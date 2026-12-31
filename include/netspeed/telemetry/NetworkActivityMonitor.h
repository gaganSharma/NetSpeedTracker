#pragma once

#include "netspeed/model/Types.h"
#include "netspeed/telemetry/HostLookupStore.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace netspeed::telemetry {

// Standard-user native Win32 live network activity monitor:
// - Enumerates active TCP (IPv4/IPv6) and UDP sockets via GetExtendedTcpTable / GetExtendedUdpTable.
// - Resolves owning process names via QueryFullProcessImageNameW and classifies Web / App / Background.
// - Maps remote IPs to exact visited domains via Windows' local DNS cache (dnsapi.dll, zero wire packets)
//   with a non-blocking low-priority reverse-DNS worker thread fallback.
class NetworkActivityMonitor {
public:
    NetworkActivityMonitor();
    ~NetworkActivityMonitor();

    NetworkActivityMonitor(const NetworkActivityMonitor&) = delete;
    NetworkActivityMonitor& operator=(const NetworkActivityMonitor&) = delete;

    // Stops the async reverse-DNS worker thread cleanly.
    void Shutdown() noexcept;

    // Polls current active TCP/UDP connections, refreshes process & domain caches, and updates snapshot_.
    // Intended to be invoked only while the Window Dashboard Network tab is visible.
    const model::NetworkActivitySnapshot& Poll();

    // Returns the most recently captured snapshot without performing I/O.
    const model::NetworkActivitySnapshot& LatestSnapshot() const noexcept;

    // Clears the custom IP-to-website lookup cache on disk and in memory.
    void   ClearLookupCache();
    size_t LookupCacheSize() const noexcept;

    // Pure helpers (unit-testable without live OS sockets):
    static model::ProcessCategory ClassifyProcess(const std::wstring& exeName,
                                                  bool                hasVisibleWindow) noexcept;

    static model::NetworkDirection InferDirection(uint16_t localPort,
                                                  uint16_t remotePort,
                                                  uint32_t tcpState) noexcept;

    static bool IsLocalOrUnspecifiedIp(const std::wstring& ip) noexcept;

    static std::wstring FormatPortTag(uint16_t port, model::NetworkProtocol protocol);

    static std::wstring FormatBrowserName(const std::wstring& exeName);

    static std::vector<model::ConnectionEntry> FilterConnections(
        const std::vector<model::ConnectionEntry>& connections,
        model::ActivityFilter                      filter);

    static std::vector<model::AppNetworkSummary> AggregateByApp(
        const std::vector<model::ConnectionEntry>& connections,
        model::ActivityFilter                      filter);

    static std::vector<model::DomainActivityEntry> AggregateByDomain(
        const std::vector<model::ConnectionEntry>& connections,
        model::ActivityFilter                      filter);

private:
    void           EnsureWorkerStarted();
    void           ReverseDnsWorkerLoop();
    void           RefreshLocalDnsCache(uint64_t nowMs, uint64_t nowEpoch);
    void           RefreshVisibleWindowPids();
    bool           QueryForegroundBrowserTab(std::wstring& outBrowserExeLower, std::wstring& outSiteLabel);
    std::wstring   ResolveProcessName(uint32_t pid);
    HostResolution ResolveRemoteHost(const std::wstring& ip, uint64_t nowEpoch);
    void           EnqueueReverseDns(const std::wstring& ip);

    void CollectTcp4(std::vector<model::ConnectionEntry>& out, uint64_t nowEpoch);
    void CollectTcp6(std::vector<model::ConnectionEntry>& out, uint64_t nowEpoch);
    void CollectUdp4(std::vector<model::ConnectionEntry>& out, uint64_t nowEpoch);
    void CollectUdp6(std::vector<model::ConnectionEntry>& out, uint64_t nowEpoch);

    model::NetworkActivitySnapshot snapshot_{};
    std::vector<uint8_t>           tableScratch_{};

    std::unordered_map<uint32_t, std::wstring> pidNameCache_{};
    std::unordered_set<uint32_t>               visibleWindowPids_{};
    std::unordered_set<std::wstring>           prevConnKeys_{};

    HostLookupStore hostStore_{};
    uint64_t        lastDnsCacheRefreshMs_ = 0;
    bool            wsaInitialized_        = false;

    mutable std::mutex               rdnsMutex_{};
    std::unordered_set<std::wstring> pendingRdnsSet_{};
    std::deque<std::wstring>         pendingRdnsQueue_{};
    std::condition_variable          rdnsCv_{};
    std::thread                      rdnsWorker_{};
    bool                             stopWorker_    = false;
    bool                             workerStarted_ = false;
};

} // namespace netspeed::telemetry
