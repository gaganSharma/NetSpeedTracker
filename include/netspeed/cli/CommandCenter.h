#pragma once

#include "netspeed/cli/DashboardStats.h"
#include "netspeed/config/ConfigManager.h"
#include "netspeed/model/Types.h"
#include "netspeed/telemetry/TelemetryEngine.h"

#include <string>
#include <vector>

namespace netspeed::cli {

enum class CliSubcommand {
    Dashboard,
    Snapshot,
    Status,
    Help,
    Invalid
};

struct CliOptions {
    CliSubcommand    subcommand = CliSubcommand::Dashboard;
    model::SpeedUnit speedUnit  = model::SpeedUnit::BytesPerSec;
    bool             unitSet    = false;
    int              intervalMs = constants::kDefaultRefreshMs;
    bool             jsonOutput = false;
    bool             forceAscii = false;
    bool             noColor    = false;
    std::string      errorMessage;
};

enum class InteractiveCommandKind {
    None,
    SetUnits,
    SetInterval,
    Pause,
    Resume,
    Reset,
    Status,
    Help,
    Quit,
    Invalid
};

struct InteractiveCommand {
    InteractiveCommandKind kind       = InteractiveCommandKind::None;
    model::SpeedUnit       speedUnit  = model::SpeedUnit::BytesPerSec;
    int                    intervalMs = constants::kDefaultRefreshMs;
    std::string            errorMessage;
};

// Coordinates CLI argument parsing, scriptable subcommands (snapshot, status, help),
// and the interactive 1 Hz TUI Shell Command Center.
class CommandCenter {
public:
    static constexpr int kMinIntervalMs = 250;
    static constexpr int kMaxIntervalMs = 5000;

    CommandCenter() = default;
    ~CommandCenter() = default;

    // Main entry point invoked from wmain(). Returns process exit code.
    int Run(int argc, wchar_t* argv[]);

    // Pure CLI parser for unit-testable argument validation.
    static CliOptions ParseCliArgs(const std::vector<std::string>& args);

    // Pure interactive command-bar parser (e.g. "units bits", "interval 500", "reset", "quit").
    static InteractiveCommand ParseCommand(const std::string& input);

    // Checks whether the NetSpeedTaskbar GUI single-instance mutex is currently held.
    static bool IsWidgetRunning() noexcept;

    // Formats a snapshot as a compact JSON object string.
    static std::string FormatSnapshotJson(const model::TelemetrySnapshot& snapshot,
                                          model::SpeedUnit                unit);

    // Returns the CLI help/usage text.
    static std::string BuildUsageText();

private:
    int RunDashboard(const CliOptions& options);
    int RunSnapshot(const CliOptions& options);
    int RunStatus() const;

    config::ConfigManager      configManager_{};
    telemetry::TelemetryEngine telemetryEngine_{};
};

} // namespace netspeed::cli
