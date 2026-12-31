#include "netspeed/telemetry/HostLookupStore.h"

#include "netspeed/core/Platform.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <fstream>
#include <sstream>

namespace netspeed::telemetry {

namespace {

std::wstring TrimWhitespace(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && std::iswspace(s[start]) != 0) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::iswspace(s[end - 1]) != 0) {
        --end;
    }
    return s.substr(start, end - start);
}

std::wstring ToLowerCopy(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& ch : out) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return out;
}

bool EndsWithCaseInsensitive(const std::wstring& text, const std::wstring& suffix) {
    if (suffix.size() > text.size()) {
        return false;
    }
    const size_t offset = text.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (std::towlower(text[offset + i]) != std::towlower(suffix[i])) {
            return false;
        }
    }
    return true;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed =
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string EscapeField(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        if (ch == '\\') {
            out += "\\\\";
        } else if (ch == '\t') {
            out += "\\t";
        } else if (ch == '\n') {
            out += "\\n";
        } else if (ch == '\r') {
            out += "\\r";
        } else if (ch == '|') {
            out += "\\p";
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

std::string UnescapeField(const std::string& esc) {
    std::string out;
    out.reserve(esc.size());
    for (size_t i = 0; i < esc.size(); ++i) {
        if (esc[i] == '\\' && i + 1 < esc.size()) {
            const char next = esc[++i];
            if (next == 't') {
                out.push_back('\t');
            } else if (next == 'n') {
                out.push_back('\n');
            } else if (next == 'r') {
                out.push_back('\r');
            } else if (next == 'p') {
                out.push_back('|');
            } else if (next == '\\') {
                out.push_back('\\');
            } else {
                out.push_back(next);
            }
        } else {
            out.push_back(esc[i]);
        }
    }
    return out;
}

std::vector<std::string> SplitChar(const std::string& s, char delim) {
    std::vector<std::string> parts;
    size_t                   start = 0;
    while (start <= s.size()) {
        const size_t pos = s.find(delim, start);
        if (pos == std::string::npos) {
            parts.push_back(s.substr(start));
            break;
        }
        parts.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

bool EnsureParentDirectory(const std::wstring& filePath) {
    const size_t slash = filePath.find_last_of(L"\\/");
    if (slash == std::wstring::npos || slash == 0) {
        return true;
    }
    const std::wstring dir = filePath.substr(0, slash);
    if (CreateDirectoryW(dir.c_str(), nullptr) != 0) {
        return true;
    }
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

bool ParseIpv4Octets(const std::wstring& ip, unsigned int octets[4]) noexcept {
    unsigned int a = 0, b = 0, c = 0, d = 0;
    wchar_t      extra = L'\0';
    if (std::swscanf(ip.c_str(), L"%u.%u.%u.%u%lc", &a, &b, &c, &d, &extra) == 4 && a <= 255 &&
        b <= 255 && c <= 255 && d <= 255) {
        octets[0] = a;
        octets[1] = b;
        octets[2] = c;
        octets[3] = d;
        return true;
    }
    return false;
}

std::wstring RemoveZeroWidthChars(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        // Strip Edge's U+200B zero-width space and BOM/zero-width joiners
        if (ch == L'\u200B' || ch == L'\u200C' || ch == L'\u200D' || ch == L'\uFEFF') {
            continue;
        }
        out.push_back(ch);
    }
    return out;
}

} // namespace

HostLookupStore::HostLookupStore(std::wstring filePath)
    : filePath_(filePath.empty() ? DefaultStoragePath() : std::move(filePath)) {}

uint64_t HostLookupStore::CurrentUnixSeconds() noexcept {
    const auto now = std::chrono::system_clock::now();
    const auto sec = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    return (sec > 0) ? static_cast<uint64_t>(sec) : 0;
}

std::wstring HostLookupStore::DefaultStoragePath() {
    wchar_t      envBuf[MAX_PATH * 2]{};
    const DWORD  len = GetEnvironmentVariableW(L"LOCALAPPDATA", envBuf, static_cast<DWORD>(std::size(envBuf)));
    if (len > 0 && len < std::size(envBuf)) {
        return std::wstring(envBuf, len) + L"\\NetSpeedTaskbar\\host_lookup.tsv";
    }
    return L"host_lookup.tsv";
}

bool HostLookupStore::Load() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
    dirty_ = false;

    if (filePath_.empty()) {
        return false;
    }

    const std::string pathUtf8 = WideToUtf8(filePath_);
    std::ifstream     in(pathUtf8, std::ios::binary);
    if (!in.is_open()) {
        return true; // Missing file on first launch is normal
    }

    const uint64_t nowEpoch = CurrentUnixSeconds();
    std::string    line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }

        const auto cols = SplitChar(line, '\t');
        if (cols.size() < 7) {
            continue;
        }

        HostLookupEntry e{};
        e.ip          = Utf8ToWide(UnescapeField(cols[0]));
        e.source      = static_cast<HostSource>(std::atoi(cols[1].c_str()));
        e.exactDomain = Utf8ToWide(UnescapeField(cols[2]));
        if (!cols[3].empty()) {
            for (const auto& tok : SplitChar(cols[3], '|')) {
                const std::wstring lbl = Utf8ToWide(UnescapeField(tok));
                if (!lbl.empty()) {
                    e.tabLabels.push_back(lbl);
                }
            }
        }
        e.reverseDns = Utf8ToWide(UnescapeField(cols[4]));
        try {
            e.lastSeenEpoch = std::stoull(cols[5]);
        } catch (...) {
            e.lastSeenEpoch = nowEpoch;
        }
        e.isSharedCdn = (cols[6] == "1");

        if (!e.ip.empty()) {
            entries_[e.ip] = std::move(e);
        }
    }

    PruneLocked(nowEpoch);
    return true;
}

bool HostLookupStore::Save() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (filePath_.empty()) {
        return false;
    }

    PruneLocked(CurrentUnixSeconds());
    if (!EnsureParentDirectory(filePath_)) {
        return false;
    }

    const std::string pathUtf8 = WideToUtf8(filePath_);
    std::ofstream     out(pathUtf8, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }

    for (const auto& kv : entries_) {
        const auto& e = kv.second;
        std::string tabsJoined;
        for (size_t i = 0; i < e.tabLabels.size(); ++i) {
            if (i > 0) {
                tabsJoined.push_back('|');
            }
            tabsJoined += EscapeField(WideToUtf8(e.tabLabels[i]));
        }

        out << EscapeField(WideToUtf8(e.ip)) << '\t'
            << static_cast<int>(e.source) << '\t'
            << EscapeField(WideToUtf8(e.exactDomain)) << '\t'
            << tabsJoined << '\t'
            << EscapeField(WideToUtf8(e.reverseDns)) << '\t'
            << e.lastSeenEpoch << '\t'
            << (e.isSharedCdn ? '1' : '0') << '\n';
    }

    out.flush();
    if (out.good()) {
        dirty_          = false;
        lastSaveTickMs_ = GetTickCount64();
        return true;
    }
    return false;
}

bool HostLookupStore::SaveIfDirty(uint64_t nowMs) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!dirty_) {
            return true;
        }
        if (lastSaveTickMs_ != 0 && nowMs >= lastSaveTickMs_ &&
            (nowMs - lastSaveTickMs_) < kSaveThrottleMs) {
            return true;
        }
    }
    return Save();
}

void HostLookupStore::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
    dirty_ = false;
    if (!filePath_.empty()) {
        DeleteFileW(filePath_.c_str());
    }
}

void HostLookupStore::RecordLocalDns(const std::wstring& ip,
                                     const std::wstring& domain,
                                     uint64_t            nowEpoch) {
    const std::wstring cleanDom = TrimWhitespace(domain);
    if (ip.empty() || cleanDom.empty()) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auto&                       e = entries_[ip];
    e.ip                          = ip;
    if (e.exactDomain != cleanDom || e.source != HostSource::LocalDns) {
        e.exactDomain = cleanDom;
        e.source      = HostSource::LocalDns;
        dirty_        = true;
    }
    e.lastSeenEpoch = nowEpoch;
}

void HostLookupStore::RecordBrowserTab(const std::wstring& ip,
                                       const std::wstring& tabLabel,
                                       uint64_t            nowEpoch) {
    const std::wstring cleanLbl = TrimWhitespace(tabLabel);
    if (ip.empty() || cleanLbl.empty()) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auto&                       e = entries_[ip];
    e.ip                          = ip;
    e.lastSeenEpoch               = nowEpoch;

    // Exact DNS domain already known: never overwrite with heuristic browser-tab label.
    if (!e.exactDomain.empty()) {
        return;
    }

    // Check if this label is already recorded (case-insensitive)
    const std::wstring lowerNew = ToLowerCopy(cleanLbl);
    for (const auto& existing : e.tabLabels) {
        if (ToLowerCopy(existing) == lowerNew) {
            return;
        }
    }

    if (e.tabLabels.size() + 1 >= kSharedCdnTabLimit) {
        e.isSharedCdn = true;
        if (e.tabLabels.size() < kSharedCdnTabLimit) {
            e.tabLabels.push_back(cleanLbl);
        }
    } else {
        e.tabLabels.push_back(cleanLbl);
    }

    if (static_cast<int>(e.source) < static_cast<int>(HostSource::BrowserTab)) {
        e.source = HostSource::BrowserTab;
    }
    dirty_ = true;
}

void HostLookupStore::RecordReverseDns(const std::wstring& ip,
                                       const std::wstring& ptrHost,
                                       uint64_t            nowEpoch) {
    if (ip.empty()) {
        return;
    }

    const std::wstring cleanPtr = TrimWhitespace(ptrHost);
    std::lock_guard<std::mutex> lock(mutex_);
    auto&                       e = entries_[ip];
    e.ip                          = ip;
    e.lastSeenEpoch               = nowEpoch;
    if (!cleanPtr.empty() && e.reverseDns != cleanPtr) {
        e.reverseDns = cleanPtr;
        if (e.source == HostSource::Unknown) {
            e.source = HostSource::ReverseDns;
        }
        dirty_ = true;
    }
}

std::wstring HostLookupStore::Resolve(const std::wstring& ip) const {
    if (ip.empty()) {
        return {};
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto                        it = entries_.find(ip);
        if (it != entries_.end()) {
            const std::wstring resolved = ResolveEntry(it->second);
            if (!resolved.empty()) {
                return resolved;
            }
        }
    }

    const std::wstring provider = InferProviderFromIp(ip);
    return provider.empty() ? ip : provider;
}

bool HostLookupStore::IsGenericInfrastructureLabel(const std::wstring& label) noexcept {
    if (label.empty()) {
        return true;
    }
    static constexpr const wchar_t* kGenericLabels[] = {
        L"Cloudflare CDN",
        L"AWS CloudFront",
        L"AWS Cloud",
        L"Akamai CDN",
        L"Fastly CDN",
        L"Microsoft / Azure",
        L"Google (1e100.net)",
        L"Google",
        L"Meta / Facebook",
        L"Discord / Cloudflare"};
    for (const wchar_t* g : kGenericLabels) {
        if (label == g) {
            return true;
        }
    }
    return false;
}

HostResolution HostLookupStore::ResolveDetailed(const std::wstring& ip) const {
    if (ip.empty()) {
        return {};
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto                        it = entries_.find(ip);
        if (it != entries_.end()) {
            return ResolveEntryDetailed(it->second);
        }
    }

    const std::wstring provider = InferProviderFromIp(ip);
    if (!provider.empty()) {
        // Generic CIDR provider without exact DNS or learned site -> unrecognized domain
        return {ip + L" (" + provider + L")", HostSource::Unknown, false};
    }
    return {ip, HostSource::Unknown, false};
}

HostResolution HostLookupStore::ResolveEntryDetailed(const HostLookupEntry& e) {
    // 1. Exact local DNS domain -> Recognized (highest confidence)
    if (!e.exactDomain.empty()) {
        return {e.exactDomain, HostSource::LocalDns, true};
    }

    // 2. Learned foreground browser-tab site label (when not a shared multi-site CDN) -> Recognized
    if (!e.isSharedCdn && !e.tabLabels.empty()) {
        std::wstring joined = e.tabLabels[0];
        if (e.tabLabels.size() >= 2) {
            joined += L", " + e.tabLabels[1];
        }
        return {joined, HostSource::BrowserTab, true};
    }

    // 3. Cleaned reverse-DNS hostname: specific domain -> Recognized; generic CDN/cloud -> Unrecognized
    if (!e.reverseDns.empty()) {
        const std::wstring cleaned = CleanReverseDnsHostname(e.reverseDns);
        if (!cleaned.empty()) {
            if (!e.isSharedCdn && !IsGenericInfrastructureLabel(cleaned) && cleaned != e.ip) {
                return {cleaned, HostSource::ReverseDns, true};
            }
            return {e.ip + L" (" + cleaned + L")", HostSource::ReverseDns, false};
        }
    }

    // 4. Generic IPv4 CIDR provider or raw IP -> Unrecognized
    const std::wstring provider = InferProviderFromIp(e.ip);
    if (!provider.empty()) {
        return {e.ip + L" (" + provider + L")", HostSource::Unknown, false};
    }
    return {e.ip, HostSource::Unknown, false};
}

bool HostLookupStore::NeedsReverseDns(const std::wstring& ip,
                                      uint64_t            nowEpoch,
                                      uint64_t            ttlSeconds) const {
    if (ip.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto                        it = entries_.find(ip);
    if (it == entries_.end()) {
        return true;
    }
    const auto& e = it->second;
    if (!e.exactDomain.empty()) {
        return false;
    }
    if (!e.reverseDns.empty()) {
        return false;
    }
    if (e.lastSeenEpoch > 0 && nowEpoch >= e.lastSeenEpoch &&
        (nowEpoch - e.lastSeenEpoch) < ttlSeconds && e.source != HostSource::BrowserTab) {
        return false;
    }
    return true;
}

size_t HostLookupStore::EntryCount() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

const std::wstring& HostLookupStore::FilePath() const noexcept {
    return filePath_;
}

std::wstring HostLookupStore::ResolveEntry(const HostLookupEntry& e) {
    // 1. Exact local DNS domain (highest priority)
    if (!e.exactDomain.empty()) {
        return e.exactDomain;
    }

    // 2. Learned browser-tab site label (when not flagged as a multi-site shared CDN)
    if (!e.isSharedCdn && !e.tabLabels.empty()) {
        std::wstring joined = e.tabLabels[0];
        if (e.tabLabels.size() >= 2) {
            joined += L", " + e.tabLabels[1];
        }
        return joined;
    }

    // 3. Cleaned reverse-DNS hostname
    if (!e.reverseDns.empty()) {
        const std::wstring cleaned = CleanReverseDnsHostname(e.reverseDns);
        if (!cleaned.empty()) {
            return cleaned;
        }
    }

    // 4. Known IPv4 CIDR provider fallback
    const std::wstring provider = InferProviderFromIp(e.ip);
    if (!provider.empty()) {
        return provider;
    }

    return e.ip;
}

void HostLookupStore::PruneLocked(uint64_t nowEpoch) {
    // Drop entries older than kMaxEntryAgeSeconds
    if (nowEpoch > kMaxEntryAgeSeconds) {
        const uint64_t cutoff = nowEpoch - kMaxEntryAgeSeconds;
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (it->second.lastSeenEpoch > 0 && it->second.lastSeenEpoch < cutoff) {
                it = entries_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Cap to kMaxStoredEntries by evicting oldest lastSeenEpoch
    if (entries_.size() > kMaxStoredEntries) {
        std::vector<std::pair<uint64_t, std::wstring>> order;
        order.reserve(entries_.size());
        for (const auto& kv : entries_) {
            order.emplace_back(kv.second.lastSeenEpoch, kv.first);
        }
        std::sort(order.begin(),
                  order.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        const size_t toRemove = entries_.size() - kMaxStoredEntries;
        for (size_t i = 0; i < toRemove; ++i) {
            entries_.erase(order[i].second);
        }
    }
}

std::wstring HostLookupStore::ExtractSiteLabelFromBrowserTitle(const std::wstring& windowTitle) {
    std::wstring s = TrimWhitespace(RemoveZeroWidthChars(windowTitle));
    if (s.empty()) {
        return {};
    }

    // Strip known trailing browser brand suffixes (longest profile-qualified suffixes first!)
    static constexpr const wchar_t* kBrowserSuffixes[] = {
        L" - Work - Microsoft Edge",
        L" - Personal - Microsoft Edge",
        L" - Microsoft Edge",
        L" - Google Chrome",
        L" \x2014 Mozilla Firefox",
        L" - Mozilla Firefox",
        L" - Brave",
        L" - Opera GX",
        L" - Opera",
        L" - Vivaldi",
        L" - Arc"};
    for (int pass = 0; pass < 2; ++pass) {
        bool stripped = false;
        for (const wchar_t* suffix : kBrowserSuffixes) {
            const std::wstring suf(suffix);
            if (EndsWithCaseInsensitive(s, suf)) {
                s        = TrimWhitespace(s.substr(0, s.size() - suf.size()));
                stripped = true;
                break;
            }
        }
        if (!stripped) {
            break;
        }
    }

    // Strip leading notification counters like "(3) YouTube" or "(12) Inbox"
    if (s.size() > 3 && s[0] == L'(') {
        const size_t closePos = s.find(L')');
        if (closePos != std::wstring::npos && closePos > 1 && closePos <= 6) {
            bool allDigits = true;
            for (size_t i = 1; i < closePos; ++i) {
                if (std::iswdigit(s[i]) == 0 && s[i] != L'+') {
                    allDigits = false;
                    break;
                }
            }
            if (allDigits) {
                s = TrimWhitespace(s.substr(closePos + 1));
            }
        }
    }

    if (s.empty()) {
        return {};
    }

    // Ignore generic blank / internal browser pages
    const std::wstring lowerFull = ToLowerCopy(s);
    static constexpr const wchar_t* kIgnoredTitles[] = {
        L"new tab",        L"start page",   L"speed dial", L"settings",
        L"extensions",     L"downloads",    L"history",    L"bookmarks",
        L"about:blank",    L"untitled",     L"chrome",     L"microsoft edge",
        L"mozilla firefox", L"brave",       L"opera"};
    for (const wchar_t* ignored : kIgnoredTitles) {
        if (lowerFull == ignored) {
            return {};
        }
    }

    // Prefer trailing brand/site segment from "Page Title - Site Name" / "Page | Site" / "Page · Site"
    static constexpr const wchar_t* kDelims[] = {L" - ", L" | ", L" \x2014 ", L" \x00B7 "};
    for (const wchar_t* d : kDelims) {
        const std::wstring delim(d);
        const size_t       pos = s.rfind(delim);
        if (pos != std::wstring::npos) {
            const std::wstring tail = TrimWhitespace(s.substr(pos + delim.size()));
            if (tail.size() >= 2 && tail.size() <= 28) {
                s = tail;
                break;
            }
        }
    }

    // Re-check ignored titles after splitting
    const std::wstring lowerFinal = ToLowerCopy(s);
    for (const wchar_t* ignored : kIgnoredTitles) {
        if (lowerFinal == ignored) {
            return {};
        }
    }

    if (s.size() > 32) {
        s.resize(32);
        s = TrimWhitespace(s);
    }
    return s;
}

std::wstring HostLookupStore::CleanReverseDnsHostname(const std::wstring& ptrHost) {
    std::wstring h = TrimWhitespace(ptrHost);
    while (!h.empty() && h.back() == L'.') {
        h.pop_back();
    }
    if (h.empty()) {
        return {};
    }

    const std::wstring lower = ToLowerCopy(h);

    if (EndsWithCaseInsensitive(lower, L".1e100.net") || lower == L"1e100.net") {
        return L"Google (1e100.net)";
    }
    if (EndsWithCaseInsensitive(lower, L".github.com") || lower == L"github.com") {
        return L"github.com";
    }
    if (EndsWithCaseInsensitive(lower, L".githubusercontent.com")) {
        return L"githubusercontent.com";
    }
    if (EndsWithCaseInsensitive(lower, L".cloudfront.net")) {
        return L"AWS CloudFront";
    }
    if (EndsWithCaseInsensitive(lower, L".amazonaws.com")) {
        return L"AWS Cloud";
    }
    if (EndsWithCaseInsensitive(lower, L".akamaitechnologies.com") ||
        EndsWithCaseInsensitive(lower, L".akamaiedge.net") ||
        EndsWithCaseInsensitive(lower, L".akamai.net")) {
        return L"Akamai CDN";
    }
    if (EndsWithCaseInsensitive(lower, L"msedge.net") ||
        EndsWithCaseInsensitive(lower, L".trafficmanager.net") ||
        EndsWithCaseInsensitive(lower, L".azureedge.net") ||
        EndsWithCaseInsensitive(lower, L".windows.com")) {
        return L"Microsoft / Azure";
    }
    if (EndsWithCaseInsensitive(lower, L".fbcdn.net") ||
        EndsWithCaseInsensitive(lower, L".facebook.com") ||
        EndsWithCaseInsensitive(lower, L".tfbnw.net")) {
        return L"Meta / Facebook";
    }
    if (EndsWithCaseInsensitive(lower, L".fastly.net") ||
        EndsWithCaseInsensitive(lower, L".fastlylb.net")) {
        return L"Fastly CDN";
    }
    if (EndsWithCaseInsensitive(lower, L".cloudflare.com") ||
        EndsWithCaseInsensitive(lower, L".cloudflare.net")) {
        return L"Cloudflare CDN";
    }

    return h;
}

std::wstring HostLookupStore::InferProviderFromIp(const std::wstring& ip) {
    unsigned int o[4]{};
    if (!ParseIpv4Octets(ip, o)) {
        return {};
    }

    // Cloudflare (104.16.0.0/12, 172.64.0.0/13, 1.1.1.1)
    if ((o[0] == 104 && o[1] >= 16 && o[1] <= 31) || (o[0] == 172 && o[1] >= 64 && o[1] <= 71) ||
        (o[0] == 1 && o[1] == 1 && o[2] == 1)) {
        return L"Cloudflare CDN";
    }
    // Discord / Cloudflare Spectrum (162.159.0.0/16)
    if (o[0] == 162 && o[1] == 159) {
        return L"Discord / Cloudflare";
    }
    // Google (142.250.0.0/15, 172.217.0.0/16, 216.58.0.0/16, 8.8.8.8 / 8.8.4.4)
    if ((o[0] == 142 && (o[1] == 250 || o[1] == 251)) || (o[0] == 172 && o[1] == 217) ||
        (o[0] == 216 && o[1] == 58) || (o[0] == 8 && o[1] == 8 && (o[2] == 8 || o[2] == 4))) {
        return L"Google";
    }
    // GitHub (140.82.112.0/20)
    if (o[0] == 140 && o[1] == 82 && o[2] >= 112 && o[2] <= 127) {
        return L"github.com";
    }
    // Fastly (151.101.0.0/16)
    if (o[0] == 151 && o[1] == 101) {
        return L"Fastly CDN";
    }

    return {};
}

} // namespace netspeed::telemetry
