# NetSpeedTaskbar — User Guide

Complete end-user documentation for running, configuring, and troubleshooting **NetSpeedTaskbar** on Windows 10 and Windows 11.

---

## 1. Overview & System Requirements

**NetSpeedTaskbar** is a portable, single-executable native Win32 utility that displays live download (`↓`) and upload (`↑`) network throughput directly inside the Windows taskbar—or as a compact translucent floating pill.

- **Operating System**: Windows 10 (1703+) or Windows 11 (x64)
- **Runtime Dependencies**: None (no .NET, Electron, WebView2, or VC++ Redistributable required)
- **Privileges**: Standard user (`asInvoker` UAC — never requires Administrator rights)
- **Disk Footprint**: Portable `.exe` only; settings are stored under `HKCU\Software\NetSpeedTaskbar` (no `.ini` or `.json` files written next to the executable)

---

## 2. Launching & Single-Instance Behavior

Run the latest version automatically via `run_latest.bat` (which reads `version` from `package.json`, stops any older running instance, and launches `build\vX.Y.Z\NetSpeedTaskbar.exe`), or launch `NetSpeedTaskbar.exe` directly from any folder:

```powershell
# Recommended from the repository root (always launches the latest version in package.json)
.\run_latest.bat

# Or launch a specific versioned binary directly
Start-Process .\build\v1.2.1\NetSpeedTaskbar.exe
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

## 4. Tabbed Dashboard (Widget Flyout & App Window) & Context Menu

### Opening & Switching Dashboard Modes *(Left-Click Anywhere on Widget)*
Left-click anywhere inside the taskbar widget container (or quick-click without dragging in Floating mode) — or choose **Open Dashboard** from the right-click menu — to open the live dashboard.

Use the top-right header button (**`↗ Window`** / **`↙ Flyout`**) or the widget's right-click menu to switch anytime between two presentation modes (your choice is saved automatically):

- **Widget Flyout Mode *(Default)***: Compact `304×336` borderless rounded popup anchored cleanly above or below the widget; auto-dismisses when clicking outside or pressing `Esc`.
- **Application Window Mode**: Full resizable native Windows desktop window (`WS_OVERLAPPEDWINDOW`) with the NetSpeedTaskbar app icon, Minimize / Maximize / Close title bar, Windows taskbar & Alt+Tab entry, responsive resizing for the 60-second Network graph and To-Do list, and **no auto-dismiss** so you can keep it open beside other apps. Closing the window (`×`) hides it while keeping the taskbar widget running; its position and size are restored automatically next time you open it.

The top **Tab Bar (`Network` | `To-Do`)** switches between two views, and **automatically saves your last active tab** so the next open (and next app launch) opens straight to the tab you were using:

#### Tab 1: **Network**
- **Live Throughput Cards**: Side-by-side **Download (`↓`)** and **Upload (`↑`)** cards showing current speed, session peak, and cumulative transferred volume.
- **Live 60-Second Graph**: Real-time auto-scaled polyline graph of recent Download (blue) and Upload (green) throughput (expands fluidly in Application Window mode).
- **Quick Controls**: Segmented toggles for **Docked / Floating** and **B/s / bps**, plus **Reset Stats** and **Exit**.

#### Tab 2: **To-Do**
- **`Add+` Button**: Opens a single-line text input supporting long texts (horizontally scrollable up to 1,024 characters) paired with a green **`✔`** accept button.
- **Quick Save**: Press **`Enter`** or click **`✔`** to add the task at the **top** of the list (press `Esc` to cancel input without closing the dashboard).
- **Checkbox List**: Click any checkbox or task row to toggle completion (checked tasks display a checkmark and strikethrough style); hover a row to reveal the **`×`** delete button; scroll long lists with the mouse wheel; use **Clear Done** to remove completed items.
- **Automatic Persistence**: Tasks are saved automatically in `%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv`.

- **Dismissal**: In **Flyout** mode, click anywhere outside, click the widget again, or press `Esc`. In **App Window** mode, click `×` or click the widget while focused to hide (the taskbar widget keeps running); click **Exit** to quit the full app.

### Context Menu & Keyboard Controls *(Right-Click / `Shift+F10`)*

Right-click the widget (or press `Shift+F10` / the Menu key when focused) to open the compact context menu:

| Menu Item | Action |
| :--- | :--- |
| **Open Dashboard** | Opens the live dashboard in your selected mode (Widget Flyout or App Window). |
| **Dashboard: Widget Flyout** | Switches the dashboard to compact anchored Flyout mode. |
| **Dashboard: App Window** | Switches the dashboard to a standalone resizable Windows application window. |
| **Docked in Taskbar** | Attaches the widget to `Shell_TrayWnd` next to the system tray. |
| **Floating Window** | Switches to the draggable topmost translucent pill. |
| **Bytes/sec (KB/s, MB/s)** | Displays IEC base-1024 byte throughput (`B/s`, `KB/s`, `MB/s`, `GB/s`). |
| **Bits/sec (Kbps, Mbps)** | Displays SI base-1000 bit throughput (`bps`, `Kbps`, `Mbps`, `Gbps`, computed as `Bytes/sec × 8`). |
| **Exit** | Saves any pending changes, stops timers, releases GDI handles, and exits cleanly. |

---

## 5. Registry Settings Reference

All preferences are stored as `REG_DWORD` values under **`HKCU\Software\NetSpeedTaskbar`**:

| Value Name | Type | Valid Range / Values | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `DisplayMode` | `REG_DWORD` | `0` = Docked, `1` = Floating | `0` | Active placement mode. |
| `SpeedUnit` | `REG_DWORD` | `0` = Bytes/sec, `1` = Bits/sec | `0` | Throughput display unit. |
| `FloatingPosX` | `REG_DWORD` | Signed 32-bit screen X | `100` | Last saved Floating X coordinate (supports negative multi-monitor coordinates). |
| `FloatingPosY` | `REG_DWORD` | Signed 32-bit screen Y | `100` | Last saved Floating Y coordinate (supports negative multi-monitor coordinates). |
| `RefreshIntervalMs` | `REG_DWORD` | `250` – `5000` (clamped) | `1000` | Telemetry polling interval in milliseconds. |
| `LastActiveTab` | `REG_DWORD` | `0` = Network, `1` = To-Do | `0` | Default tab opened on next dashboard open. |
| `DashboardMode` | `REG_DWORD` | `0` = Widget Flyout, `1` = App Window | `0` | Preferred dashboard window presentation style. |
| `AppWindowX` | `REG_DWORD` | Signed 32-bit screen X (`INT32_MIN` = centered) | Unset | Last saved Application Window X coordinate (clamped to work area). |
| `AppWindowY` | `REG_DWORD` | Signed 32-bit screen Y (`INT32_MIN` = centered) | Unset | Last saved Application Window Y coordinate (clamped to work area). |
| `AppWindowWidth` | `REG_DWORD` | `340` – `2400` (clamped) | `520` | Last saved Application Window width in pixels. |
| `AppWindowHeight` | `REG_DWORD` | `360` – `1600` (clamped) | `420` | Last saved Application Window height in pixels. |

> **Note**: NetSpeedTaskbar does **not** touch `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` or register itself on startup.

### Optional: Launch Automatically at Login

If you want `NetSpeedTaskbar.exe` to start automatically when you sign in, use either of Windows' built-in user mechanisms:

1. **Startup Folder (`shell:startup`)** *(simplest)*:
   - Press `Win + R`, type `shell:startup`, and press **Enter**.
   - Create a shortcut to `run_latest.bat` (automatically tracks future version bumps in `package.json`) or directly to `build\v1.2.1\NetSpeedTaskbar.exe`.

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
3. Optionally remove saved settings and To-Do data:
   ```powershell
   Remove-Item -Path "HKCU:\Software\NetSpeedTaskbar" -Recurse -ErrorAction SilentlyContinue
   Remove-Item -Path "$env:LOCALAPPDATA\NetSpeedTaskbar" -Recurse -ErrorAction SilentlyContinue
   ```

---

## 6. Troubleshooting & FAQ

### Why does my speed match Task Manager even when a VPN is active?
`TelemetryEngine` polls `GetIfTable2` and strictly counts active **physical hardware NICs** (`HardwareInterface == TRUE`, `FilterInterface == FALSE`, `OperStatus == Up`), explicitly excluding `IF_TYPE_TUNNEL` (VPN TUN/TAP), `IF_TYPE_SOFTWARE_LOOPBACK`, and NDIS lightweight filter drivers to prevent 2×–4× double-counting.

### Why did the speed drop to `0 B/s` right after waking from sleep or switching Wi-Fi/Ethernet?
To prevent false multi-GB/s spikes after sleep/hibernation or adapter counter resets, any tick with `elapsedSec > 5.0` or `currOctets < prevOctets` clamps cleanly to `0.0`. Newly connected NICs are baselined on their first tick before contributing deltas.

### Windows Defender flagged my locally compiled MinGW `.exe`
Unsigned MinGW/TDM-GCC `-mwindows` binaries statically linked with `-static-libgcc -static-libstdc++` often trigger machine-learning false positives in Windows Defender.
- **Recommended**: Build with **MSVC** (`scripts\build_msvc.bat` or `cmake --preset msvc-release`), or add your local `build\` directory to **Windows Security → Virus & threat protection → Exclusions** during development.
- Verify embedded metadata anytime via:
  ```powershell
  (Get-Item .\build\v1.2.1\NetSpeedTaskbar.exe).VersionInfo | Format-List *
  ```

### The widget did not launch when I double-clicked it
Another instance of `NetSpeedTaskbar.exe` is likely already running (enforced by the single-instance mutex). Verify with:
```powershell
.\build\v1.2.1\netspeed-ctl.exe status
```
