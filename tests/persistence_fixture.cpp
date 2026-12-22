// The monitor uses real production state logic and only fixture-local files.
// Processes, event objects and shell/profile calls are all synthetic.
#include <windows.h>
#include <shlobj.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fixture {
enum class Mode { ParentStop, Clean, Retry, ChildStop, Intent, SpawnMonitor, Running, Exited, GracefulStop };
constexpr wchar_t exe_path[] = L"C:\\Fixture Path\\altrightclick.exe";
constexpr wchar_t config[] = L"settings.ini";
constexpr UINT_PTR parent = 21, event = 22, process = 23, thread = 24;
constexpr DWORD parent_pid = 1401, monitor_pid = 1402;

Mode mode;
int launches = 0;
int marker_removals = 0;
int signals = 0;
int exit_queries = 0;
int marker_creations = 0;
std::vector<UINT_PTR> closed;

void require(bool ok) {
    if (!ok)
        std::abort();
}

UINT_PTR id(HANDLE handle) { return reinterpret_cast<UINT_PTR>(handle); }
HANDLE handle(UINT_PTR value) { return reinterpret_cast<HANDLE>(value); }

void reset(Mode candidate) {
    mode = candidate;
    launches = marker_removals = signals = exit_queries = marker_creations = 0;
    closed.clear();
}

int history_rows() {
    std::ifstream history("restart_history.log");
    std::string line;
    int count = 0;
    while (std::getline(history, line)) {
        const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        const auto timestamp = std::stoll(line);
        require(timestamp <= now && timestamp >= now - 60);
        ++count;
    }
    return count;
}

DWORD WINAPI self() { return parent_pid; }

HRESULT WINAPI known_folder(REFKNOWNFOLDERID, DWORD, HANDLE, PWSTR *path) {
    *path = nullptr;
    return E_FAIL;  // Force the existing fixture working-directory path.
}

BOOL WINAPI create_dir(LPCWSTR, LPSECURITY_ATTRIBUTES) { std::abort(); }

HANDLE WINAPI open_process(DWORD access, BOOL inherit, DWORD pid) {
    require(!inherit);
    if (pid == parent_pid) {
        require(access == (SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION));
        return mode == Mode::ParentStop ? handle(parent) : nullptr;
    }
    require(pid == monitor_pid);
    if (mode == Mode::GracefulStop)
        require(access == (SYNCHRONIZE | PROCESS_TERMINATE));
    else
        require(access == SYNCHRONIZE && (mode == Mode::Running || mode == Mode::Exited));
    return handle(process);
}

HANDLE WINAPI create_event(LPSECURITY_ATTRIBUTES, BOOL manual, BOOL signaled, LPCWSTR name) {
    require(manual && !signaled && std::wstring(name) == L"Local\\altrightclick_stop_1401");
    return handle(event);
}

BOOL WINAPI set_event(HANDLE object) {
    require(id(object) == event && mode == Mode::GracefulStop);
    ++signals;
    return TRUE;
}

BOOL WINAPI close(HANDLE object) {
    const auto token = id(object);
    require(token >= parent && token <= thread);
    closed.push_back(token);
    return TRUE;
}

DWORD WINAPI wait_any(DWORD count, const HANDLE *objects, BOOL all, DWORD timeout) {
    require(count == 2 && !all && timeout == INFINITE && id(objects[1]) == event);
    if (mode == Mode::ParentStop) {
        require(id(objects[0]) == parent);
        return WAIT_OBJECT_0 + 1;
    }
    require(id(objects[0]) == process);
    return mode == Mode::ChildStop ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;
}

DWORD WINAPI wait_one(HANDLE object, DWORD timeout) {
    if (mode == Mode::ParentStop)
        require(id(object) == event && timeout == 0);
    else
        require(mode == Mode::GracefulStop && id(object) == process && timeout == 42);
    return WAIT_OBJECT_0;
}

BOOL WINAPI create_process(LPCWSTR application, LPWSTR cmd, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL inherit,
                           DWORD flags, LPVOID, LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION child) {
    require((!application || std::wstring(application) == exe_path) && cmd && !inherit && child);
    require((flags & CREATE_NO_WINDOW) != 0);
    const std::wstring quoted = L"\"C:\\Fixture Path\\altrightclick.exe\"";
    if (mode == Mode::SpawnMonitor) {
        require(std::wstring(cmd) == quoted + L" --monitor --parent 1401 --config \"settings.ini\"");
    } else {
        require(std::wstring(cmd) == quoted + L" --launched-by-monitor --config \"settings.ini\"");
    }
    ++launches;
    require(launches <= (mode == Mode::Retry ? 3 : 1));
    if (mode == Mode::Retry && launches == 1)
        return FALSE;
    if (mode == Mode::Retry && launches == 3)
        require(history_rows() == 1);
    child->hProcess = handle(process);
    child->hThread = handle(thread);
    child->dwProcessId = monitor_pid;
    return TRUE;
}

BOOL WINAPI exit_code(HANDLE object, LPDWORD code) {
    require(id(object) == process && code && mode != Mode::ChildStop);
    ++exit_queries;
    *code = 0;
    if (mode == Mode::Running)
        *code = STILL_ACTIVE;
    if ((mode == Mode::Retry && launches == 2) || mode == Mode::Intent)
        *code = 5;
    return TRUE;
}

DWORD WINAPI attrs(LPCWSTR path) {
    require(std::wstring(path) == L".\\intentional_exit");
    return mode == Mode::Intent ? FILE_ATTRIBUTE_NORMAL : INVALID_FILE_ATTRIBUTES;
}

BOOL WINAPI delete_file(LPCWSTR path) {
    require(std::wstring(path) == L".\\intentional_exit");
    ++marker_removals;
    return TRUE;  // Never delete a marker outside or inside the fixture via Win32.
}

HANDLE WINAPI create_file(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES, DWORD disposition,
                          DWORD flags, HANDLE previous) {
    require(std::wstring(path) == L".\\intentional_exit" && access == GENERIC_WRITE &&
            share == FILE_SHARE_READ && disposition == CREATE_ALWAYS && flags == FILE_ATTRIBUTE_NORMAL && !previous);
    ++marker_creations;
    return handle(thread);
}

BOOL WINAPI terminate(HANDLE, UINT) { std::abort(); }
}  // namespace fixture

#define GetCurrentProcessId fixture::self
#define SHGetKnownFolderPath fixture::known_folder
#define CreateDirectoryW fixture::create_dir
#define OpenProcess fixture::open_process
#define CreateEventW fixture::create_event
#define SetEvent fixture::set_event
#define CloseHandle fixture::close
#define WaitForMultipleObjects fixture::wait_any
#define WaitForSingleObject fixture::wait_one
#define CreateProcessW fixture::create_process
#define GetExitCodeProcess fixture::exit_code
#define GetFileAttributesW fixture::attrs
#define DeleteFileW fixture::delete_file
#define CreateFileW fixture::create_file
#define TerminateProcess fixture::terminate
#include "../src/persistence.cpp"  // NOLINT(build/include)

int main() {
    using fixture::Mode;
    using fixture::config;
    using fixture::exe_path;
    using fixture::require;
    using fixture::reset;

    // CTest supplies a fresh working directory; do not overwrite even fixture
    // names if this test is launched from a directory containing those files.
    require(!std::filesystem::exists("settings.ini") && !std::filesystem::exists("restart_history.log"));
    std::ofstream("settings.ini") << "persistence_max_restarts=3\npersistence_backoff_ms=0\n"
                                    "persistence_backoff_max_ms=0\n";
    reset(Mode::ParentStop);
    require(arc::persistence::run_monitor(fixture::parent_pid, exe_path, config) == 0);
    require(fixture::launches == 0 &&
            fixture::closed == std::vector<UINT_PTR>{fixture::parent, fixture::event});

    for (const auto scenario : {Mode::Clean, Mode::Retry, Mode::ChildStop, Mode::Intent}) {
        std::ofstream("restart_history.log") << "not a timestamp\n1546300800\n";
        reset(scenario);
        require(arc::persistence::run_monitor(fixture::parent_pid, exe_path, config) == 0);
        require(!std::filesystem::exists("restart_history.log"));
        require(fixture::launches == (scenario == Mode::Retry ? 3 : 1));
        require(fixture::exit_queries == (scenario == Mode::ChildStop ? 0 : scenario == Mode::Retry ? 2 : 1));
        require(fixture::marker_removals == (scenario == Mode::Retry ? 3 : scenario == Mode::Intent ? 2 : 1));
        require(fixture::closed.back() == fixture::event);
    }

    require(!arc::persistence::is_monitor_running());
    reset(Mode::SpawnMonitor);
    require(arc::persistence::spawn_monitor(exe_path, "settings.ini"));
    require(fixture::closed == std::vector<UINT_PTR>{fixture::thread, fixture::process});
    reset(Mode::Running);
    require(arc::persistence::is_monitor_running());
    reset(Mode::GracefulStop);
    require(arc::persistence::stop_monitor_graceful(42) && fixture::signals == 1);
    require(!arc::persistence::is_monitor_running());

    reset(Mode::SpawnMonitor);
    require(arc::persistence::spawn_monitor(exe_path, "settings.ini"));
    reset(Mode::Exited);
    require(!arc::persistence::is_monitor_running() && fixture::exit_queries == 1);
    require(!arc::persistence::is_monitor_running() && fixture::exit_queries == 1);

    require(arc::persistence::intent_marker_path() == L".\\intentional_exit");
    arc::persistence::write_intent_marker();
    require(fixture::marker_creations == 1);
    std::ofstream("restart_history.log") << "1700000000\nbad\n1700000001\n";
    const auto stored = arc::persistence::restart_history();
    require(stored.size() == 2 && stored[1] - stored[0] == std::chrono::seconds(1));
    return 0;
}
