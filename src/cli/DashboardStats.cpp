#include "netspeed/cli/DashboardStats.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace netspeed::cli {

DashboardStats::DashboardStats(size_t historyCapacity)
    : capacity_(historyCapacity > 0 ? historyCapacity : 1),
      downloadRing_(capacity_, 0.0),
      uploadRing_(capacity_, 0.0) {}

void DashboardStats::Record(const model::TelemetrySnapshot& snapshot, double elapsedSec) {
    lastDeltaValid_ = snapshot.isValidDelta;

    const double safeElapsed = (std::isfinite(elapsedSec) && elapsedSec > 0.0) ? elapsedSec : 0.0;
    if (safeElapsed > 0.0) {
        uptimeSeconds_ += safeElapsed;
    }

    if (!snapshot.isValidDelta) {
        latestDownloadBps_ = 0.0;
        latestUploadBps_   = 0.0;
        return;
    }

    const double down =
        (std::isfinite(snapshot.downloadBps) && snapshot.downloadBps > 0.0) ? snapshot.downloadBps : 0.0;
    const double up =
        (std::isfinite(snapshot.uploadBps) && snapshot.uploadBps > 0.0) ? snapshot.uploadBps : 0.0;

    latestDownloadBps_ = down;
    latestUploadBps_   = up;
    peakDownloadBps_   = std::max(peakDownloadBps_, down);
    peakUploadBps_     = std::max(peakUploadBps_, up);

    if (safeElapsed > 0.0) {
        totalDownloadedAccum_ += down * safeElapsed;
        totalUploadedAccum_   += up * safeElapsed;
    }

    downloadRing_[writeIndex_] = down;
    uploadRing_[writeIndex_]   = up;
    writeIndex_                = (writeIndex_ + 1) % capacity_;
    if (count_ < capacity_) {
        ++count_;
    }
    ++validSampleCount_;
}

void DashboardStats::Reset() noexcept {
    std::fill(downloadRing_.begin(), downloadRing_.end(), 0.0);
    std::fill(uploadRing_.begin(), uploadRing_.end(), 0.0);
    writeIndex_           = 0;
    count_                = 0;
    validSampleCount_     = 0;
    uptimeSeconds_        = 0.0;
    lastDeltaValid_       = false;
    latestDownloadBps_    = 0.0;
    latestUploadBps_      = 0.0;
    peakDownloadBps_      = 0.0;
    peakUploadBps_        = 0.0;
    totalDownloadedAccum_ = 0.0;
    totalUploadedAccum_   = 0.0;
}

size_t DashboardStats::Capacity() const noexcept {
    return capacity_;
}

size_t DashboardStats::HistorySize() const noexcept {
    return count_;
}

uint64_t DashboardStats::ValidSampleCount() const noexcept {
    return validSampleCount_;
}

double DashboardStats::UptimeSeconds() const noexcept {
    return uptimeSeconds_;
}

bool DashboardStats::LastDeltaValid() const noexcept {
    return lastDeltaValid_;
}

double DashboardStats::LatestDownloadBps() const noexcept {
    return latestDownloadBps_;
}

double DashboardStats::LatestUploadBps() const noexcept {
    return latestUploadBps_;
}

double DashboardStats::PeakDownloadBps() const noexcept {
    return peakDownloadBps_;
}

double DashboardStats::PeakUploadBps() const noexcept {
    return peakUploadBps_;
}

double DashboardStats::AverageDownloadBps() const noexcept {
    if (count_ == 0) {
        return 0.0;
    }
    double sum = 0.0;
    for (size_t i = 0; i < count_; ++i) {
        sum += downloadRing_[i];
    }
    return sum / static_cast<double>(count_);
}

double DashboardStats::AverageUploadBps() const noexcept {
    if (count_ == 0) {
        return 0.0;
    }
    double sum = 0.0;
    for (size_t i = 0; i < count_; ++i) {
        sum += uploadRing_[i];
    }
    return sum / static_cast<double>(count_);
}

uint64_t DashboardStats::TotalDownloadedBytes() const noexcept {
    return static_cast<uint64_t>(std::llround(totalDownloadedAccum_));
}

uint64_t DashboardStats::TotalUploadedBytes() const noexcept {
    return static_cast<uint64_t>(std::llround(totalUploadedAccum_));
}

std::vector<double> DashboardStats::DownloadHistory() const {
    std::vector<double> ordered;
    ordered.reserve(count_);
    const size_t start = (count_ == capacity_) ? writeIndex_ : 0;
    for (size_t i = 0; i < count_; ++i) {
        ordered.push_back(downloadRing_[(start + i) % capacity_]);
    }
    return ordered;
}

std::vector<double> DashboardStats::UploadHistory() const {
    std::vector<double> ordered;
    ordered.reserve(count_);
    const size_t start = (count_ == capacity_) ? writeIndex_ : 0;
    for (size_t i = 0; i < count_; ++i) {
        ordered.push_back(uploadRing_[(start + i) % capacity_]);
    }
    return ordered;
}

std::string DashboardStats::FormatByteTotal(uint64_t bytes) {
    static constexpr const char* kUnits[] = {"B", "KB", "MB", "GB", "TB"};
    static constexpr double      kBase    = 1024.0;

    double value     = static_cast<double>(bytes);
    int    unitIndex = 0;
    while (value >= kBase && unitIndex < 4) {
        value /= kBase;
        ++unitIndex;
    }

    while (unitIndex < 4) {
        const double rounded =
            (unitIndex == 0) ? std::round(value) : (std::round(value * 10.0) / 10.0);
        if (rounded >= kBase) {
            value /= kBase;
            ++unitIndex;
        } else {
            break;
        }
    }

    char buffer[32]{};
    if (unitIndex == 0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f %s", value, kUnits[unitIndex]);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.1f %s", value, kUnits[unitIndex]);
    }
    return std::string(buffer);
}

std::string DashboardStats::FormatUptime(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0) {
        seconds = 0.0;
    }
    const auto totalSec = static_cast<uint64_t>(seconds);
    const auto hrs      = totalSec / 3600;
    const auto mins     = (totalSec % 3600) / 60;
    const auto secs     = totalSec % 60;

    char buffer[32]{};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "%02llu:%02llu:%02llu",
                  static_cast<unsigned long long>(hrs),
                  static_cast<unsigned long long>(mins),
                  static_cast<unsigned long long>(secs));
    return std::string(buffer);
}

} // namespace netspeed::cli
