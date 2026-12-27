# NetSpeedTaskbar — In-Depth Codebase Learning Guide

Welcome to the guided code walkthrough of **NetSpeedTaskbar** and **`netspeed-ctl`**.
This repository is a complete, production-grade **native C++17 + Win32 systems programming** project (~10,600 lines, zero third-party runtime dependencies, 377 automated assertions across 10 suites, `v1.6.0`). This guide explains **how every piece of code works**, **why each design pattern was chosen**, and **which real-world Windows pitfalls it avoids**.

---

## Chapters

| # | Chapter | Primary Files | Key Concepts |
| :-: | :--- | :--- | :--- |
| 01 | [C++17 & Win32 Foundations](01-cpp17-and-win32-foundations.md) | `Platform.h`, `Constants.h`, `Types.h`, `main.cpp` | Header ordering, `UNICODE`, `wWinMain`, `inline constexpr`, ERD-to-struct modeling |
| 02 | [Kernel Telemetry Engine & Live Activity Monitor](02-kernel-telemetry-engine.md) | `TelemetryEngine.{h,cpp}`, `NetworkActivityMonitor.{h,cpp}`, `HostLookupStore.{h,cpp}` | `GetIfTable2`, RAII `MibTableGuard`, NDIS filter exclusion, per-LUID ring, `GetExtendedTcpTable`/`UdpTable`, `dnsapi.dll` local DNS cache, foreground browser-tab `HostLookupStore` |
| 03 | [Taskbar Docking & HiDPI Geometry](03-taskbar-docking-and-dpi.md) | `TaskbarDocker.{h,cpp}` | `Shell_TrayWnd`, MSDN `SetParent` order, `WS_EX_LAYERED` reset, `GetProcAddress`, DPI scaling, multi-monitor clamping |
| 04 | [GDI Double-Buffered Rendering & DWM](04-gdi-rendering-and-dwm.md) | `WidgetRenderer.{h,cpp}` | 32-bit premultiplied ARGB `UpdateLayeredWindow` (`alpha = 1`), `SpeedVisibility` single-row centering, cached DIBs/back-buffers, GDI handle ownership, DWM rounded corners |
| 05 | [In-App Flyout & Sidebar App Window Dashboard UI](05-in-app-flyout-dashboard.md) | `FlyoutMenu.{h,cpp}`, `TodoStore.{h,cpp}`, `AppController.cpp` | Minimalist Flyout ↔ resizable Sidebar App Window host, Network + Activity Monitor, direct To-Do `EDIT` input, Settings tab, `Polyline` graphs, `TrackMouseEvent`, `HitTest`, `DragDetect` |
| 06 | [Registry Persistence & App Lifecycle](06-registry-config-and-lifecycle.md) | `ConfigManager.{h,cpp}`, `AppController.{h,cpp}` | RAII `RegKeyGuard`, `SpeedVisibility`/`Settings` persistence, `WndProc` `this`-bridging, named mutex, `WidgetDestroyAction` & clean `HWND` mode recreation, on-demand activity polling, hidden sentinel window |
| 07 | [CLI Command Center & ANSI TUI](07-cli-tui-and-ansi-dashboard.md) | `src/cli/*`, `include/netspeed/cli/*` | Ring buffer analytics, VT100 alternate screen, UTF-8 escapes, `Ctrl+C` RAII, non-blocking input |
| 08 | [Testing, Resources & Build Packaging](08-testing-and-build-packaging.md) | `tests/*.cpp`, `resources/*`, `package.json`, `run_latest.bat` | Pure test seams, 32-bit DIB & ARGB pixel tests, 10 suites / 377 assertions, isolated Registry/mutex/TSV tests, `ws2_32` linking, multi-size `.ico`, SemVer `build/vX.Y.Z/`, `.rc` manifest & VersionInfo |

---

## Suggested Reading Paths

- **Full Systems Programming Track** *(Recommended)*: Read Chapters **01 → 08** in order. Every layer builds cleanly on the previous one.
- **Win32 Desktop UI Track**: Read **01 → 03 → 04 → 05 → 06** to focus on windows, DPI, GDI, DWM, and explorer-restart recovery.
- **Kernel Telemetry & Terminal TUI Track**: Read **01 → 02 → 07 → 08** to focus on IP Helper APIs, ring buffers, VT100 consoles, and zero-dependency testing.

---

## Concept-to-Code Quick Map

| Concept | Where to See It in Action |
| :--- | :--- |
| **RAII Resource Guards** | `MibTableGuard` (`TelemetryEngine.cpp`), `RegKeyGuard` (`ConfigManager.cpp`), `ConsoleSession` (`ConsoleSession.cpp`), `TempRegistryTreeGuard` (`test_config.cpp`) |
| **Zero Steady-State Allocations** | Reusable `std::vector` buffers in `TelemetryEngine`; cached `backBufferDc_` / `HBRUSH` in `WidgetRenderer`; fixed-capacity ring in `DashboardStats` |
| **C++ `this` Pointer in C Win32 Callbacks** | `StaticWndProc` (`WM_NCCREATE` + `GWLP_USERDATA`) in `AppController.cpp` and `FlyoutMenu.cpp` |
| **Pure Functional Seams for Testing** | `IngestSample`, `ClassifyProcess`, `InferDirection`, `ExtractSiteLabelFromBrowserTitle`, `InferProviderFromIp`, `ComputeDockedGeometry`, `ComputeAppWindowRect`, `ComputeRowLayout`, `PaintToDc`, `RenderArgbSurface`, `Sanitize`, `ReduceCommand`, `ClassifyWidgetDestroy`, `ParseCommand` |
| **Windows 10/11 Shell Resilience** | Hidden `sentinelHwnd_` + `TaskbarCreated` + 2 s recovery timer + clean `HWND` mode recreation (`AppController.cpp`) + `WS_EX_LAYERED` reset & stale-parent self-healing (`TaskbarDocker.cpp`) |
| **Zero-Privilege Network Attribution** | On-demand `GetExtendedTcpTable`/`UdpTable` + dynamic `dnsapi.dll` local DNS cache + Chromium-safe foreground browser-tab correlation + 500-entry LRU `HostLookupStore` (`NetworkActivityMonitor.cpp`, `HostLookupStore.cpp`) |

---

## Mini Win32 & C++17 Glossary

| Term | Meaning in This Codebase |
| :--- | :--- |
| `HWND` | Opaque handle to a Windows UI window (top-level or child). |
| `HDC` / `HBITMAP` / `HFONT` / `HBRUSH` | GDI (Graphics Device Interface) drawing handles; every created handle must be deleted to avoid GDI leaks. |
| `WS_CHILD` vs. `WS_POPUP` | Child window embedded inside a parent (`Shell_TrayWnd` in Docked mode) vs. independent borderless popup window (Floating pill, Flyout, Sentinel). |
| `WS_EX_LAYERED` + `UpdateLayeredWindow` (`ULW_ALPHA`) | Enables per-pixel 32-bit premultiplied ARGB compositing; Docked mode uses `alpha = 1` (`0.39%`) so the background stays visually transparent over Mica/Acrylic while remaining 100% clickable (unlike `LWA_COLORKEY`, which is click-through). |
| `GWLP_USERDATA` | Per-window pointer-sized slot storing a `this` pointer so a static Win32 `WndProc` callback can dispatch to a C++ object. |
| `LUID` (`NET_LUID`) | Locally Unique Identifier (64-bit integer) uniquely identifying a Windows network adapter across ticks. |
| `DPI` (96 = 100%) | Dots Per Inch; Windows scales UI coordinates by `dpi / 96` (120 = 125%, 144 = 150%, 192 = 200%). |
| `inline constexpr` | C++17 feature allowing compile-time constants in headers without multiple-definition linker errors. |
| `noexcept` | Promises a function will never throw C++ exceptions (important for destructors, Win32 callbacks, and pure math helpers). |
| `GetExtendedTcpTable` / `dnsapi.dll` | Standard-user (`asInvoker`) Windows APIs for listing per-PID active TCP/UDP sockets and reading the OS local DNS cache without emitting extra network queries. |
