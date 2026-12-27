# NetSpeedTaskbar — User Guide

Complete end-user documentation for running, configuring, and troubleshooting **NetSpeedTaskbar** on Windows 10 and Windows 11.

---

## 1. Overview & System Requirements

**NetSpeedTaskbar** is a portable, single-executable native Win32 utility that displays live download (`↓`) and upload (`↑`) network throughput directly inside the Windows taskbar—or as a compact translucent floating pill.

- **Operating System**: Windows 10 (1703+) or Windows 11 (x64)
- **Runtime Dependencies**: None (no .NET, Electron, WebView2, or VC++ Redistributable required)
- **Privileges**: Standard user (`asInvoker` UAC — never requires Administrator rights)
- **Disk Footprint**: Portable `.exe` only; settings are stored under `HKCU\Software\NetSpeedTaskbar`, with optional To-Do tasks (`todos.tsv`) and IP lookup cache (`host_lookup.tsv`) under `%LOCALAPPDATA%\NetSpeedTaskbar\` (nothing written next to the executable)

---

## 2. Launching & Single-Instance Behavior

Run the latest version automatically via `run_latest.bat` (which reads `version` from `package.json`, stops any older running instance, and launches `build\vX.Y.Z\NetSpeedTaskbar.exe`), or launch `NetSpeedTaskbar.exe` directly from any folder:

```powershell
# Recommended from the repository root (always launches the latest version in package.json)
.\run_latest.bat

# Or launch a specific versioned binary directly
Start-Process .\build\v1.6.0\NetSpeedTaskbar.exe
```

- **Single-Instance Guard**: `NetSpeedTaskbar` acquires a named mutex (`Local\NetSpeedTaskbar_SingleInstance`). Launching a second copy exits immediately without opening a duplicate widget.
- **Zero Focus Stealing**: The widget appears using `SW_SHOWNOACTIVATE` and updates geometry with `SWP_NOACTIVATE`, so it never interrupts fullscreen games, videos, or active typing.

---

## 3. Display Modes

### Docked in Taskbar *(Default)*
- Parents the widget into `Shell_TrayWnd` via user-space `WS_CHILD` attachment (no DLL injection or explorer hooks).
- Positions automatically immediately to the left of the system tray (`TrayNotifyWnd`) on horizontal taskbars (bottom or top), or immediately above the tray on vertical Windows 10 taskbars (left or right).
- Uses 32-bit premultiplied ARGB compositing (`UpdateLayeredWindow`) with `alpha = 1` across the entire taskbar widget box so text blends cleanly over Windows 10/11 Mica/Acrylic taskbars **and clicking anywhere inside the full container opens the dashboard**.
- Automatically adapts to Light and Dark Windows taskbar themes and Per-Monitor V2 DPI changes.
- **Automatic Fallback**: If `Shell_TrayWnd` is unavailable (for example, on a custom shell or restricted desktop), the widget automatically falls back to **Floating Window** mode.
- **Explorer Restart Recovery**: If `explorer.exe` crashes or restarts, `NetSpeedTaskbar` stays running via a hidden top-level sentinel window and automatically recreates and re-docks the widget once the new taskbar is ready.

### Floating Window
- Detaches into a compact, topmost translucent pill (`WS_POPUP | WS_EX_TOPMOST`, opacity `230/255`) with native Windows 11 DWM rounded corners and theme-matched border.
- **Click and Drag**: Left-click and drag anywhere on the pill to reposition it. The final coordinates are saved automatically on mouse release.
- **Multi-Monitor Safety**: Saved coordinates are clamped inside the nearest monitor's work area on launch so disconnecting an external display never leaves the widget stranded off-screen.

---

## 4. Dashboard Modes (Minimalist Flyout & Sidebar App Window) & Context Menu

### Opening & Switching Dashboard Modes *(Left-Click Anywhere on Widget)*
Left-click anywhere inside the taskbar widget container (or quick-click without dragging in Floating mode) — or choose **Open Dashboard** from the right-click menu — to open the live dashboard.

Use the **`↗ Window`** / **`↙ Flyout`** button (top-right in Flyout mode; bottom of the left sidebar in App Window mode) or the widget's right-click menu to switch anytime between two tailored presentations (your choice and active tab are saved automatically):

---

### Mode A: Minimalist Widget Flyout *(Default)*
Designed for fast, clutter-free glances from the taskbar (`304×336` borderless rounded popup anchored cleanly above or below the widget; auto-dismisses when clicking outside or pressing `Esc`):
- **Header**: Title (`NetSpeedTaskbar`), live session uptime, and **`↗ Window`** switch button.
- **Top Tab Bar (`Network` | `To-Do`)**: Remembers your last active tab (switching from Window **Settings** back to Flyout automatically returns to **Network**).
  - **Network Tab**: Side-by-side **Download (`↓`)** and **Upload (`↑`)** live cards (current speed, session peak, cumulative total) plus a full-height live **60-second sparkline graph**.
  - **To-Do Tab**: Clean scrollable checkbox list — click any task row or checkbox to toggle completion, or scroll with the mouse wheel. (To add/delete tasks or adjust settings, switch to **App Window** mode or use the right-click menu.)

---

### Mode B: Resizable Sidebar Application Window
Full resizable native Windows desktop window (`WS_OVERLAPPEDWINDOW`, `700×540` default / `520×440` min) with the NetSpeedTaskbar app icon, Minimize / Maximize / Close title bar, Windows taskbar & Alt+Tab entry, saved multi-monitor bounds, and **no click-outside auto-dismiss** so you can keep it open beside other apps. Closing the window (`×`) hides it while keeping the taskbar widget running.

- **Left Navigation Sidebar (`176 px` @ 96 DPI)**:
  - **Workspace Tabs**: **`Network`** and **`To-Do (N)`** at the top.
  - **Contextual Expandable Options**: When **To-Do** is active, an expandable **`▾ To-Do Options`** section reveals **`+ Add Task`** (focuses the direct input box) and **`Clear Done`**.
  - **Bottom-Pinned Utility Group**: **`Settings`**, **`↙ Flyout`**, and **`Exit`** stay anchored neatly at the bottom of the sidebar.

#### Window Tab 1: **Network**
- **Live Throughput Cards & 60-Second Graph**: Side-by-side **Download (`↓`)** and **Upload (`↑`)** cards plus a live dual-series 60-second polyline graph.
- **Live Network Activity Monitor *(On-Demand)***: Positioned below the 60-second graph and polled **only while Window mode's Network tab is open** (zero background CPU overhead when hidden):
  - **View Toggle**: **`By App`** (grouped per application showing active connection counts, `OUT`/`IN` direction badges, and top visited websites/domains) or **`Conns`** (individual TCP IPv4/IPv6 and UDP connections with protocol/port tags like `HTTPS`, `QUIC`, `DNS`, `SSH`).
  - **Category Filters**: **`All`**, **`Web`** (Chrome, Edge, Firefox, Brave, Opera, Vivaldi, Arc, etc.), and **`BG`** (headless background agents and OS services like `OneDrive`, `svchost`, updaters).
  - **Custom IP-to-Website Lookup (`HostLookupStore`)**: Resolves remote IPs to human-readable website/domain names using a 4-tier priority chain — **(1)** exact Windows local DNS cache (`dnsapi.dll`), **(2)** learned foreground browser-tab site names (automatically correlating newly opened sockets to the active browser tab, with shared-CDN collision protection), **(3)** cleaned reverse-DNS / CDN provider labels (`github.com`, `Google (1e100.net)`, `Cloudflare CDN`, `AWS CloudFront`, `Microsoft / Azure`, etc.), and **(4)** raw IP fallback — persisted locally in `%LOCALAPPDATA%\NetSpeedTaskbar\host_lookup.tsv`.

#### Window Tab 2: **To-Do**
- **Always-Visible Direct Input Box**: Type a task directly into the single-line input box at the top (horizontally scrollable up to 1,024 characters) and press **`Enter`** or click the green **`✔`** button to insert the new task at the **top** of the list (focus remains in the input box for rapid multi-task entry).
- **Interactive Checkbox List**: Click any checkbox or task row to toggle completion (checked tasks display a checkmark and strikethrough style); hover a row to reveal the **`×`** delete button; scroll long lists with the mouse wheel; use **Clear Done** in the sidebar to remove completed items.
- **Automatic Persistence**: Tasks are saved automatically in `%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv`.

#### Window Tab 3: **Settings**
Centralized preference cards for customizing both the taskbar widget and telemetry cache:
- **Widget Placement**: **`Docked`** (inside `Shell_TrayWnd`) | **`Floating`** (draggable topmost pill).
- **Speed Units**: **`Bytes/s`** (`KB/s`, `MB/s`) | **`Bits/s`** (`Kbps`, `Mbps`).
- **Widget Speed Display**: **`Both`** (`↓` + `↑`) | **`↓ Download`** (single centered row) | **`↑ Upload`** (single centered row).
- **Session Telemetry & IP Lookup Table**: **`Clear Stats`** (resets session peaks, totals, and 60s graph) and **`Clear IP Cache`** (clears learned IP-to-website mappings in memory and `host_lookup.tsv`).

- **Dismissal**: In **Flyout** mode, click anywhere outside, click the widget again, or press `Esc`. In **App Window** mode, click `×` or click the widget while focused to hide (the taskbar widget keeps running); click **Exit** in the sidebar or right-click menu to quit the full app.

### Context Menu & Keyboard Controls *(Right-Click / `Shift+F10`)*

Right-click the widget (or press `Shift+F10` / the Menu key when focused) to open the compact context menu:

| Menu Item | Action |
| :--- | :--- |
| **Open Dashboard** | Opens the live dashboard in your selected mode (Widget Flyout or App Window). |
| **Dashboard: Widget Flyout** | Switches the dashboard to minimalist anchored Flyout mode. |
| **Dashboard: App Window** | Switches the dashboard to the standalone resizable Sidebar Application Window. |
| **Docked in Taskbar** | Attaches the widget to `Shell_TrayWnd` next to the system tray. |
| **Floating Window** | Switches to the draggable topmost translucent pill. |
| **Bytes/sec (KB/s, MB/s)** | Displays IEC base-1024 byte throughput (`B/s`, `KB/s`, `MB/s`, `GB/s`). |
| **Bits/sec (Kbps, Mbps)** | Displays SI base-1000 bit throughput (`bps`, `Kbps`, `Mbps`, `Gbps`, computed as `Bytes/sec × 8`). |
| **Widget: Both (↓ & ↑)** | Shows both Download and Upload speed rows inside the taskbar / floating widget. |
| **Widget: Download Only (↓)** | Displays only Download speed, vertically centered in the widget. |
| **Widget: Upload Only (↑)** | Displays only Upload speed, vertically centered in the widget. |
| **Exit** | Saves any pending changes, stops timers, flushes caches, releases GDI handles, and exits cleanly. |

---

## 5. Registry Settings Reference

All preferences are stored as `REG_DWORD` values under **`HKCU\Software\NetSpeedTaskbar`**:

| Value Name | Type | Valid Range / Values | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `DisplayMode` | `REG_DWORD` | `0` = Docked, `1` = Floating | `0` | Active placement mode. |
| `SpeedUnit` | `REG_DWORD` | `0` = Bytes/sec, `1` = Bits/sec | `0` | Throughput display unit. |
| `SpeedVisibility` | `REG_DWORD` | `0` = Both, `1` = Download Only, `2` = Upload Only | `0` | Which speed row(s) are drawn inside the widget. |
| `FloatingPosX` | `REG_DWORD` | Signed 32-bit screen X | `100` | Last saved Floating X coordinate (supports negative multi-monitor coordinates). |
| `FloatingPosY` | `REG_DWORD` | Signed 32-bit screen Y | `100` | Last saved Floating Y coordinate (supports negative multi-monitor coordinates). |
| `RefreshIntervalMs` | `REG_DWORD` | `250` – `5000` (clamped) | `1000` | Telemetry polling interval in milliseconds. |
| `LastActiveTab` | `REG_DWORD` | `0` = Network, `1` = To-Do, `2` = Settings | `0` | Default tab opened on next dashboard open (falls back to Network in Flyout mode if set to Settings). |
| `DashboardMode` | `REG_DWORD` | `0` = Widget Flyout, `1` = App Window | `0` | Preferred dashboard window presentation style. |
| `AppWindowX` | `REG_DWORD` | Signed 32-bit screen X (`INT32_MIN` = centered) | Unset | Last saved Application Window X coordinate (clamped to work area). |
| `AppWindowY` | `REG_DWORD` | Signed 32-bit screen Y (`INT32_MIN` = centered) | Unset | Last saved Application Window Y coordinate (clamped to work area). |
| `AppWindowWidth` | `REG_DWORD` | `520` – `2400` (clamped) | `700` | Last saved Application Window width in pixels. |
| `AppWindowHeight` | `REG_DWORD` | `440` – `1600` (clamped) | `540` | Last saved Application Window height in pixels. |

> **Note**: NetSpeedTaskbar does **not** touch `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` or register itself on startup.

### Optional: Launch Automatically at Login

If you want `NetSpeedTaskbar.exe` to start automatically when you sign in, use either of Windows' built-in user mechanisms:

1. **Startup Folder (`shell:startup`)** *(simplest)*:
   - Press `Win + R`, type `shell:startup`, and press **Enter**.
   - Create a shortcut to `run_latest.bat` (automatically tracks future version bumps in `package.json`) or directly to `build\v1.6.0\NetSpeedTaskbar.exe`.

2. **Task Scheduler** *(for delayed start or custom triggers)*:
   - Open **Task Scheduler** (`taskschd.msc`) → **Create Basic Task** → Trigger: **When I log on** → Action: **Start a program** → select `NetSpeedTaskbar.exe`.
   - Or register via PowerShell:
     ```powershell
     $action  = New-ScheduledTaskAction -Execute "D:\Path\To\NetSpeedTaskbar.exe"
     $trigger = New-ScheduledTaskTrigger -AtLogOn
     Register-ScheduledTask -TaskName "NetSpeedTaskbar" -Action $action -Trigger $trigger
     ```

### Clean Uninstall / Reset
1. Right-click the widget and click **Exit** (or run `Stop-Process -Name NetSpeedTaskbar`).
2. Delete `NetSpeedTaskbar.exe` (and `netspeed-ctl.exe` if present).
3. Optionally remove saved settings, To-Do items (`todos.tsv`), and IP lookup cache (`host_lookup.tsv`):
   ```powershell
   Remove-Item -Path "HKCU:\Software\NetSpeedTaskbar" -Recurse -ErrorAction SilentlyContinue
   Remove-Item -Path "$env:LOCALAPPDATA\NetSpeedTaskbar" -Recurse -ErrorAction SilentlyContinue
   ```

---

## 6. Troubleshooting & FAQ

### Why do some browser connections show a CDN label (like `Cloudflare CDN` or `Google (1e100.net)`) instead of an exact domain?
Modern browsers often enable **DNS-over-HTTPS (DoH)** (bypassing Windows' local DNS resolver cache) and reuse shared anycast CDN IPs across hundreds of unrelated sites. NetSpeedTaskbar stays 100% standard-user (`asInvoker`) without installing kernel drivers or MITM proxies, so `HostLookupStore` combines Windows' local DNS cache, newly opened foreground browser-tab correlation (with shared-CDN collision protection once an IP serves ≥ 3 distinct sites), and cleaned PTR/CIDR provider detection to give you the clearest trustworthy label possible. You can reset learned entries anytime via **Settings → Clear IP Cache**.

### Why does my speed match Task Manager even when a VPN is active?
`TelemetryEngine` polls `GetIfTable2` and strictly counts active **physical hardware NICs** (`HardwareInterface == TRUE`, `FilterInterface == FALSE`, `OperStatus == Up`), explicitly excluding `IF_TYPE_TUNNEL` (VPN TUN/TAP), `IF_TYPE_SOFTWARE_LOOPBACK`, and NDIS lightweight filter drivers to prevent 2×–4× double-counting.

### Why did the speed drop to `0 B/s` right after waking from sleep or switching Wi-Fi/Ethernet?
To prevent false multi-GB/s spikes after sleep/hibernation or adapter counter resets, any tick with `elapsedSec > 5.0` or `currOctets < prevOctets` clamps cleanly to `0.0`. Newly connected NICs are baselined on their first tick before contributing deltas.

### Windows Defender flagged my locally compiled MinGW `.exe`
Unsigned MinGW/TDM-GCC `-mwindows` binaries statically linked with `-static-libgcc -static-libstdc++` often trigger machine-learning false positives in Windows Defender.
- **Recommended**: Build with **MSVC** (`scripts\build_msvc.bat` or `cmake --preset msvc-release`), or add your local `build\` directory to **Windows Security → Virus & threat protection → Exclusions** during development.
- Verify embedded metadata anytime via:
  ```powershell
  (Get-Item .\build\v1.6.0\NetSpeedTaskbar.exe).VersionInfo | Format-List *
  ```

### The widget did not launch when I double-clicked it
Another instance of `NetSpeedTaskbar.exe` is likely already running (enforced by the single-instance mutex). Verify with:
```powershell
.\build\v1.6.0\netspeed-ctl.exe status
```
