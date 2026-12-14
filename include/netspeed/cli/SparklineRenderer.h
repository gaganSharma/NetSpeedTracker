#pragma once

#include "netspeed/cli/DashboardStats.h"
#include "netspeed/model/Types.h"

#include <cstddef>
#include <string>
#include <vector>

namespace netspeed::cli {

// Snapshot of UI state needed to render one complete flicker-free dashboard frame.
struct DashboardViewState {
    const DashboardStats* stats           = nullptr;
    model::SpeedUnit      speedUnit       = model::SpeedUnit::BytesPerSec;
    int                   intervalMs      = constants::kDefaultRefreshMs;
    bool                  widgetRunning   = false;
    bool                  paused          = false;
    bool                  showHelp        = false;
    bool                  commandMode     = false;
    std::string           commandBuffer;
    std::string           statusMessage;
};

// Pure UTF-8 / ASCII sparkline and full-frame ANSI dashboard renderer.
class SparklineRenderer {
public:
    static constexpr double kDefaultMinScaleBps = 1024.0;

    // Renders chronological samples into a fixed-width sparkline string (UTF-8 blocks or ASCII).
    static std::string RenderSparkline(const std::vector<double>& samples,
                                       size_t                     width,
                                       bool                       useUnicode,
                                       double                     minScaleBps = kDefaultMinScaleBps);

    // Renders a complete ANSI dashboard frame into an in-memory UTF-8 string for single-flush output.
    static std::string RenderDashboardFrame(const DashboardViewState& state,
                                            int                       terminalWidth,
                                            bool                      useUnicode,
                                            bool                      useColor);

    // Converts a Bytes/sec rate into a UTF-8 speed string using TelemetryEngine::FormatSpeed.
    static std::string FormatSpeedUtf8(double bytesPerSec, model::SpeedUnit unit);
};

} // namespace netspeed::cli
