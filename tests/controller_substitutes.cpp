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

namespace fixture {
extern PHANDLER_ROUTINE console_callback;
}  // namespace fixture

namespace {
int config_applied = 0;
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
    if (scenario() == L"watch-reload") {
        ++config_applied;
        if (cfg.log_level != "debug" || cfg.log_file.find("watch-overridden.log") == std::string::npos ||
            (config_applied == 1 ? !cfg.enabled : (cfg.enabled || !cfg.log_thread_id)))
            std::abort();
    }
    applied = true;
}

bool start() {
    if (!applied || hook_running)
        std::abort();
    if (scenario() == L"hook-failure")
        return false;
    if (scenario() != L"graceful-exit" && scenario() != L"console-exit" && scenario() != L"combo-exit" &&
        scenario() != L"single-exit" && scenario() != L"watch-reload")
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
    if (scenario() == L"graceful-exit")
        ctx->exit_requested.store(true);
    return true;
}

void stop() {
    if (!tray_running)
        std::abort();
    tray_running = false;
    tray_stopped = true;
}

void notify(const std::wstring &title, const std::wstring &message) {
    if (scenario() != L"watch-reload" || config_applied != 2 || !tray_running ||
        title != L"altrightclick" || message != L"Configuration reloaded" || !fixture::console_callback ||
        !fixture::console_callback(CTRL_BREAK_EVENT))
        std::abort();
}
}  // namespace arc::tray

namespace arc::persistence {
bool spawn_monitor(const std::wstring &, const std::string &) { std::abort(); }
int run_monitor(std::uint32_t pid, const std::wstring &exe, const std::wstring &cfg) {
    if (exe != L"C:\\Synthetic Folder\\altrightclick.exe" || cfg != L"case.ini")
        std::abort();
    if (scenario() == L"monitor-valid" && pid == 21)
        return 0;
    if (scenario() == L"monitor-invalid" && pid == 0)
        return 7;
    std::abort();
}
bool is_monitor_running() { return scenario() == L"occupied"; }

void write_intent_marker() {
    // Check cleanup order without touching a filesystem marker.
    if (!hook_stopped || !tray_stopped || (scenario() == L"watch-reload" && config_applied != 2))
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
static void require_name(const std::wstring &name) {
    if (name != L"AltRightClickService")
        std::abort();
}

bool install(const std::wstring &name, const std::wstring &display, const std::wstring &command) {
    require_name(name);
    if (display != L"Alt Right Click")
        std::abort();
    const auto use = scenario();
    const std::wstring base = L"\"C:\\Synthetic Folder\\altrightclick.exe\" --service";
    if (use == L"admin-skip-config")
        return command == base;
    if (use != L"admin-all" && use != L"admin-fail")
        std::abort();
    if (command != base + L" --config \"case.ini\"")
        std::abort();
    return use == L"admin-all";
}

bool uninstall(const std::wstring &name) {
    require_name(name);
    return scenario() == L"admin-all";
}

bool start(const std::wstring &name) {
    require_name(name);
    if (scenario() != L"admin-all" && scenario() != L"fallback-admin")
        std::abort();
    return true;
}

bool stop(const std::wstring &name) {
    require_name(name);
    if (scenario() == L"admin-fail")
        std::abort();  // A failed preceding mutation must prevent later mutations.
    return scenario() == L"admin-all";
}

bool is_running(const std::wstring &name) {
    require_name(name);
    return scenario() == L"occupied" || scenario() == L"admin-all";
}

int run(const std::wstring &name) {
    require_name(name);
    if (scenario() != L"service-entry")
        std::abort();
    return 7;
}
}  // namespace arc::service

namespace arc::task {
static void require_name(const std::wstring &name) {
    if (name != L"AltRightClickTask")
        std::abort();
}

static bool check(const std::wstring &name, const std::wstring &command, bool highest) {
    require_name(name);
    if (!highest || command != L"\"C:\\Synthetic Folder\\altrightclick.exe\" --config \"case.ini\"")
        std::abort();
    return scenario() == L"task-all";
}

bool install(const std::wstring &name, const std::wstring &command, bool highest) {
    return check(name, command, highest);
}

bool uninstall(const std::wstring &name) {
    require_name(name);
    return scenario() == L"task-all";
}

bool update(const std::wstring &name, const std::wstring &command, bool highest) {
    if (scenario() == L"task-fail")
        std::abort();  // A failed install must prevent the update.
    return check(name, command, highest);
}

bool exists(const std::wstring &name) {
    require_name(name);
    return scenario() == L"occupied" || scenario() == L"task-all";
}
}  // namespace arc::task
