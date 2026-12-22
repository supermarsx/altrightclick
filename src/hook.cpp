/**
 * @file hook.cpp
 * @brief Low-level mouse hook logic and worker thread implementation.
 *
 * Translates a configurable source click (e.g., Alt+Left) into a right-click.
 * The hook runs on a dedicated thread with a private message loop to avoid
 * blocking the main controller/UI thread. A simple click-vs-drag discriminator
 * prevents interfering with drags: short click within a movement radius is
 * translated; long press or movement beyond radius simulates the original
 * source button instead (e.g., left-drag stays a left-drag).
 */

#include "arc/hook.h"

#include <windows.h>

#include <atomic>
#include <thread>
#include <vector>
#include <future>
#include <memory>
#include <mutex>
#include <utility>

#include "arc/click.h"
#include "arc/config.h"
#include "arc/log.h"

namespace {

/** Private hook state kept in-process. */
struct HookState {
    std::atomic<HHOOK> mouse_hook{nullptr};      ///< Current WH_MOUSE_LL hook handle.
} g_state;

const ULONG_PTR kArcInjectedTag = 0xA17C1C00;    ///< Tag for events we inject via SendInput.

std::atomic<bool> g_hookRunning{false};          ///< Worker thread running flag.
DWORD g_hookThreadId = 0;                        ///< Hook worker thread id for PostThreadMessage.
std::mutex g_hookLifecycle;                     ///< Serializes worker start and stop.
std::thread g_hookThread;                        ///< Hook worker thread handle.

using Settings = arc::config::Config;
std::shared_ptr<const Settings> g_config = std::make_shared<const Settings>();
std::shared_ptr<const Settings> g_gesture_config;  // Worker thread only; settings pinned from down to up.
// Click/drag discrimination
bool g_tracking = false;                         ///< Tracking a potential click between down/up.
POINT g_startPt{0, 0};                           ///< Mouse position at button down.
DWORD g_downTick = 0;                            ///< Tick count at button down.
}  // namespace

namespace arc::hook {

/**
 * Low-level mouse hook procedure.
 *
 * Workflow:
 * - If disabled or event is our own injection, pass-through.
 * - If required modifier(s) not held, pass-through.
 * - On trigger-button down: begin tracking; swallow original down.
 * - On move: if moved beyond radius while tracking, synthesize original source-button down and stop tracking
 *   (so drags continue to behave as expected); allow further events to pass-through.
 * - On trigger-button up while tracking: if within time/radius thresholds, inject a right click and swallow the up.
 *
 * Returns 1 to consume events we translate; otherwise delegates to next hook.
 */
LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam != 0) {
        const auto live = std::atomic_load(&g_config);
        const auto cfg = (g_tracking && g_gesture_config) ? g_gesture_config : live;
        const auto g_trigger = cfg->trigger;
        if (!cfg->enabled) {
            return CallNextHookEx(g_state.mouse_hook.load(), nCode, wParam, lParam);
        }
        PMSLLHOOKSTRUCT pMouse = reinterpret_cast<PMSLLHOOKSTRUCT>(lParam);
        if (pMouse && pMouse->dwExtraInfo == kArcInjectedTag) {
            // Ignore events we injected ourselves
            return CallNextHookEx(g_state.mouse_hook.load(), nCode, wParam, lParam);
        }

        // Ignore or treat cautiously any injected events from other processes or lower IL
        if (cfg->ignore_injected && pMouse && (pMouse->flags & (LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED))) {
            return CallNextHookEx(g_state.mouse_hook.load(), nCode, wParam, lParam);
        }

        if (cfg->disable_right_click) {
            if (wParam == WM_RBUTTONDOWN || wParam == WM_RBUTTONUP) {
                INPUT in{};
                in.type = INPUT_MOUSE;
                in.mi.dwFlags = (wParam == WM_RBUTTONDOWN) ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
                in.mi.dwExtraInfo = kArcInjectedTag;
                SendInput(1, &in, sizeof(INPUT));
                return 1;
            }
        }

        // Returns true when all configured modifiers are held down. If no combo
        // is configured, falls back to the legacy single modifier.
        auto all_mods_down = [&]() -> bool {
            if (!cfg->modifier_combo_vks.empty()) {
                for (auto vk : cfg->modifier_combo_vks) {
                    if (!(GetAsyncKeyState(static_cast<int>(vk)) & 0x8000))
                        return false;
                }
                return true;
            }
            unsigned int mvk = cfg->modifier_vk;
            return mvk ? (GetAsyncKeyState(static_cast<int>(mvk)) & 0x8000) != 0 : true;
        };

        // Returns true if wParam represents the configured trigger button down.
        auto is_down = [&](WPARAM wp, const MSLLHOOKSTRUCT *m) -> bool {
            (void)m;
            switch (g_trigger) {
            case arc::config::Config::Trigger::Left:
                return wp == WM_LBUTTONDOWN;
            case arc::config::Config::Trigger::Middle:
                return wp == WM_MBUTTONDOWN;
            case arc::config::Config::Trigger::X1:
            case arc::config::Config::Trigger::X2:
                if (wp == WM_XBUTTONDOWN) {
                    WORD xb = HIWORD(m->mouseData);
                    return (g_trigger == arc::config::Config::Trigger::X1 && xb == XBUTTON1) ||
                           (g_trigger == arc::config::Config::Trigger::X2 && xb == XBUTTON2);
                }
                return false;
            }
            return false;
        };
        // Returns true if wParam represents the configured trigger button up.
        auto is_up = [&](WPARAM wp, const MSLLHOOKSTRUCT *m) -> bool {
            (void)m;
            switch (g_trigger) {
            case arc::config::Config::Trigger::Left:
                return wp == WM_LBUTTONUP;
            case arc::config::Config::Trigger::Middle:
                return wp == WM_MBUTTONUP;
            case arc::config::Config::Trigger::X1:
            case arc::config::Config::Trigger::X2:
                if (wp == WM_XBUTTONUP) {
                    WORD xb = HIWORD(m->mouseData);
                    return (g_trigger == arc::config::Config::Trigger::X1 && xb == XBUTTON1) ||
                           (g_trigger == arc::config::Config::Trigger::X2 && xb == XBUTTON2);
                }
                return false;
            }
            return false;
        };

        if (is_down(wParam, pMouse)) {
            if (all_mods_down()) {
                // Begin tracking: suppress original left-down for potential translation
                g_gesture_config = cfg;
                g_tracking = true;
                g_startPt = pMouse->pt;
                g_downTick = GetTickCount();
                return 1;  // swallow original down
            }
        } else if (wParam == WM_MOUSEMOVE) {
            if (g_tracking) {
                // If moved beyond radius, treat as drag: synthesize left-down and stop tracking
                if (!arc::click::nearby(pMouse->pt.x, pMouse->pt.y, g_startPt.x, g_startPt.y, cfg->move_radius_px)) {
                    INPUT in{};
                    in.type = INPUT_MOUSE;
                    // Inject source button down depending on trigger
                    if (g_trigger == arc::config::Config::Trigger::Left) {
                        in.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                    } else if (g_trigger == arc::config::Config::Trigger::Middle) {
                        in.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN;
                    } else {
                        in.mi.dwFlags = MOUSEEVENTF_XDOWN;
                        in.mi.mouseData = (g_trigger == arc::config::Config::Trigger::X1) ? XBUTTON1 : XBUTTON2;
                    }
                    in.mi.dwExtraInfo = kArcInjectedTag;
                    SendInput(1, &in, sizeof(INPUT));
                    g_tracking = false;
                }
            }
        } else if (is_up(wParam, pMouse)) {
            if (g_tracking) {
                const bool within_move_radius =
                    arc::click::nearby(pMouse->pt.x, pMouse->pt.y, g_startPt.x, g_startPt.y, cfg->move_radius_px);
                const bool context =
                    arc::click::translate(GetTickCount(), g_downTick, cfg->click_time_ms, within_move_radius);
                DWORD down = MOUSEEVENTF_RIGHTDOWN, up = MOUSEEVENTF_RIGHTUP;
                DWORD data = 0;
                if (!context) {
                    // The source down was suppressed. Restore both edges for a hold
                    // (or a final displacement without an intervening MOVE).
                    if (g_trigger == Settings::Trigger::Left) {
                        down = MOUSEEVENTF_LEFTDOWN; up = MOUSEEVENTF_LEFTUP;
                    } else if (g_trigger == Settings::Trigger::Middle) {
                        down = MOUSEEVENTF_MIDDLEDOWN; up = MOUSEEVENTF_MIDDLEUP;
                    } else {
                        down = MOUSEEVENTF_XDOWN; up = MOUSEEVENTF_XUP;
                        data = g_trigger == Settings::Trigger::X1 ? XBUTTON1 : XBUTTON2;
                    }
                }
                INPUT inputs[2] = {};
                for (auto &input : inputs) {
                    input.type = INPUT_MOUSE;
                    input.mi.mouseData = data;
                    input.mi.dwExtraInfo = kArcInjectedTag;
                }
                inputs[0].mi.dwFlags = down;
                inputs[1].mi.dwFlags = up;
                SendInput(2, inputs, sizeof(INPUT));
                // Swallow the left-up corresponding to our swallowed left-down
                g_tracking = false;
                return 1;
            }
        }
    }

    return CallNextHookEx(g_state.mouse_hook.load(), nCode, wParam, lParam);
}

/**
 * Installs the WH_MOUSE_LL hook for the current process.
 * Should be called on the hook worker thread.
 */
bool install() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    HHOOK h = SetWindowsHookEx(WH_MOUSE_LL, LowLevelMouseProc, hInst, 0);
    g_state.mouse_hook.store(h);
    return h != nullptr;
}

/**
 * Uninstalls the WH_MOUSE_LL hook if previously installed.
 */
void remove() {
    HHOOK h = g_state.mouse_hook.exchange(nullptr);
    if (h) {
        UnhookWindowsHookEx(h);
    }
}

/**
 * Applies runtime configuration to the hook state.
 */
void apply_hook_config(const arc::config::Config &cfg) {
    std::atomic_store(&g_config, std::make_shared<const Settings>(cfg));
}

/**
 * Starts the hook worker thread and installs the hook.
 * The worker pumps a private message loop until @ref stop.
 *
 * @return true if the hook was installed successfully.
 */
bool start() {
    const std::lock_guard<std::mutex> lock(g_hookLifecycle);
    if (g_hookRunning.load())
        return true;
    // A worker can leave its message loop before stop() is called.
    if (g_hookThread.joinable())
        g_hookThread.join();
    g_hookThreadId = 0;
    g_hookRunning.store(true);
    std::promise<bool> ready;
    auto fut = ready.get_future();
    g_hookThread = std::thread([p = std::move(ready)]() mutable {
        g_hookThreadId = GetCurrentThreadId();
        bool ok = install();
        MSG msg{};
        PeekMessage(&msg, nullptr, 0, 0, PM_NOREMOVE);  // Ensure stop() has a queue to signal.
        p.set_value(ok);
        if (!ok) {
            arc::log::error("Hook worker: failed to install mouse hook");
            g_hookRunning.store(false);
            return;
        }
        while (GetMessage(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        remove();
        g_hookRunning.store(false);
    });
    bool ok = fut.get();
    if (!ok && g_hookThread.joinable()) {
        g_hookThread.join();
        g_hookThreadId = 0;
    }
    return ok;
}

/**
 * Requests the hook worker to quit and waits for it to join.
 */
void stop() {
    const std::lock_guard<std::mutex> lock(g_hookLifecycle);
    if (g_hookRunning.load() && g_hookThreadId)
        PostThreadMessage(g_hookThreadId, WM_QUIT, 0, 0);
    // Finished std::threads are still joinable and must be drained before reuse.
    if (g_hookThread.joinable())
        g_hookThread.join();
    g_hookThreadId = 0;
    g_hookRunning.store(false);
}

}  // namespace arc::hook
