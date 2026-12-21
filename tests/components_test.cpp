#include <windows.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#include "arc/app.h"
#include "arc/log.h"
#include "arc/singleton.h"

namespace {
void require(bool ok) {
    if (!ok)
        std::abort();
}
}  // namespace

int main() {
    // Pre-queued exit: no input polling or hook is installed.
    PostQuitMessage(0);
    require(arc::app::run_loop({}) == 0);

    const auto name = L"Local\\AltRightClick.Fixture." + std::to_wstring(GetCurrentProcessId());
    {
        arc::singleton::SingletonGuard first(name);
        arc::singleton::SingletonGuard second(name);
        require(first.acquired() && !second.acquired());
    }
    arc::singleton::SingletonGuard again(name);
    require(again.acquired());
    require(arc::singleton::default_name() != arc::singleton::service_name());

    arc::log::set_level_by_name("warn");
    arc::log::set_include_thread_id(true);
    arc::log::set_file("fixture.log");
    arc::log::info("must not appear");
    arc::log::warn("synchronous fixture message");
    arc::log::start_async();
    arc::log::warn("background fixture message");
    arc::log::stop_async();
    arc::log::set_file("");
    std::ifstream in("fixture.log");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    require(text.find("must not appear") == std::string::npos);
    require(text.find("[WARN] [T:") != std::string::npos);
    require(text.find("synchronous fixture message") != std::string::npos);
    require(text.find("background fixture message") != std::string::npos);
    require(!arc::log::last_error_message(ERROR_FILE_NOT_FOUND).empty());
    return 0;
}
