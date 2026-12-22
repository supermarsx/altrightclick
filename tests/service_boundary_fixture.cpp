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
    return nullptr;  // Fail closed; do not start a service worker or message loop.
}
BOOL WINAPI set_status(SERVICE_STATUS_HANDLE, LPSERVICE_STATUS) { std::abort(); }
void WINAPI quit(int) { std::abort(); }
int WINAPI get_message(LPMSG, HWND, UINT, UINT) { std::abort(); }
BOOL WINAPI translate(const MSG *) { std::abort(); }
LRESULT WINAPI dispatch_message(const MSG *) { std::abort(); }
}  // namespace fixture

namespace arc::hook {
bool start() { std::abort(); }
void stop() { std::abort(); }
}  // namespace arc::hook

namespace arc::singleton {
SingletonGuard::SingletonGuard(const std::wstring &) { std::abort(); }
SingletonGuard::~SingletonGuard() = default;
std::wstring service_name() { std::abort(); }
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
#define PostQuitMessage fixture::quit
#undef GetMessage
#define GetMessage fixture::get_message
#define TranslateMessage fixture::translate
#undef DispatchMessage
#define DispatchMessage fixture::dispatch_message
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
    return 0;
}
