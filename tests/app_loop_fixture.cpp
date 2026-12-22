// No real key state or Windows message queue is read by this fixture.
#include <windows.h>

#include <cstdlib>
#include <vector>

#include "arc/app.h"

namespace fixture {
enum class Mode { DispatchThenQuit, Error, Combo, MissingKey };
Mode mode;
int reads;
int keys;
int translated;
int dispatched;

int WINAPI message(LPMSG msg, HWND hwnd, UINT first, UINT last) {
    if (!msg || hwnd || first || last)
        std::abort();
    ++reads;
    if (mode == Mode::Error)
        return -1;
    return reads == 1 ? 1 : 0;
}

SHORT WINAPI key(int vk) {
    if (vk != VK_CONTROL && vk != VK_SHIFT)
        std::abort();
    ++keys;
    return vk == VK_SHIFT && mode == Mode::MissingKey ? 0 : static_cast<SHORT>(0x8000);
}

BOOL WINAPI translate(const MSG *) {
    ++translated;
    return TRUE;
}

LRESULT WINAPI dispatch(const MSG *) {
    ++dispatched;
    return 0;
}

void check(Mode next, const std::vector<unsigned int> &combo, int expected_exit, int expected_reads, int expected_keys,
           int expected_dispatch) {
    mode = next;
    reads = keys = translated = dispatched = 0;
    if (arc::app::run_loop(combo) != expected_exit || reads != expected_reads || keys != expected_keys ||
        translated != expected_dispatch || dispatched != expected_dispatch)
        std::abort();
}
}  // namespace fixture

#undef GetMessage
#define GetMessage fixture::message
#define GetAsyncKeyState fixture::key
#define TranslateMessage fixture::translate
#undef DispatchMessage
#define DispatchMessage fixture::dispatch
#include "../src/app.cpp"  // NOLINT(build/include)

int main() {
    using fixture::check;
    using fixture::Mode;
    check(Mode::DispatchThenQuit, {}, 0, 2, 0, 1);
    check(Mode::Error, {}, 1, 1, 0, 0);
    check(Mode::Combo, {VK_CONTROL, VK_SHIFT}, 0, 1, 2, 0);
    check(Mode::MissingKey, {VK_CONTROL, VK_SHIFT}, 0, 2, 2, 1);
}
