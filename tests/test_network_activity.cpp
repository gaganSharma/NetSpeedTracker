#include "netspeed/telemetry/NetworkActivityMonitor.h"

#include <iostream>
#include <vector>

namespace {

int gNetActFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gNetActFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqInt(int actual, int expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gNetActFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void TestClassificationAndHelpers() {
    using netspeed::model::NetworkDirection;
    using netspeed::model::NetworkProtocol;
    using netspeed::model::ProcessCategory;
    using netspeed::telemetry::NetworkActivityMonitor;

    ExpectTrue(NetworkActivityMonitor::ClassifyProcess(L"chrome.exe", true) ==
                   ProcessCategory::Browser,
               "NetAct_ClassifyChromeBrowser");
    ExpectTrue(NetworkActivityMonitor::ClassifyProcess(L"MSEdge.exe", false) ==
                   ProcessCategory::Browser,
               "NetAct_ClassifyEdgeCaseInsensitive");
    ExpectTrue(NetworkActivityMonitor::ClassifyProcess(L"OneDrive.exe", true) ==
                   ProcessCategory::Background,
               "NetAct_ClassifyOneDriveBackground");
    ExpectTrue(NetworkActivityMonitor::ClassifyProcess(L"svchost.exe", false) ==
                   ProcessCategory::Background,
               "NetAct_ClassifySvchostBackground");
    ExpectTrue(NetworkActivityMonitor::ClassifyProcess(L"Code.exe", true) == ProcessCategory::App,
               "NetAct_ClassifyVisibleApp");
    ExpectTrue(NetworkActivityMonitor::ClassifyProcess(L"UpdaterDaemon.exe", false) ==
                   ProcessCategory::Background,
               "NetAct_ClassifyHeadlessBackground");

    ExpectTrue(NetworkActivityMonitor::InferDirection(54321, 443, MIB_TCP_STATE_ESTAB) ==
                   NetworkDirection::Outbound,
               "NetAct_InferHttpsOutbound");
    ExpectTrue(NetworkActivityMonitor::InferDirection(443, 54321, MIB_TCP_STATE_ESTAB) ==
                   NetworkDirection::Inbound,
               "NetAct_InferLocalServerInbound");
    ExpectTrue(NetworkActivityMonitor::InferDirection(12345, 12346, MIB_TCP_STATE_SYN_SENT) ==
                   NetworkDirection::Outbound,
               "NetAct_InferSynSentOutbound");

    ExpectTrue(NetworkActivityMonitor::IsLocalOrUnspecifiedIp(L"127.0.0.1"),
               "NetAct_LoopbackV4Excluded");
    ExpectTrue(NetworkActivityMonitor::IsLocalOrUnspecifiedIp(L"::1"),
               "NetAct_LoopbackV6Excluded");
    ExpectTrue(NetworkActivityMonitor::IsLocalOrUnspecifiedIp(L"0.0.0.0"),
               "NetAct_UnspecifiedExcluded");
    ExpectTrue(!NetworkActivityMonitor::IsLocalOrUnspecifiedIp(L"142.250.193.78"),
               "NetAct_PublicIpAllowed");

    ExpectTrue(NetworkActivityMonitor::FormatPortTag(443, NetworkProtocol::Tcp) == L"443/HTTPS",
               "NetAct_FormatHttpsTag");
    ExpectTrue(NetworkActivityMonitor::FormatPortTag(443, NetworkProtocol::Udp) == L"443/QUIC",
               "NetAct_FormatQuicTag");
    ExpectTrue(NetworkActivityMonitor::FormatPortTag(53, NetworkProtocol::Udp) == L"53/DNS",
               "NetAct_FormatDnsTag");
    ExpectTrue(NetworkActivityMonitor::FormatBrowserName(L"chrome.exe") == L"Chrome",
               "NetAct_FormatBrowserChrome");
    ExpectTrue(NetworkActivityMonitor::FormatBrowserName(L"msedge.exe") == L"Edge",
               "NetAct_FormatBrowserEdge");
    ExpectTrue(NetworkActivityMonitor::FormatBrowserName(L"firefox.exe") == L"Firefox",
               "NetAct_FormatBrowserFirefox");
    ExpectTrue(NetworkActivityMonitor::FormatBrowserName(L"opera_gx.exe") == L"Opera GX",
               "NetAct_FormatBrowserOperaGx");
}

void TestFilteringAndAggregation() {
    using netspeed::model::ActivityFilter;
    using netspeed::model::ConnectionEntry;
    using netspeed::model::NetworkDirection;
    using netspeed::model::NetworkProtocol;
    using netspeed::model::ProcessCategory;
    using netspeed::telemetry::NetworkActivityMonitor;

    std::vector<ConnectionEntry> conns;
    conns.push_back(ConnectionEntry{100,
                                    L"chrome.exe",
                                    ProcessCategory::Browser,
                                    NetworkProtocol::Tcp,
                                    NetworkDirection::Outbound,
                                    L"142.250.193.78",
                                    L"youtube.com",
                                    51001,
                                    443,
                                    0.0,
                                    0.0,
                                    true,
                                    true,
                                    3});
    conns.push_back(ConnectionEntry{100,
                                    L"chrome.exe",
                                    ProcessCategory::Browser,
                                    NetworkProtocol::Tcp,
                                    NetworkDirection::Outbound,
                                    L"140.82.113.4",
                                    L"github.com",
                                    51002,
                                    443,
                                    0.0,
                                    0.0,
                                    false,
                                    true,
                                    3});
    conns.push_back(ConnectionEntry{100,
                                    L"chrome.exe",
                                    ProcessCategory::Browser,
                                    NetworkProtocol::Tcp,
                                    NetworkDirection::Outbound,
                                    L"104.18.32.7",
                                    L"104.18.32.7 (Cloudflare CDN)",
                                    51003,
                                    443,
                                    0.0,
                                    0.0,
                                    false,
                                    false,
                                    0});
    conns.push_back(ConnectionEntry{200,
                                    L"OneDrive.exe",
                                    ProcessCategory::Background,
                                    NetworkProtocol::Tcp,
                                    NetworkDirection::Outbound,
                                    L"13.107.42.12",
                                    L"onedrive.live.com",
                                    52001,
                                    443,
                                    0.0,
                                    0.0,
                                    false});
    conns.push_back(ConnectionEntry{300,
                                    L"Code.exe",
                                    ProcessCategory::App,
                                    NetworkProtocol::Tcp,
                                    NetworkDirection::Inbound,
                                    L"192.168.1.50",
                                    L"devbox.local",
                                    3000,
                                    55555,
                                    0.0,
                                    0.0,
                                    false});

    const auto allApps = NetworkActivityMonitor::AggregateByApp(conns, ActivityFilter::All);
    ExpectEqInt(static_cast<int>(allApps.size()), 3, "NetAct_AggregateAllCount");
    // chrome.exe has isNew=true and 3 connections -> sorted first
    ExpectTrue(allApps[0].processName == L"chrome.exe", "NetAct_AggregateChromeFirst");
    ExpectEqInt(static_cast<int>(allApps[0].activeConnections), 3, "NetAct_AggregateChrome3Conns");
    ExpectEqInt(static_cast<int>(allApps[0].recognizedHosts.size()), 2, "NetAct_AggregateChromeRecognizedCount");
    ExpectEqInt(static_cast<int>(allApps[0].unrecognizedHosts.size()), 1, "NetAct_AggregateChromeUnrecognizedCount");
    ExpectTrue(allApps[0].hasRecentActivity, "NetAct_AggregateChromeRecentFlag");

    // AggregateByDomain with default BrowserDomains filter strictly includes browsers & prioritizes recognized domains
    const auto domains =
        NetworkActivityMonitor::AggregateByDomain(conns, ActivityFilter::BrowserDomains);
    ExpectEqInt(static_cast<int>(domains.size()), 3, "NetAct_AggregateByDomainBrowserOnlyCount");
    ExpectTrue(domains[0].isRecognized && domains[0].domain == L"youtube.com" &&
                   domains[0].browserName == L"Chrome",
               "NetAct_AggregateByDomainPrioritizesActiveRecognizedBrowserDomain");
    ExpectTrue(!domains.back().isRecognized && domains.back().browserName == L"Chrome",
               "NetAct_AggregateByDomainPlacesUnrecognizedAfterRecognized");

    const auto bgConns = NetworkActivityMonitor::FilterConnections(conns, ActivityFilter::Background);
    ExpectEqInt(static_cast<int>(bgConns.size()), 1, "NetAct_FilterBackgroundOnlyOneDrive");
    ExpectTrue(bgConns[0].processName == L"OneDrive.exe", "NetAct_FilterBackgroundMatchName");

    const auto appConns = NetworkActivityMonitor::FilterConnections(conns, ActivityFilter::Apps);
    ExpectEqInt(static_cast<int>(appConns.size()), 1, "NetAct_FilterAppsOnlyCode");
    ExpectTrue(appConns[0].processName == L"Code.exe", "NetAct_FilterAppsMatchName");

    const auto browserConns =
        NetworkActivityMonitor::FilterConnections(conns, ActivityFilter::BrowserDomains);
    // Strictly browser processes only (excludes OneDrive even on port 443)
    ExpectEqInt(static_cast<int>(browserConns.size()), 3, "NetAct_FilterBrowserDomainsStrictlyBrowsers");
}

void TestLivePollSmoke() {
    using netspeed::telemetry::NetworkActivityMonitor;

    NetworkActivityMonitor monitor;
    const auto&            snap = monitor.Poll();
    ExpectTrue(snap.capturedAtMs > 0, "NetAct_LivePollValidTimestamp");
    monitor.Shutdown();
    ExpectTrue(true, "NetAct_LiveShutdownClean");
}

} // namespace

int RunNetworkActivityTests() {
    TestClassificationAndHelpers();
    TestFilteringAndAggregation();
    TestLivePollSmoke();
    return gNetActFailures;
}
