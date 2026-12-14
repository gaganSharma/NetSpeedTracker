#include "netspeed/cli/SparklineRenderer.h"

#include "netspeed/telemetry/TelemetryEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace netspeed::cli {

namespace {

// Explicit UTF-8 byte sequences ensure identical rendering across MSVC and MinGW code pages.
struct BoxGlyphs {
    const char* topLeft;
    const char* topRight;
    const char* bottomLeft;
    const char* bottomRight;
    const char* horizontal;
    const char* vertical;
    const char* leftTee;
    const char* rightTee;
    const char* downArrow;
    const char* upArrow;
};

constexpr BoxGlyphs kUnicodeGlyphs = {
    "\xE2\x95\xAD", // ╭
    "\xE2\x95\xAE", // ╮
    "\xE2\x95\xB0", // ╰
    "\xE2\x95\xAF", // ╯
    "\xE2\x94\x80", // ─
    "\xE2\x94\x82", // │
    "\xE2\x94\x9C", // ├
    "\xE2\x94\xA4", // ┤
    "\xE2\x96\xBC", // ▼
    "\xE2\x96\xB2"  // ▲
};

constexpr BoxGlyphs kAsciiGlyphs = {
    "+", "+", "+", "+", "-", "|", "+", "+", "v", "^"
};

// 8 vertical bar levels (UTF-8 U+2581..U+2588)
constexpr const char* kUnicodeBlocks[8] = {
    "\xE2\x96\x81", // ▁
    "\xE2\x96\x82", // ▂
    "\xE2\x96\x83", // ▃
    "\xE2\x96\x84", // ▄
    "\xE2\x96\x85", // ▅
    "\xE2\x96\x86", // ▆
    "\xE2\x96\x87", // ▇
    "\xE2\x96\x88"  // █
};

constexpr const char* kAsciiBlocks[8] = {
    ".", ":", "-", "=", "+", "*", "#", "%"
};

std::string RepeatGlyph(const char* glyph, size_t count) {
    std::string out;
    out.reserve(count * 3);
    for (size_t i = 0; i < count; ++i) {
        out += glyph;
    }
    return out;
}

std::string PadOrTruncateAscii(const std::string& text, size_t width) {
    if (text.size() >= width) {
        return text.substr(0, width);
    }
    return text + std::string(width - text.size(), ' ');
}

std::string PadRightVisible(const std::string& text, size_t visibleLen, size_t targetWidth) {
    if (visibleLen >= targetWidth) {
        return text;
    }
    return text + std::string(targetWidth - visibleLen, ' ');
}

const char* ColorOrEmpty(bool useColor, const char* ansiCode) noexcept {
    return useColor ? ansiCode : "";
}

} // namespace

std::string SparklineRenderer::FormatSpeedUtf8(double bytesPerSec, model::SpeedUnit unit) {
    const std::wstring wide = telemetry::TelemetryEngine::FormatSpeed(bytesPerSec, unit);
    if (wide.empty()) {
        return {};
    }

    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return "0 B/s";
    }

    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

std::string SparklineRenderer::RenderSparkline(const std::vector<double>& samples,
                                               size_t                     width,
                                               bool                       useUnicode,
                                               double                     minScaleBps) {
    if (width == 0) {
        return {};
    }

    const char* const* palette = useUnicode ? kUnicodeBlocks : kAsciiBlocks;
    const size_t       start   = (samples.size() > width) ? (samples.size() - width) : 0;
    const size_t       visible = samples.size() - start;
    const size_t       padLeft = width - visible;

    double maxVal = (std::isfinite(minScaleBps) && minScaleBps > 0.0) ? minScaleBps : 1.0;
    for (size_t i = start; i < samples.size(); ++i) {
        if (std::isfinite(samples[i]) && samples[i] > maxVal) {
            maxVal = samples[i];
        }
    }

    std::string out;
    out.reserve(width * (useUnicode ? 3 : 1));

    for (size_t i = 0; i < padLeft; ++i) {
        out += palette[0];
    }

    for (size_t i = start; i < samples.size(); ++i) {
        const double val = (std::isfinite(samples[i]) && samples[i] > 0.0) ? samples[i] : 0.0;
        const double ratio = std::clamp(val / maxVal, 0.0, 1.0);
        auto         level = static_cast<size_t>(std::lround(ratio * 7.0));
        if (level > 7) {
            level = 7;
        }
        out += palette[level];
    }

    return out;
}

std::string SparklineRenderer::RenderDashboardFrame(const DashboardViewState& state,
                                                    int                       terminalWidth,
                                                    bool                      useUnicode,
                                                    bool                      useColor) {
    const BoxGlyphs& g          = useUnicode ? kUnicodeGlyphs : kAsciiGlyphs;
    const size_t     boxWidth   = static_cast<size_t>(std::clamp(terminalWidth, 72, 120));
    const size_t     innerWidth = boxWidth - 2;
    const size_t     sparkWidth = std::clamp(innerWidth - 4, size_t{20}, size_t{110});

    const char* cReset  = ColorOrEmpty(useColor, "\x1b[0m");
    const char* cDim    = ColorOrEmpty(useColor, "\x1b[2m");
    const char* cBold   = ColorOrEmpty(useColor, "\x1b[1m");
    const char* cCyan   = ColorOrEmpty(useColor, "\x1b[36m");
    const char* cGreen  = ColorOrEmpty(useColor, "\x1b[32m");
    const char* cYellow = ColorOrEmpty(useColor, "\x1b[33m");
    const char* cBorder = ColorOrEmpty(useColor, "\x1b[90m");

    const DashboardStats emptyStats{};
    const DashboardStats& stats = (state.stats != nullptr) ? *state.stats : emptyStats;

    const std::string downCurr = FormatSpeedUtf8(stats.LatestDownloadBps(), state.speedUnit);
    const std::string downPeak = FormatSpeedUtf8(stats.PeakDownloadBps(), state.speedUnit);
    const std::string downAvg  = FormatSpeedUtf8(stats.AverageDownloadBps(), state.speedUnit);
    const std::string downTot  = DashboardStats::FormatByteTotal(stats.TotalDownloadedBytes());

    const std::string upCurr = FormatSpeedUtf8(stats.LatestUploadBps(), state.speedUnit);
    const std::string upPeak = FormatSpeedUtf8(stats.PeakUploadBps(), state.speedUnit);
    const std::string upAvg  = FormatSpeedUtf8(stats.AverageUploadBps(), state.speedUnit);
    const std::string upTot  = DashboardStats::FormatByteTotal(stats.TotalUploadedBytes());

    const std::string downSpark =
        RenderSparkline(stats.DownloadHistory(), sparkWidth, useUnicode);
    const std::string upSpark =
        RenderSparkline(stats.UploadHistory(), sparkWidth, useUnicode);

    char intervalBuf[24]{};
    std::snprintf(intervalBuf,
                  sizeof(intervalBuf),
                  state.paused ? "[PAUSED]" : "[LIVE %.2gs]",
                  static_cast<double>(state.intervalMs) / 1000.0);
    const std::string modeBadge(intervalBuf);

    std::string frame;
    frame.reserve(4096);

    // Move cursor home without full-screen clear to avoid flicker.
    frame += "\x1b[H";

    auto appendLine = [&](const std::string& line) {
        frame += line;
        frame += "\x1b[K\r\n";
    };

    // Top border with title and live/paused badge
    {
        const std::string title = " NetSpeedTaskbar -- Shell Command Center & Dashboard ";
        const std::string right = " " + modeBadge + " ";
        const size_t      used  = 1 + title.size() + right.size() + 1;
        const size_t      fill  = (innerWidth > used) ? (innerWidth - used) : 1;

        std::string line;
        line += cBorder;
        line += g.topLeft;
        line += g.horizontal;
        line += cReset;
        line += cBold;
        line += title;
        line += cReset;
        line += cBorder;
        line += RepeatGlyph(g.horizontal, fill);
        line += cReset;
        line += state.paused ? cYellow : cGreen;
        line += right;
        line += cReset;
        line += cBorder;
        line += g.horizontal;
        line += g.topRight;
        line += cReset;
        appendLine(line);
    }

    auto appendRow = [&](const std::string& content, size_t visibleLen) {
        std::string line;
        line += cBorder;
        line += g.vertical;
        line += cReset;
        line += PadRightVisible(content, visibleLen, innerWidth);
        line += cBorder;
        line += g.vertical;
        line += cReset;
        appendLine(line);
    };

    auto appendSeparator = [&]() {
        std::string line;
        line += cBorder;
        line += g.leftTee;
        line += RepeatGlyph(g.horizontal, innerWidth);
        line += g.rightTee;
        line += cReset;
        appendLine(line);
    };

    // Status summary line
    {
        char statusBuf[256]{};
        std::snprintf(statusBuf,
                      sizeof(statusBuf),
                      "  Widget: %-8s  Units: %-10s  Uptime: %s  Samples: %llu",
                      state.widgetRunning ? "Running" : "Stopped",
                      (state.speedUnit == model::SpeedUnit::BitsPerSec) ? "bps (SI)" : "B/s (IEC)",
                      DashboardStats::FormatUptime(stats.UptimeSeconds()).c_str(),
                      static_cast<unsigned long long>(stats.ValidSampleCount()));
        const std::string text = PadOrTruncateAscii(statusBuf, innerWidth);
        appendRow(text, text.size());
    }

    appendSeparator();

    // Download header & sparkline
    {
        char metricsBuf[256]{};
        std::snprintf(metricsBuf,
                      sizeof(metricsBuf),
                      " %-11s | Peak: %-10s Avg: %-10s Tot: %s",
                      downCurr.c_str(),
                      downPeak.c_str(),
                      downAvg.c_str(),
                      downTot.c_str());
        const std::string prefixVisible = "  v DOWNLOAD   ";
        const std::string suffix = PadOrTruncateAscii(
            metricsBuf, (innerWidth > prefixVisible.size()) ? (innerWidth - prefixVisible.size()) : 0);

        std::string content;
        content += "  ";
        content += cCyan;
        content += cBold;
        content += g.downArrow;
        content += " DOWNLOAD   ";
        content += cReset;
        content += suffix;
        appendRow(content, prefixVisible.size() + suffix.size());

        std::string sparkRow;
        sparkRow += "  ";
        sparkRow += cCyan;
        sparkRow += downSpark;
        sparkRow += cReset;
        appendRow(sparkRow, 2 + sparkWidth);
    }

    // Blank spacer row
    appendRow("", 0);

    // Upload header & sparkline
    {
        char metricsBuf[256]{};
        std::snprintf(metricsBuf,
                      sizeof(metricsBuf),
                      " %-11s | Peak: %-10s Avg: %-10s Tot: %s",
                      upCurr.c_str(),
                      upPeak.c_str(),
                      upAvg.c_str(),
                      upTot.c_str());
        const std::string prefixVisible = "  ^ UPLOAD     ";
        const std::string suffix = PadOrTruncateAscii(
            metricsBuf, (innerWidth > prefixVisible.size()) ? (innerWidth - prefixVisible.size()) : 0);

        std::string content;
        content += "  ";
        content += cGreen;
        content += cBold;
        content += g.upArrow;
        content += " UPLOAD     ";
        content += cReset;
        content += suffix;
        appendRow(content, prefixVisible.size() + suffix.size());

        std::string sparkRow;
        sparkRow += "  ";
        sparkRow += cGreen;
        sparkRow += upSpark;
        sparkRow += cReset;
        appendRow(sparkRow, 2 + sparkWidth);
    }

    appendSeparator();

    // Hotkeys legend
    {
        const std::string hotkeys =
            PadOrTruncateAscii("  [U] Units  [P] Pause  [R] Reset  [:] Command  [H] Help  [Q] Quit",
                               innerWidth);
        appendRow(std::string(cDim) + hotkeys + cReset, hotkeys.size());
    }

    // Optional inline help overlay
    if (state.showHelp) {
        const std::string help1 = PadOrTruncateAscii(
            "  Commands: units bytes|bits | interval <250..5000> | pause | resume", innerWidth);
        const std::string help2 = PadOrTruncateAscii(
            "            reset | status | help | quit  (Esc cancels command bar)", innerWidth);
        appendRow(help1, help1.size());
        appendRow(help2, help2.size());
    }

    // Command bar or status feedback line
    {
        std::string promptText;
        if (state.commandMode) {
            promptText = "  :" + state.commandBuffer + "_";
        } else {
            promptText = "  > " + (state.statusMessage.empty()
                                       ? "Ready. Press ':' to run a command."
                                       : state.statusMessage);
        }
        promptText = PadOrTruncateAscii(promptText, innerWidth);
        std::string styled;
        if (state.commandMode) {
            styled += cYellow;
            styled += promptText;
            styled += cReset;
        } else {
            styled = promptText;
        }
        appendRow(styled, promptText.size());
    }

    // Bottom border
    {
        std::string line;
        line += cBorder;
        line += g.bottomLeft;
        line += RepeatGlyph(g.horizontal, innerWidth);
        line += g.bottomRight;
        line += cReset;
        appendLine(line);
    }

    // Clear any leftover lines below the box (e.g., when closing the help panel).
    frame += "\x1b[J";
    return frame;
}

} // namespace netspeed::cli
