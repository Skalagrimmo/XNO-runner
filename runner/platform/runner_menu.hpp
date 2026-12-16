#pragma once

#include <array>
#include <string_view>

namespace xno::runner::platform {

enum class RunnerMenu { none, main, paused, game_over };
enum class MenuAction { none, play, resume, restart, main, exit, wallet, test_run };

struct MenuButton {
    MenuAction action;
    std::string_view label;
    float left, bottom, right, top;

    constexpr bool contains(float x, float y) const noexcept {
        return x >= left && x <= right && y >= bottom && y <= top;
    }
};

constexpr MenuButton menu_button(MenuAction action, std::string_view label, float y) {
    return {action, label, 0.32F, y, 0.68F, y + 0.12F};
}

constexpr std::array<MenuButton, 4> menu_buttons(RunnerMenu menu) {
    constexpr MenuButton empty{MenuAction::none, "", 0, 0, 0, 0};
    switch (menu) {
        case RunnerMenu::main:
            return {menu_button(MenuAction::play, "PLAY OFFLINE", 0.48F),
                    menu_button(MenuAction::test_run, "TEST RUN", 0.35F),
                    menu_button(MenuAction::wallet, "XNO WALLET", 0.22F),
                    menu_button(MenuAction::exit, "EXIT", 0.09F)};
        case RunnerMenu::paused:
            return {menu_button(MenuAction::resume, "RESUME", 0.48F),
                    menu_button(MenuAction::restart, "RESTART", 0.32F),
                    menu_button(MenuAction::main, "MAIN MENU", 0.16F), empty};
        case RunnerMenu::game_over:
            return {menu_button(MenuAction::restart, "RESTART", 0.40F),
                    menu_button(MenuAction::main, "MAIN MENU", 0.23F), empty, empty};
        default: return {empty, empty, empty, empty};
    }
}

// Coordinates use the same bottom-left origin as the vector HUD.
constexpr MenuAction menu_hit(RunnerMenu menu, float x, float y) {
    for (const auto& button : menu_buttons(menu)) {
        if (button.action != MenuAction::none && button.contains(x, y)) {
            return button.action;
        }
    }
    return MenuAction::none;
}

static_assert(menu_hit(RunnerMenu::main, 0.5F, 0.54F) == MenuAction::play);
static_assert(menu_hit(RunnerMenu::main, 0.5F, 0.41F) == MenuAction::test_run);
static_assert(menu_hit(RunnerMenu::main, 0.5F, 0.28F) == MenuAction::wallet);
static_assert(menu_hit(RunnerMenu::paused, 0.5F, 0.54F) == MenuAction::resume);
static_assert(menu_hit(RunnerMenu::paused, 0.5F, 0.38F) == MenuAction::restart);
static_assert(menu_hit(RunnerMenu::paused, 0.5F, 0.22F) == MenuAction::main);
static_assert(menu_hit(RunnerMenu::game_over, 0.5F, 0.29F) == MenuAction::main);
static_assert(menu_hit(RunnerMenu::paused, 0.1F, 0.54F) == MenuAction::none);

} // namespace xno::runner::platform
