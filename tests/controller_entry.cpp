// Compile production CLI dispatch while making privileged queries and input inert.
#include <windows.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fixture {
std::string mode() {
    const char *value = std::getenv("ARC_TEST_SCENARIO");
    return value ? value : "";
}

BOOL WINAPI open_token(HANDLE, DWORD access, PHANDLE token) {
    if (access != TOKEN_QUERY || !token)
        std::abort();
    if (mode().find("fallback") == 0)
        return FALSE;
    *token = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(91));
    return TRUE;
}

BOOL WINAPI token_information(HANDLE token, TOKEN_INFORMATION_CLASS cls, LPVOID data, DWORD size, PDWORD length) {
    if (token != reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(91)) || cls != TokenElevation ||
        !data || size != sizeof(TOKEN_ELEVATION) || !length)
        std::abort();
    if (mode() == "token-fails")
        return FALSE;
    static_cast<TOKEN_ELEVATION *>(data)->TokenIsElevated = mode().find("admin-") == 0;
    *length = sizeof(TOKEN_ELEVATION);
    return TRUE;
}

BOOL WINAPI close_token(HANDLE token) {
    if (token != reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(91)))
        std::abort();
    return TRUE;
}

static int dummy_sid = 0;
BOOL WINAPI alloc_sid(PSID_IDENTIFIER_AUTHORITY, BYTE count, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD,
                     PSID *sid) {
    if (count != 2 || !sid)
        std::abort();
    if (mode() == "fallback-sid-fails")
        return FALSE;
    *sid = &dummy_sid;
    return TRUE;
}

BOOL WINAPI check_sid(HANDLE token, PSID sid, PBOOL member) {
    if (token || sid != &dummy_sid || !member)
        std::abort();
    *member = mode() == "fallback-admin";
    return TRUE;
}

PVOID WINAPI free_sid(PSID sid) {
    if (sid != &dummy_sid)
        std::abort();
    return nullptr;
}

DWORD WINAPI self(HMODULE module, LPWSTR path, DWORD size) {
    constexpr wchar_t name[] = L"C:\\Synthetic Folder\\altrightclick.exe";
    constexpr DWORD count = sizeof(name) / sizeof(*name);
    if (module || size < count)
        std::abort();
    for (DWORD i = 0; i < count; ++i)
        path[i] = name[i];
    return count - 1;
}

DWORD WINAPI file_attributes(LPCWSTR path) {
    if (std::wstring(path) != L"C:\\Synthetic Folder\\altrightclick.exe")
        std::abort();
    if (mode() == "admin-missing")
        return INVALID_FILE_ATTRIBUTES;
    return mode() == "admin-directory" ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

PHANDLER_ROUTINE console_callback = nullptr;
int watch_reads = 0;

BOOL WINAPI watch_mtime(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID data) {
    if (mode() != "watch-reload" || level != GetFileExInfoStandard || !data ||
        std::filesystem::path(path).filename() != L"watch.ini")
        std::abort();
    ++watch_reads;
    if (watch_reads == 1)
        return FALSE;  // First stat is transiently unavailable.
    if (watch_reads == 2) {
        std::ofstream cfg{std::filesystem::path(path), std::ios::trunc};
        cfg << "show_tray=true\nwatch_config=true\nexit_key=DISABLED\nenabled=false\n"
               "log_file=must-not-exist.log\nlog_level=error\nlog_thread_id=true\n";
        if (!cfg)
            std::abort();
        // Change just the low word; the real watcher combines both words.
    }
    auto *attributes = static_cast<WIN32_FILE_ATTRIBUTE_DATA *>(data);
    attributes->ftLastWriteTime.dwHighDateTime = 1;
    attributes->ftLastWriteTime.dwLowDateTime = 17;
    return TRUE;
}

void WINAPI pause(DWORD millis) {
    if (mode() != "watch-reload" || (millis != 500 && millis != 50))
        std::abort();
    ::Sleep(1);
}

BOOL WINAPI console_handler(PHANDLER_ROUTINE callback, BOOL add) {
    if (!callback || !add)
        std::abort();
    if (mode() == "console-exit") {
        if (callback(0xffffffff) || !callback(CTRL_C_EVENT))
            std::abort();
    }
    if (mode() == "watch-reload")
        console_callback = callback;  // Written before any fixture thread starts.
    return TRUE;
}

SHORT WINAPI key_state(int key) {
    if (mode() == "combo-exit")
        return (key == VK_CONTROL || key == VK_SHIFT) ? static_cast<SHORT>(0x8000) : 0;
    if (mode() == "single-exit")
        return key == VK_ESCAPE ? static_cast<SHORT>(0x8000) : 0;
    std::abort();
}
}  // namespace fixture

#define OpenProcessToken fixture::open_token
#define GetTokenInformation fixture::token_information
#define CloseHandle fixture::close_token
#define AllocateAndInitializeSid fixture::alloc_sid
#define CheckTokenMembership fixture::check_sid
#define FreeSid fixture::free_sid
#define GetModuleFileNameW fixture::self
#define GetFileAttributesW fixture::file_attributes
#define SetConsoleCtrlHandler fixture::console_handler
#define GetAsyncKeyState fixture::key_state
#define GetFileAttributesExW fixture::watch_mtime
#define Sleep fixture::pause
#include "../src/main.cpp"  // NOLINT(build/include)
