// Host application for Conker's Bad Fur Day (US), recompiled with N64Recomp.
//
// With RT64 (CONKER_RT64) it opens RecompFrontend's launcher and menus with
// remappable keyboard/controller input (frontend.cpp) and plays sound
// (audio_output.cpp); otherwise, or with --headless, it runs with a null renderer,
// no input and no sound output.
// Usage: ConkerRecomp [--rom <baserom.us.z64>] [--seconds N] [--headless] [--window WxH] [--data DIR]
//   --rom PATH   the US ROM (a bare path works too, e.g. a ROM dropped onto the exe);
//                only needed once, it is then kept with the game's data. The window
//                build can also load it from the launcher.
//   --seconds N  start the game right away (no launcher) and quit after N seconds
//   --headless   null renderer, no window, input or sound
//   --window WxH open the window at this size, e.g. 2520x1080 to try a 21:9 screen
//                (the window mode, windowed or fullscreen, is still the setting's)
//   --my-view-only  in a netplay match, show only this machine's players' parts of the split screen
//   --my-view-ports <players>  replaying a recording with --my-view-only: whose views are shown, e.g. 12
//                (players 1 and 2), as on a machine with those players (1 by default)
//   --data DIR   keep the game's data (the stored ROM, saves, settings) in DIR instead,
//                created if need be: e.g. to run two copies at once, as netplay's tests do

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/rsp.hpp"
#include "ultramodern/ultramodern.hpp"

#include "conker.hpp"

#if defined(CONKER_RT64)
#include "nfd.h"
#include "recompui/program_config.h"
#include "util/file.h"
#endif

// The game's RDRAM, for reporting fault addresses as N64 addresses.
static uint8_t* crash_rdram = nullptr;

#if defined(__linux__) || defined(__APPLE__)
#include <csignal>
#include <execinfo.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

// Debugging aid: report where a crash happened (the recompiled functions are
// named after their vram, so the backtrace maps straight back to game code).
static void crash_handler(int sig, siginfo_t* info, void*) {
    char buf[96];
    int n = std::snprintf(buf, sizeof(buf), "[host] signal %d at address %p\n", sig, info->si_addr);
    write(STDERR_FILENO, buf, n);
    void* frames[48];
    int count = backtrace(frames, 48);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
    _exit(128 + sig);
}

static void install_crash_handler() {
    struct sigaction sa{};
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
}
#elif defined(_WIN32)
#include <Windows.h>
#include <shellapi.h>
#include <DbgHelp.h>
#include <atomic>
#include <csignal>
#include <cstdarg>
#include <exception>

// Debugging aid: report where the game died (the recompiled functions are named
// after their vram, and their source lines give the MIPS instruction), using the
// PDB next to the exe.
using CrashReport = std::string;

static void crash_add(CrashReport& report, const char* fmt, ...) {
    char line[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    report += line;
}

static void crash_add_stack(CrashReport& report, void* const* frames, USHORT count) {
    HANDLE process = GetCurrentProcess();
    SymInitialize(process, nullptr, TRUE);
    alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    for (USHORT i = 0; i < count; i++) {
        DWORD64 offset = 0;
        if (SymFromAddr(process, (DWORD64)frames[i], &offset, symbol)) {
            // The source line: in RecompiledFuncs/ the line's comment gives the MIPS instruction.
            IMAGEHLP_LINE64 line{};
            line.SizeOfStruct = sizeof(line);
            DWORD displacement = 0;
            if (SymGetLineFromAddr64(process, (DWORD64)frames[i], &displacement, &line)) {
                crash_add(report, "  %s+0x%llx (%s:%lu)\n", symbol->Name, (unsigned long long)offset,
                    reinterpret_cast<const char*>(std::filesystem::path(line.FileName).filename().u8string().c_str()), line.LineNumber);
            }
            else {
                crash_add(report, "  %s+0x%llx\n", symbol->Name, (unsigned long long)offset);
            }
        }
        else {
            crash_add(report, "  %p\n", frames[i]);
        }
    }
}

// The console window closes with the process, so also keep the report in
// crash.log next to the executable, and show it with where it was saved.
constexpr uintmax_t crash_log_most_bytes = 1024 * 1024;
static void crash_publish(const CrashReport& report) {
    std::fputs(report.c_str(), stderr);
    std::fflush(stderr);
    wchar_t exe[MAX_PATH];
    DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::filesystem::path log_path = (length > 0 && length < MAX_PATH)
        ? std::filesystem::path(exe).parent_path() / "crash.log" : std::filesystem::path("crash.log");
    // (Begun afresh once it has grown big, so it keeps the latest reports.)
    std::error_code size_error;
    if (std::filesystem::file_size(log_path, size_error) > crash_log_most_bytes && !size_error) {
        std::filesystem::remove(log_path, size_error);
    }
    if (FILE* log = _wfopen(log_path.c_str(), L"a")) {
        std::fputs(report.c_str(), log);
        std::fputs("\n", log);
        std::fclose(log);
    }
    // (Wide: a path with characters outside the system's code page can't be made narrow, and threw here.)
    std::wstring message = L"Conker's Bad Fur Day (recompiled) crashed. The report below was saved to " +
        log_path.wstring() + L".\n\n" + std::wstring(report.begin(), report.end());
    MessageBoxW(nullptr, message.c_str(), L"Conker's Bad Fur Day (recompiled)", MB_OK | MB_ICONERROR);
}

static LONG WINAPI crash_handler(EXCEPTION_POINTERS* info) {
    DWORD code = info->ExceptionRecord->ExceptionCode;
    CrashReport report;
    crash_add(report, "[host] exception 0x%08lX at %p\n", code, info->ExceptionRecord->ExceptionAddress);
    if (code == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
        // The faulting address, and the N64 address it stands for (rdram is the KSEG0 base).
        uintptr_t fault = (uintptr_t)info->ExceptionRecord->ExceptionInformation[1];
        crash_add(report, "[host] %s %p", info->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading", (void*)fault);
        if (crash_rdram != nullptr) {
            crash_add(report, " (N64 address 0x%08X)", (uint32_t)(fault - (uintptr_t)crash_rdram + 0x80000000u));
        }
        crash_add(report, "\n");
    }
    // The first frame is the faulting instruction itself.
    void* frames[32];
    frames[0] = info->ExceptionRecord->ExceptionAddress;
    USHORT count = 1 + CaptureStackBackTrace(0, 31, frames + 1, nullptr);
    crash_add_stack(report, frames, count);
    crash_publish(report);
    return EXCEPTION_CONTINUE_SEARCH;
}

// abort() (the runtime's fatal errors, e.g. switch_error, and std::terminate) ends
// the process with a fast fail that skips the exception filter, so report it here.
// The runtime prints its reason to the console just before; the stack shows where.
static std::atomic<bool> crash_reported{ false };

static void abort_handler(int) {
    if (crash_reported.exchange(true)) {
        return;
    }
    CrashReport report;
    crash_add(report, "[host] abort() called (the console output just before it gives the reason)\n");
    void* frames[40];
    USHORT count = CaptureStackBackTrace(1, 40, frames, nullptr);
    crash_add_stack(report, frames, count);
    crash_publish(report);
}

// An exception nothing caught (in any thread): name it, then abort as usual.
static void on_terminate() {
    CrashReport report;
    crash_add(report, "[host] uncaught C++ exception");
    if (std::exception_ptr current = std::current_exception()) {
        try {
            std::rethrow_exception(current);
        }
        catch (const std::exception& e) {
            crash_add(report, ": %s", e.what());
        }
        catch (...) {
        }
    }
    crash_add(report, "\n");
    void* frames[40];
    USHORT count = CaptureStackBackTrace(1, 40, frames, nullptr);
    crash_add_stack(report, frames, count);
    if (!crash_reported.exchange(true)) {
        crash_publish(report);
    }
    std::abort();
}

static void install_crash_handler() {
    // Only exceptions nothing else handles: libraries like DXC raise and catch their own.
    SetUnhandledExceptionFilter(crash_handler);
    std::signal(SIGABRT, abort_handler);
    std::set_terminate(on_terminate);
    // No "abort() has been called" dialog or error report on top of ours.
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
}
#else
static void install_crash_handler() {}
#endif

#if defined(_WIN32)
// On Windows the program is a GUI app (host/CMakeLists.txt: WIN32_EXECUTABLE), so no console window
// opens beside the game's (issue #128). Its output still goes where it went: a stream already handed
// over (redirected to a file or a pipe) is kept, and otherwise, started from a terminal, the program
// writes to that terminal's console. Started from Explorer or Steam there's none, and nothing's shown.
// Whether what it prints goes somewhere (a stream handed over, or a console): else it's written to conker.log.
static bool attach_parent_console() {
    auto handed_over = [](DWORD which) {
        const HANDLE handle = GetStdHandle(which);
        return handle != nullptr && handle != INVALID_HANDLE_VALUE && GetFileType(handle) != FILE_TYPE_UNKNOWN;
    };
    const bool out_handed_over = handed_over(STD_OUTPUT_HANDLE);
    const bool err_handed_over = handed_over(STD_ERROR_HANDLE);
    if (out_handed_over && err_handed_over) {
        return true;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return out_handed_over;
    }
    FILE* stream = nullptr;
    if (!out_handed_over) {
        freopen_s(&stream, "CONOUT$", "w", stdout);
    }
    if (!err_handed_over) {
        freopen_s(&stream, "CONOUT$", "w", stderr);
    }
    return true;
}
#else
// Whether what it prints goes somewhere: a terminal, a file or a pipe (not nowhere, as from a desktop: /dev/null, or a
// session's journal).
static bool attach_parent_console() {
    struct stat info;
    return isatty(STDOUT_FILENO) || (fstat(STDOUT_FILENO, &info) == 0 && (S_ISREG(info.st_mode) || S_ISFIFO(info.st_mode)));
}
#endif

// Conker's audio microcode, recompiled by RSPRecomp (recomp/audio_ucode.toml).
RspExitReason conker_audio_ucode(uint8_t* rdram, uint32_t ucode_addr);

namespace {
    const std::u8string game_id = u8"conker.n64.us.1.0";

    std::atomic<uint32_t> vi_count{0};

    // Conker runs with Status.FR set: 32 independent FPRs, which the hand-written
    // math code relies on. The boot code's own Status write is patched out in
    // conker.toml, so put every context into FR=1 mode here. cop0_status_write
    // also points ctx->f_odd at the odd registers themselves, which the
    // recompiled lwc1/mtc1 to odd FPRs go through.
    void set_fr_mode(recomp_context* ctx) {
        constexpr uint32_t STATUS_FR = 0x04000000;
        cop0_status_write(ctx, ctx->status_reg | STATUS_FR);
    }

    void on_thread_create(uint8_t*, recomp_context* ctx) {
        set_fr_mode(ctx);
    }

    void on_init(uint8_t* rdram, recomp_context* ctx) {
        crash_rdram = rdram;
        set_fr_mode(ctx);
        conker::register_tlb_mapped_code();
        conker::map_tlb_code_pages(rdram);

        // osCicId, normally left by IPL3; librecomp's init doesn't set it. Conker's
        // idle thread only starts the main thread if it reads 6105 (CIC-NUS-6105).
        constexpr int32_t osCicId = 0x80000310;
        MEM_W(osCicId, 0) = 6105;

        // Game code reads libultra's __osRunningThread directly (e.g. func_10004514
        // reads its id); have the runtime keep it pointing at the running thread.
        const conker::GameGpr osRunningThread{0x8002BE00};
        ultramodern::set_running_thread_variable(osRunningThread);

#if defined(CONKER_NETPLAY)
        conker::harness::start(rdram);
#endif
    }

    RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
        if (task->t.type == M_AUDTASK) {
            return conker_audio_ucode;
        }
        std::fprintf(stderr, "[host] no RSP microcode for task type %u\n", (unsigned)task->t.type);
        return nullptr;
    }

    void queue_samples(int16_t*, size_t) {}
    size_t get_frames_remaining() { return 0; }
    void set_frequency(uint32_t) {}

    bool headless = true;

    void poll_input() {}
    bool get_input(int, uint16_t*, float*, float*) { return false; }
    void set_rumble(int, bool) {}

    ultramodern::renderer::WindowHandle create_window(void*) {
        return ultramodern::renderer::WindowHandle{};
    }

    void vi_callback() {
        ++vi_count;
#if defined(CONKER_RT64)
        if (!headless) {
            conker::frontend::on_vi();
        }
#endif
    }

    void message_box(const char* msg) {
        std::fprintf(stderr, "[host] %s\n", msg);
    }
}

ultramodern::input::connected_device_info_t conker::get_connected_device_info(int controller_num) {
#if defined(CONKER_NETPLAY)
    if (conker::harness::fixes_ports()) {
        return conker::harness::connected_device_info(controller_num);
    }
#endif
#if defined(CONKER_RT64)
    if (!headless) {
        return conker::frontend::get_connected_device_info(controller_num);
    }
#endif
    if (controller_num == 0) {
        return { ultramodern::input::Device::Controller, ultramodern::input::Pak::None };
    }
    return { ultramodern::input::Device::None, ultramodern::input::Pak::None };
}

namespace {
    // The executable, however the game is started: double-click, shortcut or another directory.
    std::filesystem::path exe_path(const char* argv0) {
#if defined(_WIN32)
        wchar_t buffer[MAX_PATH];
        DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        if (length > 0 && length < MAX_PATH) {
            return std::filesystem::path(buffer);
        }
#elif defined(__linux__)
        std::error_code error;
        std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", error);
        if (!error) {
            return exe;
        }
#elif defined(__APPLE__)
        char buffer[4096];
        uint32_t size = sizeof(buffer);
        if (_NSGetExecutablePath(buffer, &size) == 0) {
            std::error_code error;
            std::filesystem::path exe = std::filesystem::canonical(buffer, error);
            if (!error) {
                return exe;
            }
        }
#endif
        return std::filesystem::absolute(argv0);
    }

    // conker_data/ (the stored ROM and saves) lives next to the executable, so it's
    // found however the game is started.
    std::filesystem::path exe_directory(const char* argv0) {
        return exe_path(argv0).parent_path();
    }

    // The Quit prompt's Return to Launcher (issue #133): the game quits as ever, and once it has (its saves
    // written, everything shut down) main starts the program again with --launcher, which opens the
    // launcher even with Start Game Directly on. A running game can't be stopped and started again in
    // place. On Linux and macOS the program replaces itself (the same process, which Steam goes on
    // tracking); on Windows it starts a new one and this one ends. Only --data and --window carry over:
    // the rest (a ROM, a netplay match or replay, --seconds) was for the game just quit.
    std::atomic<bool> restart_into_launcher = false;

    template <typename Char>
    bool carried_over(const Char* option) {
        const char* kept[] = { "--data", "--window" };
        for (const char* k : kept) {
            size_t i = 0;
            while (k[i] != '\0' && option[i] == (Char)k[i]) {
                i++;
            }
            if (k[i] == '\0' && option[i] == 0) {
                return true;
            }
        }
        return false;
    }

#if defined(_WIN32)
    // An argument quoted as CommandLineToArgvW reads it back, after a space unless it's the first. (A space
    // before the first made the program's name empty, and the path to the program read as a ROM to open:
    // Return to Launcher closed the game instead.)
    void append_quoted(std::wstring& line, const std::wstring& arg) {
        if (!line.empty()) {
            line += L' ';
        }
        line += L'"';
        size_t backslashes = 0;
        for (wchar_t c : arg) {
            if (c == L'\\') {
                backslashes++;
                continue;
            }
            line.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
            backslashes = 0;
            line += c;
        }
        line.append(backslashes * 2, L'\\');
        line += L'"';
    }
#endif

    void restart_at_launcher(int argc, char** argv) {
        const std::filesystem::path exe = exe_path(argv[0]);
#if defined(_WIN32)
        int count = 0;
        wchar_t** wargs = CommandLineToArgvW(GetCommandLineW(), &count);
        std::wstring command_line;
        append_quoted(command_line, exe.wstring());
        for (int i = 1; wargs != nullptr && i + 1 < count; i++) {
            if (carried_over(wargs[i])) {
                append_quoted(command_line, wargs[i]);
                append_quoted(command_line, wargs[++i]);
            }
        }
        if (wargs != nullptr) {
            LocalFree(wargs);
        }
        command_line += L" --launcher";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                &startup, &process)) {
            std::fprintf(stderr, "[host] couldn't start the program again (error %lu)\n", GetLastError());
            return;
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
#else
        std::vector<char*> args{ argv[0] };
        for (int i = 1; i + 1 < argc; i++) {
            if (carried_over(argv[i])) {
                args.push_back(argv[i]);
                args.push_back(argv[++i]);
            }
        }
        args.push_back((char*)"--launcher");
        args.push_back(nullptr);
        const std::string path = exe.string();
        std::fflush(stdout);
        std::fflush(stderr);
        execv(path.c_str(), args.data());
        std::fprintf(stderr, "[host] couldn't start the program again (%s)\n", std::strerror(errno));
#endif
    }
}

void conker::return_to_launcher() {
    restart_into_launcher = true;
    ultramodern::quit();
}

// The versions this build plays.
#if defined(CONKER_EU)
#define CONKER_VERSIONS "US or European"
#else
#define CONKER_VERSIONS "US"
#endif

const char* conker::rom_error_text(recomp::RomValidationError error) {
    switch (error) {
        case recomp::RomValidationError::FailedToOpen:
            return "The file couldn't be opened.";
        case recomp::RomValidationError::NotARom:
            return "The file isn't an N64 ROM.";
        case recomp::RomValidationError::IncorrectRom:
            return "This isn't the " CONKER_VERSIONS " version of Conker's Bad Fur Day.";
        case recomp::RomValidationError::IncorrectVersion:
            return "This is Conker's Bad Fur Day, but not the " CONKER_VERSIONS " version, or a ROM hack that changes the "
                "game's code (hacks that only change its assets, such as its audio or textures, work).";
        default:
            return "The ROM couldn't be loaded.";
    }
}

namespace {
    std::string path_text(const std::filesystem::path& path) {
        std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }

    // A ROM from the command line is stored with the game's data; without one, an
    // earlier run's stored copy is used. The window build's launcher can also load
    // one, so there it's only required when starting the game directly.
    bool select_rom(const std::filesystem::path& rom_path, bool required) {
        if (!rom_path.empty()) {
            recomp::RomValidationError result = recomp::select_rom(rom_path, game_id);
            if (result != recomp::RomValidationError::Good) {
                std::fprintf(stderr, "[host] %s: %s\n", path_text(rom_path).c_str(), conker::rom_error_text(result));
                return false;
            }
            return true;
        }
        recomp::check_all_stored_roms();
        if (!required || recomp::is_rom_valid(game_id)) {
            return true;
        }
        std::fprintf(stderr, "[host] No ROM yet: run once with --rom <path to the US ROM>.\n");
        return false;
    }

    // Earlier builds kept the ROM and saves in conker_data/ next to the executable.
    // Copy them to the window build's data folder once, if it doesn't have them yet.
    void migrate_old_data(const std::filesystem::path& old_dir, const std::filesystem::path& new_dir) {
        std::error_code error;
        if (!std::filesystem::is_directory(old_dir, error) || old_dir == new_dir) {
            return;
        }
        for (const auto& entry : std::filesystem::recursive_directory_iterator(old_dir, error)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            std::filesystem::path target = new_dir / std::filesystem::relative(entry.path(), old_dir);
            if (!std::filesystem::exists(target)) {
                std::filesystem::create_directories(target.parent_path(), error);
                std::filesystem::copy_file(entry.path(), target, error);
            }
        }
    }
}

int main(int argc, char** argv) {
    const bool output_seen = attach_parent_console();
    // Unbuffered, so diagnostics (e.g. RT64's microcode hashes) survive a crash.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    install_crash_handler();
    std::filesystem::path rom_path;
    std::filesystem::path data_dir;
    int seconds = 0;
    bool show_launcher = false;
#if defined(CONKER_RT64)
    headless = false;
#endif
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--rom") == 0 && i + 1 < argc) {
            rom_path = argv[++i];
        }
        else if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) {
            seconds = std::atoi(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--headless") == 0) {
            headless = true;
        }
        else if (std::strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
            data_dir = std::filesystem::absolute(argv[++i]);
        }
#if defined(CONKER_NETPLAY)
        else if (conker::harness::parse_option(argc, argv, i)) {
        }
#endif
#if defined(CONKER_RT64) && defined(CONKER_NETPLAY)
        else if (std::strcmp(argv[i], "--my-view-only") == 0) {
            conker::netplay_view::set_mine_only(true);
        }
        else if (std::strcmp(argv[i], "--my-view-ports") == 0 && i + 1 < argc) {
            uint8_t ports = 0;
            for (const char* c = argv[++i]; *c != '\0'; c++) {
                if (*c >= '1' && *c <= '4') ports |= (uint8_t)(1u << (*c - '1'));
            }
            conker::netplay_view::set_replay_ports(ports);
        }
#endif
        else if (std::strcmp(argv[i], "--launcher") == 0) {
            show_launcher = true; // Return to Launcher's restart: the launcher, whatever Start Game Directly says
        }
#if defined(CONKER_RT64)
        else if (std::strcmp(argv[i], "--window") == 0 && i + 1 < argc) {
            int width = 0, height = 0;
            if (std::sscanf(argv[++i], "%dx%d", &width, &height) == 2 && width > 0 && height > 0) {
                conker::frontend::window_width = width;
                conker::frontend::window_height = height;
            }
        }
#endif
        else if (argv[i][0] != '-' && rom_path.empty()) {
            rom_path = argv[i]; // e.g. a ROM dropped onto the executable
        }
    }

    std::filesystem::path old_data_dir = exe_directory(argv[0]) / "conker_data";
#if defined(CONKER_RT64)
    if (!headless) {
        // NFD_Init() is called once SDL is up (frontend.cpp's create_gfx).
        // recompui loads assets/ (and looks for portable.txt) relative to the working
        // directory: make that the executable's folder, wherever the game is started from.
        std::filesystem::current_path(exe_directory(argv[0]));
        recompui::programconfig::set_program_id(conker::program_id());
    }
#endif
    if (!data_dir.empty()) {
        recomp::register_config_path(data_dir);
    }
#if defined(CONKER_RT64)
    else if (!headless) {
        recomp::register_config_path(recompui::file::get_app_folder_path());
        migrate_old_data(old_data_dir, recomp::get_config_path());
    }
#endif
    else {
        recomp::register_config_path(old_data_dir);
    }
    std::filesystem::create_directories(recomp::get_config_path());
    // conker.log, if what it prints would go nowhere: next to the game, where a player finds it (with crash.log), unless
    // that's somewhere it can't write (or, on macOS, the app bundle); else in the data folder.
    if (!output_seen) {
        std::filesystem::path log_folder = recomp::get_config_path();
#if !defined(__APPLE__)
        if (data_dir.empty()) {
            log_folder = exe_directory(argv[0]);
        }
#endif
        conker::log_file::start(log_folder, recomp::get_config_path());
    }
    // --seconds (test runs) starts the game directly instead of opening the launcher.
    bool start_directly = headless || seconds > 0;
#if defined(CONKER_NETPLAY)
    if (!conker::harness::prepare()) {
        return EXIT_FAILURE;
    }
    // A replay starts the game directly too, from boot.
    start_directly = start_directly || conker::harness::replaying();
#endif

    recomp::GameEntry game{};
    game.rom_hash = conker::roms::us_rom_hash;
    // The US ROM, or a ROM hack that only changes the game's assets.
    game.accept_rom = conker::roms::accept;
    game.internal_name = "CONKER BFD";
    game.display_name = "Conker's Bad Fur Day";
    game.game_id = game_id;
    game.mod_game_id = "conker";
    game.save_type = recomp::SaveType::Eep16k;
    game.is_enabled = true;
    // .game's code is compressed in the ROM (Rare's own format). Mods' hooks
    // (RECOMP_HOOK) rebuild game functions from their original instructions, which
    // decompress_rom provides from the copy of the code the exe already carries.
    game.has_compressed_code = true;
    game.decompression_routine = conker::decompress_rom;
    game.entrypoint_address = (gpr)(int32_t)0x80001000u;
    // The US or the European version's code (overlays.cpp), as before_init picked it for the ROM in play.
    game.entrypoint = conker::entrypoint;
    game.before_init_callback = conker::before_init;
#if defined(CONKER_NETPLAY)
    // Always: a netplay match can be started from the menu.
    game.entrypoint = conker::harness::entrypoint;
#endif
    game.on_init_callback = on_init;
    game.thread_create_callback = on_thread_create;
#if defined(CONKER_RT64)
    if (!headless) {
        conker::frontend::init(game);
    }
#endif
    recomp::register_game(game);

    conker::register_overlays();
    conker::register_mod_exports();
#if defined(CONKER_EU)
    conker::register_eu_mods();
#endif

#if defined(CONKER_RT64)
    // General: Start Game Directly (issue #133): the game starts without the launcher once a ROM has been
    // picked (and the launcher is shown as ever without one), unless Return to Launcher restarted the program.
    if (!headless && !start_directly && !show_launcher && rom_path.empty() && conker::start_game_directly()) {
        recomp::check_all_stored_roms();
        start_directly = recomp::is_rom_valid(game_id);
    }
#endif
    if (!select_rom(rom_path, start_directly)) {
        return EXIT_FAILURE;
    }

    // librecomp starts a game named on the command line with --game; otherwise the
    // launcher does.
    std::vector<char*> runtime_argv{ argv[0] };
    if (start_directly) {
        runtime_argv.push_back((char*)"--game");
        runtime_argv.push_back((char*)"conker");
    }

    recomp::Configuration cfg{};
    cfg.argc = (int)runtime_argv.size();
    cfg.argv = runtime_argv.data();
    cfg.project_version = recomp::Version{ 0, 1, 7 };
    cfg.rsp_callbacks.get_rsp_microcode = get_rsp_microcode;
    cfg.audio_callbacks = { queue_samples, get_frames_remaining, set_frequency };
    cfg.renderer_callbacks.create_render_context = conker::create_null_renderer;
    cfg.input_callbacks = { poll_input, get_input, set_rumble, conker::get_connected_device_info };
    cfg.gfx_callbacks = { nullptr, create_window, nullptr };
#if defined(CONKER_RT64)
    if (!headless) {
        cfg.audio_callbacks = { conker::audio::queue_samples, conker::audio::get_frames_remaining,
                                conker::audio::set_frequency };
    }
#endif
    // In deterministic mode the buffers play on the timeline instead, headless or not (audio_clock.cpp).
    cfg.audio_callbacks = conker::audio_clock::wrap(cfg.audio_callbacks);
    cfg.events_callbacks = { vi_callback, nullptr };
    cfg.error_handling_callbacks = { message_box };
#if defined(CONKER_RT64)
    if (!headless) {
        conker::frontend::set_callbacks(cfg);
    }
#endif

    std::thread timer;
    if (seconds > 0) {
        timer = std::thread([seconds] {
            std::this_thread::sleep_for(std::chrono::seconds(seconds));
            std::printf("[host] %d seconds elapsed, %u VIs; quitting\n", seconds, vi_count.load());
            ultramodern::quit();
        });
    }

    recomp::start(cfg);

#if defined(CONKER_NETPLAY)
    conker::harness::finish();
#endif

#if defined(CONKER_RT64)
    if (!headless) {
        NFD_Quit();
    }
#endif

    if (timer.joinable()) {
        timer.join();
    }
    // Ended here rather than by returning: some of the runtime's threads (the game's own, the audio's) are never joined,
    // and destroying the program's statics under them made quitting crash now and then (a message queue freed while one
    // took from it). Everything kept is written by now (recomp::start joins the game, saving and timer threads; the
    // settings are written as they change; stdout and stderr aren't buffered), but a save state just taken. Return to
    // Launcher starts the program again first (on Linux and macOS it replaces this one, so doesn't come back).
    conker::save_states::wait_for_writes();
    std::fflush(stdout);
    std::fflush(stderr);
    if (restart_into_launcher) {
        restart_at_launcher(argc, argv);
    }
    std::_Exit(EXIT_SUCCESS);
}
