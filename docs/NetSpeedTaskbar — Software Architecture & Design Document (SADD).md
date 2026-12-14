# **NetSpeedTaskbar — Software Architecture & Design Document (SADD)**

# **1\. Document Control**

| Field | Value |
| :---- | :---- |
| Document Title | NetSpeedTaskbar — Software Architecture & Design Document |
| Document ID | ARCH-NST-001 |
| Version | 1.0 |
| Date | 14 December 2026 |
| Related PRD | PRD-NST-001 |

# **2\. Architectural Overview & Design Principles**

NetSpeedTaskbar follows a single-threaded, event-driven Win32 architecture driven by a standard Windows message loop (GetMessageW / DispatchMessageW) and a 1 Hz system timer (WM\_TIMER).

## **Guiding Principles**

* Zero Runtime Dependencies: Pure C++17 linked only against native Windows system libraries.  
* Single-Threaded Simplicity: GetIfTable2 completes in under 1 ms and GDI blitting takes microseconds; keeping telemetry and UI on one thread eliminates locks, race conditions, and thread-stack RAM overhead.  
* Non-Invasive OS Integration: Strictly user-space Win32 window management; no hooks or DLL injection into explorer.exe.

# **3\. System Modules & Responsibilities**

| Module | Core Responsibilities | Primary Win32 / Windows APIs |
| :---- | :---- | :---- |
| AppController | Application entry (wWinMain), named mutex enforcement, DPI awareness setup, Registry configuration load/save, and context menu handling. | CreateMutexW, SetProcessDpiAwarenessContext, RegOpenKeyExW, RegSetValueExW, TrackPopupMenu |
| TelemetryEngine | Polls kernel interface table, filters active hardware NICs, tracks monotonic tick deltas, clamps anomalies, and formats speed strings. | GetIfTable2, FreeMibTable, GetTickCount64 |
| TaskbarDocker | Resolves Shell\_TrayWnd and TrayNotifyWnd, switches between WS\_CHILD (Docked) and WS\_POPUP (Floating), synchronises geometry, and handles TaskbarCreated. | FindWindowW, FindWindowExW, SetParent, SetWindowPos, RegisterWindowMessageW |
| WidgetRenderer | Manages DPI-scaled HFONT resources, off-screen double-buffering, colour-key transparency, Light/Dark theme colour palettes, and DWM rounded corners. | CreateCompatibleDC, BitBlt, DrawTextW, SetLayeredWindowAttributes, DwmSetWindowAttribute |

# **4\. Data Flow & Execution Lifecycle (1 Hz Tick)**

* Tick Event: OS posts WM\_TIMER (TIMER\_ID \= 1\) to WndProc every 1,000 ms.  
* Telemetry Poll: TelemetryEngine::Update() calls GetIfTable2(\&table) and aggregates InOctets and OutOctets across all qualifying physical adapters.  
* Delta Computation: Computes elapsedSec \= (nowTick \- prevTick) / 1000.0. If currBytes \< prevBytes or elapsedSec \> 5.0, rates clamp to 0.0 to guard against sleep/resume spikes or adapter resets.  
* Geometry Sync (Docked Mode): TaskbarDocker::SyncPosition() reads GetWindowRect for Shell\_TrayWnd and TrayNotifyWnd. If the tray edge moved, SetWindowPos repositions the widget without stealing focus (SWP\_NOACTIVATE).  
* Render Pass: InvalidateRect(hwnd, nullptr, FALSE) triggers WM\_PAINT. WidgetRenderer draws the colour-key background (RGB(1, 1, 1)) and formatted speed rows to an off-screen memory DC, then copies to the screen via a single BitBlt.

# **5\. Entity-Relationship Diagram (ERD) & Data Model**

Although NetSpeedTaskbar uses no relational database, its runtime state and Windows Registry persistence follow a clean, normalised logical entity model.

## **Logical ERD (Mermaid Standard Notation)**

```
erDiagram
    USER_CONFIGURATION ||--|| WIDGET_WINDOW_STATE : "configures"
    WIDGET_WINDOW_STATE }o--|| DISPLAY_CONTEXT : "renders_on"
    WIDGET_WINDOW_STATE ||--|| TELEMETRY_SNAPSHOT : "displays_latest"
    TELEMETRY_SNAPSHOT ||--|{ ADAPTER_READING : "aggregates"
    NETWORK_ADAPTER ||--o{ ADAPTER_READING : "produces"

    USER_CONFIGURATION {
        string config_id PK "HKCU\\Software\\NetSpeedTaskbar"
        enum display_mode "DOCKED | FLOATING"
        enum speed_unit "BYTES_PER_SEC | BITS_PER_SEC"
        bool start_with_windows "HKCU Run key sync"
        int floating_pos_x "Last saved X coordinate"
        int floating_pos_y "Last saved Y coordinate"
        int refresh_interval_ms "Default 1000"
    }

    WIDGET_WINDOW_STATE {
        uint64 hwnd PK "Win32 window handle"
        uint64 parent_hwnd "Shell_TrayWnd or NULL"
        int width_px "DPI-scaled width"
        int height_px "DPI-scaled height"
        int current_x "Relative or screen X"
        int current_y "Relative or screen Y"
        uint8 opacity_alpha "230 in Floating mode"
        bool is_attached_to_taskbar "True if WS_CHILD valid"
    }

    DISPLAY_CONTEXT {
        uint64 monitor_handle PK "HMONITOR"
        int dpi_scale "96, 120, 144, 192"
        rect taskbar_bounds "Shell_TrayWnd RECT"
        rect tray_bounds "TrayNotifyWnd RECT"
        enum system_theme "DARK | LIGHT"
    }

    TELEMETRY_SNAPSHOT {
        uint64 tick_timestamp_ms PK "GetTickCount64()"
        uint64 total_in_octets "Summed active NICs"
        uint64 total_out_octets "Summed active NICs"
        double download_bps "Calculated Bytes/sec"
        double upload_bps "Calculated Bytes/sec"
        bool is_valid_delta "False on init or wake spike"
    }

    NETWORK_ADAPTER {
        uint64 interface_luid PK "MIB_IF_ROW2.InterfaceLuid"
        uint32 interface_type "IF_TYPE_*"
        bool is_hardware "HardwareInterface flag"
        enum oper_status "Up | Down"
        string description "Adapter friendly name"
    }

    ADAPTER_READING {
        uint64 reading_id PK "Composite tick + luid"
        uint64 tick_timestamp_ms FK "References TELEMETRY_SNAPSHOT"
        uint64 interface_luid FK "References NETWORK_ADAPTER"
        uint64 in_octets "MIB_IF_ROW2.InOctets"
        uint64 out_octets "MIB_IF_ROW2.OutOctets"
    }
```

## **Entity & Persistence Mapping**

| Entity | Storage Layer | Lifecycle | Relationship Summary |
| :---- | :---- | :---- | :---- |
| USER\_CONFIGURATION | Windows Registry (HKCU\\Software\\NetSpeedTaskbar) | Persistent across reboots | 1:1 configuration binding to WIDGET\_WINDOW\_STATE. |
| WIDGET\_WINDOW\_STATE | In-memory (struct WidgetState) | Application runtime | Bound to one active DISPLAY\_CONTEXT and displays the latest TELEMETRY\_SNAPSHOT. |
| DISPLAY\_CONTEXT | In-memory (queried via Win32) | Updated on WM\_DPICHANGED, WM\_DISPLAYCHANGE, WM\_SETTINGCHANGE | Tracks taskbar/tray geometry and Light/Dark theme state. |
| TELEMETRY\_SNAPSHOT | In-memory (2-slot ring: prev, curr) | Refreshed every 1,000 ms | Aggregates one or more ADAPTER\_READING records per tick. |
| NETWORK\_ADAPTER | Kernel MIB Table (GetIfTable2) | Enumerated dynamically per tick | Only active hardware NICs contribute to ADAPTER\_READING. |
| ADAPTER\_READING | Transient (stack-scoped per tick) | Freed immediately via FreeMibTable | Links each physical NETWORK\_ADAPTER to a TELEMETRY\_SNAPSHOT. |

# **6\. Architecture Decision Records (ADRs)**

## **ADR-001: Taskbar Integration via WS\_CHILD Parenting**

* Options Considered: (A) COM DeskBand (IDeskBand2), (B) XAML Visual Tree DLL Injection, (C) WS\_CHILD parenting to Shell\_TrayWnd.  
* Decision: Option C (WS\_CHILD parenting) with Floating Mode fallback.  
* Rationale: DeskBands were removed in Windows 11, and DLL injection breaks across OS updates and triggers antivirus heuristics. WS\_CHILD parenting works reliably across Windows 10 and 11 in user space.

## **ADR-002: Transparency & Font Anti-Aliasing Strategy**

* Decision: WS\_EX\_LAYERED with LWA\_COLORKEY (RGB(1, 1, 1)) and ANTIALIASED\_QUALITY GDI font rendering.  
* Rationale: ClearType sub-pixel blending leaves colour fringes against transparent colour-keyed pixels. Greyscale anti-aliasing renders cleanly over Mica/Acrylic taskbars without requiring Direct2D overhead in v1.0.

## **ADR-003: Single-Instance & Registry Persistence**

* Decision: Named mutex (Local\\NetSpeedTaskbar\_SingleInstance) \+ HKCU Registry values (REG\_DWORD).  
* Rationale: Eliminates external .ini/.json config files next to the portable .exe and requires no write permissions to Program Files.

# **7\. Edge Cases, Failure Modes & Recovery**

| Scenario | Failure Mode | Architectural Mitigation |
| :---- | :---- | :---- |
| explorer.exe crash/restart | Shell\_TrayWnd handle becomes invalid; child window destroyed or orphaned. | Handle RegisterWindowMessageW(L"TaskbarCreated") to re-locate Shell\_TrayWnd and re-parent automatically. |
| System Sleep / Hibernation | Large elapsed time or reset NIC counters cause false speed spikes. | Clamp delta to 0 if currOctets \< prevOctets or elapsedSec \> 5.0. |
| Active VPN Client | Virtual TUN/TAP adapter duplicates encrypted traffic already counted on physical NIC. | Filter HardwareInterface \== TRUE and exclude IF\_TYPE\_TUNNEL and IF\_TYPE\_SOFTWARE\_LOOPBACK. |
| Monitor DPI / Resolution Change | Blurry text or misaligned widget inside taskbar. | Handle WM\_DPICHANGED and WM\_DISPLAYCHANGE to recreate HFONT at the new DPI and re-run SyncPosition(). |

# **8\. Build, Packaging & Deployment Specification**

* Language Standard: C++17 (UNICODE and \_UNICODE defined).  
* Linked Libraries: iphlpapi.lib, dwmapi.lib, user32.lib, gdi32.lib, advapi32.lib.  
* Embedded Manifest: Declares PerMonitorV2 DPI awareness and asInvoker UAC execution level.  
* MSVC Release Command: cl /std:c++17 /O2 /MT /EHsc /DUNICODE /D\_UNICODE NetSpeedTaskbar.cpp /link /SUBSYSTEM:WINDOWS

