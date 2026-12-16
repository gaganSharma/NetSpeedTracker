# `netspeed-ctl` — Shell Command Center & Dashboard Reference

`netspeed-ctl.exe` is a zero-dependency native C++17 console companion linked directly against `netspeed_core`. It provides both an **interactive live ANSI TUI dashboard** and **scriptable CLI subcommands** for monitoring live network speeds and inspecting `NetSpeedTaskbar` status.

---

## 1. Quick Usage

```powershell
# Launch the interactive 1 Hz live dashboard (default subcommand)
.\build\preview\netspeed-ctl.exe

# Launch with bits/sec units and 500 ms refresh rate
.\build\preview\netspeed-ctl.exe dashboard --bits --interval 500

# Capture a single live reading as JSON (automation / scripting)
.\build\preview\netspeed-ctl.exe snapshot --json

# Inspect widget process status and persisted HKCU configuration
.\build\preview\netspeed-ctl.exe status

# Print full CLI usage
.\build\preview\netspeed-ctl.exe --help
```

---

## 2. Subcommands & Flags

### Subcommands

| Subcommand | Aliases | Description |
| :--- | :--- | :--- |
| `dashboard` *(default)* | `tui` | Starts the flicker-free alternate-screen ANSI live telemetry dashboard & interactive command center. |
| `snapshot` | `once` | Samples one interval via `TelemetryEngine` (`GetIfTable2`), prints the measurement, and exits with code `0`. |
| `status` | — | Checks whether `Local\NetSpeedTaskbar_SingleInstance` is active and displays loaded `HKCU\Software\NetSpeedTaskbar` settings. |
| `help` | `-h`, `--help` | Prints usage, options, and TUI hotkeys. |

### CLI Options

| Flag | Applies To | Description |
| :--- | :--- | :--- |
| `--bytes` | `dashboard`, `snapshot` | Display speeds in IEC bytes (`B/s`, `KB/s`, `MB/s`, `GB/s`). |
| `--bits` | `dashboard`, `snapshot` | Display speeds in SI bits (`bps`, `Kbps`, `Mbps`, `Gbps`). |
| `--interval <ms>` | `dashboard`, `snapshot` | Polling interval in milliseconds (`250`–`5000`, default `1000`). |
| `--json` | `snapshot` | Emit a single-line JSON payload instead of human-readable text. |
| `--ascii` | `dashboard` | Force plain ASCII box borders (`+-|`) and sparkline glyphs (`.:-=+*#%`) for legacy non-UTF-8 terminals. |
| `--no-color` | `dashboard` | Disable ANSI colour escape sequences. |

### Exit Codes

| Exit Code | Meaning |
| :--- | :--- |
| `0` | Success (clean exit or `Ctrl+C` / `Q` from TUI). |
| `1` | Interactive TUI requested when stdin/stdout is not a console TTY (redirected pipe). |
| `2` | Invalid subcommand, unknown flag, or out-of-range `--interval`. |

---

## 3. Live TUI Dashboard

```text
╭─ NetSpeedTaskbar -- Shell Command Center & Dashboard ───────────── [LIVE 1s] ─╮
│  Widget: Running   Units: B/s (IEC)   Uptime: 00:04:18   Samples: 258         │
├───────────────────────────────────────────────────────────────────────────────┤
│  ▼ DOWNLOAD    12.4 MB/s  | Peak: 28.1 MB/s  Avg: 4.2 MB/s   Tot: 1.06 GB     │
│  ▁▁▂▃▅▇█▆▄▃▂▁▁▂▄▆▇▅▃▂▁▁▂▃▄▅▆▇██▇▅▃▂▁▁▂▃▄▅▆▇▆▄▃▂▁▁▂▃▅▆▇▆▅▄▃                   │
│                                                                               │
│  ▲ UPLOAD       1.8 MB/s  | Peak:  5.4 MB/s  Avg: 0.6 MB/s   Tot: 158.4 MB    │
│  ▁▁▁▂▁▁▂▃▂▁▁▁▂▄▃▂▁▁▁▂▃▅▄▃▂▁▁▁▂▃▂▁▁▁▂▄▆▅▃▂▁▁▁▂▃▂▁▁▁▂▃▄▃▂▁▁▁                    │
├───────────────────────────────────────────────────────────────────────────────┤
│  [U] Units  [P] Pause  [R] Reset  [:] Command  [H] Help  [Q] Quit             │
│  > Ready. Press ':' to run a command or 'H' for help.                         │
╰───────────────────────────────────────────────────────────────────────────────╯
```

### Dashboard Metrics
- **Rolling Sparklines**: 60-sample rolling ring buffer auto-scaled dynamically against `max(windowPeak, 1 KB/s)` so idle noise stays flat and active bursts fill the vertical range.
- **Session Peaks & Averages**: Peak rates across the current session and rolling-window averages over the active ring buffer.
- **Cumulative Totals (`Tot`)**: Accumulated strictly from valid deltas (`rate × elapsedSec`) so sleep/resume or NIC resets never corrupt session transfer totals.
- **Clean Terminal Restoration**: Entering TUI mode switches to the alternate screen buffer (`\x1b[?1049h`) and hides the cursor; exiting via `Q`, `Esc`, or `Ctrl+C` unconditionally restores the original console mode, code page, cursor visibility, and main screen buffer.

### Single-Key Hotkeys

| Key | Action |
| :--- | :--- |
| `U` | Toggle units between `B/s (IEC)` and `bps (SI)` live without resetting totals. |
| `P` | Pause or resume telemetry sampling (re-baselines cleanly on resume). |
| `R` | Reset session peaks, totals, uptime, and sparkline history. |
| `:` | Open the inline **Command Bar** at the bottom of the dashboard. |
| `H` or `?` | Toggle the inline command help panel. |
| `Q`, `Esc`, or `Ctrl+C` | Exit cleanly (pressing `Esc` while help or command bar is open closes that panel first). |

### Inline Command Bar Commands (`:`)

| Command | Arguments | Effect |
| :--- | :--- | :--- |
| `units` / `unit` | `bytes` \| `b` \| `iec` \| `bits` \| `bps` \| `si` | Switches live display units. |
| `interval` | `<250..5000>` | Changes the live polling interval in milliseconds. |
| `pause` / `p` | — | Freezes sampling for inspection. |
| `resume` / `unpause` | — | Resumes sampling and re-baselines `TelemetryEngine`. |
| `reset` / `clear` / `r` | — | Clears session peaks, cumulative totals, and sparkline buffers. |
| `status` | — | Re-checks whether `NetSpeedTaskbar.exe` is running and shows the result in the status bar. |
| `help` / `h` / `?` | — | Toggles the inline help panel. |
| `quit` / `exit` / `q` | — | Exits `netspeed-ctl`. |

---

## 4. Scripting with `snapshot --json`

### Output Schema

```json
{
  "tick_ms": 16787625,
  "valid": true,
  "unit": "bytes_per_sec",
  "download_bps": 248.12,
  "upload_bps": 7563.91,
  "download_formatted": "248 B/s",
  "upload_formatted": "7.4 KB/s"
}
```

- `download_bps` and `upload_bps` are always raw **Bytes/sec** (`double`) regardless of `--bits`/`--bytes`, while `unit`, `download_formatted`, and `upload_formatted` reflect the selected display unit.

### PowerShell Example

```powershell
$sample = .\build\preview\netspeed-ctl.exe snapshot --json --bits | ConvertFrom-Json
"Down: $($sample.download_formatted) | Up: $($sample.upload_formatted)"
```
