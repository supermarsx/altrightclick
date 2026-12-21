// Exercise the compiled hook callback with synthetic values only.
// OS input, injection, hook registration and downstream dispatch are replaced.
#include <windows.h>
#include <cstdlib>
#include <vector>

namespace fixture {
DWORD tick = 0;
bool held = false;
std::vector<INPUT> sent;
int released_key = -1;
SHORT WINAPI keys(int vk) { return held && vk != released_key ? static_cast<SHORT>(0x8000) : 0; }
DWORD WINAPI ticks() { return tick; }
UINT WINAPI send(UINT n, LPINPUT p, int) {
    sent.insert(sent.end(), p, p + n);
    return n;
}
LRESULT WINAPI next(HHOOK, int, WPARAM, LPARAM) { return 91; }
HHOOK WINAPI reject_hook(int, HOOKPROC, HINSTANCE, DWORD) { std::abort(); }
void check(bool value) { if (!value) std::abort(); }
}  // namespace fixture

#define GetAsyncKeyState fixture::keys
#define GetTickCount fixture::ticks
#define SendInput fixture::send
#define CallNextHookEx fixture::next
#undef SetWindowsHookEx
#define SetWindowsHookEx fixture::reject_hook
// Compile the actual callback against the harmless test substitutes defined above.
#include "../src/hook.cpp"  // NOLINT(build/include)
#undef GetAsyncKeyState
#undef GetTickCount
#undef SendInput
#undef CallNextHookEx
#undef SetWindowsHookEx

int main() {
    using fixture::check;
    using fixture::held;
    using fixture::released_key;
    using fixture::sent;
    using fixture::tick;
    using arc::hook::LowLevelMouseProc;
    using Config = arc::config::Config;
    MSLLHOOKSTRUCT mouse{};
    auto event = [&](WPARAM msg) {
        return LowLevelMouseProc(HC_ACTION, msg, reinterpret_cast<LPARAM>(&mouse));
    };
    Config cfg;
    for (auto trigger : {Config::Trigger::Left, Config::Trigger::Middle, Config::Trigger::X1, Config::Trigger::X2}) {
        cfg.trigger = trigger;
        cfg.disable_right_click = false;
        arc::hook::apply_hook_config(cfg);
        const bool x = trigger == Config::Trigger::X1 || trigger == Config::Trigger::X2;
        const DWORD side = trigger == Config::Trigger::X1 ? XBUTTON1 : XBUTTON2;
        const bool left = trigger == Config::Trigger::Left;
        const WPARAM down = x ? WM_XBUTTONDOWN : left ? WM_LBUTTONDOWN : WM_MBUTTONDOWN;
        const WPARAM up = x ? WM_XBUTTONUP : left ? WM_LBUTTONUP : WM_MBUTTONUP;
        const DWORD want_down = x ? MOUSEEVENTF_XDOWN : left ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_MIDDLEDOWN;
        const DWORD want_up = x ? MOUSEEVENTF_XUP : left ? MOUSEEVENTF_LEFTUP : MOUSEEVENTF_MIDDLEUP;
        mouse = {};
        mouse.mouseData = x ? side << 16 : 0;
        held = false;
        check(event(down) == 91 && event(up) == 91);
        held = true;
        for (auto duration : {250u, 251u}) {
            sent.clear();
            tick = 0;
            check(event(down) == 1);
            tick = duration;
            check(event(up) == 1 && sent.size() == 2);
            check(sent[0].mi.dwFlags == (duration == 250 ? MOUSEEVENTF_RIGHTDOWN : want_down));
            check(sent[1].mi.dwFlags == (duration == 250 ? MOUSEEVENTF_RIGHTUP : want_up));
            check(sent[0].mi.mouseData == (duration > 250 && x ? side : 0));
        }
        sent.clear();
        check(event(down) == 1);
        mouse.pt.x += 7;
        check(event(WM_MOUSEMOVE) == 91 && sent.size() == 1 && sent.front().mi.dwFlags == want_down);
        check(event(up) == 91);
        mouse.flags = LLMHF_INJECTED;
        sent.clear();
        check(event(down) == 91 && event(up) == 91 && sent.empty());
    }
    mouse = {};
    cfg.trigger = Config::Trigger::Left;
    cfg.disable_right_click = true;
    arc::hook::apply_hook_config(cfg);
    sent.clear();
    check(event(WM_RBUTTONDOWN) == 1 && event(WM_RBUTTONUP) == 1 && sent.size() == 2);
    check(sent[0].mi.dwFlags == MOUSEEVENTF_LEFTDOWN && sent[1].mi.dwFlags == MOUSEEVENTF_LEFTUP);
    mouse.dwExtraInfo = sent[0].mi.dwExtraInfo;
    check(event(WM_RBUTTONUP) == 91 && sent.size() == 2);
    mouse = {};
    cfg.modifier_combo_vks = {VK_MENU, VK_CONTROL};
    cfg.disable_right_click = false;
    arc::hook::apply_hook_config(cfg);
    sent.clear();
    released_key = VK_CONTROL;
    check(event(WM_LBUTTONDOWN) == 91 && event(WM_LBUTTONUP) == 91 && sent.empty());
    released_key = -1;
    tick = 0;
    check(event(WM_LBUTTONDOWN) == 1);
    // Finishing an already suppressed gesture uses the old configuration;
    // a new gesture must use the updated, disabled configuration.
    cfg.enabled = false;
    cfg.trigger = Config::Trigger::Middle;
    arc::hook::apply_hook_config(cfg);
    check(event(WM_LBUTTONUP) == 1 && sent.size() == 2);
    check(sent[0].mi.dwFlags == MOUSEEVENTF_RIGHTDOWN && sent[1].mi.dwFlags == MOUSEEVENTF_RIGHTUP);
    check(event(WM_MBUTTONDOWN) == 91 && event(WM_MBUTTONUP) == 91 && sent.size() == 2);
    check(LowLevelMouseProc(-1, WM_LBUTTONDOWN, 0) == 91);
    check(LowLevelMouseProc(HC_ACTION, WM_LBUTTONDOWN, 0) == 91);
    return 0;
}
