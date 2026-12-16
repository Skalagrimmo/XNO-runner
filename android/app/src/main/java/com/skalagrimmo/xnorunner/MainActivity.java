package com.skalagrimmo.xnorunner;

import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.text.InputType;
import android.widget.*;
import android.view.ViewGroup;
import org.libsdl.app.SDLActivity;
import org.json.JSONObject;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Test-only reward UI; all HTTP work is on a single worker, never on SDL's thread. */
public final class MainActivity extends SDLActivity {
    private static final int MAX_BYTES = 4 * 1024 * 1024;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private static final class Challenge {
        final String base, id, seed;
        final long expires;
        Challenge(String b, JSONObject j) throws Exception {
            base = b; id = j.getString("challenge_id"); seed = j.getString("seed");
            expires = j.getLong("expires_at");
            if (!id.matches("[0-9a-f]{48}") || !seed.matches("[0-9]{1,20}") ||
                Long.parseUnsignedLong(seed) == 0 || j.getInt("ruleset") != 4 ||
                !"test".equals(j.getString("mode")) || expired())
                throw new IOException("Invalid test challenge");
        }
        boolean expired() { return System.currentTimeMillis()/1000 >= expires; }
    }
    private Challenge prepared, active, pendingChallenge;
    private byte[] pending;
    private boolean busy;
    private String status = "No test challenge prepared.";
    private TextView statusView;

    private SharedPreferences prefs() { return getSharedPreferences("xno_test", MODE_PRIVATE); }
    private static String baseUrl(String raw) throws Exception {
        URI u = new URI(raw.trim());
        String host = u.getHost();
        String path = u.getRawPath();
        if (host == null || u.getRawUserInfo() != null || u.getRawQuery() != null ||
            u.getRawFragment() != null || (path != null && !path.isEmpty() && !path.equals("/")))
            throw new IOException("Enter a server origin, without a path");
        if (!"https".equalsIgnoreCase(u.getScheme()) &&
            !("http".equalsIgnoreCase(u.getScheme()) && "127.0.0.1".equals(host)))
            throw new IOException("Use HTTPS or http://127.0.0.1 for local testing");
        return u.getScheme().toLowerCase(java.util.Locale.ROOT) + "://" + u.getRawAuthority();
    }
    private static JSONObject request(String url, byte[] body) throws Exception {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        try {
            c.setConnectTimeout(5000); c.setReadTimeout(12000);
            c.setInstanceFollowRedirects(false);
            c.setRequestMethod("POST"); c.setDoOutput(true);
            c.setRequestProperty("Content-Type", "application/octet-stream");
            c.setFixedLengthStreamingMode(body.length);
            try (OutputStream out = c.getOutputStream()) { out.write(body); }
            int code = c.getResponseCode();
            if (code < 200 || code >= 300) throw new IOException("Server HTTP " + code);
            try (InputStream in = c.getInputStream();
                 ByteArrayOutputStream out = new ByteArrayOutputStream()) {
                byte[] buf = new byte[1024]; int n;
                while ((n = in.read(buf)) != -1) {
                    if (out.size()+n > 16384) throw new IOException("Response too large");
                    out.write(buf, 0, n);
                }
                return new JSONObject(new String(out.toByteArray(), StandardCharsets.UTF_8));
            }
        } finally { c.disconnect(); }
    }
    private synchronized void update(String s) {
        status = s;
        runOnUiThread(() -> {
            synchronized (MainActivity.this) {
                if (statusView != null) statusView.setText(status);
            }
        });
    }
    private void saveSettings(EditText address, EditText server) throws Exception {
        String a = address.getText().toString().trim();
        if (!a.isEmpty() && !a.matches("(nano_|xrb_)[13][13456789abcdefghijkmnopqrstuwxyz]{59}"))
            throw new IOException("Invalid Nano address format");
        String b = baseUrl(server.getText().toString());
        prefs().edit().putString("address", a).putString("server", b).apply();
    }
    public void openRewardWallet() {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            LinearLayout panel = new LinearLayout(this);
            panel.setOrientation(LinearLayout.VERTICAL);
            int pad = (int)(16 * getResources().getDisplayMetrics().density);
            panel.setPadding(pad, pad/2, pad, pad/2);
            TextView balance = new TextView(this);
            balance.setText("TEST MODE | Balance: 0 XNO\nNo real payouts. Address stored locally only.");
            panel.addView(balance);
            EditText address = new EditText(this);
            address.setHint("Public nano_ receive address (optional)");
            address.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
            address.setSingleLine(true);
            address.setText(prefs().getString("address", ""));
            panel.addView(address);
            EditText server = new EditText(this);
            server.setHint("Test server URL");
            server.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
            server.setSingleLine(true);
            server.setText(prefs().getString("server", "http://127.0.0.1:8765"));
            panel.addView(server);
            TextView info = new TextView(this);
            synchronized (this) { statusView = info; info.setText(status); }
            panel.addView(info);
            Button save = new Button(this); save.setText("SAVE SETTINGS");
            save.setOnClickListener(v -> {
                try { saveSettings(address, server); Toast.makeText(this, "Saved locally", Toast.LENGTH_SHORT).show(); }
                catch (Exception e) { update(e.getMessage()); }
            });
            panel.addView(save);
            Button prepare = new Button(this); prepare.setText("PREPARE TEST RUN");
            prepare.setOnClickListener(v -> {
                try { saveSettings(address, server); prepareChallenge(baseUrl(server.getText().toString())); }
                catch (Exception e) { update(e.getMessage()); }
            });
            panel.addView(prepare);
            Button retry = new Button(this); retry.setText("RETRY SUBMISSION");
            retry.setOnClickListener(v -> retrySubmission());
            panel.addView(retry);
            Button discard = new Button(this); discard.setText("DISCARD PENDING TEST");
            discard.setOnClickListener(v -> discardPending());
            panel.addView(discard);
            ScrollView scroll = new ScrollView(this); scroll.addView(panel);
            AlertDialog dialog = new AlertDialog.Builder(this).setTitle("XNO WALLET")
                .setView(scroll).setPositiveButton("CLOSE", null).create();
            dialog.setOnDismissListener(d -> { synchronized (this) {
                if (statusView == info) statusView = null;
            }});
            dialog.show();
        });
    }
    private synchronized void prepareChallenge(String base) {
        if (busy || active != null || pending != null) { update("Finish or discard pending test first."); return; }
        prepared = null; busy = true; update("Requesting test challenge...");
        worker.execute(() -> {
            try {
                Challenge c = new Challenge(base, request(base + "/v1/challenges", new byte[0]));
                synchronized (this) { prepared = c; busy = false; update("Ready. Close wallet and tap TEST RUN."); }
            } catch (Exception e) {
                synchronized (this) { busy = false; update("Challenge failed: " + e.getMessage()); }
            }
        });
    }
    public synchronized String takeTestSeed() {
        if (busy || pending != null || prepared == null || prepared.expired()) {
            update("Prepare a fresh test challenge first.");
            return "";
        }
        active = prepared; prepared = null; update("Test run active.");
        return active.seed;
    }
    public synchronized void abandonTestRun() {
        if (active != null) { active = null; update("Test run abandoned; no reward."); }
    }
    public synchronized void submitTestReplay(byte[] replay) {
        if (active == null || replay.length == 0 || replay.length > MAX_BYTES) {
            abandonTestRun(); return;
        }
        pendingChallenge = active; active = null; pending = replay;
        retrySubmission();
    }
    private synchronized void retrySubmission() {
        if (busy) return;
        if (pending == null) { update("No submission waiting."); return; }
        final Challenge c = pendingChallenge; final byte[] bytes = pending;
        // Retry even after expiry: the server may already have accepted these exact bytes.
        busy = true; update("Verifying test replay...");
        worker.execute(() -> {
            try {
                JSONObject result = request(c.base + "/v1/runs/" + c.id, bytes);
                if (!c.id.equals(result.getString("challenge_id")) ||
                    !result.getBoolean("verified") || !"test".equals(result.getString("mode")) ||
                    !"0".equals(result.getString("reward_raw")))
                    throw new IOException("Unexpected test response");
                synchronized (this) {
                    pending = null; pendingChallenge = null; busy = false;
                    update("VERIFIED | Score: " + result.getLong("score") + " | Reward: 0 XNO");
                }
            } catch (Exception e) {
                synchronized (this) { busy = false; update("Submission failed: " + e.getMessage() + ". Retry or discard."); }
            }
        });
    }
    private synchronized void discardPending() {
        if (busy || active != null) return;
        pending = null; pendingChallenge = null; prepared = null; update("Test discarded.");
    }
    @Override protected void onDestroy() {
        worker.shutdownNow();
        super.onDestroy();
    }
}
