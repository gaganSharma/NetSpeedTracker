#include "netspeed/cli/CommandCenter.h"
#include "netspeed/cli/DashboardStats.h"
#include "netspeed/cli/SparklineRenderer.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int gCliFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gCliFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectNear(double actual, double expected, double epsilon, const char* name) {
    if (std::fabs(actual - expected) > epsilon) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gCliFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqStr(const std::string& actual, const std::string& expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected '" << expected << "', got '" << actual
                  << "'\n";
        ++gCliFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqU64(uint64_t actual, uint64_t expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gCliFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void TestDashboardStats() {
    using netspeed::cli::DashboardStats;
    using netspeed::model::TelemetrySnapshot;

    DashboardStats stats(3);

    // Invalid delta (e.g. baseline tick) should not pollute history or totals
    TelemetrySnapshot baseline{};
    baseline.isValidDelta = false;
    baseline.downloadBps  = 9999.0;
    stats.Record(baseline, 0.0);
    ExpectEqU64(stats.ValidSampleCount(), 0, "DashboardStats_IgnoresInvalidDeltaCount");
    ExpectEqU64(stats.HistorySize(), 0, "DashboardStats_IgnoresInvalidDeltaHistory");
    ExpectNear(stats.PeakDownloadBps(), 0.0, 1e-6, "DashboardStats_IgnoresInvalidDeltaPeak");

    // Push 4 valid samples into capacity-3 ring to test wrap-around
    const double downs[4] = {1000.0, 4000.0, 2000.0, 3000.0};
    const double ups[4]   = {500.0, 1000.0, 500.0, 2000.0};
    for (int i = 0; i < 4; ++i) {
        TelemetrySnapshot snap{};
        snap.isValidDelta = true;
        snap.downloadBps  = downs[i];
        snap.uploadBps    = ups[i];
        stats.Record(snap, 1.0);
    }

    ExpectEqU64(stats.ValidSampleCount(), 4, "DashboardStats_ValidSampleCount");
    ExpectEqU64(stats.HistorySize(), 3, "DashboardStats_RingBufferCapacityClamped");
    ExpectNear(stats.PeakDownloadBps(), 4000.0, 1e-6, "DashboardStats_PeakDownload");
    ExpectNear(stats.PeakUploadBps(), 2000.0, 1e-6, "DashboardStats_PeakUpload");
    ExpectNear(stats.AverageDownloadBps(), 3000.0, 1e-6, "DashboardStats_RollingAverageDownload");
    ExpectEqU64(stats.TotalDownloadedBytes(), 10000, "DashboardStats_TotalDownloadedBytes");
    ExpectEqU64(stats.TotalUploadedBytes(), 4000, "DashboardStats_TotalUploadedBytes");

    const auto history = stats.DownloadHistory();
    ExpectTrue(history.size() == 3 && history[0] == 4000.0 && history[1] == 2000.0 &&
                   history[2] == 3000.0,
               "DashboardStats_ChronologicalRingOrder");

    stats.Reset();
    ExpectEqU64(stats.ValidSampleCount(), 0, "DashboardStats_ResetClearsCount");
    ExpectEqU64(stats.TotalDownloadedBytes(), 0, "DashboardStats_ResetClearsTotals");
    ExpectNear(stats.PeakDownloadBps(), 0.0, 1e-6, "DashboardStats_ResetClearsPeaks");

    ExpectEqStr(DashboardStats::FormatByteTotal(0), "0 B", "FormatByteTotal_Zero");
    ExpectEqStr(DashboardStats::FormatByteTotal(1536), "1.5 KB", "FormatByteTotal_KB");
    ExpectEqStr(DashboardStats::FormatByteTotal(2ULL * 1024 * 1024 * 1024),
                "2.0 GB",
                "FormatByteTotal_GB");
    ExpectEqStr(DashboardStats::FormatUptime(3661.0), "01:01:01", "FormatUptime_HMS");
}

void TestSparklineRenderer() {
    using netspeed::cli::DashboardStats;
    using netspeed::cli::DashboardViewState;
    using netspeed::cli::SparklineRenderer;
    using netspeed::model::SpeedUnit;
    using netspeed::model::TelemetrySnapshot;

    // Empty history pads with lowest level glyph
    ExpectEqStr(SparklineRenderer::RenderSparkline({}, 5, false),
                ".....",
                "Sparkline_EmptyPadsAscii");

    // Impulse scales to peak against minScaleBps
    ExpectEqStr(SparklineRenderer::RenderSparkline({0.0, 512.0, 1024.0}, 5, false, 1024.0),
                "...+%",
                "Sparkline_AutoScaleAscii");

    // Unicode output has 3 bytes per glyph
    const std::string uni = SparklineRenderer::RenderSparkline({0.0, 2048.0}, 4, true, 1024.0);
    ExpectEqU64(uni.size(), 12, "Sparkline_UnicodeByteLength");

    // Full dashboard frame smoke check
    DashboardStats stats(10);
    TelemetrySnapshot snap{};
    snap.isValidDelta = true;
    snap.downloadBps  = 2048.0;
    snap.uploadBps    = 512.0;
    stats.Record(snap, 1.0);

    DashboardViewState view{};
    view.stats         = &stats;
    view.speedUnit     = SpeedUnit::BytesPerSec;
    view.intervalMs    = 1000;
    view.paused        = true;
    view.showHelp      = true;
    view.commandMode   = true;
    view.commandBuffer = "units bits";

    const std::string frame = SparklineRenderer::RenderDashboardFrame(view, 88, false, false);
    ExpectTrue(frame.find("NetSpeedTaskbar -- Shell Command Center & Dashboard") != std::string::npos,
               "DashboardFrame_ContainsTitle");
    ExpectTrue(frame.find("[PAUSED]") != std::string::npos, "DashboardFrame_ContainsPausedBadge");
    ExpectTrue(frame.find("2.0 KB/s") != std::string::npos, "DashboardFrame_ContainsDownloadRate");
    ExpectTrue(frame.find(":units bits_") != std::string::npos,
               "DashboardFrame_ContainsCommandPrompt");
    ExpectTrue(frame.find("Commands: units bytes|bits") != std::string::npos,
               "DashboardFrame_ContainsHelpOverlay");
}

void TestCommandCenterParsing() {
    using netspeed::cli::CliSubcommand;
    using netspeed::cli::CommandCenter;
    using netspeed::cli::InteractiveCommandKind;
    using netspeed::model::SpeedUnit;
    using netspeed::model::TelemetrySnapshot;

    // Default (no args) -> Dashboard
    const auto defOpts = CommandCenter::ParseCliArgs({});
    ExpectTrue(defOpts.subcommand == CliSubcommand::Dashboard, "ParseCliArgs_DefaultDashboard");

    // Snapshot with --json and --bits
    const auto snapOpts = CommandCenter::ParseCliArgs({"snapshot", "--json", "--bits", "--interval", "500"});
    ExpectTrue(snapOpts.subcommand == CliSubcommand::Snapshot, "ParseCliArgs_SnapshotSubcommand");
    ExpectTrue(snapOpts.jsonOutput, "ParseCliArgs_JsonFlag");
    ExpectTrue(snapOpts.speedUnit == SpeedUnit::BitsPerSec && snapOpts.unitSet,
               "ParseCliArgs_BitsFlag");
    ExpectEqU64(static_cast<uint64_t>(snapOpts.intervalMs), 500, "ParseCliArgs_IntervalFlag");

    // Invalid interval rejected
    const auto badInterval = CommandCenter::ParseCliArgs({"dashboard", "--interval", "50"});
    ExpectTrue(badInterval.subcommand == CliSubcommand::Invalid,
               "ParseCliArgs_RejectsOutOfRangeInterval");

    // Unknown subcommand rejected
    const auto badSub = CommandCenter::ParseCliArgs({"bogus"});
    ExpectTrue(badSub.subcommand == CliSubcommand::Invalid, "ParseCliArgs_RejectsUnknownSubcommand");

    // Interactive commands
    const auto cUnits = CommandCenter::ParseCommand("units bits");
    ExpectTrue(cUnits.kind == InteractiveCommandKind::SetUnits &&
                   cUnits.speedUnit == SpeedUnit::BitsPerSec,
               "ParseCommand_UnitsBits");

    const auto cInt = CommandCenter::ParseCommand("interval 750");
    ExpectTrue(cInt.kind == InteractiveCommandKind::SetInterval && cInt.intervalMs == 750,
               "ParseCommand_Interval750");

    const auto cBadInt = CommandCenter::ParseCommand("interval 99999");
    ExpectTrue(cBadInt.kind == InteractiveCommandKind::Invalid, "ParseCommand_InvalidInterval");

    const auto cReset = CommandCenter::ParseCommand("reset");
    ExpectTrue(cReset.kind == InteractiveCommandKind::Reset, "ParseCommand_Reset");

    const auto cQuit = CommandCenter::ParseCommand("quit");
    ExpectTrue(cQuit.kind == InteractiveCommandKind::Quit, "ParseCommand_Quit");

    const auto cUnknown = CommandCenter::ParseCommand("foobar");
    ExpectTrue(cUnknown.kind == InteractiveCommandKind::Invalid, "ParseCommand_Unknown");

    // JSON formatting check
    TelemetrySnapshot snap{};
    snap.tickTimestampMs = 12345;
    snap.isValidDelta    = true;
    snap.downloadBps     = 1024.0;
    snap.uploadBps       = 256.0;
    const std::string json = CommandCenter::FormatSnapshotJson(snap, SpeedUnit::BytesPerSec);
    ExpectTrue(json.find("\"valid\":true") != std::string::npos &&
                   json.find("\"download_formatted\":\"1.0 KB/s\"") != std::string::npos &&
                   json.find("\"upload_formatted\":\"256 B/s\"") != std::string::npos,
               "FormatSnapshotJson_ValidPayload");
}

} // namespace

int RunCliTests() {
    TestDashboardStats();
    TestSparklineRenderer();
    TestCommandCenterParsing();
    return gCliFailures;
}
