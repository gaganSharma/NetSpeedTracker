#pragma once

#include "netspeed/core/Platform.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace netspeed::telemetry {

enum class HostSource : uint8_t {
    Unknown    = 0,
    ReverseDns = 1, // Cleaned PTR hostname / CDN provider fallback
    BrowserTab = 2, // Learned from foreground browser tab title on newly opened sockets
    LocalDns   = 3  // Exact domain from Windows local DNS cache (highest confidence)
};

struct HostResolution {
    std::wstring displayName;
    HostSource   source       = HostSource::Unknown;
    bool         isRecognized = false; // True for exact DNS, learned site tab, or specific non-CDN domain
};

struct HostLookupEntry {
    std::wstring              ip;
    std::wstring              exactDomain;
    std::vector<std::wstring> tabLabels;   // Distinct learned site labels; >= 3 sets isSharedCdn
    std::wstring              reverseDns;
    HostSource                source        = HostSource::Unknown;
    uint64_t                  lastSeenEpoch = 0;
    bool                      isSharedCdn   = false;
};

// Thread-safe, persistent custom IP-to-website lookup table (%LOCALAPPDATA%\NetSpeedTaskbar\host_lookup.tsv).
// Resolution priority: Exact Local DNS -> Learned Browser Tab (non-shared) -> Cleaned PTR / Provider -> Raw IP.
class HostLookupStore {
public:
    static constexpr size_t   kMaxStoredEntries    = 500;
    static constexpr uint64_t kMaxEntryAgeSeconds  = 30ULL * 24ULL * 60ULL * 60ULL; // 30 days
    static constexpr uint64_t kSaveThrottleMs      = 10000;
    static constexpr size_t   kSharedCdnTabLimit   = 3;

    // Empty filePath resolves automatically to %LOCALAPPDATA%\NetSpeedTaskbar\host_lookup.tsv.
    // Non-empty filePath allows isolated unit testing without touching user data.
    explicit HostLookupStore(std::wstring filePath = {});
    ~HostLookupStore() = default;

    HostLookupStore(const HostLookupStore&) = delete;
    HostLookupStore& operator=(const HostLookupStore&) = delete;

    // Persistence
    bool Load();
    bool Save();
    bool SaveIfDirty(uint64_t nowMs);
    void Clear();

    // Recording signals
    void RecordLocalDns(const std::wstring& ip, const std::wstring& domain, uint64_t nowEpoch);
    void RecordBrowserTab(const std::wstring& ip, const std::wstring& tabLabel, uint64_t nowEpoch);
    void RecordReverseDns(const std::wstring& ip, const std::wstring& ptrHost, uint64_t nowEpoch);

    // Lookup & diagnostics
    std::wstring   Resolve(const std::wstring& ip) const;
    HostResolution ResolveDetailed(const std::wstring& ip) const;
    bool           NeedsReverseDns(const std::wstring& ip, uint64_t nowEpoch, uint64_t ttlSeconds = 300) const;
    size_t         EntryCount() const noexcept;
    const std::wstring& FilePath() const noexcept;

    // Pure helpers (100% unit-testable without live OS windows/sockets):
    static std::wstring ExtractSiteLabelFromBrowserTitle(const std::wstring& windowTitle);
    static std::wstring CleanReverseDnsHostname(const std::wstring& ptrHost);
    static std::wstring InferProviderFromIp(const std::wstring& ip);
    static bool         IsGenericInfrastructureLabel(const std::wstring& label) noexcept;
    static std::wstring DefaultStoragePath();
    static uint64_t     CurrentUnixSeconds() noexcept;

private:
    void                  PruneLocked(uint64_t nowEpoch);
    static std::wstring   ResolveEntry(const HostLookupEntry& entry);
    static HostResolution ResolveEntryDetailed(const HostLookupEntry& entry);

    std::wstring                                    filePath_;
    mutable std::mutex                              mutex_{};
    std::unordered_map<std::wstring, HostLookupEntry> entries_{};
    bool                                            dirty_          = false;
    uint64_t                                        lastSaveTickMs_ = 0;
};

} // namespace netspeed::telemetry
