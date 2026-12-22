// Feed a fake tray window, shell and menu selection to the production code.
// No native windows, menus, pointer queries, shell launches or notifications.
#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "arc/config.h"
#include "arc/hook.h"
#include "arc/persistence.h"
#include "arc/tray.h"

namespace fixture {
HWND window() { return reinterpret_cast<HWND>(static_cast<UINT_PTR>(55)); }
HMENU menu() { return reinterpret_cast<HMENU>(static_cast<UINT_PTR>(66)); }
LONG_PTR context = 0;
WNDPROC procedure = nullptr;
UINT selection = 0;
std::vector<std::pair<UINT_PTR, std::wstring>> labels;
int adds = 0, deletes = 0, destroys = 0, popups = 0, menus_closed = 0, exits = 0, applied = 0, saves = 0;
bool save_ok = true;
std::vector<std::wstring> notices;
std::wstring opened;

std::mutex loop_mutex;
std::condition_variable cv;
bool waiting = false, delivered = false, stop_requested = false;
int dispatches = 0;

void require(bool ok) {
    if (!ok)
        std::abort();
}

BOOL WINAPI cursor(LPPOINT point) {
    *point = POINT{20, 40};
    return TRUE;
}

BOOL WINAPI foreground(HWND hwnd) {
    require(hwnd == window());
    return TRUE;
}

LONG_PTR WINAPI get_context(HWND hwnd, int index) {
    require(hwnd == window() && index == GWLP_USERDATA);
    return context;
}

LONG_PTR WINAPI set_context(HWND hwnd, int index, LONG_PTR value) {
    require(hwnd == window() && index == GWLP_USERDATA);
    const auto old = context;
    context = value;
    return old;
}

HMENU WINAPI create_menu() {
    labels.clear();
    ++popups;
    return menu();
}

BOOL WINAPI add_item(HMENU h, UINT flags, UINT_PTR id, LPCWSTR name) {
    require(h == menu() && (flags == MF_STRING || flags == MF_SEPARATOR));
    if (name)
        labels.emplace_back(id, name);
    return TRUE;
}

BOOL WINAPI show_menu(HMENU h, UINT flags, int x, int y, int reserved, HWND hwnd, const RECT *rect) {
    require(h == menu() && flags == (TPM_RETURNCMD | TPM_NONOTIFY) && x == 20 && y == 40 &&
            !reserved && hwnd == window() && !rect);
    return static_cast<BOOL>(selection);
}

BOOL WINAPI destroy_menu(HMENU h) {
    require(h == menu());
    ++menus_closed;
    return TRUE;
}

LRESULT WINAPI default_proc(HWND hwnd, UINT, WPARAM, LPARAM) {
    require(hwnd == window());
    return 125;
}

BOOL WINAPI destroy_window(HWND hwnd) {
    require(hwnd == window());
    ++destroys;
    return TRUE;
}

ATOM WINAPI register_window(const WNDCLASSEXW *params) {
    require(params && params->lpfnWndProc && params->cbSize == sizeof(WNDCLASSEXW));
    procedure = params->lpfnWndProc;
    return 1;
}

HWND WINAPI create_window(DWORD ex, LPCWSTR class_name, LPCWSTR, DWORD style, int, int, int, int, HWND, HMENU,
                          HINSTANCE, LPVOID) {
    require(ex == WS_EX_TOOLWINDOW && style == WS_POPUP);
    require(std::wstring(class_name) == L"AltRightClickTrayWindow");
    return window();
}

HICON WINAPI icon(HINSTANCE, LPCWSTR) { return nullptr; }
HCURSOR WINAPI load_cursor(HINSTANCE, LPCWSTR) { return nullptr; }

BOOL WINAPI notify(DWORD what, PNOTIFYICONDATAW data) {
    require(data && data->cbSize == sizeof(NOTIFYICONDATAW) && data->hWnd == window() && data->uID == 1);
    switch (what) {
    case NIM_ADD:
        require((data->uFlags & NIF_MESSAGE) != 0 && data->uCallbackMessage == WM_APP + 1);
        require(std::wstring(data->szTip) == L"Fixture");
        ++adds;
        break;
    case NIM_MODIFY:
        require((data->uFlags & NIF_INFO) != 0 && data->dwInfoFlags == NIIF_INFO);
        notices.emplace_back(data->szInfo);
        break;
    case NIM_DELETE:
        ++deletes;
        break;
    default:
        std::abort();
    }
    return TRUE;
}

HINSTANCE WINAPI shell(HWND, LPCWSTR verb, LPCWSTR path, LPCWSTR, LPCWSTR, INT show) {
    require(std::wstring(verb) == L"open" && show == SW_SHOWNORMAL);
    opened = path;
    return reinterpret_cast<HINSTANCE>(static_cast<UINT_PTR>(33));
}

void WINAPI quit(int code) {
    require(code == 0);
    ++exits;
}

DWORD WINAPI thread_id() { return 73; }
HINSTANCE WINAPI module(LPCWSTR) { return nullptr; }

DWORD WINAPI module_file(HMODULE, LPWSTR, DWORD) {
    std::abort();  // A normal tray action must not attempt a persistence launch.
}

BOOL WINAPI next_message(LPMSG, HWND, UINT, UINT) {
    std::unique_lock<std::mutex> lock(loop_mutex);
    if (!delivered) {
        delivered = true;
        return TRUE;
    }
    waiting = true;
    cv.notify_all();
    require(cv.wait_for(lock, std::chrono::seconds(10), [] { return stop_requested; }));
    return FALSE;
}

BOOL WINAPI post(DWORD thread, UINT msg, WPARAM word, LPARAM param) {
    require(thread == 73 && msg == WM_QUIT && word == 0 && param == 0);
    std::lock_guard<std::mutex> lock(loop_mutex);
    stop_requested = true;
    cv.notify_all();
    return TRUE;
}

BOOL WINAPI translate(const MSG *) { return TRUE; }
LRESULT WINAPI dispatch_message(const MSG *) {
    ++dispatches;
    return 0;
}
}  // namespace fixture

namespace arc::hook {
void apply_hook_config(const config::Config &) { ++fixture::applied; }
}  // namespace arc::hook

namespace arc::config {
bool save(const std::filesystem::path &path, const Config &) {
    fixture::require(path.filename() == "fixture.ini");
    ++fixture::saves;
    return fixture::save_ok;
}
}  // namespace arc::config

namespace arc::persistence {
bool is_monitor_running() { return false; }
bool spawn_monitor(const std::wstring &, const std::string &) { std::abort(); }
bool stop_monitor_graceful(unsigned int) { std::abort(); }
}  // namespace arc::persistence

#define GetCursorPos fixture::cursor
#define SetForegroundWindow fixture::foreground
#undef GetWindowLongPtr
#define GetWindowLongPtr fixture::get_context
#undef SetWindowLongPtr
#define SetWindowLongPtr fixture::set_context
#define CreatePopupMenu fixture::create_menu
#define AppendMenuW fixture::add_item
#define TrackPopupMenu fixture::show_menu
#define DestroyMenu fixture::destroy_menu
#undef DefWindowProc
#define DefWindowProc fixture::default_proc
#define DestroyWindow fixture::destroy_window
#define RegisterClassExW fixture::register_window
#define CreateWindowExW fixture::create_window
#undef LoadIcon
#define LoadIcon fixture::icon
#undef LoadCursor
#define LoadCursor fixture::load_cursor
#define Shell_NotifyIconW fixture::notify
#define ShellExecuteW fixture::shell
#define PostQuitMessage fixture::quit
#define GetCurrentThreadId fixture::thread_id
#define GetModuleHandleW fixture::module
#define GetModuleFileNameW fixture::module_file
#undef GetMessage
#define GetMessage fixture::next_message
#undef PostThreadMessage
#define PostThreadMessage fixture::post
#define TranslateMessage fixture::translate
#undef DispatchMessage
#define DispatchMessage fixture::dispatch_message
#include "../src/tray.cpp"  // NOLINT(build/include)

int main() {
    using fixture::require;
    arc::config::Config cfg;
    cfg.click_time_ms = 4999;
    cfg.move_radius_px = 0;
    std::atomic<bool> exit_requested{false};
    const auto config_path = std::filesystem::path("fixture") / "fixture.ini";
    arc::tray::TrayContext ctx{cfg, config_path, exit_requested};
    arc::tray::notify(L"Ignored", L"no icon yet");
    require(fixture::notices.empty());
    require(arc::tray::init(nullptr, L"Fixture", &ctx) == fixture::window());
    require(fixture::adds == 1 && fixture::procedure);
    require(fixture::procedure(fixture::window(), WM_APP + 1, 0, 0) == 125 && fixture::popups == 0);
    auto choose = [](UINT selected, LPARAM click = WM_CONTEXTMENU) {
        fixture::selection = selected;
        require(fixture::procedure(fixture::window(), WM_APP + 1, 0, click) == 125);
        require(fixture::popups == fixture::menus_closed);
    };
    choose(kMenuToggleEnabled);
    require(!cfg.enabled && fixture::applied == 1 && fixture::saves == 1 && fixture::notices.back() == L"Disabled");
    choose(kMenuClickTimeInc);
    require(cfg.click_time_ms == 5000 && fixture::labels.front().second == L"Enabled: OFF");
    choose(kMenuClickTimeDec);
    require(cfg.click_time_ms == 4990);
    cfg.click_time_ms = 11;
    choose(kMenuClickTimeDec);
    require(cfg.click_time_ms == 10);
    choose(kMenuMoveRadiusDec);
    require(cfg.move_radius_px == 0);
    choose(kMenuMoveRadiusInc);
    require(cfg.move_radius_px == 1);
    cfg.move_radius_px = 100;
    choose(kMenuMoveRadiusInc);
    require(cfg.move_radius_px == 100);
    fixture::save_ok = false;
    choose(kMenuToggleIgnoreInjected, WM_RBUTTONUP);
    require(!cfg.ignore_injected && fixture::applied == 8 && fixture::saves == 8 &&
            fixture::notices.back() == L"Failed to save config. Check disk permissions.");
    fixture::save_ok = true;
    choose(kMenuSaveConfig);
    require(fixture::applied == 8 && fixture::saves == 9);
    choose(kMenuOpenConfigFolder);
    require(fixture::opened == L"fixture" && fixture::saves == 9);
    choose(0);
    require(fixture::applied == 8 && fixture::saves == 9 && !exit_requested.load());
    choose(kMenuExit);
    require(exit_requested.load() && fixture::exits == 1 && !cfg.persistence_enabled);
    arc::tray::cleanup(fixture::window());
    require(fixture::deletes == 1 && fixture::destroys == 1);

    // Check worker-loop handoff without letting a native message queue escape.
    require(arc::tray::start(L"Fixture", &ctx));
    {
        std::unique_lock<std::mutex> lock(fixture::loop_mutex);
        require(fixture::cv.wait_for(lock, std::chrono::seconds(10), [] { return fixture::waiting; }));
    }
    require(arc::tray::start(L"Fixture", &ctx));
    arc::tray::stop();
    require(fixture::dispatches == 1 && fixture::adds == 2 && fixture::deletes == 2 && fixture::destroys == 2);
    return 0;
}
