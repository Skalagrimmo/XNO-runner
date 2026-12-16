#include "runner/core/runner_replay.hpp"
#include <charconv>
#include <fstream>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: xno_reward_verify <seed> <replay.xnr>\n";
        return 64;
    }
    std::uint64_t seed = 0;
    const std::string_view arg(argv[1]);
    const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), seed);
    if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size() || seed == 0)
        return 64;
    std::ifstream file(argv[2], std::ios::binary | std::ios::ate);
    if (!file || file.tellg() > 4 * 1024 * 1024) return 65;
    file.seekg(0);
    xno::runner::RunnerReplay replay{};
    std::string error;
    if (!xno::runner::read_runner_replay(file, replay, &error,
                                       xno::runner::kRewardMaxFrames)) {
        std::cerr << error << '\n';
        return 65;
    }
    const auto result = xno::runner::verify_reward_replay(replay, seed);
    if (!result.success) {
        std::cerr << result.error << '\n';
        return 2;
    }
    std::cout << "{\"score\":" << result.final_state.score
              << ",\"simulation_ticks\":" << result.final_state.simulation_ticks
              << ",\"obstacles_cleared\":" << result.final_state.obstacles_cleared
              << "}\n";
}
