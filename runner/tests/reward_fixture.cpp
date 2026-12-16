#include "runner/core/runner_replay.hpp"
#include <cassert>
#include <charconv>
#include <fstream>
#include <string_view>

using namespace xno::runner;
int main(int argc, char** argv) {
    if (argc != 3) return 64;
    std::uint64_t seed = 0;
    const std::string_view arg(argv[1]);
    const auto p = std::from_chars(arg.data(), arg.data()+arg.size(), seed);
    if (p.ec != std::errc{} || p.ptr != arg.data()+arg.size() || seed == 0) return 64;
    RunnerGame game(seed);
    RunnerReplayRecorder recorder(seed);
    const int lane = game.obstacles().front().blocked_lane;
    recorder.step(game, {.lane_delta = lane - 1, .start = true});
    for (int i = 0; i < 600 && game.state().status != RunStatus::crashed; ++i)
        recorder.step(game, {});
    assert(game.state().status == RunStatus::crashed);
    recorder.finish(game);
    const auto good = recorder.replay();
    const auto result = verify_reward_replay(good, seed);
    assert(result.success && result.final_state.score == game.state().score);
    assert(!verify_reward_replay(good, seed ^ 1U).success);
    auto bad = good;
    bad.config.base_speed = 9.0F;
    assert(!verify_reward_replay(bad, seed).success);
    bad = good;
    bad.checkpoints.clear();
    assert(!verify_reward_replay(bad, seed).success);
    bad = good;
    bad.checkpoints.back().state_hash ^= 1U;
    assert(!verify_reward_replay(bad, seed).success);
    bad = good;
    bad.events.front().input.restart = true;
    assert(!verify_reward_replay(bad, seed).success);
    RunnerGame unfinished(seed);
    RunnerReplayRecorder short_recorder(seed);
    short_recorder.step(unfinished, {.start = true});
    short_recorder.finish(unfinished);
    assert(!verify_reward_replay(short_recorder.replay(), seed).success);
    std::ofstream file(argv[2]);
    return write_runner_replay(file, good) ? 0 : 1;
}
