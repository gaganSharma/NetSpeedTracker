#pragma once

#include "netspeed/model/Types.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace netspeed::cli {

// Pure session analytics & fixed-capacity rolling history ring buffer for the live TUI dashboard.
class DashboardStats {
public:
    explicit DashboardStats(size_t historyCapacity = 60);

    // Records a telemetry snapshot and its elapsed interval (in seconds).
    // Valid deltas update peaks, rolling averages, sparkline history, and cumulative byte totals.
    void Record(const model::TelemetrySnapshot& snapshot, double elapsedSec);

    // Clears peaks, totals, sample count, uptime, and rolling history.
    void Reset() noexcept;

    size_t   Capacity() const noexcept;
    size_t   HistorySize() const noexcept;
    uint64_t ValidSampleCount() const noexcept;
    double   UptimeSeconds() const noexcept;
    bool     LastDeltaValid() const noexcept;

    double   LatestDownloadBps() const noexcept;
    double   LatestUploadBps() const noexcept;
    double   PeakDownloadBps() const noexcept;
    double   PeakUploadBps() const noexcept;
    double   AverageDownloadBps() const noexcept;
    double   AverageUploadBps() const noexcept;
    uint64_t TotalDownloadedBytes() const noexcept;
    uint64_t TotalUploadedBytes() const noexcept;

    // Returns chronological samples (oldest -> newest) currently in the rolling window.
    std::vector<double> DownloadHistory() const;
    std::vector<double> UploadHistory() const;

    // Formats cumulative byte volume (e.g. "0 B", "142.6 MB", "1.24 GB").
    static std::string FormatByteTotal(uint64_t bytes);

    // Formats uptime seconds as "HH:MM:SS".
    static std::string FormatUptime(double seconds);

private:
    size_t              capacity_;
    std::vector<double> downloadRing_;
    std::vector<double> uploadRing_;
    size_t              writeIndex_           = 0;
    size_t              count_                = 0;
    uint64_t            validSampleCount_     = 0;
    double              uptimeSeconds_        = 0.0;
    bool                lastDeltaValid_       = false;
    double              latestDownloadBps_    = 0.0;
    double              latestUploadBps_      = 0.0;
    double              peakDownloadBps_      = 0.0;
    double              peakUploadBps_        = 0.0;
    double              totalDownloadedAccum_ = 0.0;
    double              totalUploadedAccum_   = 0.0;
};

} // namespace netspeed::cli
