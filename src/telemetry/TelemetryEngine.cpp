#include "netspeed/telemetry/TelemetryEngine.h"

#include "netspeed/core/Constants.h"

#include <cmath>
#include <cstdio>

namespace netspeed::telemetry {

namespace {

// RAII guard guaranteeing FreeMibTable is always invoked for GetIfTable2 buffers.
struct MibTableGuard {
    PMIB_IF_TABLE2 table = nullptr;

    MibTableGuard() = default;
    ~MibTableGuard() {
        if (table != nullptr) {
            FreeMibTable(table);
        }
    }

    MibTableGuard(const MibTableGuard&) = delete;
    MibTableGuard& operator=(const MibTableGuard&) = delete;
};

} // namespace

const model::TelemetrySnapshot& TelemetryEngine::Update() {
    const uint64_t nowTick = GetTickCount64();

    MibTableGuard guard{};
    const NETIO_STATUS status = GetIfTable2(&guard.table);
    if (status != NO_ERROR || guard.table == nullptr) {
        // Re-baseline cleanly on the next healthy tick rather than emitting a false spike.
        Reset();
        currSnapshot_.tickTimestampMs = nowTick;
        return currSnapshot_;
    }

    pollScratch_.clear();
    const ULONG count = guard.table->NumEntries;
    for (ULONG i = 0; i < count; ++i) {
        const MIB_IF_ROW2& row = guard.table->Table[i];
        if (!IsQualifyingAdapter(row)) {
            continue;
        }

        model::AdapterReading reading{};
        reading.tickTimestampMs = nowTick;
        reading.interfaceLuid   = row.InterfaceLuid.Value;
        reading.inOctets        = row.InOctets;
        reading.outOctets       = row.OutOctets;
        pollScratch_.push_back(reading);
    }

    return IngestSample(nowTick, pollScratch_);
}

const model::TelemetrySnapshot& TelemetryEngine::IngestSample(
    uint64_t                                  tickTimestampMs,
    const std::vector<model::AdapterReading>& readings) {
    prevSnapshot_ = currSnapshot_;

    currReadings_.assign(readings.begin(), readings.end());

    model::TelemetrySnapshot next{};
    next.tickTimestampMs = tickTimestampMs;

    for (const auto& reading : currReadings_) {
        next.totalInOctets  += reading.inOctets;
        next.totalOutOctets += reading.outOctets;
    }

    if (hasPreviousSample_ && tickTimestampMs > prevSnapshot_.tickTimestampMs) {
        const double elapsedSec =
            static_cast<double>(tickTimestampMs - prevSnapshot_.tickTimestampMs) / 1000.0;

        if (elapsedSec > 0.0 && elapsedSec <= constants::kMaxValidElapsedSec) {
            bool   hadCounterReset = false;
            double totalDownload   = 0.0;
            double totalUpload     = 0.0;

            for (const auto& curr : currReadings_) {
                const auto* prev = FindReadingByLuid(prevReadings_, curr.interfaceLuid);
                if (prev == nullptr) {
                    // Newly connected NIC: baseline on this tick without spiking.
                    continue;
                }

                if (curr.inOctets < prev->inOctets || curr.outOctets < prev->outOctets) {
                    hadCounterReset = true;
                }

                totalDownload += ComputeClampedRate(prev->inOctets, curr.inOctets, elapsedSec);
                totalUpload   += ComputeClampedRate(prev->outOctets, curr.outOctets, elapsedSec);
            }

            next.downloadBps  = totalDownload;
            next.uploadBps    = totalUpload;
            next.isValidDelta = !hadCounterReset;
        }
    }

    prevReadings_.swap(currReadings_);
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
    prevReadings_.clear();
    currReadings_.clear();
    pollScratch_.clear();
    hasPreviousSample_ = false;
}

bool TelemetryEngine::IsQualifyingAdapter(const MIB_IF_ROW2& row) noexcept {
    if (!row.InterfaceAndOperStatusFlags.HardwareInterface) {
        return false;
    }
    // Exclude NDIS lightweight filter layers stacked over physical NICs to prevent double-counting.
    if (row.InterfaceAndOperStatusFlags.FilterInterface) {
        return false;
    }
    if (row.OperStatus != IfOperStatusUp) {
        return false;
    }
    if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) {
        return false;
    }
    if (row.AccessType == NET_IF_ACCESS_LOOPBACK) {
        return false;
    }
    return true;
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
    if (!std::isfinite(bytesPerSec) || bytesPerSec <= 0.0) {
        bytesPerSec = 0.0;
    }

    static constexpr const wchar_t* kByteUnits[] = {L"B/s", L"KB/s", L"MB/s", L"GB/s"};
    static constexpr const wchar_t* kBitUnits[]  = {L"bps", L"Kbps", L"Mbps", L"Gbps"};

    double                value = (unit == model::SpeedUnit::BitsPerSec) ? (bytesPerSec * 8.0) : bytesPerSec;
    const wchar_t* const* units = (unit == model::SpeedUnit::BitsPerSec) ? kBitUnits : kByteUnits;
    const double          base  = (unit == model::SpeedUnit::BitsPerSec) ? 1000.0 : 1024.0;

    int unitIndex = 0;
    while (value >= base && unitIndex < 3) {
        value /= base;
        ++unitIndex;
    }

    // Promote when rounding at display precision reaches the next unit threshold (e.g. 1024.0 KB/s -> 1.0 MB/s).
    while (unitIndex < 3) {
        const double rounded =
            (unitIndex == 0) ? std::round(value) : (std::round(value * 10.0) / 10.0);
        if (rounded >= base) {
            value /= base;
            ++unitIndex;
        } else {
            break;
        }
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

const model::AdapterReading* TelemetryEngine::FindReadingByLuid(
    const std::vector<model::AdapterReading>& readings,
    uint64_t                                  interfaceLuid) noexcept {
    for (const auto& reading : readings) {
        if (reading.interfaceLuid == interfaceLuid) {
            return &reading;
        }
    }
    return nullptr;
}

} // namespace netspeed::telemetry
