#pragma once

#include "netspeed/model/Types.h"

#include <string>
#include <vector>

namespace netspeed::telemetry {

// Polls the kernel MIB interface table (GetIfTable2), filters active hardware NICs,
// computes anomaly-clamped 1 Hz throughput deltas, and formats display speed strings.
class TelemetryEngine {
public:
    TelemetryEngine() = default;
    ~TelemetryEngine() = default;

    // Polls GetIfTable2, aggregates qualifying physical adapters, and updates the
    // 2-slot snapshot ring (prev, curr). Returns the latest snapshot.
    const model::TelemetrySnapshot& Update();

    // Pure state-machine entry point used by Update() and deterministic unit tests.
    // Aggregates per-LUID octet deltas against the previous tick and updates the snapshot ring.
    const model::TelemetrySnapshot& IngestSample(
        uint64_t                                  tickTimestampMs,
        const std::vector<model::AdapterReading>& readings,
        model::ConnectionStatus                   connectionStatus = model::ConnectionStatus::Online);

    // Returns the most recently computed snapshot.
    const model::TelemetrySnapshot& GetLatestSnapshot() const noexcept;

    // Resets the previous snapshot and per-adapter history (e.g., on suspend/resume or API error).
    void Reset() noexcept;

    // Evaluates whether a MIB_IF_ROW2 represents an active physical hardware NIC
    // (HardwareInterface == TRUE, FilterInterface == FALSE, OperStatus Up,
    // MediaConnectState != Disconnected, excluding loopback and tunnel/VPN interfaces).
    static bool IsQualifyingAdapter(const MIB_IF_ROW2& row) noexcept;

    // Pure connectivity classifier combining physical adapter count, IP default-route
    // presence, and Windows NCSI state (1 = Internet, 0 = No Internet, -1 = NLM unavailable).
    static model::ConnectionStatus EvaluateConnectivity(size_t activeAdapterCount,
                                                        bool   hasDefaultRoute,
                                                        int    windowsInternetState) noexcept;

    // Pure calculation helper: computes clamped Bytes/sec delta between two samples.
    // Clamps to 0.0 when currBytes < prevBytes or elapsedSec <= 0.0 or elapsedSec > 5.0.
    static double ComputeClampedRate(uint64_t prevBytes,
                                     uint64_t currBytes,
                                     double   elapsedSec) noexcept;

    // Pure formatting helper: converts a Bytes/sec rate into a compact display string
    // using the configured unit (BYTES_PER_SEC or BITS_PER_SEC).
    static std::wstring FormatSpeed(double bytesPerSec, model::SpeedUnit unit);

    // Convenience helper to format both download and upload rows from a snapshot.
    static model::FormattedSpeeds FormatSnapshot(const model::TelemetrySnapshot& snapshot,
                                                 model::SpeedUnit                unit);

private:
    static const model::AdapterReading* FindReadingByLuid(
        const std::vector<model::AdapterReading>& readings,
        uint64_t                                  interfaceLuid) noexcept;
    static bool QueryHasDefaultRoute() noexcept;
    int         QueryWindowsNcsiInternetState(uint64_t nowTick, size_t activeAdapterCount) noexcept;

    model::TelemetrySnapshot         prevSnapshot_{};
    model::TelemetrySnapshot         currSnapshot_{};
    std::vector<model::AdapterReading> prevReadings_{};
    std::vector<model::AdapterReading> currReadings_{};
    std::vector<model::AdapterReading> pollScratch_{};
    bool                             hasPreviousSample_    = false;
    uint64_t                         lastNcsiCheckTickMs_  = 0;
    size_t                           lastNcsiAdapterCount_ = 0;
    int                              cachedNcsiState_      = -1;
};

} // namespace netspeed::telemetry
