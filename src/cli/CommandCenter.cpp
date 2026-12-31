#include "netspeed/cli/CommandCenter.h"

#include "netspeed/cli/ConsoleSession.h"
#include "netspeed/cli/SparklineRenderer.h"
#include "netspeed/core/Constants.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iostream>
#include <sstream>

namespace netspeed::cli {

namespace {

std::string WideToUtf8(const wchar_t* wide) {
    if (wide == nullptr || *wide == L'\0') {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) {
        return {};
    }
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

bool TryParseInt(const std::string& text, int& outValue) {
    if (text.empty()) {
        return false;
    }
    char*      endPtr = nullptr;
    const long parsed = std::strtol(text.c_str(), &endPtr, 10);
    if (endPtr == nullptr || *endPtr != '\0') {
        return false;
    }
    outValue = static_cast<int>(parsed);
    return true;
}

} // namespace

int CommandCenter::Run(int argc, wchar_t* argv[]) {
    std::vector<std::string> args;
    args.reserve(argc > 1 ? static_cast<size_t>(argc - 1) : 0);
    for (int i = 1; i < argc; ++i) {
        args.push_back(WideToUtf8(argv[i]));
    }

    const CliOptions options = ParseCliArgs(args);
    switch (options.subcommand) {
        case CliSubcommand::Dashboard:
            return RunDashboard(options);
        case CliSubcommand::Snapshot:
            return RunSnapshot(options);
        case CliSubcommand::Status:
            return RunStatus();
        case CliSubcommand::Help:
            std::cout << BuildUsageText();
            return 0;
        case CliSubcommand::Invalid:
        default:
            std::cerr << "Error: " << options.errorMessage << "\n\n" << BuildUsageText();
            return 2;
    }
}

CliOptions CommandCenter::ParseCliArgs(const std::vector<std::string>& args) {
    CliOptions options{};
    size_t     index = 0;

    if (!args.empty()) {
        const std::string first = ToLowerAscii(args[0]);
        if (first == "dashboard" || first == "tui") {
            options.subcommand = CliSubcommand::Dashboard;
            index              = 1;
        } else if (first == "snapshot" || first == "once") {
            options.subcommand = CliSubcommand::Snapshot;
            index              = 1;
        } else if (first == "status") {
            options.subcommand = CliSubcommand::Status;
            index              = 1;
        } else if (first == "help" || first == "--help" || first == "-h") {
            options.subcommand = CliSubcommand::Help;
            return options;
        } else if (!first.empty() && first[0] != '-') {
            options.subcommand   = CliSubcommand::Invalid;
            options.errorMessage = "Unknown subcommand: '" + args[0] + "'";
            return options;
        }
    }

    while (index < args.size()) {
        const std::string arg = ToLowerAscii(args[index]);
        if (arg == "--help" || arg == "-h") {
            options.subcommand = CliSubcommand::Help;
            return options;
        }
        if (arg == "--bits") {
            options.speedUnit = model::SpeedUnit::BitsPerSec;
            options.unitSet   = true;
        } else if (arg == "--bytes") {
            options.speedUnit = model::SpeedUnit::BytesPerSec;
            options.unitSet   = true;
        } else if (arg == "--json") {
            options.jsonOutput = true;
        } else if (arg == "--ascii") {
            options.forceAscii = true;
        } else if (arg == "--no-color") {
            options.noColor = true;
        } else if (arg == "--interval") {
            if (index + 1 >= args.size()) {
                options.subcommand   = CliSubcommand::Invalid;
                options.errorMessage = "--interval requires a value in milliseconds (250..5000)";
                return options;
            }
            int ms = 0;
            if (!TryParseInt(args[++index], ms) || ms < kMinIntervalMs || ms > kMaxIntervalMs) {
                options.subcommand   = CliSubcommand::Invalid;
                options.errorMessage = "Invalid interval; expected integer between 250 and 5000 ms";
                return options;
            }
            options.intervalMs = ms;
        } else {
            options.subcommand   = CliSubcommand::Invalid;
            options.errorMessage = "Unknown option: '" + args[index] + "'";
            return options;
        }
        ++index;
    }

    return options;
}

InteractiveCommand CommandCenter::ParseCommand(const std::string& input) {
    InteractiveCommand cmd{};

    std::istringstream iss(input);
    std::string        verb;
    if (!(iss >> verb)) {
        cmd.kind = InteractiveCommandKind::None;
        return cmd;
    }

    verb = ToLowerAscii(verb);

    if (verb == "q" || verb == "quit" || verb == "exit") {
        cmd.kind = InteractiveCommandKind::Quit;
        return cmd;
    }
    if (verb == "p" || verb == "pause") {
        cmd.kind = InteractiveCommandKind::Pause;
        return cmd;
    }
    if (verb == "resume" || verb == "unpause") {
        cmd.kind = InteractiveCommandKind::Resume;
        return cmd;
    }
    if (verb == "r" || verb == "reset" || verb == "clear") {
        cmd.kind = InteractiveCommandKind::Reset;
        return cmd;
    }
    if (verb == "status") {
        cmd.kind = InteractiveCommandKind::Status;
        return cmd;
    }
    if (verb == "h" || verb == "help" || verb == "?") {
        cmd.kind = InteractiveCommandKind::Help;
        return cmd;
    }
    if (verb == "units" || verb == "unit") {
        std::string arg;
        if (!(iss >> arg)) {
            cmd.kind         = InteractiveCommandKind::Invalid;
            cmd.errorMessage = "Usage: units bytes|bits";
            return cmd;
        }
        arg = ToLowerAscii(arg);
        if (arg == "bytes" || arg == "b" || arg == "iec") {
            cmd.kind      = InteractiveCommandKind::SetUnits;
            cmd.speedUnit = model::SpeedUnit::BytesPerSec;
            return cmd;
        }
        if (arg == "bits" || arg == "bps" || arg == "si") {
            cmd.kind      = InteractiveCommandKind::SetUnits;
            cmd.speedUnit = model::SpeedUnit::BitsPerSec;
            return cmd;
        }
        cmd.kind         = InteractiveCommandKind::Invalid;
        cmd.errorMessage = "Unknown unit '" + arg + "' (use 'bytes' or 'bits')";
        return cmd;
    }
    if (verb == "interval") {
        std::string arg;
        int         ms = 0;
        if (!(iss >> arg) || !TryParseInt(arg, ms) || ms < kMinIntervalMs || ms > kMaxIntervalMs) {
            cmd.kind         = InteractiveCommandKind::Invalid;
            cmd.errorMessage = "Usage: interval <250..5000>";
            return cmd;
        }
        cmd.kind       = InteractiveCommandKind::SetInterval;
        cmd.intervalMs = ms;
        return cmd;
    }

    cmd.kind         = InteractiveCommandKind::Invalid;
    cmd.errorMessage = "Unknown command: '" + verb + "' (try 'help')";
    return cmd;
}

bool CommandCenter::IsWidgetRunning() noexcept {
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, constants::kMutexName);
    if (mutex != nullptr) {
        CloseHandle(mutex);
        return true;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;
}

std::string CommandCenter::FormatSnapshotJson(const model::TelemetrySnapshot& snapshot,
                                              model::SpeedUnit                unit) {
    const std::string downFmt = SparklineRenderer::FormatSpeedUtf8(snapshot.downloadBps, unit);
    const std::string upFmt   = SparklineRenderer::FormatSpeedUtf8(snapshot.uploadBps, unit);

    const char* statusStr = "online";
    if (snapshot.connectionStatus == model::ConnectionStatus::Offline) {
        statusStr = "offline";
    } else if (snapshot.connectionStatus == model::ConnectionStatus::LocalOnly) {
        statusStr = "no_internet";
    }

    char buffer[512]{};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "{\"tick_ms\":%llu,\"valid\":%s,\"status\":\"%s\",\"unit\":\"%s\","
                  "\"download_bps\":%.2f,\"upload_bps\":%.2f,"
                  "\"download_formatted\":\"%s\",\"upload_formatted\":\"%s\"}",
                  static_cast<unsigned long long>(snapshot.tickTimestampMs),
                  snapshot.isValidDelta ? "true" : "false",
                  statusStr,
                  (unit == model::SpeedUnit::BitsPerSec) ? "bits_per_sec" : "bytes_per_sec",
                  snapshot.downloadBps,
                  snapshot.uploadBps,
                  downFmt.c_str(),
                  upFmt.c_str());
    return std::string(buffer);
}

std::string CommandCenter::BuildUsageText() {
    return "NetSpeedTaskbar Shell Command Center & Live Dashboard (netspeed-ctl)\n"
           "\n"
           "Usage:\n"
           "  netspeed-ctl [dashboard] [options]   Launch live 1 Hz TUI dashboard\n"
           "  netspeed-ctl snapshot [options]      Capture one live sample and exit\n"
           "  netspeed-ctl status                  Show widget process & config status\n"
           "  netspeed-ctl help                    Show this usage guide\n"
           "\n"
           "Options:\n"
           "  --bytes              Display speeds in B/s, KB/s, MB/s (IEC)\n"
           "  --bits               Display speeds in bps, Kbps, Mbps (SI)\n"
           "  --interval <ms>      Polling interval in milliseconds (250..5000, default 1000)\n"
           "  --json               Output JSON (snapshot subcommand)\n"
           "  --ascii              Use ASCII box & sparkline glyphs instead of UTF-8\n"
           "  --no-color           Disable ANSI colour codes\n"
           "\n"
           "Interactive TUI Keys:\n"
           "  [U] Toggle units   [P] Pause/Resume   [R] Reset session\n"
           "  [:] Command bar    [H] Toggle help    [Q] / Ctrl+C Quit\n";
}

int CommandCenter::RunDashboard(const CliOptions& options) {
    ConsoleSession console;
    if (!console.EnterTuiMode()) {
        std::cerr << "Unable to initialize interactive console (stdout/stdin is not a TTY).\n"
                  << "Use 'netspeed-ctl snapshot [--json]' or 'netspeed-ctl status' for non-interactive shells.\n";
        return 1;
    }

    const model::UserConfiguration savedConfig = configManager_.Load();

    DashboardStats     stats(60);
    DashboardViewState view{};
    view.stats         = &stats;
    view.speedUnit     = options.unitSet ? options.speedUnit : savedConfig.speedUnit;
    view.intervalMs    = options.intervalMs;
    view.widgetRunning = IsWidgetRunning();
    view.statusMessage = "Ready. Press ':' to run a command or 'H' for help.";

    const bool useUnicode = !options.forceAscii && console.SupportsUnicode();
    const bool useColor   = !options.noColor && console.SupportsColor();

    // Baseline sample so the first full interval computes an accurate delta.
    telemetryEngine_.Reset();
    uint64_t prevPollTick = telemetryEngine_.Update().tickTimestampMs;
    uint64_t nextPollTick = prevPollTick + static_cast<uint64_t>(view.intervalMs);

    auto renderNow = [&]() {
        const TerminalSize size = console.GetTerminalSize();
        const std::string  frame =
            SparklineRenderer::RenderDashboardFrame(view, size.width, useUnicode, useColor);
        console.WriteFrame(frame);
    };

    renderNow();

    bool running = true;
    while (running && !console.IsInterruptRequested()) {
        const uint64_t now        = GetTickCount64();
        const DWORD    waitBudget = (now < nextPollTick)
                                        ? static_cast<DWORD>(std::min<uint64_t>(nextPollTick - now, 100))
                                        : 0;

        const KeyEvent ev = console.PollKeyEvent(waitBudget);
        bool           dirty = false;

        if (ev.kind == KeyKind::Interrupt) {
            running = false;
            break;
        }

        if (view.commandMode) {
            if (ev.kind == KeyKind::Escape) {
                view.commandMode = false;
                view.commandBuffer.clear();
                view.statusMessage = "Command cancelled.";
                dirty              = true;
            } else if (ev.kind == KeyKind::Backspace) {
                if (!view.commandBuffer.empty()) {
                    view.commandBuffer.pop_back();
                    dirty = true;
                }
            } else if (ev.kind == KeyKind::Enter) {
                const InteractiveCommand cmd = ParseCommand(view.commandBuffer);
                view.commandMode             = false;
                view.commandBuffer.clear();
                dirty = true;

                switch (cmd.kind) {
                    case InteractiveCommandKind::None:
                        view.statusMessage = "Ready.";
                        break;
                    case InteractiveCommandKind::SetUnits:
                        view.speedUnit     = cmd.speedUnit;
                        view.statusMessage = (cmd.speedUnit == model::SpeedUnit::BitsPerSec)
                                                 ? "Switched display units to bps (SI)."
                                                 : "Switched display units to B/s (IEC).";
                        break;
                    case InteractiveCommandKind::SetInterval:
                        view.intervalMs    = cmd.intervalMs;
                        nextPollTick       = GetTickCount64() + static_cast<uint64_t>(view.intervalMs);
                        view.statusMessage = "Polling interval updated to " +
                                             std::to_string(cmd.intervalMs) + " ms.";
                        break;
                    case InteractiveCommandKind::Pause:
                        view.paused        = true;
                        view.statusMessage = "Telemetry sampling paused.";
                        break;
                    case InteractiveCommandKind::Resume:
                        view.paused        = false;
                        telemetryEngine_.Reset();
                        prevPollTick       = telemetryEngine_.Update().tickTimestampMs;
                        nextPollTick       = prevPollTick + static_cast<uint64_t>(view.intervalMs);
                        view.statusMessage = "Telemetry sampling resumed.";
                        break;
                    case InteractiveCommandKind::Reset:
                        stats.Reset();
                        view.statusMessage = "Session peaks, totals, and sparklines reset.";
                        break;
                    case InteractiveCommandKind::Status:
                        view.widgetRunning = IsWidgetRunning();
                        view.statusMessage = view.widgetRunning
                                                 ? "Widget status: NetSpeedTaskbar is running."
                                                 : "Widget status: NetSpeedTaskbar is not running.";
                        break;
                    case InteractiveCommandKind::Help:
                        view.showHelp      = !view.showHelp;
                        view.statusMessage = view.showHelp ? "Showing command help." : "Help hidden.";
                        break;
                    case InteractiveCommandKind::Quit:
                        running = false;
                        break;
                    case InteractiveCommandKind::Invalid:
                        view.statusMessage = cmd.errorMessage;
                        break;
                }
            } else if (ev.kind == KeyKind::Character) {
                if (view.commandBuffer.size() < 64) {
                    view.commandBuffer.push_back(ev.ch);
                    dirty = true;
                }
            }
        } else if (ev.kind == KeyKind::Escape) {
            if (view.showHelp) {
                view.showHelp = false;
                dirty         = true;
            } else {
                running = false;
            }
        } else if (ev.kind == KeyKind::Character) {
            const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(ev.ch)));
            if (lower == 'q') {
                running = false;
            } else if (lower == 'u') {
                view.speedUnit = (view.speedUnit == model::SpeedUnit::BytesPerSec)
                                     ? model::SpeedUnit::BitsPerSec
                                     : model::SpeedUnit::BytesPerSec;
                view.statusMessage = (view.speedUnit == model::SpeedUnit::BitsPerSec)
                                         ? "Switched display units to bps (SI)."
                                         : "Switched display units to B/s (IEC).";
                dirty = true;
            } else if (lower == 'p') {
                view.paused = !view.paused;
                if (!view.paused) {
                    telemetryEngine_.Reset();
                    prevPollTick = telemetryEngine_.Update().tickTimestampMs;
                    nextPollTick = prevPollTick + static_cast<uint64_t>(view.intervalMs);
                    view.statusMessage = "Telemetry sampling resumed.";
                } else {
                    view.statusMessage = "Telemetry sampling paused.";
                }
                dirty = true;
            } else if (lower == 'r') {
                stats.Reset();
                view.statusMessage = "Session peaks, totals, and sparklines reset.";
                dirty              = true;
            } else if (lower == 'h' || ev.ch == '?') {
                view.showHelp      = !view.showHelp;
                view.statusMessage = view.showHelp ? "Showing command help." : "Help hidden.";
                dirty              = true;
            } else if (ev.ch == ':') {
                view.commandMode = true;
                view.commandBuffer.clear();
                dirty = true;
            }
        }

        if (!running) {
            break;
        }

        const uint64_t tickNow = GetTickCount64();
        if (tickNow >= nextPollTick) {
            if (!view.paused) {
                const auto&  snapshot   = telemetryEngine_.Update();
                const double elapsedSec = (snapshot.tickTimestampMs > prevPollTick)
                                              ? static_cast<double>(snapshot.tickTimestampMs - prevPollTick) /
                                                    1000.0
                                              : 0.0;
                prevPollTick            = snapshot.tickTimestampMs;
                stats.Record(snapshot, elapsedSec);
                view.widgetRunning = IsWidgetRunning();
                dirty              = true;
            }
            nextPollTick = tickNow + static_cast<uint64_t>(view.intervalMs);
        }

        if (dirty) {
            renderNow();
        }
    }

    console.LeaveTuiMode();
    return 0;
}

int CommandCenter::RunSnapshot(const CliOptions& options) {
    const model::UserConfiguration savedConfig = configManager_.Load();
    const model::SpeedUnit         unit = options.unitSet ? options.speedUnit : savedConfig.speedUnit;

    telemetryEngine_.Reset();
    telemetryEngine_.Update();
    Sleep(static_cast<DWORD>(options.intervalMs));
    const auto& snapshot = telemetryEngine_.Update();

    if (options.jsonOutput) {
        std::cout << FormatSnapshotJson(snapshot, unit) << "\n";
    } else {
        const std::string down = SparklineRenderer::FormatSpeedUtf8(snapshot.downloadBps, unit);
        const std::string up   = SparklineRenderer::FormatSpeedUtf8(snapshot.uploadBps, unit);
        const char*       st   = (snapshot.connectionStatus == model::ConnectionStatus::Offline)
                                     ? "Offline"
                                     : ((snapshot.connectionStatus == model::ConnectionStatus::LocalOnly)
                                            ? "No Internet"
                                            : "Online");
        std::cout << "Status: " << st << "  |  Download: " << down << "  |  Upload: " << up
                  << "  |  Valid: " << (snapshot.isValidDelta ? "yes" : "no") << "\n";
    }
    return 0;
}

int CommandCenter::RunStatus() const {
    const bool                     running = IsWidgetRunning();
    const model::UserConfiguration config  = configManager_.Load();

    std::cout << "NetSpeedTaskbar Status\n"
              << "  Widget Process : " << (running ? "Running" : "Stopped") << "\n"
              << "  Display Mode   : "
              << (config.displayMode == model::DisplayMode::Docked ? "Docked" : "Floating") << "\n"
              << "  Speed Unit     : "
              << (config.speedUnit == model::SpeedUnit::BitsPerSec ? "bps (SI)" : "B/s (IEC)")
              << "\n"
              << "  Refresh (ms)   : " << config.refreshIntervalMs << "\n";
    return 0;
}

} // namespace netspeed::cli
