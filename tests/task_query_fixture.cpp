// Exercise the read-only Task Scheduler query without launching any process.
#include <windows.h>

#include <cstdlib>
#include <cwchar>
#include <string>

namespace fixture {
enum class Mode { Success, Missing, NoDirectory, ProcessFailure };
Mode mode = Mode::Success;
int launches = 0;
int closes = 0;

void require(bool ok) {
    if (!ok)
        std::abort();
}

UINT WINAPI system_directory(LPWSTR buffer, UINT capacity) {
    if (mode == Mode::NoDirectory)
        return 0;
    const wchar_t system[] = L"C:\\Windows\\System32";
    const auto length = static_cast<UINT>(std::wcslen(system));
    require(capacity > length);
    std::wmemcpy(buffer, system, length + 1);
    return length;
}

BOOL WINAPI create(LPCWSTR path, LPWSTR args, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL inherit,
                   DWORD flags, LPVOID, LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION result) {
    ++launches;
    require(path && std::wstring(path) == L"C:\\Windows\\System32\\schtasks.exe");
    require(args && std::wstring(args) == L"\"C:\\Windows\\System32\\schtasks.exe\" /Query /TN \"Fixture Task\"");
    require(!inherit && (flags & CREATE_NO_WINDOW) != 0);
    if (mode == Mode::ProcessFailure)
        return FALSE;
    result->hProcess = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(10));
    result->hThread = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(11));
    return TRUE;
}

DWORD WINAPI wait(HANDLE handle, DWORD timeout) {
    require(handle == reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(10)) && timeout == INFINITE);
    return WAIT_OBJECT_0;
}

BOOL WINAPI exit_code(HANDLE handle, LPDWORD code) {
    require(handle == reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(10)));
    *code = mode == Mode::Missing ? 1 : 0;
    return TRUE;
}

BOOL WINAPI close(HANDLE handle) {
    require(handle == reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(10)) ||
            handle == reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(11)));
    ++closes;
    return TRUE;
}
}  // namespace fixture

#define GetSystemDirectoryW fixture::system_directory
#define CreateProcessW fixture::create
#define WaitForSingleObject fixture::wait
#define GetExitCodeProcess fixture::exit_code
#define CloseHandle fixture::close
// Swap only the process boundary; all target selection and error handling is production code.
#include "../src/task.cpp"  // NOLINT(build/include)
#undef GetSystemDirectoryW
#undef CreateProcessW
#undef WaitForSingleObject
#undef GetExitCodeProcess
#undef CloseHandle

int main() {
    using fixture::Mode;
    using fixture::mode;
    using fixture::require;
    constexpr wchar_t name[] = L"Fixture Task";
    require(arc::task::exists(name) && fixture::launches == 1 && fixture::closes == 2);
    mode = Mode::Missing;
    require(!arc::task::exists(name) && fixture::launches == 2 && fixture::closes == 4);
    mode = Mode::NoDirectory;
    require(!arc::task::exists(name) && fixture::launches == 2 && fixture::closes == 4);
    mode = Mode::ProcessFailure;
    SetLastError(ERROR_ACCESS_DENIED);
    require(!arc::task::exists(name) && fixture::launches == 3 && fixture::closes == 4);
    return 0;
}
