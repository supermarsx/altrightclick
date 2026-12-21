/**
 * @file config_test.cpp
 * @brief Regression tests for arc::config load/save helpers.
 */

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>

#include "arc/config.h"

using arc::config::Config;

/**
 * @brief Write a temporary config file to exercise parser behavior.
 *
 * @param name Relative file name used for writing.
 * @param content File content.
 * @return Path of the file that was written.
 */
static std::string write_temp_file(const std::string &name, const std::string &content) {
    // Write to current working directory used by ctest
    std::string path = name;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
    out.close();
    return path;
}

/**
 * @brief Minimal assertion helper printing failures to stderr.
 *
 * @param cond Condition that must hold.
 * @param msg Description printed on failure.
 */
static void expect(bool cond, const char *msg) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s\n", msg);
        std::exit(1);
    }
}

/** @brief Entry point for config load/save regression tests. */
int main() {
    // Defaults
    {
        Config defaults = arc::config::load("nonexistent.ini");
        expect(defaults.enabled == true, "enabled default true");
        expect(defaults.show_tray == true, "show_tray default true");
        expect(defaults.modifier_vk != 0u, "modifier default non-zero");
        expect(defaults.exit_hotkey_enabled == true, "exit hotkey enabled by default");
        expect(!defaults.exit_hotkey_combo_vks.empty(), "exit combo default non-empty");
        expect(defaults.exit_vk == defaults.exit_hotkey_combo_vks.front(), "exit vk mirrors combo head");
        expect(defaults.ignore_injected == true, "ignore_injected default true");
        expect(defaults.click_time_ms == 250u, "click_time_ms default 250");
        expect(defaults.move_radius_px == 6, "move_radius_px default 6");
        expect(defaults.log_thread_id == false, "log_thread_id default false");
    }

    // Parse a custom config
    {
        const char *cfg = "enabled=false\n"
                          "show_tray=false\n"
                          "modifier=ALT+CTRL\n"
                          "exit_key=CTRL+ALT+Q\n"
                          "ignore_injected=false\n"
                          "click_time_ms=333\n"
                          "move_radius_px=9\n"
                          "trigger=X2\n"
                          "log_level=debug\n"
                          "log_file=mylog.txt\n"
                          "log_thread_id=true\n"
                          "watch_config=true\n";
        std::string path = write_temp_file("config_test.ini", cfg);
        Config c = arc::config::load(path);
        expect(c.enabled == false, "enabled parsed false");
        expect(c.show_tray == false, "show_tray parsed false");
        expect(!c.modifier_combo_vks.empty(), "modifier combo parsed");
        expect(c.modifier_combo_vks.size() == 2, "modifier combo size 2");
        expect(c.exit_hotkey_combo_vks.size() == 3, "exit hotkey combo parsed");
        expect(c.exit_hotkey_enabled == true, "exit hotkey enabled");
        expect(c.ignore_injected == false, "ignore_injected parsed false");
        expect(c.click_time_ms == 333u, "click_time_ms parsed 333");
        expect(c.move_radius_px == 9, "move_radius_px parsed 9");
        expect(c.trigger == Config::Trigger::X2, "trigger parsed X2");
        expect(c.log_level == std::string("debug"), "log_level parsed debug");
        expect(c.log_file == std::string("mylog.txt"), "log_file parsed");
        expect(c.log_thread_id == true, "log_thread_id parsed true");
        expect(c.watch_config == true, "watch_config parsed true");
        std::remove(path.c_str());
    }

    // Disabled exit hotkey
    {
        const char *cfg = "exit_key=DISABLED\n";
        std::string path = write_temp_file("config_exit_disabled.ini", cfg);
        Config c = arc::config::load(path);
        expect(c.exit_hotkey_enabled == false, "exit hotkey disabled via config");
        expect(c.exit_hotkey_combo_vks.empty(), "exit combo cleared when disabled");
        expect(c.exit_vk == 0u, "exit vk cleared when disabled");
        std::remove(path.c_str());
    }

    // Round-trip save and load
    {
        Config w;
        w.enabled = false;
        w.show_tray = true;
        w.modifier_combo_vks = {0x12 /*ALT*/, 0x11 /*CTRL*/};
        w.modifier_vk = 0x12;
        w.exit_hotkey_combo_vks = {VK_CONTROL, VK_MENU, static_cast<unsigned int>('Q')};
        w.exit_vk = VK_CONTROL;
        w.exit_hotkey_enabled = true;
        w.ignore_injected = true;
        w.click_time_ms = 123;
        w.move_radius_px = 7;
        w.trigger = Config::Trigger::Middle;
        w.log_level = "warn";
        w.log_file = "test_output.log";
        w.watch_config = false;
        w.log_thread_id = true;
        std::string out = "config_roundtrip.ini";
        expect(arc::config::save(out, w), "save_config success");
        Config r = arc::config::load(out);
        expect(r.enabled == w.enabled, "roundtrip enabled");
        expect(r.show_tray == w.show_tray, "roundtrip show_tray");
        expect(r.modifier_vk == w.modifier_vk, "roundtrip modifier_vk representative");
        expect(r.exit_hotkey_combo_vks == w.exit_hotkey_combo_vks, "roundtrip exit combo");
        expect(r.exit_hotkey_enabled == w.exit_hotkey_enabled, "roundtrip exit enabled flag");
        expect(r.ignore_injected == w.ignore_injected, "roundtrip ignore_injected");
        expect(r.click_time_ms == w.click_time_ms, "roundtrip click_time_ms");
        expect(r.move_radius_px == w.move_radius_px, "roundtrip move_radius_px");
        expect(r.trigger == w.trigger, "roundtrip trigger");
        expect(r.log_level == w.log_level, "roundtrip log_level");
        expect(r.log_file == w.log_file, "roundtrip log_file");
        expect(r.log_thread_id == w.log_thread_id, "roundtrip log_thread_id");
        std::remove(out.c_str());
    }

    // Path precedence uses synthetic directories only. Never open or unlink
    // default_path(): that may be someone's real roaming or portable config.
    {
        const auto portable = std::filesystem::current_path() / "portable";
        const auto profile = std::filesystem::current_path() / "profile";
        std::filesystem::create_directories(portable);
        const auto fallback = profile / "altrightclick" / "config.ini";
        expect(arc::config::select_path(portable, profile) == fallback, "roaming fallback");
        expect(arc::config::select_path(portable, {}) == portable / "config.ini", "lookup failure fallback");
        std::ofstream(portable / "config.ini") << "enabled=false\n";
        expect(arc::config::select_path(portable, profile) == portable / "config.ini", "portable takes precedence");
    }

    std::printf("[OK] config tests passed\n");
    return 0;
}
