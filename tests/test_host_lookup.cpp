#include "netspeed/telemetry/HostLookupStore.h"

#include "netspeed/core/Platform.h"

#include <iostream>
#include <string>

namespace {

int gHostLookupFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gHostLookupFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqInt(int actual, int expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gHostLookupFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct TempFileGuard {
    std::wstring path;
    explicit TempFileGuard(std::wstring p) : path(std::move(p)) {}
    ~TempFileGuard() {
        if (!path.empty()) {
            DeleteFileW(path.c_str());
        }
    }
};

void TestBrowserTitleExtraction() {
    using netspeed::telemetry::HostLookupStore;

    ExpectTrue(HostLookupStore::ExtractSiteLabelFromBrowserTitle(
                   L"Lofi Hip Hop Radio - YouTube - Google Chrome") == L"YouTube",
               "HostLookup_TitleChromeYoutube");
    ExpectTrue(HostLookupStore::ExtractSiteLabelFromBrowserTitle(
                   L"(3) Inbox - Gmail - Personal - Microsoft\u200B Edge") == L"Gmail",
               "HostLookup_TitleEdgeZeroWidthUnread");
    ExpectTrue(HostLookupStore::ExtractSiteLabelFromBrowserTitle(
                   L"gaganSharma/NetSpeedTracker \x00B7 GitHub \x2014 Mozilla Firefox") == L"GitHub",
               "HostLookup_TitleFirefoxGithub");
    ExpectTrue(HostLookupStore::ExtractSiteLabelFromBrowserTitle(
                   L"Pricing | OpenAI - Brave") == L"OpenAI",
               "HostLookup_TitleBravePipe");
    ExpectTrue(HostLookupStore::ExtractSiteLabelFromBrowserTitle(
                   L"New Tab - Google Chrome")
                   .empty(),
               "HostLookup_TitleIgnoresNewTab");
    ExpectTrue(HostLookupStore::ExtractSiteLabelFromBrowserTitle(
                   L"Settings - Microsoft Edge")
                   .empty(),
               "HostLookup_TitleIgnoresSettings");
}

void TestPtrCleanupAndProviderInference() {
    using netspeed::telemetry::HostLookupStore;

    ExpectTrue(HostLookupStore::CleanReverseDnsHostname(L"lb-140-82-113-4-iad.github.com.") ==
                   L"github.com",
               "HostLookup_CleanPtrGithub");
    ExpectTrue(HostLookupStore::CleanReverseDnsHostname(L"bom07s29-in-f14.1e100.net") ==
                   L"Google (1e100.net)",
               "HostLookup_CleanPtrGoogle");
    ExpectTrue(HostLookupStore::CleanReverseDnsHostname(L"server-13-32-1-2.bom52.r.cloudfront.net") ==
                   L"AWS CloudFront",
               "HostLookup_CleanPtrCloudFront");
    ExpectTrue(HostLookupStore::CleanReverseDnsHostname(L"ec2-52-1-2-3.compute-1.amazonaws.com") ==
                   L"AWS Cloud",
               "HostLookup_CleanPtrAws");
    ExpectTrue(HostLookupStore::CleanReverseDnsHostname(L"a-0001.a-msedge.net") ==
                   L"Microsoft / Azure",
               "HostLookup_CleanPtrMicrosoft");

    ExpectTrue(HostLookupStore::InferProviderFromIp(L"104.18.32.7") == L"Cloudflare CDN",
               "HostLookup_InferCloudflareCidr");
    ExpectTrue(HostLookupStore::InferProviderFromIp(L"142.250.193.78") == L"Google",
               "HostLookup_InferGoogleCidr");
    ExpectTrue(HostLookupStore::InferProviderFromIp(L"198.51.100.42").empty(),
               "HostLookup_InferUnknownIpEmpty");
}

void TestPriorityAndCollisionProtection() {
    using netspeed::telemetry::HostLookupStore;

    HostLookupStore store(L"");
    const uint64_t  now = HostLookupStore::CurrentUnixSeconds();

    // Unknown public IP falls back to raw IP
    ExpectTrue(store.Resolve(L"198.51.100.42") == L"198.51.100.42",
               "HostLookup_UnknownFallsBackToRawIp");

    // Reverse DNS resolves cleanly
    store.RecordReverseDns(L"198.51.100.42", L"edge.cloudfront.net", now);
    ExpectTrue(store.Resolve(L"198.51.100.42") == L"AWS CloudFront",
               "HostLookup_ReverseDnsBeatsRawIp");

    // Learned Browser Tab beats Reverse DNS
    store.RecordBrowserTab(L"198.51.100.42", L"YouTube", now);
    ExpectTrue(store.Resolve(L"198.51.100.42") == L"YouTube",
               "HostLookup_BrowserTabBeatsReverseDns");

    // 2nd distinct tab joins cleanly
    store.RecordBrowserTab(L"198.51.100.42", L"Gmail", now);
    ExpectTrue(store.Resolve(L"198.51.100.42") == L"YouTube, Gmail",
               "HostLookup_TwoTabsJoined");

    // 3rd distinct tab flags shared CDN -> falls back to cleaned PTR/provider instead of stale site
    store.RecordBrowserTab(L"198.51.100.42", L"Drive", now);
    ExpectTrue(store.Resolve(L"198.51.100.42") == L"AWS CloudFront",
               "HostLookup_ThreeTabsTriggerSharedCdnFallback");

    // Exact Local DNS always beats everything (and is never overwritten by BrowserTab)
    store.RecordLocalDns(L"198.51.100.42", L"api.example.com", now);
    store.RecordBrowserTab(L"198.51.100.42", L"RandomSite", now);
    ExpectTrue(store.Resolve(L"198.51.100.42") == L"api.example.com",
               "HostLookup_LocalDnsBeatsBrowserTab");

    // ResolveDetailed classification: Recognized vs. Unrecognized
    const auto dLocal = store.ResolveDetailed(L"198.51.100.42");
    ExpectTrue(dLocal.isRecognized && dLocal.displayName == L"api.example.com",
               "HostLookup_DetailedLocalDnsIsRecognized");

    store.RecordBrowserTab(L"198.51.100.55", L"YouTube", now);
    const auto dTab = store.ResolveDetailed(L"198.51.100.55");
    ExpectTrue(dTab.isRecognized && dTab.displayName == L"YouTube",
               "HostLookup_DetailedBrowserTabIsRecognized");

    store.RecordReverseDns(L"140.82.113.4", L"lb-140-82-113-4-iad.github.com.", now);
    const auto dGithub = store.ResolveDetailed(L"140.82.113.4");
    ExpectTrue(dGithub.isRecognized && dGithub.displayName == L"github.com",
               "HostLookup_DetailedSpecificPtrIsRecognized");

    const auto dCdn = store.ResolveDetailed(L"104.18.32.7");
    ExpectTrue(!dCdn.isRecognized && dCdn.displayName == L"104.18.32.7 (Cloudflare CDN)",
               "HostLookup_DetailedGenericCdnIsUnrecognized");

    const auto dRaw = store.ResolveDetailed(L"203.0.113.99");
    ExpectTrue(!dRaw.isRecognized && dRaw.displayName == L"203.0.113.99",
               "HostLookup_DetailedRawIpIsUnrecognized");
}

void TestDiskPersistenceAndLruCap() {
    using netspeed::telemetry::HostLookupStore;

    wchar_t tempDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tempDir);
    const std::wstring testPath = std::wstring(tempDir) + L"netspeed_host_lookup_test_" +
                                  std::to_wstring(GetCurrentProcessId()) + L".tsv";
    TempFileGuard guard(testPath);

    const uint64_t now = HostLookupStore::CurrentUnixSeconds();
    {
        HostLookupStore writer(testPath);
        writer.RecordLocalDns(L"140.82.113.4", L"github.com", now);
        writer.RecordBrowserTab(L"198.51.100.77", L"ChatGPT | Web", now);
        writer.RecordReverseDns(L"198.51.100.88", L"ec2-1-2-3-4.compute-1.amazonaws.com", now);
        ExpectTrue(writer.Save(), "HostLookup_DiskSaveSuccess");
    }

    {
        HostLookupStore reader(testPath);
        ExpectTrue(reader.Load(), "HostLookup_DiskLoadSuccess");
        ExpectEqInt(static_cast<int>(reader.EntryCount()), 3, "HostLookup_DiskReloadCount");
        ExpectTrue(reader.Resolve(L"140.82.113.4") == L"github.com",
                   "HostLookup_DiskReloadLocalDns");
        ExpectTrue(reader.Resolve(L"198.51.100.77") == L"ChatGPT | Web",
                   "HostLookup_DiskReloadEscapedTabLabel");
        ExpectTrue(reader.Resolve(L"198.51.100.88") == L"AWS Cloud",
                   "HostLookup_DiskReloadReverseDns");

        // Verify 500-entry LRU cap on Save
        for (int i = 0; i < 520; ++i) {
            const std::wstring ip = L"203.0." + std::to_wstring(i / 256) + L"." + std::to_wstring(i % 256);
            reader.RecordBrowserTab(ip, L"Site" + std::to_wstring(i), now + static_cast<uint64_t>(i));
        }
        ExpectTrue(reader.Save(), "HostLookup_SaveWithLruPrune");
        ExpectEqInt(static_cast<int>(reader.EntryCount()),
                    static_cast<int>(HostLookupStore::kMaxStoredEntries),
                    "HostLookup_Enforces500EntryCap");

        // Clear wipes memory & disk cleanly
        reader.Clear();
        ExpectEqInt(static_cast<int>(reader.EntryCount()), 0, "HostLookup_ClearEmptiesMemory");
    }
}

} // namespace

int RunHostLookupTests() {
    TestBrowserTitleExtraction();
    TestPtrCleanupAndProviderInference();
    TestPriorityAndCollisionProtection();
    TestDiskPersistenceAndLruCap();
    return gHostLookupFailures;
}
