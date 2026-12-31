#include "netspeed/telemetry/NetworkActivityMonitor.h"

#include <algorithm>
#include <cstring>
#include <cwctype>

namespace netspeed::telemetry {

namespace {

constexpr uint64_t kLocalDnsRefreshMs  = 5000;
constexpr size_t   kMaxPendingRdns     = 32;
constexpr size_t   kMaxTopHostsPerApp  = 3;

constexpr uint16_t kDnsTypeA    = 1;
constexpr uint16_t kDnsTypeAaaa = 28;
constexpr DWORD    kDnsQueryNoWire = 0x00000010 | 0x00000020; // NO_WIRE_QUERY | CACHE_ONLY

// Minimal portable layout for dnsapi.dll's DnsGetCacheDataTable & DnsQuery_W records.
struct RawDnsCacheEntry {
    RawDnsCacheEntry* pNext;
    PWSTR             pszName;
    WORD              wType;
    WORD              wDataLength;
    DWORD             dwFlags;
};

struct RawDnsRecordHeader {
    RawDnsRecordHeader* pNext;
    PWSTR               pName;
    WORD                wType;
    WORD                wDataLength;
    DWORD               dwFlags;
    DWORD               dwTtl;
    DWORD               dwReserved;
    union {
        DWORD    ip4Addr;
        uint8_t  ip6Addr[16];
    } data;
};

std::wstring ToLowerCopy(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& ch : out) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return out;
}

std::wstring BaseNameFromPath(const std::wstring& fullPath) {
    const size_t slash = fullPath.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? fullPath : fullPath.substr(slash + 1);
}

std::wstring FormatIpv4(DWORD addrNetworkOrder) {
    wchar_t buf[64]{};
    IN_ADDR addr{};
    addr.S_un.S_addr = addrNetworkOrder;
    if (InetNtopW(AF_INET, &addr, buf, 64) != nullptr) {
        return buf;
    }
    return {};
}

std::wstring FormatIpv6(const UCHAR bytes[16]) {
    wchar_t  buf[96]{};
    IN6_ADDR addr{};
    std::memcpy(&addr, bytes, 16);
    if (InetNtopW(AF_INET6, &addr, buf, 96) != nullptr) {
        return buf;
    }
    return {};
}

bool IsWellKnownServicePort(uint16_t port) noexcept {
    switch (port) {
        case 20:
        case 21:
        case 22:
        case 25:
        case 53:
        case 80:
        case 110:
        case 123:
        case 143:
        case 443:
        case 465:
        case 587:
        case 853:
        case 993:
        case 995:
        case 1433:
        case 3306:
        case 3389:
        case 5222:
        case 5228:
        case 5432:
        case 6379:
        case 8080:
        case 8443:
            return true;
        default:
            return false;
    }
}

BOOL CALLBACK EnumVisibleWindowsProc(HWND hwnd, LPARAM lParam) {
    if (IsWindowVisible(hwnd) != FALSE && GetWindowTextLengthW(hwnd) > 0) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != 0) {
            auto* pidSet = reinterpret_cast<std::unordered_set<uint32_t>*>(lParam);
            pidSet->insert(static_cast<uint32_t>(pid));
        }
    }
    return TRUE;
}

std::wstring MakeConnKey(const model::ConnectionEntry& e) {
    return std::to_wstring(e.pid) + L"|" + std::to_wstring(static_cast<int>(e.protocol)) + L"|" +
           e.remoteIp + L":" + std::to_wstring(e.remotePort) + L":" + std::to_wstring(e.localPort);
}

} // namespace

NetworkActivityMonitor::NetworkActivityMonitor() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
        wsaInitialized_ = true;
    }
    hostStore_.Load();
}

NetworkActivityMonitor::~NetworkActivityMonitor() {
    Shutdown();
    if (wsaInitialized_) {
        WSACleanup();
        wsaInitialized_ = false;
    }
}

void NetworkActivityMonitor::Shutdown() noexcept {
    {
        std::lock_guard<std::mutex> lock(rdnsMutex_);
        stopWorker_ = true;
    }
    rdnsCv_.notify_all();
    if (rdnsWorker_.joinable()) {
        rdnsWorker_.join();
    }
    workerStarted_ = false;
    hostStore_.Save();
}

void NetworkActivityMonitor::ClearLookupCache() {
    hostStore_.Clear();
    lastDnsCacheRefreshMs_ = 0;
}

size_t NetworkActivityMonitor::LookupCacheSize() const noexcept {
    return hostStore_.EntryCount();
}

void NetworkActivityMonitor::EnsureWorkerStarted() {
    if (workerStarted_) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(rdnsMutex_);
        stopWorker_ = false;
    }
    workerStarted_ = true;
    rdnsWorker_    = std::thread(&NetworkActivityMonitor::ReverseDnsWorkerLoop, this);
}

void NetworkActivityMonitor::ReverseDnsWorkerLoop() {
    // Keep reverse-DNS resolution low-priority so UI & telemetry never contend.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    for (;;) {
        std::wstring ip;
        {
            std::unique_lock<std::mutex> lock(rdnsMutex_);
            rdnsCv_.wait(lock, [this]() { return stopWorker_ || !pendingRdnsQueue_.empty(); });
            if (stopWorker_) {
                return;
            }
            ip = std::move(pendingRdnsQueue_.front());
            pendingRdnsQueue_.pop_front();
        }

        std::wstring resolved;
        ADDRINFOW    hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_flags  = AI_NUMERICHOST;
        ADDRINFOW* res  = nullptr;
        if (GetAddrInfoW(ip.c_str(), nullptr, &hints, &res) == 0 && res != nullptr) {
            wchar_t hostBuf[NI_MAXHOST]{};
            if (GetNameInfoW(res->ai_addr,
                             static_cast<DWORD>(res->ai_addrlen),
                             hostBuf,
                             NI_MAXHOST,
                             nullptr,
                             0,
                             NI_NAMEREQD) == 0) {
                resolved = hostBuf;
            }
            FreeAddrInfoW(res);
        }

        hostStore_.RecordReverseDns(ip, resolved, HostLookupStore::CurrentUnixSeconds());
        {
            std::lock_guard<std::mutex> lock(rdnsMutex_);
            pendingRdnsSet_.erase(ip);
        }
    }
}

void NetworkActivityMonitor::RefreshLocalDnsCache(uint64_t nowMs, uint64_t nowEpoch) {
    if (lastDnsCacheRefreshMs_ != 0 && (nowMs - lastDnsCacheRefreshMs_) < kLocalDnsRefreshMs) {
        return;
    }
    lastDnsCacheRefreshMs_ = nowMs;

    HMODULE dnsApi = LoadLibraryW(L"dnsapi.dll");
    if (dnsApi == nullptr) {
        return;
    }

    using DnsGetCacheFn = DWORD(WINAPI*)(RawDnsCacheEntry**);
    using DnsQueryFn    = LONG(WINAPI*)(PCWSTR, WORD, DWORD, PVOID, RawDnsRecordHeader**, PVOID*);
    using DnsFreeListFn = void(WINAPI*)(RawDnsRecordHeader*, DWORD);
    using DnsFreeFn     = void(WINAPI*)(PVOID, DWORD);

    DnsGetCacheFn pGetCache = nullptr;
    DnsQueryFn    pQuery    = nullptr;
    DnsFreeListFn pFreeList = nullptr;
    DnsFreeFn     pDnsFree  = nullptr;

    auto loadProc = [&](const char* name, auto& fn) {
        FARPROC raw = GetProcAddress(dnsApi, name);
        if (raw != nullptr) {
            std::memcpy(&fn, &raw, sizeof(fn));
        }
    };

    loadProc("DnsGetCacheDataTable", pGetCache);
    loadProc("DnsQuery_W", pQuery);
    loadProc("DnsRecordListFree", pFreeList);
    loadProc("DnsFree", pDnsFree);

    if (pGetCache == nullptr || pQuery == nullptr || pFreeList == nullptr || pDnsFree == nullptr) {
        FreeLibrary(dnsApi);
        return;
    }

    RawDnsCacheEntry* head = nullptr;
    (void)pGetCache(&head);
    if (head == nullptr) {
        FreeLibrary(dnsApi);
        return;
    }

    RawDnsCacheEntry* cur = head;
    while (cur != nullptr) {
        RawDnsCacheEntry* next = cur->pNext;
        if (cur->pszName != nullptr && (cur->wType == kDnsTypeA || cur->wType == kDnsTypeAaaa)) {
            const std::wstring domain(cur->pszName);
            RawDnsRecordHeader* recs = nullptr;
            if (pQuery(cur->pszName, cur->wType, kDnsQueryNoWire, nullptr, &recs, nullptr) == 0 &&
                recs != nullptr) {
                for (RawDnsRecordHeader* r = recs; r != nullptr; r = r->pNext) {
                    if (r->wType == kDnsTypeA) {
                        const std::wstring ip = FormatIpv4(r->data.ip4Addr);
                        if (!ip.empty() && !IsLocalOrUnspecifiedIp(ip)) {
                            hostStore_.RecordLocalDns(ip, domain, nowEpoch);
                        }
                    } else if (r->wType == kDnsTypeAaaa) {
                        const std::wstring ip = FormatIpv6(r->data.ip6Addr);
                        if (!ip.empty() && !IsLocalOrUnspecifiedIp(ip)) {
                            hostStore_.RecordLocalDns(ip, domain, nowEpoch);
                        }
                    }
                }
                pFreeList(recs, 1); // DnsFreeRecordList
            }
        }
        if (cur->pszName != nullptr) {
            pDnsFree(cur->pszName, 0); // DnsFreeFlat
        }
        pDnsFree(cur, 0); // DnsFreeFlat
        cur = next;
    }

    FreeLibrary(dnsApi);
}

void NetworkActivityMonitor::RefreshVisibleWindowPids() {
    visibleWindowPids_.clear();
    EnumWindows(&EnumVisibleWindowsProc, reinterpret_cast<LPARAM>(&visibleWindowPids_));
}

bool NetworkActivityMonitor::QueryForegroundBrowserTab(std::wstring& outBrowserExeLower,
                                                       std::wstring& outSiteLabel) {
    outBrowserExeLower.clear();
    outSiteLabel.clear();

    HWND fg = GetForegroundWindow();
    if (fg == nullptr || !IsWindow(fg)) {
        return false;
    }

    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid == 0) {
        return false;
    }

    const std::wstring exeName = ResolveProcessName(static_cast<uint32_t>(fgPid));
    if (ClassifyProcess(exeName, true) != model::ProcessCategory::Browser) {
        return false;
    }

    wchar_t titleBuf[512]{};
    const int len = GetWindowTextW(fg, titleBuf, static_cast<int>(std::size(titleBuf)));
    if (len <= 0) {
        return false;
    }

    const std::wstring siteLabel =
        HostLookupStore::ExtractSiteLabelFromBrowserTitle(std::wstring(titleBuf, static_cast<size_t>(len)));
    if (siteLabel.empty()) {
        return false;
    }

    outBrowserExeLower = ToLowerCopy(exeName);
    outSiteLabel       = siteLabel;
    return true;
}

std::wstring NetworkActivityMonitor::ResolveProcessName(uint32_t pid) {
    if (pid == 0) {
        return L"System Idle";
    }
    if (pid == 4) {
        return L"System";
    }

    auto it = pidNameCache_.find(pid);
    if (it != pidNameCache_.end()) {
        return it->second;
    }

    std::wstring name;
    HANDLE       proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (proc != nullptr) {
        wchar_t pathBuf[MAX_PATH * 2]{};
        DWORD   len = static_cast<DWORD>(std::size(pathBuf));
        if (QueryFullProcessImageNameW(proc, 0, pathBuf, &len) != FALSE && len > 0) {
            name = BaseNameFromPath(std::wstring(pathBuf, len));
        }
        CloseHandle(proc);
    }

    if (name.empty()) {
        name = L"PID " + std::to_wstring(pid);
    }

    if (pidNameCache_.size() > 512) {
        pidNameCache_.clear();
    }
    pidNameCache_[pid] = name;
    return name;
}

void NetworkActivityMonitor::EnqueueReverseDns(const std::wstring& ip) {
    if (ip.empty() || IsLocalOrUnspecifiedIp(ip)) {
        return;
    }
    EnsureWorkerStarted();
    {
        std::lock_guard<std::mutex> lock(rdnsMutex_);
        if (pendingRdnsSet_.count(ip) != 0 || pendingRdnsQueue_.size() >= kMaxPendingRdns) {
            return;
        }
        pendingRdnsSet_.insert(ip);
        pendingRdnsQueue_.push_back(ip);
    }
    rdnsCv_.notify_one();
}

HostResolution NetworkActivityMonitor::ResolveRemoteHost(const std::wstring& ip,
                                                         uint64_t            nowEpoch) {
    if (ip.empty()) {
        return {};
    }
    if (hostStore_.NeedsReverseDns(ip, nowEpoch)) {
        EnqueueReverseDns(ip);
    }
    return hostStore_.ResolveDetailed(ip);
}

void NetworkActivityMonitor::CollectTcp4(std::vector<model::ConnectionEntry>& out,
                                         uint64_t                             nowEpoch) {
    DWORD size = 0;
    if (GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) !=
            ERROR_INSUFFICIENT_BUFFER ||
        size == 0) {
        return;
    }

    tableScratch_.resize(size + 512);
    DWORD bufSize = static_cast<DWORD>(tableScratch_.size());
    if (GetExtendedTcpTable(
            tableScratch_.data(), &bufSize, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) != NO_ERROR) {
        return;
    }

    const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(tableScratch_.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto& row = table->table[i];
        if (row.dwState != MIB_TCP_STATE_ESTAB && row.dwState != MIB_TCP_STATE_SYN_SENT &&
            row.dwState != MIB_TCP_STATE_SYN_RCVD && row.dwState != MIB_TCP_STATE_CLOSE_WAIT) {
            continue;
        }

        const std::wstring remoteIp = FormatIpv4(row.dwRemoteAddr);
        if (remoteIp.empty() || IsLocalOrUnspecifiedIp(remoteIp)) {
            continue;
        }

        const uint16_t localPort  = ntohs(static_cast<u_short>(row.dwLocalPort));
        const uint16_t remotePort = ntohs(static_cast<u_short>(row.dwRemotePort));

        const HostResolution res = ResolveRemoteHost(remoteIp, nowEpoch);
        model::ConnectionEntry entry{};
        entry.pid              = static_cast<uint32_t>(row.dwOwningPid);
        entry.processName      = ResolveProcessName(entry.pid);
        entry.category         = ClassifyProcess(entry.processName, visibleWindowPids_.count(entry.pid) != 0);
        entry.protocol         = model::NetworkProtocol::Tcp;
        entry.direction        = InferDirection(localPort, remotePort, row.dwState);
        entry.remoteIp         = remoteIp;
        entry.remoteHost       = res.displayName;
        entry.isHostRecognized = res.isRecognized;
        entry.hostConfidence   = static_cast<uint8_t>(res.source);
        entry.localPort        = localPort;
        entry.remotePort       = remotePort;
        out.push_back(std::move(entry));
    }
}

void NetworkActivityMonitor::CollectTcp6(std::vector<model::ConnectionEntry>& out,
                                         uint64_t                             nowEpoch) {
    DWORD size = 0;
    if (GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0) !=
            ERROR_INSUFFICIENT_BUFFER ||
        size == 0) {
        return;
    }

    tableScratch_.resize(size + 512);
    DWORD bufSize = static_cast<DWORD>(tableScratch_.size());
    if (GetExtendedTcpTable(
            tableScratch_.data(), &bufSize, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0) != NO_ERROR) {
        return;
    }

    const auto* table = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(tableScratch_.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto& row = table->table[i];
        if (row.dwState != MIB_TCP_STATE_ESTAB && row.dwState != MIB_TCP_STATE_SYN_SENT &&
            row.dwState != MIB_TCP_STATE_SYN_RCVD && row.dwState != MIB_TCP_STATE_CLOSE_WAIT) {
            continue;
        }

        const std::wstring remoteIp = FormatIpv6(row.ucRemoteAddr);
        if (remoteIp.empty() || IsLocalOrUnspecifiedIp(remoteIp)) {
            continue;
        }

        const uint16_t localPort  = ntohs(static_cast<u_short>(row.dwLocalPort));
        const uint16_t remotePort = ntohs(static_cast<u_short>(row.dwRemotePort));

        const HostResolution res = ResolveRemoteHost(remoteIp, nowEpoch);
        model::ConnectionEntry entry{};
        entry.pid              = static_cast<uint32_t>(row.dwOwningPid);
        entry.processName      = ResolveProcessName(entry.pid);
        entry.category         = ClassifyProcess(entry.processName, visibleWindowPids_.count(entry.pid) != 0);
        entry.protocol         = model::NetworkProtocol::Tcp;
        entry.direction        = InferDirection(localPort, remotePort, row.dwState);
        entry.remoteIp         = remoteIp;
        entry.remoteHost       = res.displayName;
        entry.isHostRecognized = res.isRecognized;
        entry.hostConfidence   = static_cast<uint8_t>(res.source);
        entry.localPort        = localPort;
        entry.remotePort       = remotePort;
        out.push_back(std::move(entry));
    }
}

void NetworkActivityMonitor::CollectUdp4(std::vector<model::ConnectionEntry>& out,
                                         uint64_t /*nowEpoch*/) {
    DWORD size = 0;
    if (GetExtendedUdpTable(nullptr, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) !=
            ERROR_INSUFFICIENT_BUFFER ||
        size == 0) {
        return;
    }

    tableScratch_.resize(size + 512);
    DWORD bufSize = static_cast<DWORD>(tableScratch_.size());
    if (GetExtendedUdpTable(
            tableScratch_.data(), &bufSize, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) != NO_ERROR) {
        return;
    }

    // Track unique active UDP endpoints per PID (e.g., QUIC/HTTP3 browsers, DNS, VoIP)
    std::unordered_set<uint32_t> seenUdpPids;
    for (const auto& e : out) {
        seenUdpPids.insert(e.pid);
    }

    const auto* table = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(tableScratch_.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto&    row       = table->table[i];
        const uint32_t pid       = static_cast<uint32_t>(row.dwOwningPid);
        const uint16_t localPort = ntohs(static_cast<u_short>(row.dwLocalPort));
        if (pid == 0 || localPort == 0) {
            continue;
        }
        // Only add a UDP summary row for apps not already listed via TCP, or for QUIC/DNS ports
        if (seenUdpPids.count(pid) != 0 && localPort != 443 && localPort != 53 && localPort != 5353) {
            continue;
        }
        seenUdpPids.insert(pid);

        model::ConnectionEntry entry{};
        entry.pid         = pid;
        entry.processName = ResolveProcessName(pid);
        entry.category    = ClassifyProcess(entry.processName, visibleWindowPids_.count(pid) != 0);
        entry.protocol    = model::NetworkProtocol::Udp;
        entry.direction   = (localPort < 1024 || localPort == 5353)
                                ? model::NetworkDirection::Inbound
                                : model::NetworkDirection::Outbound;
        entry.remoteIp         = L"*";
        entry.remoteHost       = (localPort == 5353) ? L"mDNS (Local)" : L"UDP Socket";
        entry.isHostRecognized = false;
        entry.hostConfidence   = 0;
        entry.localPort        = localPort;
        entry.remotePort  = 0;
        out.push_back(std::move(entry));
    }
}

void NetworkActivityMonitor::CollectUdp6(std::vector<model::ConnectionEntry>& /*out*/, uint64_t /*nowMs*/) {
    // IPv4 UDP + TCPv4/TCPv6 already cover active endpoints without duplicating wildcard sockets.
}

const model::NetworkActivitySnapshot& NetworkActivityMonitor::Poll() {
    const uint64_t nowMs    = GetTickCount64();
    const uint64_t nowEpoch = HostLookupStore::CurrentUnixSeconds();

    RefreshVisibleWindowPids();
    RefreshLocalDnsCache(nowMs, nowEpoch);

    std::wstring fgBrowserLower;
    std::wstring fgSiteLabel;
    const bool   hasFgBrowser = QueryForegroundBrowserTab(fgBrowserLower, fgSiteLabel);

    std::vector<model::ConnectionEntry> conns;
    conns.reserve(64);
    CollectTcp4(conns, nowEpoch);
    CollectTcp6(conns, nowEpoch);
    CollectUdp4(conns, nowEpoch);
    CollectUdp6(conns, nowEpoch);

    std::unordered_set<std::wstring> nextKeys;
    nextKeys.reserve(conns.size());
    const bool hasBaseline = !prevConnKeys_.empty();
    for (auto& c : conns) {
        const std::wstring key = MakeConnKey(c);
        c.isNew                = hasBaseline && (prevConnKeys_.count(key) == 0);
        nextKeys.insert(key);

        // Learn IP -> site label strictly on newly opened public TCP sockets of the active foreground browser
        if (hasFgBrowser && c.isNew && c.protocol == model::NetworkProtocol::Tcp &&
            ToLowerCopy(c.processName) == fgBrowserLower && !IsLocalOrUnspecifiedIp(c.remoteIp)) {
            hostStore_.RecordBrowserTab(c.remoteIp, fgSiteLabel, nowEpoch);
            const HostResolution updated = hostStore_.ResolveDetailed(c.remoteIp);
            c.remoteHost                 = updated.displayName;
            c.isHostRecognized           = updated.isRecognized;
            c.hostConfidence             = static_cast<uint8_t>(updated.source);
        }
    }
    prevConnKeys_ = std::move(nextKeys);
    hostStore_.SaveIfDirty(nowMs);

    // Sort connections: recognized domains first, newly active first, TCP before UDP, then process name
    std::sort(conns.begin(),
              conns.end(),
              [](const model::ConnectionEntry& a, const model::ConnectionEntry& b) {
                  if (a.isHostRecognized != b.isHostRecognized) {
                      return a.isHostRecognized > b.isHostRecognized;
                  }
                  if (a.isNew != b.isNew) {
                      return a.isNew > b.isNew;
                  }
                  if (a.protocol != b.protocol) {
                      return static_cast<int>(a.protocol) < static_cast<int>(b.protocol);
                  }
                  if (a.processName != b.processName) {
                      return a.processName < b.processName;
                  }
                  return a.remoteHost < b.remoteHost;
              });

    snapshot_.apps               = AggregateByApp(conns, model::ActivityFilter::All);
    snapshot_.connections        = std::move(conns);
    snapshot_.hasPerAppByteRates = false;
    snapshot_.capturedAtMs       = nowMs;
    return snapshot_;
}

const model::NetworkActivitySnapshot& NetworkActivityMonitor::LatestSnapshot() const noexcept {
    return snapshot_;
}

model::ProcessCategory NetworkActivityMonitor::ClassifyProcess(const std::wstring& exeName,
                                                               bool hasVisibleWindow) noexcept {
    const std::wstring lower = ToLowerCopy(exeName);

    static constexpr const wchar_t* kBrowsers[] = {
        L"chrome.exe",   L"msedge.exe",    L"firefox.exe",  L"brave.exe",
        L"opera.exe",    L"opera_gx.exe",  L"vivaldi.exe",  L"arc.exe",
        L"waterfox.exe", L"librewolf.exe", L"tor.exe",      L"iexplore.exe"};
    for (const wchar_t* browser : kBrowsers) {
        if (lower == browser) {
            return model::ProcessCategory::Browser;
        }
    }

    static constexpr const wchar_t* kBackgroundServices[] = {
        L"system",          L"svchost.exe",        L"onedrive.exe",
        L"searchhost.exe",  L"searchapp.exe",      L"widgetservice.exe",
        L"widgets.exe",     L"backgroundtaskhost.exe", L"runtimebroker.exe",
        L"msmpeng.exe",     L"tiworker.exe",       L"wuauclt.exe",
        L"usocoreworker.exe", L"deliveryoptimization", L"googleupdate.exe",
        L"microsoftedgeupdate.exe", L"dropboxupdate.exe", L"steamwebhelper.exe"};
    for (const wchar_t* bg : kBackgroundServices) {
        if (lower == bg) {
            return model::ProcessCategory::Background;
        }
    }

    return hasVisibleWindow ? model::ProcessCategory::App : model::ProcessCategory::Background;
}

model::NetworkDirection NetworkActivityMonitor::InferDirection(uint16_t localPort,
                                                               uint16_t remotePort,
                                                               uint32_t tcpState) noexcept {
    if (tcpState == MIB_TCP_STATE_SYN_SENT) {
        return model::NetworkDirection::Outbound;
    }
    if (tcpState == MIB_TCP_STATE_SYN_RCVD) {
        return model::NetworkDirection::Inbound;
    }

    const bool remoteKnown = IsWellKnownServicePort(remotePort);
    const bool localKnown  = IsWellKnownServicePort(localPort);
    if (remoteKnown && !localKnown) {
        return model::NetworkDirection::Outbound;
    }
    if (localKnown && !remoteKnown) {
        return model::NetworkDirection::Inbound;
    }
    // Ephemeral local port (>= 49152) talking to lower remote port is standard outbound client traffic.
    if (localPort >= 49152 && remotePort < 49152) {
        return model::NetworkDirection::Outbound;
    }
    if (remotePort >= 49152 && localPort < 49152) {
        return model::NetworkDirection::Inbound;
    }
    return model::NetworkDirection::Outbound;
}

bool NetworkActivityMonitor::IsLocalOrUnspecifiedIp(const std::wstring& ip) noexcept {
    if (ip.empty() || ip == L"0.0.0.0" || ip == L"::" || ip == L"::1" || ip == L"127.0.0.1") {
        return true;
    }
    // 127.x.x.x loopback block
    if (ip.rfind(L"127.", 0) == 0) {
        return true;
    }
    return false;
}

std::wstring NetworkActivityMonitor::FormatPortTag(uint16_t port, model::NetworkProtocol protocol) {
    if (port == 0) {
        return (protocol == model::NetworkProtocol::Udp) ? L"UDP" : L"TCP";
    }
    switch (port) {
        case 443:
            return (protocol == model::NetworkProtocol::Udp) ? L"443/QUIC" : L"443/HTTPS";
        case 80:
            return L"80/HTTP";
        case 53:
            return L"53/DNS";
        case 22:
            return L"22/SSH";
        case 3389:
            return L"3389/RDP";
        default:
            return std::to_wstring(port);
    }
}

std::wstring NetworkActivityMonitor::FormatBrowserName(const std::wstring& exeName) {
    const std::wstring lower = ToLowerCopy(exeName);
    if (lower == L"chrome.exe") return L"Chrome";
    if (lower == L"msedge.exe") return L"Edge";
    if (lower == L"firefox.exe") return L"Firefox";
    if (lower == L"brave.exe") return L"Brave";
    if (lower == L"opera.exe") return L"Opera";
    if (lower == L"opera_gx.exe") return L"Opera GX";
    if (lower == L"vivaldi.exe") return L"Vivaldi";
    if (lower == L"arc.exe") return L"Arc";
    if (lower == L"waterfox.exe") return L"Waterfox";
    if (lower == L"librewolf.exe") return L"LibreWolf";
    if (lower == L"tor.exe") return L"Tor";
    if (lower == L"iexplore.exe") return L"IE";

    // Strip trailing ".exe" for cleaner app badges
    if (exeName.size() > 4 && ToLowerCopy(exeName.substr(exeName.size() - 4)) == L".exe") {
        return exeName.substr(0, exeName.size() - 4);
    }
    return exeName;
}

std::vector<model::ConnectionEntry> NetworkActivityMonitor::FilterConnections(
    const std::vector<model::ConnectionEntry>& connections,
    model::ActivityFilter                      filter) {
    if (filter == model::ActivityFilter::All) {
        return connections;
    }

    std::vector<model::ConnectionEntry> filtered;
    filtered.reserve(connections.size());
    for (const auto& c : connections) {
        if (filter == model::ActivityFilter::BrowserDomains &&
            c.category == model::ProcessCategory::Browser) {
            filtered.push_back(c);
        } else if (filter == model::ActivityFilter::Apps &&
                   c.category == model::ProcessCategory::App) {
            filtered.push_back(c);
        } else if (filter == model::ActivityFilter::Background &&
                   c.category == model::ProcessCategory::Background) {
            filtered.push_back(c);
        }
    }
    return filtered;
}

std::vector<model::AppNetworkSummary> NetworkActivityMonitor::AggregateByApp(
    const std::vector<model::ConnectionEntry>& connections,
    model::ActivityFilter                      filter) {
    const auto filtered = FilterConnections(connections, filter);

    std::unordered_map<std::wstring, size_t> nameToIdx;
    std::vector<model::AppNetworkSummary>    apps;
    apps.reserve(24);

    for (const auto& c : filtered) {
        const std::wstring key = ToLowerCopy(c.processName);
        auto               it  = nameToIdx.find(key);
        if (it == nameToIdx.end()) {
            model::AppNetworkSummary summary{};
            summary.pid         = c.pid;
            summary.processName = c.processName;
            summary.category    = c.category;
            nameToIdx[key]      = apps.size();
            apps.push_back(std::move(summary));
            it = nameToIdx.find(key);
        }

        auto& summary = apps[it->second];
        ++summary.activeConnections;
        if (c.direction == model::NetworkDirection::Outbound) {
            ++summary.outboundCount;
        } else {
            ++summary.inboundCount;
        }
        summary.downloadBps += c.downloadBps;
        summary.uploadBps += c.uploadBps;
        if (c.isNew) {
            summary.hasRecentActivity = true;
        }

        const std::wstring& host = !c.remoteHost.empty() ? c.remoteHost : c.remoteIp;
        if (!host.empty() && host != L"*") {
            if (c.isHostRecognized) {
                ++summary.recognizedCount;
                if (summary.recognizedHosts.size() < kMaxTopHostsPerApp &&
                    std::find(summary.recognizedHosts.begin(), summary.recognizedHosts.end(), host) ==
                        summary.recognizedHosts.end()) {
                    summary.recognizedHosts.push_back(host);
                }
            } else {
                ++summary.unrecognizedCount;
                if (summary.unrecognizedHosts.size() < kMaxTopHostsPerApp &&
                    std::find(summary.unrecognizedHosts.begin(),
                              summary.unrecognizedHosts.end(),
                              host) == summary.unrecognizedHosts.end()) {
                    summary.unrecognizedHosts.push_back(host);
                }
            }
            if (summary.topHosts.size() < kMaxTopHostsPerApp &&
                std::find(summary.topHosts.begin(), summary.topHosts.end(), host) ==
                    summary.topHosts.end()) {
                summary.topHosts.push_back(host);
            }
        }
    }

    // Prefer recognized hosts ahead of unrecognized in topHosts
    for (auto& summary : apps) {
        if (!summary.recognizedHosts.empty()) {
            std::vector<std::wstring> ordered = summary.recognizedHosts;
            for (const auto& u : summary.unrecognizedHosts) {
                if (ordered.size() >= kMaxTopHostsPerApp) {
                    break;
                }
                if (std::find(ordered.begin(), ordered.end(), u) == ordered.end()) {
                    ordered.push_back(u);
                }
            }
            summary.topHosts = std::move(ordered);
        }
    }

    // Sort: recent activity or higher byte rates first, then highest active connections, then name
    std::sort(apps.begin(),
              apps.end(),
              [](const model::AppNetworkSummary& a, const model::AppNetworkSummary& b) {
                  const double rateA = a.downloadBps + a.uploadBps;
                  const double rateB = b.downloadBps + b.uploadBps;
                  if (rateA != rateB) {
                      return rateA > rateB;
                  }
                  if (a.hasRecentActivity != b.hasRecentActivity) {
                      return a.hasRecentActivity > b.hasRecentActivity;
                  }
                  if (a.activeConnections != b.activeConnections) {
                      return a.activeConnections > b.activeConnections;
                  }
                  return a.processName < b.processName;
              });

    return apps;
}

std::vector<model::DomainActivityEntry> NetworkActivityMonitor::AggregateByDomain(
    const std::vector<model::ConnectionEntry>& connections,
    model::ActivityFilter                      filter) {
    const auto filtered = FilterConnections(connections, filter);

    std::unordered_map<std::wstring, size_t> keyToIdx;
    std::vector<model::DomainActivityEntry>  domains;
    domains.reserve(filtered.size());

    for (const auto& c : filtered) {
        const std::wstring host = !c.remoteHost.empty() ? c.remoteHost : c.remoteIp;
        if (host.empty() || host == L"*") {
            continue;
        }
        const std::wstring procLower = ToLowerCopy(c.processName);
        const std::wstring key       = ToLowerCopy(host) + L"|" + procLower + L"|" +
                                       (c.isHostRecognized ? L"1" : L"0");

        auto it = keyToIdx.find(key);
        if (it == keyToIdx.end()) {
            model::DomainActivityEntry entry{};
            entry.domain            = host;
            entry.processName       = c.processName;
            entry.browserName       = FormatBrowserName(c.processName);
            entry.category          = c.category;
            entry.protocol          = c.protocol;
            entry.direction         = c.direction;
            entry.remotePort        = c.remotePort;
            entry.isRecognized      = c.isHostRecognized;
            entry.hostConfidence    = c.hostConfidence;
            entry.hasRecentActivity = c.isNew;
            entry.connectionCount   = 1;
            keyToIdx[key]           = domains.size();
            domains.push_back(std::move(entry));
        } else {
            auto& entry = domains[it->second];
            ++entry.connectionCount;
            if (c.isNew) {
                entry.hasRecentActivity = true;
            }
            if (c.hostConfidence > entry.hostConfidence) {
                entry.hostConfidence = c.hostConfidence;
            }
            if (c.remotePort == 443) {
                entry.remotePort = 443;
            }
        }
    }

    // Prioritized ordering:
    // 1. Recognized domains strictly before Unrecognized domains/IPs
    // 2. Browsers ahead of non-browsers
    // 3. Recently active (new sockets) first
    // 4. Higher confidence (LocalDns > BrowserTab > ReverseDns)
    // 5. Higher active connection count
    // 6. Alphabetical domain, then browser name
    std::sort(domains.begin(),
              domains.end(),
              [](const model::DomainActivityEntry& a, const model::DomainActivityEntry& b) {
                  if (a.isRecognized != b.isRecognized) {
                      return a.isRecognized > b.isRecognized;
                  }
                  const bool aBrowser = (a.category == model::ProcessCategory::Browser);
                  const bool bBrowser = (b.category == model::ProcessCategory::Browser);
                  if (aBrowser != bBrowser) {
                      return aBrowser > bBrowser;
                  }
                  if (a.hasRecentActivity != b.hasRecentActivity) {
                      return a.hasRecentActivity > b.hasRecentActivity;
                  }
                  if (a.hostConfidence != b.hostConfidence) {
                      return a.hostConfidence > b.hostConfidence;
                  }
                  if (a.connectionCount != b.connectionCount) {
                      return a.connectionCount > b.connectionCount;
                  }
                  if (a.domain != b.domain) {
                      return a.domain < b.domain;
                  }
                  return a.browserName < b.browserName;
              });

    return domains;
}

} // namespace netspeed::telemetry
