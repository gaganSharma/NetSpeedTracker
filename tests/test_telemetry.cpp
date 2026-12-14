#include "netspeed/telemetry/TelemetryEngine.h"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int gFailures = 0;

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

} // namespace

int RunTelemetryTests() {
    using netspeed::model::SpeedUnit;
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

    ExpectEqual(TelemetryEngine::FormatSpeed(0.0, SpeedUnit::BytesPerSec),
                L"0 B/s",
                "FormatSpeed_ZeroBytes");

    ExpectEqual(TelemetryEngine::FormatSpeed(1536.0, SpeedUnit::BytesPerSec),
                L"1.5 KB/s",
                "FormatSpeed_KilobytesPerSec");

    ExpectEqual(TelemetryEngine::FormatSpeed(125000.0, SpeedUnit::BitsPerSec),
                L"1.0 Mbps",
                "FormatSpeed_MegabitsPerSec");

    return gFailures;
}
