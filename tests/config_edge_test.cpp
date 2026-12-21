/**
 * @file config_edge_test.cpp
 * @brief Edge-case regression tests for arc::config parsing.
 */

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "arc/config.h"

using arc::config::Config;

/**
 * @brief Write a temporary config file with the provided contents.
 */
static std::string write_tmp(const std::string &name, const std::string &content) {
    std::ofstream out(name, std::ios::binary | std::ios::trunc);
    out << content;
    out.close();
    return name;
}

/**
 * @brief Minimal assertion helper used by this test.
 */
static void expect(bool cond, const char *msg) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s\n", msg);
        std::exit(1);
    }
}

/** @brief Entry point for config edge-case tests. */
int main() {
    // Case-insensitive keys/values, whitespace, comments
    {
        const char *cfg = "; comment\n"
                          " # another\n"
                          "  Enabled = FaLsE  \n"
                          "  SHOW_TRAY = true\n"
                          "  modifier = alt , ctrl \n"
                          "  exit_key = esc \n"
                          "  trigger = mbutton \n"
                          "  click_time_ms = 99999  \n"  // ignored (out of range)
                          "  move_radius_px = -2 \n"     // ignored (out of range), stays default
                          "  log_thread_id = TRUE\n";
        std::string path = write_tmp("config_edge_case.ini", cfg);
        Config c = arc::config::load(path);
        expect(c.enabled == false, "enabled parsed false (case-insensitive)");
        expect(c.show_tray == true, "show_tray parsed true");
        expect(c.modifier_combo_vks.size() == 2, "modifier combo via commas and whitespace");
        expect(c.exit_hotkey_enabled == true, "exit hotkey enabled");
        expect(!c.exit_hotkey_combo_vks.empty(), "exit combo parsed");
        expect(c.trigger == Config::Trigger::Middle, "trigger synonyms parsed (mbutton->Middle)");
        expect(c.click_time_ms == 250u, "out-of-range click_time_ms ignored -> default 250");
        expect(c.move_radius_px == 6, "negative radius ignored -> default 6");
        expect(c.log_thread_id == true, "log_thread_id parsed case-insensitive true");
        std::remove(path.c_str());
    }

    // Unknown modifier should keep default; unknown tokens in combo are ignored
    {
        const char *cfg = "modifier=UNKNOWN\n";
        std::string path = write_tmp("config_unknown_modifier.ini", cfg);
        Config c = arc::config::load(path);
        expect(c.modifier_vk != 0u, "unknown modifier leaves default non-zero");
        std::remove(path.c_str());
    }

    // Combo list via '+'
    {
        const char *cfg = "modifier=ALT+CTRL+SHIFT\n";
        std::string path = write_tmp("config_combo_plus.ini", cfg);
        Config c = arc::config::load(path);
        expect(c.modifier_combo_vks.size() >= 3, "modifier combo via plus parsed");
        std::remove(path.c_str());
    }

    // Save includes recomposed combo with '+'
    {
        Config w;
        w.modifier_combo_vks = {VK_MENU, VK_CONTROL};
        w.modifier_vk = VK_MENU;
        std::string out = "config_save_format.ini";
        expect(arc::config::save(out, w), "save_config success for combo");
        std::ifstream in(out);
        std::string txt((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        expect(txt.find("modifier=ALT+CTRL") != std::string::npos, "saved modifier combo contains ALT+CTRL");
        std::remove(out.c_str());
    }

    // Trigger synonyms X buttons
    {
        const char *cfg = "trigger=xbutton1\n";
        std::string p1 = write_tmp("config_x1.ini", cfg);
        Config c1 = arc::config::load(p1);
        expect(c1.trigger == Config::Trigger::X1, "xbutton1 -> X1");
        std::remove(p1.c_str());

        const char *cfg2 = "trigger=X2\n";
        std::string p2 = write_tmp("config_x2.ini", cfg2);
        Config c2 = arc::config::load(p2);
        expect(c2.trigger == Config::Trigger::X2, "X2 parsed");
        std::remove(p2.c_str());
    }

    // Read aliases from a user-style config and reserialize/reparse them.
    {
        const auto src = write_tmp("config_keys.ini",
                                   "modifier=Control, super, shift, F1, F24, 9\n"
                                   "exit_key=space+tab+return+bksp+del+ins+home+end+pageup+pagedown+up+down+left+right+"
                                   "caps+break\n"
                                   "click_time_ms=5000\nmove_radius_px=100\ndisable_right_click=false\n"
                                   "persistence_enabled=yes\npersistence_max_restarts=-1\n"
                                   "persistence_window_sec=0\npersistence_backoff_ms=75\n"
                                   "persistence_backoff_max_ms=125\npersistence_stop_timeout_ms=250\n");
        const auto cfg = arc::config::load(src);
        const std::vector<unsigned int> mods{VK_CONTROL, VK_LWIN, VK_SHIFT, VK_F1, VK_F24, '9'};
        const std::vector<unsigned int> exit_keys{
            VK_SPACE, VK_TAB, VK_RETURN, VK_BACK, VK_DELETE, VK_INSERT, VK_HOME, VK_END,
            VK_PRIOR, VK_NEXT, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_CAPITAL, VK_PAUSE};
        expect(cfg.modifier_combo_vks == mods, "parse modifier aliases exactly");
        expect(cfg.exit_hotkey_combo_vks == exit_keys, "parse exit key aliases exactly");
        expect(cfg.click_time_ms == 5000 && cfg.move_radius_px == 100, "accept documented inclusive limits");
        expect(!cfg.disable_right_click && cfg.persistence_enabled, "parse explicit behavior toggles");
        expect(cfg.persistence_max_restarts == 0 && cfg.persistence_window_sec == 1, "clamp restart limits");
        expect(cfg.persistence_backoff_ms == 75 && cfg.persistence_backoff_max_ms == 125 &&
                   cfg.persistence_stop_timeout_ms == 250, "parse persistence timing settings");
        expect(arc::config::save("config_keys_saved.ini", cfg), "save aliases as canonical keys");
        const auto saved = arc::config::load("config_keys_saved.ini");
        expect(saved.modifier_combo_vks == mods && saved.exit_hotkey_combo_vks == exit_keys, "roundtrip key aliases");
        expect(saved.persistence_enabled && saved.persistence_backoff_max_ms == 125, "roundtrip timing flags");
    }

    // Reject malformed numeric values (not merely out-of-range ones).
    {
        const auto src = write_tmp("config_invalid.ini",
                                   "line without equals\nmodifier=Fxx\nclick_time_ms=NaN\nmove_radius_px=NaN\n"
                                   "persistence_max_restarts=NaN\npersistence_window_sec=NaN\n"
                                   "persistence_backoff_ms=NaN\npersistence_backoff_max_ms=NaN\n"
                                   "persistence_stop_timeout_ms=NaN\n");
        const auto cfg = arc::config::load(src);
        const Config defaults;
        expect(cfg.modifier_vk == defaults.modifier_vk && cfg.modifier_combo_vks.empty(), "reject malformed key");
        expect(cfg.click_time_ms == defaults.click_time_ms && cfg.move_radius_px == defaults.move_radius_px,
               "preserve default gesture bounds after malformed inputs");
        expect(cfg.persistence_max_restarts == defaults.persistence_max_restarts &&
                   cfg.persistence_window_sec == defaults.persistence_window_sec &&
                   cfg.persistence_backoff_ms == defaults.persistence_backoff_ms &&
                   cfg.persistence_backoff_max_ms == defaults.persistence_backoff_max_ms &&
                   cfg.persistence_stop_timeout_ms == defaults.persistence_stop_timeout_ms,
               "preserve default persistence settings after malformed inputs");
    }

    std::printf("[OK] config edge tests passed\n");
    return 0;
}
