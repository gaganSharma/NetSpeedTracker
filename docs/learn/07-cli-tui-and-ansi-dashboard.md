# Chapter 7: CLI Command Center & ANSI TUI

> **Previous**: [Chapter 6: Registry Persistence & App Lifecycle](06-registry-config-and-lifecycle.md) · **Next**: [Chapter 8: Testing, Resources & Build Packaging](08-testing-and-build-packaging.md)

## Learning Objectives
- Design a fixed-capacity **ring buffer** (`DashboardStats`) that computes rolling averages, session peaks, and cumulative byte totals in $O(1)$ per tick.
- Render **flicker-free ANSI terminal dashboards** using Windows' Virtual Terminal (`ENABLE_VIRTUAL_TERMINAL_PROCESSING`), alternate screen buffers, and portable UTF-8 escape sequences.
- Build an **RAII Console Guard** (`ConsoleSession`) with `SetConsoleCtrlHandler` + `std::atomic<bool>` so `Ctrl+C` never leaves the user's terminal broken.
- Implement a **zero-busy-spin single-threaded TUI event loop** combining `WaitForSingleObject(stdinHandle, budgetMs)` with a 1 Hz telemetry schedule.

## Files Covered
- `include/netspeed/cli/DashboardStats.h` & `src/cli/DashboardStats.cpp`
- `include/netspeed/cli/SparklineRenderer.h` & `src/cli/SparklineRenderer.cpp`
- `include/netspeed/cli/ConsoleSession.h` & `src/cli/ConsoleSession.cpp`
- `include/netspeed/cli/CommandCenter.h` & `src/cli/CommandCenter.cpp`
- `tests/test_cli.cpp`

---

## Architecture & Mental Model

```mermaid
flowchart LR
    Args["wmain(argc, argv)"] --> Parse["CommandCenter::ParseCliArgs()"]
    Parse -->|"help"| Help["BuildUsageText() -> stdout"]
    Parse -->|"status"| Status["OpenMutexW(kMutexName) + ConfigManager::Load()"]
    Parse -->|"snapshot"| Snap["TelemetryEngine 2-tick sample -> Text or JSON"]
    Parse -->|"dashboard (default)"| TUI["RunDashboard()"]

    TUI --> Console["ConsoleSession (RAII VT100 + UTF-8 + Ctrl+C)"]
    TUI --> Loop["Single-Threaded Wait Loop:<br/>PollKeyEvent(remainingMs) + 1 Hz Update()"]
    Loop --> Stats["DashboardStats (60-sample ring)"]
    Stats --> Render["SparklineRenderer::RenderDashboardFrame()<br/>Single WriteFile flush with \\x1b[H"]
```

---

## Annotated Code Walkthrough

### 1. Fixed-Capacity Ring Buffer (`DashboardStats.cpp`)

Why use a ring buffer instead of `std::vector::erase(begin())` every second?
Erasing from the front of a vector shifts every element left ($O(N)$). A ring buffer writes into `ring_[writeIndex_]` and wraps `writeIndex_ = (writeIndex_ + 1) % capacity_` in **$O(1)$ time with zero allocations**:

```cpp
    downloadRing_[writeIndex_] = down;
    uploadRing_[writeIndex_]   = up;
    writeIndex_                = (writeIndex_ + 1) % capacity_;
    if (count_ < capacity_) {
        ++count_;
    }
    ++validSampleCount_;
```
And when reading samples in chronological order (oldest → newest) for the sparkline:
```cpp
std::vector<double> DashboardStats::DownloadHistory() const {
    std::vector<double> ordered;
    ordered.reserve(count_);
    const size_t start = (count_ == capacity_) ? writeIndex_ : 0;
    for (size_t i = 0; i < count_; ++i) {
        ordered.push_back(downloadRing_[(start + i) % capacity_]);
    }
    return ordered;
}
```
Notice the clever `start` formula:
- Before the ring is full (`count_ < capacity_`), the oldest sample sits at index `0`.
- Once full (`count_ == capacity_`), `writeIndex_` always points to the slot that will be overwritten next—which is **the oldest sample**!

Also notice how cumulative volume is accumulated (`totalDownloadedAccum_ += down * safeElapsed;`) rather than storing raw `totalInOctets`: because `down` already went through `TelemetryEngine`'s per-LUID anomaly clamping, adapter disconnects or sleep/wake counter resets can **never** corrupt the session byte total!

### 2. Cross-Compiler UTF-8 & Flicker-Free ANSI Framing (`SparklineRenderer.cpp`)

If you put raw Unicode characters like `"▁"` or `"╭"` directly inside C++ string literals, MSVC (without `/utf-8`) interprets source files using your system's legacy Windows ANSI codepage (e.g. CP-1252), silently mangling the box borders!

`SparklineRenderer.cpp` eliminates that compiler trap completely by encoding UTF-8 glyphs as explicit byte escapes:
```cpp
constexpr const char* kUnicodeBlocks[8] = {
    "\xE2\x96\x81", // ▁ (U+2581)
    "\xE2\x96\x82", // ▂ (U+2582)
    ...
    "\xE2\x96\x88"  // █ (U+2588)
};
```
Every compiler on Earth emits the exact same UTF-8 bytes!

**How flicker-free rendering works:**
- Never call `system("cls")` or `\x1b[2J` on every frame—clearing the whole screen causes visible blinking!
- Instead, `RenderDashboardFrame` builds the **entire dashboard** inside one `std::string frame`:
  1. Begins with `\x1b[H` (move cursor to row 1, col 1—overwrite in place!).
  2. Ends every line with `\x1b[K\r\n` (clear any leftover trailing characters on that line).
  3. Ends the frame with `\x1b[J` (clear any leftover lines below the box, e.g., right after closing the `[H]` help panel).
  4. Flushes `frame` in a **single** `WriteFile(stdOut_, ...)` call!

### 3. Bulletproof RAII Console Management & `Ctrl+C` (`ConsoleSession.cpp`)

If a TUI hides the cursor (`\x1b[?25l`), switches to the alternate screen buffer (`\x1b[?1049h`), disables line input (`ENABLE_LINE_INPUT`), and then exits abnormally on `Ctrl+C`, the user's PowerShell prompt stays invisible and broken!

`ConsoleSession` makes terminal corruption impossible:
1. `EnterTuiMode()` saves `originalOutMode_`, `originalInMode_`, and `originalOutputCp_`, then installs `SetConsoleCtrlHandler(&ConsoleCtrlHandler, TRUE)`.
2. `ConsoleCtrlHandler` runs on a Windows-spawned control thread and sets a lock-free `std::atomic<bool> gInterruptRequested{true}` (returning `TRUE` so Windows doesn't abruptly terminate the process before cleanup!).
3. `~ConsoleSession()` unconditionally runs `LeaveTuiMode()`, writing `\x1b[0m\x1b[?25h\x1b[?1049l` and restoring the original console modes and code page!

### 4. Zero-CPU-Spin Responsive Event Loop (`PollKeyEvent` + `RunDashboard`)

How do you check for instant keypresses (`U`, `P`, `R`, `:`, `Q`) **and** tick `TelemetryEngine` once every 1,000 ms on a single thread without burning 100% CPU in a tight `while` loop?

```cpp
const uint64_t now        = GetTickCount64();
const DWORD    waitBudget = (now < nextPollTick)
                                ? static_cast<DWORD>(std::min<uint64_t>(nextPollTick - now, 100))
                                : 0;

const KeyEvent ev = console.PollKeyEvent(waitBudget);
```
Inside `PollKeyEvent`, `WaitForSingleObject(stdIn_, remaining)` puts the thread completely to **sleep in the Windows kernel** (0% CPU!) and wakes up instantaneously in microseconds the moment a key is pressed—or wakes up when `remaining` ms elapses so the next 1 Hz telemetry sample fires right on schedule!

---

## Pitfalls & "Why Not the Naive Way?"

| Pitfall | What Goes Wrong | How `netspeed-ctl` Prevents It |
| :--- | :--- | :--- |
| **Polling `_kbhit()` in a `while(true)` loop** | Burns 100% of a CPU core just waiting for keys. | `WaitForSingleObject(stdIn_, remaining)` sleeps in the kernel until input or timer deadline. |
| **Calling `Sleep(1000)` between frames** | Pressing `Q` or `U` feels sluggish (up to 1 second delay!). | Capped `waitBudget` wakes immediately on `KEY_EVENT` and re-renders at 0 ms latency. |
| **Scaling sparkline strictly to `max(samples)`** | When idle traffic is `20 B/s`, a tiny `20 B/s` packet looks like a 100% full `█` bar! | `minScaleBps = 1024.0` floor keeps idle noise visually quiet near `▁`. |

---

## Hands-On Exercises

1. **Add a `peak` Reset Command**: Add a `peak` command to `CommandCenter::ParseCommand` that resets only `peakDownloadBps_` / `peakUploadBps_` without clearing cumulative byte totals, and test it in `tests/test_cli.cpp`.
2. **Pipe `snapshot --json` into PowerShell**: Run `.\build\flyout\netspeed-ctl.exe snapshot --json --interval 500 | ConvertFrom-Json` and inspect the parsed object fields.
3. **Test Legacy ASCII Mode**: Launch `.\build\flyout\netspeed-ctl.exe --ascii --no-color` and compare its visual output against the default UTF-8 colour TUI.
