#include "netspeed/telemetry/TelemetryEngine.h"

#include "netspeed/core/Constants.h"

#include <cstdio>

namespace netspeed::telemetry {

const model::TelemetrySnapshot& TelemetryEngine::Update() {
    prevSnapshot_ = currSnapshot_;

    model::TelemetrySnapshot next{};
    next.tickTimestampMs = GetTickCount64();

    // TODO: Poll kernel interface table with GetIfTable2(&table), aggregate InOctets / OutOctets
    // across all rows passing IsQualifyingAdapter(), and release via FreeMibTable(table).
    if (hasPreviousSample_) {
        const double elapsedSec =
            static_cast<double>(next.tickTimestampMs - prevSnapshot_.tickTimestampMs) / 1000.0;
        if (elapsedSec > 0.0 && elapsedSec <= constants::kMaxValidElapsedSec &&
            next.totalInOctets >= prevSnapshot_.totalInOctets &&
            next.totalOutOctets >= prevSnapshot_.totalOutOctets) {
            next.downloadBps =
                ComputeClampedRate(prevSnapshot_.totalInOctets, next.totalInOctets, elapsedSec);
            next.uploadBps =
                ComputeClampedRate(prevSnapshot_.totalOutOctets, next.totalOutOctets, elapsedSec);
            next.isValidDelta = true;
        }
    }

    currSnapshot_      = next;
    hasPreviousSample_ = true;
    return currSnapshot_;
}

const model::TelemetrySnapshot& TelemetryEngine::GetLatestSnapshot() const noexcept {
    return currSnapshot_;
}

void TelemetryEngine::Reset() noexcept {
    prevSnapshot_      = {};
    currSnapshot_      = {};
    hasPreviousSample_ = false;
}

double TelemetryEngine::ComputeClampedRate(uint64_t prevBytes,
                                           uint64_t currBytes,
                                           double   elapsedSec) noexcept {
    if (currBytes < prevBytes || elapsedSec <= 0.0 ||
        elapsedSec > constants::kMaxValidElapsedSec) {
        return 0.0;
    }
    return static_cast<double>(currBytes - prevBytes) / elapsedSec;
}

std::wstring TelemetryEngine::FormatSpeed(double bytesPerSec, model::SpeedUnit unit) {
    if (bytesPerSec < 0.0) {
        bytesPerSec = 0.0;
    }

    static constexpr const wchar_t* kByteUnits[] = {L"B/s", L"KB/s", L"MB/s", L"GB/s"};
    static constexpr const wchar_t* kBitUnits[]  = {L"bps", L"Kbps", L"Mbps", L"Gbps"};

    double          value = (unit == model::SpeedUnit::BitsPerSec) ? (bytesPerSec * 8.0) : bytesPerSec;
    const wchar_t* const* units = (unit == model::SpeedUnit::BitsPerSec) ? kBitUnits : kByteUnits;
    const double    base  = (unit == model::SpeedUnit::BitsPerSec) ? 1000.0 : 1024.0;

    int unitIndex = 0;
    while (value >= base && unitIndex < 3) {
        value /= base;
        ++unitIndex;
    }

    wchar_t buffer[32]{};
    if (unitIndex == 0) {
        std::swprintf(buffer, 32, L"%.0f %ls", value, units[unitIndex]);
    } else {
        std::swprintf(buffer, 32, L"%.1f %ls", value, units[unitIndex]);
    }
    return std::wstring(buffer);
}

model::FormattedSpeeds TelemetryEngine::FormatSnapshot(const model::TelemetrySnapshot& snapshot,
                                                       model::SpeedUnit                unit) {
    model::FormattedSpeeds formatted{};
    formatted.downloadText = L"\x2193 " + FormatSpeed(snapshot.downloadBps, unit);
    formatted.uploadText   = L"\x2191 " + FormatSpeed(snapshot.uploadBps, unit);
    return formatted;
}

bool TelemetryEngine::IsQualifyingAdapter(const MIB_IF_ROW2& row) noexcept {
    if (!row.InterfaceAndOperStatusFlags.HardwareInterface) {
        return false;
    }
    if (row.OperStatus != IfOperStatusUp) {
        return false;
    }
    if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) {
        return false;
    }
    return true;
}

} // namespace netspeed::telemetry
