// Show Console Window (General, Windows only; issue #196). The program is a GUI app, so no console opens beside
// the game, and what it prints goes to conker.log (log_file.cpp) unless it's started from a terminal. With this on,
// a console window opens and shows conker.log as it's written, from the start of the run: the ROM in play, mods
// loading, the achievement and cash lines, a crash. stdout and stderr stay on the file (crash.log's last lines are
// written there as the process dies, and a player still has a log to send); a thread of this file's own copies what
// the file gains into the console. Turned off, the console closes. Started from a terminal (or redirected), the
// output already goes there and there's no conker.log: the option does nothing then.

#if defined(_WIN32)

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include <Windows.h>

#include "librecomp/config.hpp"
#include "recompui/config.h"

#include "conker.hpp"

namespace {
    const std::string option_id = "show_console_window";
    enum class Show : uint32_t { Off, On };

    bool options_added = false;
    bool shown = false;
    std::thread copier;
    std::atomic<bool> copying = false;
    HANDLE console_out = INVALID_HANDLE_VALUE;

    std::optional<Show> setting() {
        if (!options_added) {
            return std::nullopt;
        }
        recomp::config::Config* config = recompui::config::find_option_config(option_id);
        if (config == nullptr) {
            return std::nullopt;
        }
        return static_cast<Show>(std::get<uint32_t>(config->get_option_value(option_id)));
    }

    // Ctrl+C and Ctrl+Break in the console would end the game: ignored. (Closing the window still does: Windows ends
    // a process whose console is closed, whatever the handler says. Its close button is taken away where it can be.)
    BOOL WINAPI ignore_breaks(DWORD event) {
        return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT;
    }

    // Copies what conker.log gains into the console, from its start, until stopped.
    void copy_log(std::filesystem::path path) {
        std::FILE* file = _wfopen(path.c_str(), L"rb");
        if (file == nullptr) {
            return;
        }
        std::vector<char> buffer(16 * 1024);
        while (copying) {
            const size_t read = std::fread(buffer.data(), 1, buffer.size(), file);
            if (read > 0) {
                DWORD written = 0;
                WriteFile(console_out, buffer.data(), (DWORD)read, &written, nullptr);
                continue;
            }
            // At the end for now: clear it to read on as the game writes more.
            std::clearerr(file);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        std::fclose(file);
    }

    void open() {
        const std::filesystem::path path = conker::log_file::path();
        if (!conker::log_file::active() || path.empty() || !AllocConsole()) {
            return;
        }
        SetConsoleTitleW(L"Conker's Bad Fur Day: Recompiled - conker.log");
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCtrlHandler(ignore_breaks, TRUE);
        // In a classic console window the close button goes (the setting turns it off). Windows Terminal's tab can
        // still be closed: the option's description says that closes the game.
        if (HWND window = GetConsoleWindow()) {
            if (HMENU menu = GetSystemMenu(window, FALSE)) {
                DeleteMenu(menu, SC_CLOSE, MF_BYCOMMAND);
            }
        }
        console_out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, 0, nullptr);
        if (console_out == INVALID_HANDLE_VALUE) {
            FreeConsole();
            return;
        }
        copying = true;
        copier = std::thread(copy_log, path);
        shown = true;
    }

    void close() {
        copying = false;
        if (copier.joinable()) {
            copier.join();
        }
        if (console_out != INVALID_HANDLE_VALUE) {
            CloseHandle(console_out);
            console_out = INVALID_HANDLE_VALUE;
        }
        SetConsoleCtrlHandler(ignore_breaks, FALSE);
        FreeConsole();
        shown = false;
    }
}

void conker::console_window::add_options(recomp::config::Config& config) {
    static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
        {Show::Off, "Off", "Off"},
        {Show::On, "On", "On"},
    };
    config.add_enum_option(option_id, "Show Console Window",
        "Opens a window beside the game that shows <recomp-color primary>conker.log</recomp-color> as it's written: "
        "the ROM in play, mods loading, achievements, and what happened before a crash. For troubleshooting and "
        "making mods. The log is still written. Closing that window closes the game too: turn this off instead. "
        "Started from a terminal, the game's messages are shown there instead, and this does nothing.",
        choices, Show::Off);
    options_added = true;
}

void conker::console_window::update() {
    const std::optional<Show> show = setting();
    if (!show) {
        return;
    }
    const bool want = *show == Show::On;
    if (want && !shown) {
        open();
        // Tried once while it's on: a console that couldn't open (no conker.log) isn't tried again every frame.
        shown = true;
    }
    else if (!want && shown) {
        close();
    }
}

#endif
