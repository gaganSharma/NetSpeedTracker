#include "netspeed/telemetry/TelemetryEngine.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectFalse(bool condition, const char* name) {
    if (condition) {
        std::cerr << "[FAIL] " << name << ": expected false, got true\n";
        ++gFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectNear(double actual, double expected, double epsilon, const char* name) {
    if (std::fabs(actual - expected) > epsilon) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqual(const std::wstring& actual, const std::wstring& expected, const char* name) {
    if (actual != expected) {
        std::wcerr << L"[FAIL] " << name << L": expected '" << expected << L"', got '" << actual
                   << L"'\n";
        ++gFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

MIB_IF_ROW2 MakeAdapterRow(ULONG             type,
                           IF_OPER_STATUS    operStatus,
                           BOOLEAN           isHardware,
                           BOOLEAN           isFilter,
                           NET_IF_ACCESS_TYPE accessType = NET_IF_ACCESS_BROADCAST) {
    MIB_IF_ROW2 row{};
    std::memset(&row, 0, sizeof(row));
    row.Type                                         = type;
    row.OperStatus                                   = operStatus;
    row.InterfaceAndOperStatusFlags.HardwareInterface = isHardware;
    row.InterfaceAndOperStatusFlags.FilterInterface   = isFilter;
    row.AccessType                                   = accessType;
    return row;
}

void TestAdapterFiltering() {
    using netspeed::telemetry::TelemetryEngine;

    const auto ethernetUp =
        MakeAdapterRow(IF_TYPE_ETHERNET_CSMACD, IfOperStatusUp, TRUE, FALSE);
    ExpectTrue(TelemetryEngine::IsQualifyingAdapter(ethernetUp),
               "IsQualifyingAdapter_PhysicalEthernetUp");

    const auto wifiUp =
        MakeAdapterRow(IF_TYPE_IEEE80211, IfOperStatusUp, TRUE, FALSE);
    ExpectTrue(TelemetryEngine::IsQualifyingAdapter(wifiUp),
               "IsQualifyingAdapter_PhysicalWifiUp");

    const auto ndisFilter =
        MakeAdapterRow(IF_TYPE_ETHERNET_CSMACD, IfOperStatusUp, TRUE, TRUE);
    ExpectFalse(TelemetryEngine::IsQualifyingAdapter(ndisFilter),
                "IsQualifyingAdapter_ExcludesFilterInterface");

    const auto loopbackType =
        MakeAdapterRow(IF_TYPE_SOFTWARE_LOOPBACK, IfOperStatusUp, TRUE, FALSE);
    ExpectFalse(TelemetryEngine::IsQualifyingAdapter(loopbackType),
                "IsQualifyingAdapter_ExcludesSoftwareLoopback");

    const auto loopbackAccess = MakeAdapterRow(
        IF_TYPE_ETHERNET_CSMACD, IfOperStatusUp, TRUE, FALSE, NET_IF_ACCESS_LOOPBACK);
    ExpectFalse(TelemetryEngine::IsQualifyingAdapter(loopbackAccess),
                "IsQualifyingAdapter_ExcludesLoopbackAccessType");

    const auto vpnTunnel =
        MakeAdapterRow(IF_TYPE_TUNNEL, IfOperStatusUp, TRUE, FALSE);
    ExpectFalse(TelemetryEngine::IsQualifyingAdapter(vpnTunnel),
                "IsQualifyingAdapter_ExcludesVpnTunnel");

    const auto disconnectedNic =
        MakeAdapterRow(IF_TYPE_ETHERNET_CSMACD, IfOperStatusDown, TRUE, FALSE);
    ExpectFalse(TelemetryEngine::IsQualifyingAdapter(disconnectedNic),
                "IsQualifyingAdapter_ExcludesDownAdapter");

    const auto virtualNic =
        MakeAdapterRow(IF_TYPE_ETHERNET_CSMACD, IfOperStatusUp, FALSE, FALSE);
    ExpectFalse(TelemetryEngine::IsQualifyingAdapter(virtualNic),
                "IsQualifyingAdapter_ExcludesNonHardwareAdapter");

    auto mediaDisconnected              = MakeAdapterRow(IF_TYPE_IEEE80211, IfOperStatusUp, TRUE, FALSE);
    mediaDisconnected.MediaConnectState = MediaConnectStateDisconnected;
    ExpectFalse(TelemetryEngine::IsQualifyingAdapter(mediaDisconnected),
                "IsQualifyingAdapter_ExcludesMediaDisconnected");

    using netspeed::model::ConnectionStatus;
    ExpectTrue(TelemetryEngine::EvaluateConnectivity(0, true, 1) == ConnectionStatus::Offline,
               "EvaluateConnectivity_ZeroAdaptersIsOffline");
    ExpectTrue(TelemetryEngine::EvaluateConnectivity(1, false, 1) == ConnectionStatus::Offline,
               "EvaluateConnectivity_NoDefaultRouteIsOffline");
    ExpectTrue(TelemetryEngine::EvaluateConnectivity(1, true, 0) == ConnectionStatus::LocalOnly,
               "EvaluateConnectivity_NcsiNoInternetIsLocalOnly");
    ExpectTrue(TelemetryEngine::EvaluateConnectivity(1, true, 1) == ConnectionStatus::Online,
               "EvaluateConnectivity_NcsiInternetIsOnline");
    ExpectTrue(TelemetryEngine::EvaluateConnectivity(1, true, -1) == ConnectionStatus::Online,
               "EvaluateConnectivity_NcsiUnavailableFallsBackOnline");
}

void TestClampedRate() {
    using netspeed::telemetry::TelemetryEngine;

    ExpectNear(TelemetryEngine::ComputeClampedRate(1000, 3000, 1.0),
               2000.0,
               1e-6,
               "ComputeClampedRate_NormalDelta");

    ExpectNear(TelemetryEngine::ComputeClampedRate(5000, 1000, 1.0),
               0.0,
               1e-6,
               "ComputeClampedRate_ClampsCounterReset");

    ExpectNear(TelemetryEngine::ComputeClampedRate(1000, 6000, 6.0),
               0.0,
               1e-6,
               "ComputeClampedRate_ClampsSleepWakeGap");

    ExpectNear(TelemetryEngine::ComputeClampedRate(1000, 6000, 0.0),
               0.0,
               1e-6,
               "ComputeClampedRate_ClampsZeroElapsed");
}

void TestIngestSampleStateMachine() {
    using netspeed::model::AdapterReading;
    using netspeed::telemetry::TelemetryEngine;

    TelemetryEngine engine;

    // Tick 1: initial baseline (no previous sample)
    const auto& s1 = engine.IngestSample(
        1000,
        {
            AdapterReading{1000, 101, 10'000'000, 2'000'000},
        });
    ExpectFalse(s1.isValidDelta, "IngestSample_FirstTickInvalidDelta");
    ExpectNear(s1.downloadBps, 0.0, 1e-6, "IngestSample_FirstTickZeroDownload");
    ExpectNear(s1.uploadBps, 0.0, 1e-6, "IngestSample_FirstTickZeroUpload");

    // Tick 2: +1.0 s normal traffic on NIC 101 (+2000 B down, +500 B up)
    const auto& s2 = engine.IngestSample(
        2000,
        {
            AdapterReading{2000, 101, 10'002'000, 2'000'500},
        });
    ExpectTrue(s2.isValidDelta, "IngestSample_NormalTickValidDelta");
    ExpectNear(s2.downloadBps, 2000.0, 1e-6, "IngestSample_NormalTickDownload");
    ExpectNear(s2.uploadBps, 500.0, 1e-6, "IngestSample_NormalTickUpload");

    // Tick 3: secondary NIC 202 joins with huge lifetime counter (5 GB) — must NOT spike!
    const auto& s3 = engine.IngestSample(
        3000,
        {
            AdapterReading{3000, 101, 10'005'000, 2'001'500},
            AdapterReading{3000, 202, 5'000'000'000ULL, 1'000'000'000ULL},
        });
    ExpectTrue(s3.isValidDelta, "IngestSample_SecondaryNicJoinValidDelta");
    ExpectNear(s3.downloadBps, 3000.0, 1e-6, "IngestSample_SecondaryNicJoinNoSpikeDown");
    ExpectNear(s3.uploadBps, 1000.0, 1e-6, "IngestSample_SecondaryNicJoinNoSpikeUp");

    // Tick 4: both NICs active — deltas should sum cleanly
    const auto& s4 = engine.IngestSample(
        4000,
        {
            AdapterReading{4000, 101, 10'007'000, 2'002'000},        // +2000 / +500
            AdapterReading{4000, 202, 5'000'004'000ULL, 1'000'001'000ULL}, // +4000 / +1000
        });
    ExpectTrue(s4.isValidDelta, "IngestSample_MultiNicSumValidDelta");
    ExpectNear(s4.downloadBps, 6000.0, 1e-6, "IngestSample_MultiNicSumDownload");
    ExpectNear(s4.uploadBps, 1500.0, 1e-6, "IngestSample_MultiNicSumUpload");

    // Tick 5: NIC 202 disconnects — NIC 101 continues smoothly without zeroing
    const auto& s5 = engine.IngestSample(
        5000,
        {
            AdapterReading{5000, 101, 10'008'500, 2'002'250}, // +1500 / +250
        });
    ExpectTrue(s5.isValidDelta, "IngestSample_NicDisconnectValidDelta");
    ExpectNear(s5.downloadBps, 1500.0, 1e-6, "IngestSample_NicDisconnectRemainingDownload");
    ExpectNear(s5.uploadBps, 250.0, 1e-6, "IngestSample_NicDisconnectRemainingUpload");

    // Tick 6: sleep/hibernation gap (elapsedSec = 8.0 > 5.0) — clamps to 0.0
    const auto& s6 = engine.IngestSample(
        13000,
        {
            AdapterReading{13000, 101, 10'090'000, 2'050'000},
        });
    ExpectFalse(s6.isValidDelta, "IngestSample_SleepGapInvalidDelta");
    ExpectNear(s6.downloadBps, 0.0, 1e-6, "IngestSample_SleepGapClampsDownload");
    ExpectNear(s6.uploadBps, 0.0, 1e-6, "IngestSample_SleepGapClampsUpload");

    // Tick 7: counter reset (inOctets drops) — marks invalid and clamps reset direction to 0.0
    const auto& s7 = engine.IngestSample(
        14000,
        {
            AdapterReading{14000, 101, 500, 2'050'100},
        });
    ExpectFalse(s7.isValidDelta, "IngestSample_CounterResetInvalidDelta");
    ExpectNear(s7.downloadBps, 0.0, 1e-6, "IngestSample_CounterResetClampsDownload");

    // Reset() clears state so next tick re-baselines
    engine.Reset();
    const auto& s8 = engine.IngestSample(
        15000,
        {
            AdapterReading{15000, 101, 9000, 4000},
        });
    ExpectFalse(s8.isValidDelta, "IngestSample_AfterResetRebaselines");
    ExpectNear(s8.downloadBps, 0.0, 1e-6, "IngestSample_AfterResetZeroDownload");

    // Empty adapter sample marks snapshot Offline and resets baseline cleanly
    const auto& sOffline = engine.IngestSample(16000, {});
    ExpectTrue(sOffline.connectionStatus == netspeed::model::ConnectionStatus::Offline,
               "IngestSample_EmptyAdaptersMarksOffline");
    ExpectFalse(sOffline.isValidDelta, "IngestSample_OfflineInvalidDelta");
    ExpectNear(sOffline.downloadBps, 0.0, 1e-6, "IngestSample_OfflineZeroDownload");

    // Reconnecting after Offline re-baselines on first online tick without spiking
    const auto& sReconnect = engine.IngestSample(
        17000,
        {
            AdapterReading{17000, 101, 99'000'000, 12'000'000},
        },
        netspeed::model::ConnectionStatus::Online);
    ExpectTrue(sReconnect.connectionStatus == netspeed::model::ConnectionStatus::Online,
               "IngestSample_ReconnectRestoresOnline");
    ExpectFalse(sReconnect.isValidDelta, "IngestSample_ReconnectRebaselinesWithoutSpike");
}

void TestSpeedFormatting() {
    using netspeed::model::SpeedUnit;
    using netspeed::model::TelemetrySnapshot;
    using netspeed::telemetry::TelemetryEngine;

    ExpectEqual(TelemetryEngine::FormatSpeed(0.0, SpeedUnit::BytesPerSec),
                L"0 B/s",
                "FormatSpeed_ZeroBytes");

    ExpectEqual(TelemetryEngine::FormatSpeed(-42.0, SpeedUnit::BytesPerSec),
                L"0 B/s",
                "FormatSpeed_NegativeClampsToZero");

    ExpectEqual(
        TelemetryEngine::FormatSpeed(std::numeric_limits<double>::quiet_NaN(), SpeedUnit::BitsPerSec),
        L"0 bps",
        "FormatSpeed_NaNClampsToZero");

    ExpectEqual(
        TelemetryEngine::FormatSpeed(std::numeric_limits<double>::infinity(), SpeedUnit::BytesPerSec),
        L"0 B/s",
        "FormatSpeed_InfClampsToZero");

    ExpectEqual(TelemetryEngine::FormatSpeed(1536.0, SpeedUnit::BytesPerSec),
                L"1.5 KB/s",
                "FormatSpeed_KilobytesPerSec");

    ExpectEqual(TelemetryEngine::FormatSpeed(2.5 * 1024.0 * 1024.0, SpeedUnit::BytesPerSec),
                L"2.5 MB/s",
                "FormatSpeed_MegabytesPerSec");

    ExpectEqual(TelemetryEngine::FormatSpeed(125000.0, SpeedUnit::BitsPerSec),
                L"1.0 Mbps",
                "FormatSpeed_MegabitsPerSec");

    // Rounding threshold promotion (1023.99 KB/s rounds to 1024.0 KB/s -> promote to 1.0 MB/s)
    ExpectEqual(TelemetryEngine::FormatSpeed(1023.99 * 1024.0, SpeedUnit::BytesPerSec),
                L"1.0 MB/s",
                "FormatSpeed_RoundingBoundaryPromotionBytes");

    ExpectEqual(TelemetryEngine::FormatSpeed((999.99 * 1000.0) / 8.0, SpeedUnit::BitsPerSec),
                L"1.0 Mbps",
                "FormatSpeed_RoundingBoundaryPromotionBits");

    TelemetrySnapshot snap{};
    snap.downloadBps = 1536.0;
    snap.uploadBps   = 512.0;
    const auto formatted = TelemetryEngine::FormatSnapshot(snap, SpeedUnit::BytesPerSec);
    ExpectEqual(formatted.downloadText, L"\x2193 1.5 KB/s", "FormatSnapshot_DownloadRow");
    ExpectEqual(formatted.uploadText, L"\x2191 512 B/s", "FormatSnapshot_UploadRow");

    TelemetrySnapshot offlineSnap{};
    offlineSnap.connectionStatus = netspeed::model::ConnectionStatus::Offline;
    const auto offFmt            = TelemetryEngine::FormatSnapshot(offlineSnap, SpeedUnit::BytesPerSec);
    ExpectEqual(offFmt.downloadText, L"\x00D7 Offline", "FormatSnapshot_OfflineDownloadLabel");
    ExpectEqual(offFmt.uploadText, L"\x00D7 No Net", "FormatSnapshot_OfflineUploadLabel");

    TelemetrySnapshot localSnap{};
    localSnap.connectionStatus = netspeed::model::ConnectionStatus::LocalOnly;
    const auto locFmt          = TelemetryEngine::FormatSnapshot(localSnap, SpeedUnit::BytesPerSec);
    ExpectEqual(locFmt.downloadText, L"! No Net", "FormatSnapshot_LocalOnlyDownloadLabel");
    ExpectEqual(locFmt.uploadText, L"LAN Only", "FormatSnapshot_LocalOnlyUploadLabel");
}

void TestLiveWin32Smoke() {
    using netspeed::telemetry::TelemetryEngine;

    TelemetryEngine engine;
    const auto      first = engine.Update();
    ExpectTrue(first.tickTimestampMs > 0, "LiveSmoke_FirstPollValidTimestamp");
    ExpectFalse(first.isValidDelta, "LiveSmoke_FirstPollBaseline");

    Sleep(20);
    const auto second = engine.Update();
    ExpectTrue(second.tickTimestampMs >= first.tickTimestampMs,
               "LiveSmoke_SecondPollMonotonicTimestamp");
    ExpectTrue(second.downloadBps >= 0.0 && std::isfinite(second.downloadBps),
               "LiveSmoke_SecondPollFiniteDownload");
    ExpectTrue(second.uploadBps >= 0.0 && std::isfinite(second.uploadBps),
               "LiveSmoke_SecondPollFiniteUpload");
}

} // namespace

int RunTelemetryTests() {
    TestAdapterFiltering();
    TestClampedRate();
    TestIngestSampleStateMachine();
    TestSpeedFormatting();
    TestLiveWin32Smoke();
    return gFailures;
}
