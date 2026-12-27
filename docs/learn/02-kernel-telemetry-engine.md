# Chapter 2: Kernel Telemetry Engine

> **Previous**: [Chapter 1: C++17 & Win32 Foundations](01-cpp17-and-win32-foundations.md) · **Next**: [Chapter 3: Taskbar Docking & HiDPI Geometry](03-taskbar-docking-and-dpi.md)

## Learning Objectives
- Learn how Windows exposes real-time NIC byte counters via the IP Helper API (`GetIfTable2` / `FreeMibTable`).
- Master the **RAII Guard** pattern for C-style Windows heap allocations.
- Understand why Windows reports duplicate network rows (NDIS lightweight filters, VPN tunnels, loopbacks) and how to filter strictly to physical hardware NICs.
- Learn why **per-LUID delta aggregation** prevents multi-gigabyte spikes when a secondary NIC connects, and how to design a **zero-allocation steady-state loop** with a testable pure seam.

## Files Covered
- `include/netspeed/telemetry/TelemetryEngine.h` & `src/telemetry/TelemetryEngine.cpp`
- `include/netspeed/telemetry/NetworkActivityMonitor.h` & `src/telemetry/NetworkActivityMonitor.cpp` *(v1.5.0+)*
- `include/netspeed/telemetry/HostLookupStore.h` & `src/telemetry/HostLookupStore.cpp` *(v1.6.0+)*
- `tests/test_telemetry.cpp`, `tests/test_network_activity.cpp`, `tests/test_host_lookup.cpp`

---

## Architecture & Mental Model

```mermaid
flowchart TD
    Tick["1 Hz Tick: TelemetryEngine::Update()"] --> Time["GetTickCount64() monotonic clock"]
    Tick --> API["GetIfTable2(&guard.table)"]
    API -->|"Error != NO_ERROR"| Err["Reset() + return invalid zero snapshot"]
    API -->|"NO_ERROR"| Loop["Iterate table->Table[0..NumEntries-1]"]
    Loop --> Filter{"IsQualifyingAdapter(row)?<br/>Hardware=1, Filter=0, Up,<br/>Not Loopback/Tunnel"}
    Filter -->|"No"| Loop
    Filter -->|"Yes"| Push["Append AdapterReading to pollScratch_"]
    Push --> Ingest["IngestSample(nowTick, pollScratch_)"]
    Ingest --> Match["Match each curr LUID in prevReadings_"]
    Match --> Clamp["ComputeClampedRate(prev, curr, elapsedSec)<br/>Clamp 0.0 if reset or elapsed > 5.0s"]
    Clamp --> Swap["prevReadings_.swap(currReadings_)<br/>Update 2-slot TelemetrySnapshot ring"]
    Swap --> Free["~MibTableGuard() calls FreeMibTable()"]
```

---

## Annotated Code Walkthrough

### 1. Guaranteeing Memory Cleanup with RAII (`MibTableGuard`)

Windows' `GetIfTable2(&table)` allocates an array of `MIB_IF_ROW2` structures on the OS heap and hands back a raw pointer. Forgetting to call `FreeMibTable(table)` on an error branch leaks tens of kilobytes every second!

```cpp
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
```

**Why delete copy constructor & copy assignment?**
If two `MibTableGuard` objects ever copied the same raw `PMIB_IF_TABLE2` pointer, both destructors would call `FreeMibTable` on the same address—a **double-free crash**. Deleting the copy operations makes ownership strictly single-owner at compile time.

### 2. Filtering Real Hardware NICs (`IsQualifyingAdapter`)

```cpp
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
    if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) {
        return false;
    }
    if (row.AccessType == NET_IF_ACCESS_LOOPBACK) {
        return false;
    }
    return true;
}
```

**Every check prevents a real Windows networking distortion:**
1. `HardwareInterface`: Rejects Hyper-V virtual switches, Bluetooth PAN stubs, and software miniports.
2. `FilterInterface`: **Crucial Windows 10/11 trap!** Windows stacks NDIS LightWeight Filter (LWF) drivers—like QoS Packet Scheduler, WFP MAC Layer Filter, and packet capture drivers—*on top of* your physical Ethernet/Wi-Fi adapter. Those filter rows carry the exact same `InOctets`/`OutOctets` as the underlying NIC. Excluding `FilterInterface == 1` stops 2×–4× inflated speed readings.
3. `OperStatus == IfOperStatusUp`: Ignores unplugged Ethernet ports or disabled radios.
4. `IF_TYPE_TUNNEL` & `IF_TYPE_SOFTWARE_LOOPBACK`: When a VPN (WireGuard, OpenVPN, Tailscale) runs, encrypted packets already traverse your physical Wi-Fi/Ethernet NIC; counting the virtual TUN/TAP tunnel adapter too would double-count all VPN traffic.

### 3. Zero-Allocation Per-LUID Delta Aggregation (`IngestSample`)

Look at `TelemetryEngine`'s private members in `TelemetryEngine.h`:
```cpp
model::TelemetrySnapshot           prevSnapshot_{};
model::TelemetrySnapshot           currSnapshot_{};
std::vector<model::AdapterReading> prevReadings_{};
std::vector<model::AdapterReading> currReadings_{};
std::vector<model::AdapterReading> pollScratch_{};
bool                               hasPreviousSample_ = false;
```

And inside `IngestSample(...)`:
```cpp
    currReadings_.assign(readings.begin(), readings.end());
    ...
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
            ...
        }
    }

    prevReadings_.swap(currReadings_);
```

**Two subtle engineering ideas working together here:**
1. **Why per-LUID matching instead of subtracting summed totals?**
   Suppose Ethernet has `10 GB` of lifetime `InOctets`. At tick $T_2$, Wi-Fi connects carrying `5 GB` of lifetime `InOctets`.
   - *Naive total subtraction*: `(10 GB + 5 GB) - 10 GB = +5 GB/s` fake spike!
   - *Per-LUID matching*: Ethernet's LUID is found in `prevReadings_` and contributes its true 1-second delta; Wi-Fi's LUID is not in `prevReadings_`, so it is silently baselined on tick $T_2$ and begins contributing accurate deltas on tick $T_3$!
2. **Why `prevReadings_.swap(currReadings_)` and member `pollScratch_`?**
   In C++, `std::vector::clear()` sets `size()` to `0` **without freeing its heap capacity**, and `.swap()` just exchanges 3 pointers in $O(1)$. After the very first tick allocates space for ~1–4 physical NICs, every subsequent 1 Hz tick performs **zero `malloc`/`new` calls**.

### 4. Anomaly Clamping & Rounding-Boundary Promotion (`ComputeClampedRate` & `FormatSpeed`)

```cpp
double TelemetryEngine::ComputeClampedRate(uint64_t prevBytes,
                                           uint64_t currBytes,
                                           double   elapsedSec) noexcept {
    if (currBytes < prevBytes || elapsedSec <= 0.0 ||
        elapsedSec > constants::kMaxValidElapsedSec) {
        return 0.0;
    }
    return static_cast<double>(currBytes - prevBytes) / elapsedSec;
}
```

- Using `GetTickCount64()` (monotonic milliseconds since boot) rather than wall-clock time (`GetSystemTime`) ensures NTP/DST clock adjustments never produce negative elapsed times.
- Checking `elapsedSec > 5.0` catches laptop sleep/hibernation wake-ups where a stale counter delta would otherwise divide over a huge gap or burst.
- In `FormatSpeed`, notice the rounding promotion loop:
  ```cpp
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
  ```
  Without this, `1023.99 KB/s` passes `value < 1024.0`, yet `std::swprintf(L"%.1f")` rounds it up and prints the awkward string `"1024.0 KB/s"`! Checking the rounded value promotes it cleanly to `"1.0 MB/s"`.

---

## Pitfalls & "Why Not the Naive Way?"

| Naive Approach | Failure Mode | Production Fix in `TelemetryEngine` |
| :--- | :--- | :--- |
| **Sum all `GetIfTable2` rows** | Counts NDIS filters + VPN tunnels + loopback → 2×–4× inflated speeds. | `IsQualifyingAdapter` enforces `HardwareInterface && !FilterInterface && Up && !Loopback && !Tunnel`. |
| **Subtract aggregate `totalInOctets`** | Connecting Wi-Fi while Ethernet is active creates a multi-GB/s false spike. | Match individual `AdapterReading` records by `InterfaceLuid.Value`. |
| **Keep previous snapshot on `GetIfTable2` error** | Returning `0` octets on an error tick causes a huge spike on the next healthy tick. | Call `Reset()` on API error so the next healthy tick cleanly re-baselines. |
| **Format `double` directly without `std::isfinite`** | `NaN` or `Inf` renders `"nan B/s"` in the taskbar! | Guard `!std::isfinite(bytesPerSec) || bytesPerSec <= 0.0` at the top of `FormatSpeed`. |

---

## Upgrade Notes (`v1.5.0`–`v1.6.0`): On-Demand `NetworkActivityMonitor` & Custom `HostLookupStore`

While `TelemetryEngine` gives exact system-wide throughput at 1 Hz, **Window Mode's Network tab** also shows *which apps and websites* hold active sockets—strictly under standard-user (`asInvoker`) permissions and polled **only while that tab is visible**:

1. **Socket & Process Attribution (`NetworkActivityMonitor`)**:
   - Calls `GetExtendedTcpTable(..., TCP_TABLE_OWNER_PID_ALL)` and `GetExtendedUdpTable(..., UDP_TABLE_OWNER_PID_ALL)` for IPv4 & IPv6 into a reusable `tableScratch_` byte buffer.
   - Maps each owning PID to its `.exe` filename via `OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION)` + `QueryFullProcessImageNameW` (cached per PID), and checks `EnumWindows` for visible top-level windows so processes classify cleanly into `Browser` (`Web`), `App`, or `Background` (`BG`).
   - Infers `Outbound` vs. `Inbound` direction via `InferDirection(localPort, remotePort, tcpState)` and aggregates into both per-connection (`Conns`) and per-app (`By App`) views.
2. **4-Tier Custom IP-to-Website Lookup Table (`HostLookupStore`)**:
   - Modern browsers frequently enable **DNS-over-HTTPS (DoH)** (bypassing the OS DNS cache) and reuse shared anycast CDN IPs. `HostLookupStore` persists up to `500` LRU-pruned entries (30-day TTL, throttled 10 s saves) in `%LOCALAPPDATA%\NetSpeedTaskbar\host_lookup.tsv` and resolves each IP through a strict priority hierarchy:
     1. **Exact Local DNS (`HostSource::LocalDns`)**: Dynamically loads `dnsapi.dll` (`DnsGetCacheDataTable` + `DnsQuery_W` with `DNS_QUERY_NO_WIRE_QUERY`) to read OS-cached A/AAAA records without sending wire packets.
     2. **Foreground Browser-Tab Correlation (`HostSource::BrowserTab`)**: Reads `GetForegroundWindow()`'s title and owning browser `.exe` name, strips browser/profile suffixes (`- Personal - Microsoft Edge`, `- Google Chrome`, `— Mozilla Firefox`, etc.), and learns newly opened public TCP sockets matching that browser `.exe` name (matching by `.exe` rather than PID handles Chromium's separate Network Service child process!). If an IP accumulates `>= 3` distinct learned sites (`kSharedCdnTabLimit`), it is flagged `isSharedCdn = true` so shared anycast CDNs never mislabel unrelated domains.
     3. **Cleaned PTR Hostname & CIDR Provider (`HostSource::ReverseDns`)**: A single low-priority background worker thread resolves unknown IPs with `getnameinfo` (`ws2_32`), and `CleanReverseDnsHostname` + `InferProviderFromIp` map infrastructure hostnames / CIDRs to clean labels (`github.com`, `Google (1e100.net)`, `Cloudflare CDN`, `AWS CloudFront`, `Microsoft / Azure`, etc.).
     4. **Raw IP Fallback**: Displays the IP unchanged if no higher signal exists.

---

## Hands-On Exercises

1. **Expose Active NIC Count**: Add an `size_t activeAdapterCount = 0;` field to `model::TelemetrySnapshot` in `Types.h`, populate it inside `TelemetryEngine::IngestSample`, and add a unit test assertion in `tests/test_telemetry.cpp`.
2. **Trace a Sleep/Resume Cycle**: Read `TestIngestSampleStateMachine()` in `tests/test_telemetry.cpp` (lines 130–215) and trace step-by-step what happens across Ticks 1 through 8.
3. **Add `TB/s` Support**: Notice `FormatSpeed` currently caps `unitIndex` at `3` (`GB/s` / `Gbps`). What three lines would you edit to support `TB/s` / `Tbps`?
