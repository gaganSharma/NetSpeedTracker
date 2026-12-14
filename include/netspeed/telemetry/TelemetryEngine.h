#pragma once

#include "netspeed/model/Types.h"

#include <string>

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

    // Returns the most recently computed snapshot.
    const model::TelemetrySnapshot& GetLatestSnapshot() const noexcept;

    // Resets the previous snapshot (e.g., on suspend/resume or interface reset).
    void Reset() noexcept;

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
    // Evaluates whether a MIB_IF_ROW2 represents an active physical hardware NIC
    // (HardwareInterface == TRUE, OperationalStatus Up, excluding loopback & tunnels).
    static bool IsQualifyingAdapter(const MIB_IF_ROW2& row) noexcept;

    model::TelemetrySnapshot prevSnapshot_{};
    model::TelemetrySnapshot currSnapshot_{};
    bool                     hasPreviousSample_ = false;
};

} // namespace netspeed::telemetry
