// Compile the actual service wrappers with fake SCM handles. None of these
// commands contacts, starts, stops or registers a Windows service.
#include <windows.h>
#include <winsvc.h>

#include <cstdlib>
#include <string>
#include <vector>

#include "arc/hook.h"
#include "arc/singleton.h"

namespace fixture {
enum class Request { Query, Install, Uninstall, Start, Stop };
enum class Failure { None, Manager, Service, Operation };

constexpr wchar_t name[] = L"Fixture Service";
constexpr wchar_t friendly[] = L"Fixture Display";
constexpr wchar_t image[] = L"\"C:\\Fixture\\altrightclick.exe\" --service";
constexpr auto manager_id = static_cast<UINT_PTR>(11);
constexpr auto service_id = static_cast<UINT_PTR>(22);

Request request = Request::Query;
Failure failure = Failure::None;
DWORD query_state = SERVICE_RUNNING;
int opened_manager = 0;
int opened_service = 0;
int calls = 0;
std::vector<UINT_PTR> closed;
bool dispatched = false;
int registration_attempts = 0;
enum class Lifecycle { Denied, Duplicate, EventFailure, WorkerFailure, Stop, Shutdown, WaitFailure };
Lifecycle lifecycle = Lifecycle::Denied;
LPHANDLER_FUNCTION control_handler = nullptr;
std::vector<DWORD> states;
bool singleton_held = false;
bool event_open = false;
bool event_signaled = false;
bool worker_running = false;
const auto stop_event = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(44));

void reset_lifecycle(Lifecycle next) {
    lifecycle = next;
    control_handler = nullptr;
    states.clear();
    singleton_held = event_open = event_signaled = worker_running = false;
}

void require(bool ok) {
    if (!ok)
        std::abort();
}

void reset(Request use, Failure fail = Failure::None) {
    request = use;
    failure = fail;
    opened_manager = opened_service = calls = 0;
    closed.clear();
}

SC_HANDLE WINAPI manager(LPCWSTR machine, LPCWSTR database, DWORD access) {
    const auto required = request == Request::Install ? SC_MANAGER_CREATE_SERVICE : SC_MANAGER_CONNECT;
    require(machine == nullptr && database == nullptr && access == required);
    ++opened_manager;
    return failure == Failure::Manager ? nullptr : reinterpret_cast<SC_HANDLE>(manager_id);
}

SC_HANDLE WINAPI open_service(SC_HANDLE handle, LPCWSTR service, DWORD access) {
    require(handle == reinterpret_cast<SC_HANDLE>(manager_id) && std::wstring(service) == name);
    DWORD required = SERVICE_QUERY_STATUS;
    if (request == Request::Uninstall)
        required = DELETE;
    if (request == Request::Start)
        required = SERVICE_START;
    if (request == Request::Stop)
        required = SERVICE_STOP;
    require(access == required && request != Request::Install);
    ++opened_service;
    return failure == Failure::Service ? nullptr : reinterpret_cast<SC_HANDLE>(service_id);
}

BOOL WINAPI close(SC_HANDLE handle) {
    const auto token = reinterpret_cast<UINT_PTR>(handle);
    require(token == manager_id || token == service_id);
    closed.push_back(token);
    return TRUE;
}

BOOL WINAPI query(SC_HANDLE handle, SC_STATUS_TYPE level, LPBYTE buffer, DWORD bytes, LPDWORD needed) {
    require(handle == reinterpret_cast<SC_HANDLE>(service_id) && request == Request::Query);
    require(level == SC_STATUS_PROCESS_INFO && buffer && needed && bytes == sizeof(SERVICE_STATUS_PROCESS));
    ++calls;
    if (failure == Failure::Operation) {
        // Even a buffer claiming RUNNING must not become success when the API fails.
        reinterpret_cast<SERVICE_STATUS_PROCESS *>(buffer)->dwCurrentState = SERVICE_RUNNING;
        return FALSE;
    }
    reinterpret_cast<SERVICE_STATUS_PROCESS *>(buffer)->dwCurrentState = query_state;
    *needed = sizeof(SERVICE_STATUS_PROCESS);
    return TRUE;
}

SC_HANDLE WINAPI create(SC_HANDLE handle, LPCWSTR service, LPCWSTR display, DWORD access, DWORD type,
                        DWORD start_mode, DWORD error_mode, LPCWSTR path, LPCWSTR group, LPDWORD tag, LPCWSTR depends,
                        LPCWSTR user, LPCWSTR password) {
    require(handle == reinterpret_cast<SC_HANDLE>(manager_id) && request == Request::Install);
    require(std::wstring(service) == name && std::wstring(display) == friendly && std::wstring(path) == image);
    require(access == SERVICE_ALL_ACCESS && type == SERVICE_WIN32_OWN_PROCESS && start_mode == SERVICE_AUTO_START &&
            error_mode == SERVICE_ERROR_NORMAL && !group && !tag && !depends && !user && !password);
    ++calls;
    return failure == Failure::Operation ? nullptr : reinterpret_cast<SC_HANDLE>(service_id);
}

BOOL WINAPI erase(SC_HANDLE handle) {
    require(handle == reinterpret_cast<SC_HANDLE>(service_id) && request == Request::Uninstall);
    ++calls;
    return failure != Failure::Operation;
}

BOOL WINAPI start(SC_HANDLE handle, DWORD argc, LPCWSTR *args) {
    require(handle == reinterpret_cast<SC_HANDLE>(service_id) && request == Request::Start && argc == 0 && !args);
    ++calls;
    return failure != Failure::Operation;
}

BOOL WINAPI control(SC_HANDLE handle, DWORD code, LPSERVICE_STATUS status) {
    require(handle == reinterpret_cast<SC_HANDLE>(service_id) && request == Request::Stop &&
            code == SERVICE_CONTROL_STOP && status);
    ++calls;
    return failure != Failure::Operation;
}

BOOL WINAPI dispatch(const SERVICE_TABLE_ENTRYW *entries) {
    require(std::wstring(entries[0].lpServiceName) == name && entries[0].lpServiceProc);
    require(!entries[1].lpServiceName && !entries[1].lpServiceProc);
    dispatched = true;
    return failure != Failure::Manager;
}

SERVICE_STATUS_HANDLE WINAPI register_handler(LPCWSTR service, LPHANDLER_FUNCTION handler) {
    require(std::wstring(service) == L"AltRightClickService" && handler);
    ++registration_attempts;
    control_handler = handler;
    return lifecycle == Lifecycle::Denied ? nullptr :
           reinterpret_cast<SERVICE_STATUS_HANDLE>(static_cast<UINT_PTR>(55));
}

BOOL WINAPI set_status(SERVICE_STATUS_HANDLE status_handle, LPSERVICE_STATUS status) {
    require(status_handle == reinterpret_cast<SERVICE_STATUS_HANDLE>(static_cast<UINT_PTR>(55)));
    const DWORD state = status->dwCurrentState;
    const DWORD accepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    require(status->dwControlsAccepted == accepted);
    require(status->dwServiceType == SERVICE_WIN32_OWN_PROCESS);
    if (state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING)
        require(status->dwCheckPoint == 1 && status->dwWaitHint > 0);
    else
        require(status->dwCheckPoint == 0 && status->dwWaitHint == 0);
    if (state == SERVICE_RUNNING || state == SERVICE_STOP_PENDING)
        require(singleton_held && event_open && worker_running);
    if (state == SERVICE_STOPPED) {
        require(singleton_held && !event_open && !worker_running);
        const DWORD expected = lifecycle == Lifecycle::EventFailure ? ERROR_NOT_ENOUGH_MEMORY :
                               lifecycle == Lifecycle::WorkerFailure ? ERROR_SERVICE_SPECIFIC_ERROR :
                               lifecycle == Lifecycle::WaitFailure ? ERROR_INVALID_HANDLE : NO_ERROR;
        require(status->dwWin32ExitCode == expected);
        require(status->dwServiceSpecificExitCode == (lifecycle == Lifecycle::WorkerFailure ? 2u : 0u));
    }
    states.push_back(state);
    return TRUE;
}

HANDLE WINAPI create_event(LPSECURITY_ATTRIBUTES attrs, BOOL manual, BOOL signaled, LPCWSTR event_name) {
    require(!attrs && manual && !signaled && !event_name && singleton_held);
    if (lifecycle == Lifecycle::EventFailure) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    event_open = true;
    return stop_event;
}

BOOL WINAPI signal_event(HANDLE event) {
    require(event == stop_event && event_open && worker_running);
    event_signaled = true;
    return TRUE;
}

BOOL WINAPI close_event(HANDLE event) {
    require(event == stop_event && event_open && !worker_running);
    event_open = false;
    return TRUE;
}

DWORD WINAPI wait_event(HANDLE event, DWORD timeout) {
    require(event == stop_event && timeout == INFINITE && event_open && worker_running && control_handler);
    if (lifecycle == Lifecycle::WaitFailure) {
        SetLastError(ERROR_INVALID_HANDLE);
        return WAIT_FAILED;
    }
    control_handler(SERVICE_CONTROL_INTERROGATE);
    require(!event_signaled);
    control_handler(lifecycle == Lifecycle::Stop ? SERVICE_CONTROL_STOP : SERVICE_CONTROL_SHUTDOWN);
    require(event_signaled && worker_running && states.back() == SERVICE_RUNNING);
    return WAIT_OBJECT_0;
}
}  // namespace fixture

namespace arc::hook {
bool start() {
    fixture::require(fixture::singleton_held && fixture::event_open);
    fixture::worker_running = fixture::lifecycle != fixture::Lifecycle::WorkerFailure;
    return fixture::worker_running;
}
void stop() {
    fixture::require(fixture::worker_running && fixture::singleton_held && fixture::event_open);
    fixture::require(fixture::states.back() == SERVICE_STOP_PENDING);
    fixture::worker_running = false;
}
}  // namespace arc::hook

namespace arc::singleton {
SingletonGuard::SingletonGuard(const std::wstring &name) {
    fixture::require(name == L"Fixture Singleton");
    fixture::singleton_held = true;
    acquired_ = fixture::lifecycle != fixture::Lifecycle::Duplicate;
}
SingletonGuard::~SingletonGuard() {
    fixture::require(!fixture::worker_running && !fixture::event_open);
    fixture::singleton_held = false;
}
std::wstring service_name() { return L"Fixture Singleton"; }
}  // namespace arc::singleton

#define OpenSCManagerW fixture::manager
#define OpenServiceW fixture::open_service
#define CloseServiceHandle fixture::close
#define QueryServiceStatusEx fixture::query
#define CreateServiceW fixture::create
#define DeleteService fixture::erase
#define StartServiceW fixture::start
#define ControlService fixture::control
#define StartServiceCtrlDispatcherW fixture::dispatch
#define RegisterServiceCtrlHandlerW fixture::register_handler
#define SetServiceStatus fixture::set_status
#define CreateEventW fixture::create_event
#define SetEvent fixture::signal_event
#define CloseHandle fixture::close_event
#define WaitForSingleObject fixture::wait_event
#include "../src/service.cpp"  // NOLINT(build/include)

int main() {
    using fixture::Failure;
    using fixture::Request;
    using fixture::name;
    using fixture::require;
    using fixture::reset;

    for (const auto fail : {Failure::None, Failure::Manager, Failure::Service, Failure::Operation}) {
        for (const auto action : {Request::Query, Request::Uninstall, Request::Start, Request::Stop}) {
            reset(action, fail);
            bool ok = false;
            switch (action) {
            case Request::Query:
                ok = arc::service::is_running(name);
                break;
            case Request::Uninstall:
                ok = arc::service::uninstall(name);
                break;
            case Request::Start:
                ok = arc::service::start(name);
                break;
            case Request::Stop:
                ok = arc::service::stop(name);
                break;
            case Request::Install:
                std::abort();
            }
            require(ok == (fail == Failure::None));
            require(fixture::opened_manager == 1 && fixture::opened_service == (fail != Failure::Manager));
            require(fixture::calls == (fail == Failure::None || fail == Failure::Operation));
            const std::vector<UINT_PTR> expected =
                fail == Failure::Manager ? std::vector<UINT_PTR>{} :
                fail == Failure::Service ? std::vector<UINT_PTR>{fixture::manager_id} :
                                           std::vector<UINT_PTR>{fixture::service_id, fixture::manager_id};
            require(fixture::closed == expected);
        }
    }

    reset(Request::Query);
    fixture::query_state = SERVICE_STOP_PENDING;
    require(!arc::service::is_running(name) && fixture::calls == 1 && fixture::closed.size() == 2);

    reset(Request::Install);
    require(!arc::service::install(name, fixture::friendly, L""));
    require(!arc::service::install(name, fixture::friendly, L"missing quotes"));
    require(!arc::service::install(name, fixture::friendly, L"\"fixture.exe\"\n"));
    require(fixture::opened_manager == 0 && fixture::calls == 0);
    for (const auto fail : {Failure::None, Failure::Manager, Failure::Operation}) {
        reset(Request::Install, fail);
        require(arc::service::install(name, fixture::friendly, fixture::image) == (fail == Failure::None));
        require(fixture::opened_manager == 1 && fixture::opened_service == 0);
        require(fixture::calls == (fail != Failure::Manager));
        require(fixture::closed.size() ==
                (fail == Failure::Manager ? 0u : fail == Failure::Operation ? 1u : 2u));
    }

    reset(Request::Query, Failure::Manager);
    require(arc::service::run(name) == 1 && fixture::dispatched);
    reset(Request::Query);
    require(arc::service::run(name) == 0 && fixture::registration_attempts == 0);
    SvcMain(0, nullptr);  // A denied control-handler registration must not reach hook startup.
    require(fixture::registration_attempts == 1);
    using fixture::Lifecycle;
    for (const auto scenario : {Lifecycle::Duplicate, Lifecycle::EventFailure, Lifecycle::WorkerFailure,
                                Lifecycle::Stop, Lifecycle::Shutdown, Lifecycle::WaitFailure}) {
        fixture::reset_lifecycle(scenario);
        SvcMain(0, nullptr);
        auto expected = std::vector<DWORD>{SERVICE_START_PENDING};
        if (scenario == Lifecycle::Stop || scenario == Lifecycle::Shutdown || scenario == Lifecycle::WaitFailure)
            expected.insert(expected.end(), {SERVICE_RUNNING, SERVICE_STOP_PENDING});
        expected.push_back(SERVICE_STOPPED);
        require(fixture::states == expected);
        require(!fixture::singleton_held && !fixture::worker_running && !fixture::event_open);
        fixture::control_handler(SERVICE_CONTROL_STOP);  // A late control must not touch the closed handle.
    }
    return 0;
}
