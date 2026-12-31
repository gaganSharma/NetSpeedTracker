#include "netspeed/telemetry/TelemetryEngine.h"

#include "netspeed/core/Constants.h"

#include <netlistmgr.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace netspeed::telemetry {

namespace {

constexpr uint64_t kNcsiRefreshIntervalMs = 2000;

// Inline GUIDs for INetworkListManager so MinGW & MSVC link cleanly without uuid.lib discrepancies.
constexpr GUID kClsidNetworkListManager = {
    0xDCB00C01, 0x570F, 0x4A9B, {0x8D, 0x69, 0x19, 0x9F, 0xDB, 0xA5, 0x72, 0x3B}};
constexpr GUID kIidINetworkListManager = {
    0xDCB00000, 0x570F, 0x4A9B, {0x8D, 0x69, 0x19, 0x9F, 0xDB, 0xA5, 0x72, 0x3B}};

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

struct IpForwardTableGuard {
    PMIB_IPFORWARD_TABLE2 table = nullptr;

    IpForwardTableGuard() = default;
    ~IpForwardTableGuard() {
        if (table != nullptr) {
            FreeMibTable(table);
        }
    }

    IpForwardTableGuard(const IpForwardTableGuard&) = delete;
    IpForwardTableGuard& operator=(const IpForwardTableGuard&) = delete;
};

} // namespace

bool TelemetryEngine::QueryHasDefaultRoute() noexcept {
    IpForwardTableGuard guard{};
    if (GetIpForwardTable2(AF_UNSPEC, &guard.table) != NO_ERROR || guard.table == nullptr) {
        return true; // Fail open if route table query is restricted
    }

    const ULONG count = guard.table->NumEntries;
    for (ULONG i = 0; i < count; ++i) {
        const MIB_IPFORWARD_ROW2& row = guard.table->Table[i];
        if (row.DestinationPrefix.PrefixLength != 0) {
            continue;
        }
        if (row.DestinationPrefix.Prefix.si_family == AF_INET ||
            row.DestinationPrefix.Prefix.si_family == AF_INET6) {
            if (row.InterfaceLuid.Value != 0) {
                return true;
            }
        }
    }
    return false;
}

int TelemetryEngine::QueryWindowsNcsiInternetState(uint64_t nowTick,
                                                   size_t   activeAdapterCount) noexcept {
    if (activeAdapterCount == 0) {
        cachedNcsiState_      = 0;
        lastNcsiCheckTickMs_  = nowTick;
        lastNcsiAdapterCount_ = 0;
        return 0;
    }

    if (lastNcsiCheckTickMs_ != 0 && activeAdapterCount == lastNcsiAdapterCount_ &&
        nowTick >= lastNcsiCheckTickMs_ &&
        (nowTick - lastNcsiCheckTickMs_) < kNcsiRefreshIntervalMs) {
        return cachedNcsiState_;
    }

    lastNcsiCheckTickMs_  = nowTick;
    lastNcsiAdapterCount_ = activeAdapterCount;

    HMODULE ole32 = LoadLibraryW(L"ole32.dll");
    if (ole32 == nullptr) {
        cachedNcsiState_ = -1;
        return -1;
    }

    using CoInitExFn   = HRESULT(WINAPI*)(LPVOID, DWORD);
    using CoUninitFn   = void(WINAPI*)();
    using CoCreateFn   = HRESULT(WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);

    CoInitExFn pCoInit   = nullptr;
    CoUninitFn pCoUninit = nullptr;
    CoCreateFn pCoCreate = nullptr;

    auto loadProc = [&](const char* name, auto& fn) {
        FARPROC raw = GetProcAddress(ole32, name);
        if (raw != nullptr) {
            std::memcpy(&fn, &raw, sizeof(fn));
        }
    };

    loadProc("CoInitializeEx", pCoInit);
    loadProc("CoUninitialize", pCoUninit);
    loadProc("CoCreateInstance", pCoCreate);

    int result = -1;
    if (pCoInit != nullptr && pCoUninit != nullptr && pCoCreate != nullptr) {
        const HRESULT initHr    = pCoInit(nullptr, COINIT_APARTMENTTHREADED);
        const bool    needUninit = (initHr == S_OK || initHr == S_FALSE);
        if (needUninit || initHr == RPC_E_CHANGED_MODE) {
            INetworkListManager* nlm = nullptr;
            const HRESULT        crHr = pCoCreate(kClsidNetworkListManager,
                                           nullptr,
                                           CLSCTX_ALL,
                                           kIidINetworkListManager,
                                           reinterpret_cast<void**>(&nlm));
            if (SUCCEEDED(crHr) && nlm != nullptr) {
                NLM_CONNECTIVITY conn = NLM_CONNECTIVITY_DISCONNECTED;
                if (SUCCEEDED(nlm->GetConnectivity(&conn))) {
                    const bool hasInternet =
                        ((conn & NLM_CONNECTIVITY_IPV4_INTERNET) != 0) ||
                        ((conn & NLM_CONNECTIVITY_IPV6_INTERNET) != 0);
                    result = hasInternet ? 1 : 0;
                }
                nlm->Release();
            }
            if (needUninit) {
                pCoUninit();
            }
        }
    }

    FreeLibrary(ole32);
    cachedNcsiState_ = result;
    return result;
}

model::ConnectionStatus TelemetryEngine::EvaluateConnectivity(size_t activeAdapterCount,
                                                              bool   hasDefaultRoute,
                                                              int    windowsInternetState) noexcept {
    if (activeAdapterCount == 0 || !hasDefaultRoute) {
        return model::ConnectionStatus::Offline;
    }
    if (windowsInternetState == 0) {
        return model::ConnectionStatus::LocalOnly;
    }
    return model::ConnectionStatus::Online;
}

const model::TelemetrySnapshot& TelemetryEngine::Update() {
    const uint64_t nowTick = GetTickCount64();

    MibTableGuard guard{};
    const NETIO_STATUS status = GetIfTable2(&guard.table);
    if (status != NO_ERROR || guard.table == nullptr) {
        // Re-baseline cleanly on the next healthy tick rather than emitting a false spike.
        Reset();
        currSnapshot_.tickTimestampMs  = nowTick;
        currSnapshot_.connectionStatus = model::ConnectionStatus::Offline;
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

    const bool hasRoute = !pollScratch_.empty() && QueryHasDefaultRoute();
    const int  ncsi     = QueryWindowsNcsiInternetState(nowTick, pollScratch_.size());
    const model::ConnectionStatus connStatus =
        EvaluateConnectivity(pollScratch_.size(), hasRoute, ncsi);

    return IngestSample(nowTick, pollScratch_, connStatus);
}

const model::TelemetrySnapshot& TelemetryEngine::IngestSample(
    uint64_t                                  tickTimestampMs,
    const std::vector<model::AdapterReading>& readings,
    model::ConnectionStatus                   connectionStatus) {
    prevSnapshot_ = currSnapshot_;

    currReadings_.assign(readings.begin(), readings.end());

    model::TelemetrySnapshot next{};
    next.tickTimestampMs    = tickTimestampMs;
    next.activeAdapterCount = currReadings_.size();
    next.connectionStatus   = currReadings_.empty() ? model::ConnectionStatus::Offline : connectionStatus;

    for (const auto& reading : currReadings_) {
        next.totalInOctets  += reading.inOctets;
        next.totalOutOctets += reading.outOctets;
    }

    if (next.connectionStatus == model::ConnectionStatus::Offline) {
        // Clear reading baseline while offline so reconnecting re-baselines without spiking.
        prevReadings_.clear();
        currSnapshot_      = next;
        hasPreviousSample_ = false;
        return currSnapshot_;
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
    prevSnapshot_         = {};
    currSnapshot_         = {};
    prevReadings_.clear();
    currReadings_.clear();
    pollScratch_.clear();
    hasPreviousSample_    = false;
    lastNcsiCheckTickMs_  = 0;
    lastNcsiAdapterCount_ = 0;
    cachedNcsiState_      = -1;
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
    if (row.MediaConnectState == MediaConnectStateDisconnected) {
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
    formatted.connectionStatus = snapshot.connectionStatus;
    if (snapshot.connectionStatus == model::ConnectionStatus::Offline) {
        formatted.downloadText = L"\x00D7 Offline";
        formatted.uploadText   = L"\x00D7 No Net";
        return formatted;
    }
    if (snapshot.connectionStatus == model::ConnectionStatus::LocalOnly) {
        formatted.downloadText = L"! No Net";
        formatted.uploadText   = L"LAN Only";
        return formatted;
    }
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
