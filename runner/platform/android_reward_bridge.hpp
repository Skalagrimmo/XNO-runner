#pragma once
#include <cstdint>
#include <string>
#include <charconv>
#include <limits>
#include <SDL3/SDL.h>
#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>
#endif

namespace xno::runner::platform {
#if defined(__ANDROID__)
class AndroidRewardCall {
public:
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    jobject activity = env ? static_cast<jobject>(SDL_GetAndroidActivity()) : nullptr;
    jclass type = activity ? env->GetObjectClass(activity) : nullptr;
    ~AndroidRewardCall() {
        if (env && env->ExceptionCheck()) {
            env->ExceptionClear();
            SDL_Log("Android reward bridge call failed");
        }
        if (type) env->DeleteLocalRef(type);
        if (activity) env->DeleteLocalRef(activity);
    }
    jmethodID method(const char* name, const char* signature) {
        return type ? env->GetMethodID(type, name, signature) : nullptr;
    }
};
inline void reward_void(const char* method) {
    AndroidRewardCall call;
    if (auto id = call.method(method, "()V"))
        call.env->CallVoidMethod(call.activity, id);
}
inline void reward_wallet() { reward_void("openRewardWallet"); }
inline void reward_abandon() { reward_void("abandonTestRun"); }
inline std::uint64_t reward_seed() {
    AndroidRewardCall call;
    auto id = call.method("takeTestSeed", "()Ljava/lang/String;");
    if (!id) return 0;
    auto value = static_cast<jstring>(call.env->CallObjectMethod(call.activity, id));
    if (!value || call.env->ExceptionCheck()) return 0;
    const char* chars = call.env->GetStringUTFChars(value, nullptr);
    std::uint64_t seed = 0;
    if (chars) {
        std::string text(chars);
        auto r = std::from_chars(text.data(), text.data()+text.size(), seed);
        if (r.ec != std::errc{} || r.ptr != text.data()+text.size()) seed = 0;
        call.env->ReleaseStringUTFChars(value, chars);
    }
    call.env->DeleteLocalRef(value);
    return seed;
}
inline void reward_submit(const std::string& trace) {
    AndroidRewardCall call;
    auto id = call.method("submitTestReplay", "([B)V");
    if (!id || trace.empty() || trace.size() > 4U*1024U*1024U) {
        reward_abandon();
        return;
    }
    const auto length = static_cast<jsize>(trace.size());
    auto bytes = call.env->NewByteArray(length);
    if (!bytes) return;
    call.env->SetByteArrayRegion(bytes, 0, length,
        reinterpret_cast<const jbyte*>(trace.data()));
    if (!call.env->ExceptionCheck())
        call.env->CallVoidMethod(call.activity, id, bytes);
    call.env->DeleteLocalRef(bytes);
}
#else
inline void reward_wallet() { SDL_Log("Reward wallet is available on Android only."); }
inline void reward_abandon() {}
inline std::uint64_t reward_seed() { return 0; }
inline void reward_submit(const std::string&) {}
#endif
} // namespace xno::runner::platform
