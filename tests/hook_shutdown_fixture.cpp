// Exercise worker ownership with fake Windows hooks, queues and input APIs.
#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "arc/click.h"
#include "arc/config.h"
#include "arc/hook.h"
#include "arc/log.h"

namespace fixture {
enum class Mode { InstallFailure, Stop, LoopError };
Mode mode;
std::atomic<int> installed{0};
std::atomic<int> removed{0};
std::atomic<int> dispatches{0};
constexpr DWORD thread_id = 445;
const auto hook_handle = reinterpret_cast<HHOOK>(static_cast<UINT_PTR>(12));
std::mutex mutex;
std::condition_variable queue;
bool quit = false;
int posts = 0;
int reads = 0;

void require(bool result) {
    if (!result)
        std::abort();
}

void reset(Mode next) {
    mode = next;
    installed = removed = dispatches = 0;
    quit = false;
    posts = reads = 0;
}

HHOOK WINAPI install(int kind, HOOKPROC callback, HINSTANCE, DWORD target) {
    require(kind == WH_MOUSE_LL && callback && target == 0);
    ++installed;
    return mode == Mode::InstallFailure ? nullptr : hook_handle;
}

BOOL WINAPI remove(HHOOK candidate) {
    require(candidate == hook_handle);
    ++removed;
    return TRUE;
}

DWORD WINAPI id() { return thread_id; }

BOOL WINAPI peek(LPMSG msg, HWND hwnd, UINT first, UINT last, UINT flags) {
    require(msg && !hwnd && !first && !last && flags == PM_NOREMOVE);
    return FALSE;
}

int WINAPI message(LPMSG msg, HWND hwnd, UINT first, UINT last) {
    require(msg && !hwnd && !first && !last && mode != Mode::InstallFailure);
    if (mode == Mode::LoopError)
        return -1;
    if (++reads == 1)
        return 1;
    std::unique_lock<std::mutex> lock(mutex);
    require(queue.wait_for(lock, std::chrono::seconds(3), [] { return quit; }));
    return 0;
}

BOOL WINAPI post(DWORD thread, UINT msg, WPARAM w, LPARAM l) {
    require(thread == thread_id && msg == WM_QUIT && !w && !l && mode == Mode::Stop);
    {
        const std::lock_guard<std::mutex> lock(mutex);
        ++posts;
        quit = true;
    }
    queue.notify_one();
    return TRUE;
}

BOOL WINAPI translate(const MSG *) { return TRUE; }
LRESULT WINAPI dispatch(const MSG *) {
    ++dispatches;
    return 0;
}

SHORT WINAPI keys(int) { std::abort(); }
UINT WINAPI send(UINT, LPINPUT, int) { std::abort(); }
LRESULT WINAPI next(HHOOK, int, WPARAM, LPARAM) { std::abort(); }
}  // namespace fixture

// Expand standard and project headers before redefining any Windows API token.
#undef SetWindowsHookEx
#define SetWindowsHookEx fixture::install
#define UnhookWindowsHookEx fixture::remove
#define GetCurrentThreadId fixture::id
#undef PeekMessage
#define PeekMessage fixture::peek
#undef GetMessage
#define GetMessage fixture::message
#undef PostThreadMessage
#define PostThreadMessage fixture::post
#define TranslateMessage fixture::translate
#undef DispatchMessage
#define DispatchMessage fixture::dispatch
#define GetAsyncKeyState fixture::keys
#define SendInput fixture::send
#define CallNextHookEx fixture::next
#include "../src/hook.cpp"  // NOLINT(build/include)

int main() {
    using fixture::Mode;
    using fixture::require;

    fixture::reset(Mode::InstallFailure);
    require(!arc::hook::start());
    require(!g_hookThread.joinable() && g_hookThreadId == 0 && !g_hookRunning.load());
    require(fixture::installed == 1 && fixture::removed == 0 && fixture::posts == 0);

    fixture::reset(Mode::Stop);
    require(arc::hook::start());
    require(arc::hook::start() && fixture::installed == 1);
    arc::hook::stop();
    arc::hook::stop();
    require(!g_hookThread.joinable() && g_hookThreadId == 0 && !g_hookRunning.load());
    require(fixture::posts == 1 && fixture::removed == 1 && fixture::dispatches == 1);

    fixture::reset(Mode::LoopError);
    const auto wait_for_exit = [] {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (g_hookRunning.load() && std::chrono::steady_clock::now() < limit)
            std::this_thread::yield();
        require(!g_hookRunning.load() && g_hookThread.joinable());
    };
    require(arc::hook::start());
    wait_for_exit();
    require(arc::hook::start());  // Joins the already-finished worker before replacing it.
    wait_for_exit();
    arc::hook::stop();  // Also joins if the message loop failed first.
    require(!g_hookThread.joinable() && g_hookThreadId == 0 && !g_hookRunning.load());
    require(fixture::installed == 2 && fixture::removed == 2 && fixture::posts == 0 && fixture::dispatches == 0);
}
