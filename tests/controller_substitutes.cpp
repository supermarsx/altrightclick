// Test-only implementations of controller boundaries. This executable never
// links the native hook, tray, Task Scheduler, SCM or persistence modules.
#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <string>
#include <vector>

#include "arc/config.h"
#include "arc/hook.h"
#include "arc/persistence.h"
#include "arc/service.h"
#include "arc/singleton.h"
#include "arc/task.h"
#include "arc/tray.h"

namespace {
bool applied = false;
bool hook_running = false;
bool tray_running = false;
bool hook_stopped = false;
bool tray_stopped = false;

std::wstring scenario() {
    wchar_t text[32]{};
    const DWORD length = GetEnvironmentVariableW(L"ARC_TEST_SCENARIO", text, 32);
    if (!length || length >= 32)
        std::abort();
    return std::wstring(text, length);
}
}  // namespace

namespace arc::singleton {
SingletonGuard::SingletonGuard(const std::wstring &) { acquired_ = scenario() != L"occupied"; }
SingletonGuard::~SingletonGuard() = default;
std::wstring default_name() { return L"synthetic"; }
}  // namespace arc::singleton

namespace arc::hook {
void apply_hook_config(const config::Config &cfg) {
    if (cfg.persistence_enabled)
        std::abort();
    applied = true;
}

bool start() {
    if (!applied || hook_running)
        std::abort();
    if (scenario() == L"hook-failure")
        return false;
    if (scenario() != L"graceful-exit")
        std::abort();
    hook_running = true;
    return true;
}

void stop() {
    if (!hook_running || tray_running || !tray_stopped)
        std::abort();
    hook_running = false;
    hook_stopped = true;
}
}  // namespace arc::hook

namespace arc::tray {
bool start(const std::wstring &, TrayContext *ctx) {
    if (!hook_running || !ctx || tray_running)
        std::abort();
    tray_running = true;
    // Simulate selecting Exit. The controller never polls physical keys.
    ctx->exit_requested.store(true);
    return true;
}

void stop() {
    if (!tray_running)
        std::abort();
    tray_running = false;
    tray_stopped = true;
}

void notify(const std::wstring &, const std::wstring &) { std::abort(); }
}  // namespace arc::tray

namespace arc::persistence {
bool spawn_monitor(const std::wstring &, const std::string &) { std::abort(); }
int run_monitor(std::uint32_t, const std::wstring &, const std::wstring &) { std::abort(); }
bool is_monitor_running() { return scenario() == L"occupied"; }

void write_intent_marker() {
    // Check cleanup order without touching a filesystem marker.
    if (!hook_stopped || !tray_stopped)
        std::abort();
}

std::vector<std::chrono::system_clock::time_point> restart_history() {
    if (scenario() != L"occupied")
        return {};
    return {std::chrono::system_clock::time_point(std::chrono::seconds(1735689600)),
            std::chrono::system_clock::time_point(std::chrono::seconds(1735689601))};
}
}  // namespace arc::persistence

namespace arc::service {
bool install(const std::wstring &, const std::wstring &, const std::wstring &) { std::abort(); }
bool uninstall(const std::wstring &) { std::abort(); }
bool start(const std::wstring &) { std::abort(); }
bool stop(const std::wstring &) { std::abort(); }
bool is_running(const std::wstring &) { return scenario() == L"occupied"; }
int run(const std::wstring &) { std::abort(); }
}  // namespace arc::service

namespace arc::task {
bool install(const std::wstring &, const std::wstring &, bool) { std::abort(); }
bool uninstall(const std::wstring &) { std::abort(); }
bool update(const std::wstring &, const std::wstring &, bool) { std::abort(); }
bool exists(const std::wstring &) { return scenario() == L"occupied"; }
}  // namespace arc::task
