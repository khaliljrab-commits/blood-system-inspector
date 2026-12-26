# Blood System Inspector

A lightweight, local-only Windows hardware and health dashboard written in [Blood](https://blood-lang.org).
It shows live CPU, per-core load, memory, GPU, storage, network, battery, and thermal readings in a dark crimson UI, flags sustained problems with configurable alert rules, shows process trees with guarded batch termination, logs sessions to CSV, and exports text, HTML, or JSON reports.

**Repository:** https://github.com/khaliljrab-commits/blood-system-inspector · **License:** MIT · **Release:** 1.0.0

![Blood System Inspector dashboard](docs/screenshot-dashboard.png)

## Features

- **Dashboard** — health score, radial CPU / GPU / RAM / storage gauges, trend charts, compact power and network readouts, hardware details, and a health summary.
- **CPU / Memory** — topology, frequency, live load, per-logical-core utilization bars, 60-sample usage charts, a CPU thermal-zone trend chart, and processor details.
- **GPU** — adapters, VRAM, driver details, live load, and GPU load and temperature trend charts (temperature where NVML exposes it).
- **Storage** — capacity and activity per drive, NVMe health (temperature, wear, spare, power-on hours, media errors) with ATA fallback.
- **Network** — adapters with IPv4/MAC, link state and speed, total bytes, live download/upload rates, and 60-sample download and upload trend charts for the primary adapter.
- **Power** — AC state, battery charge, charging state, capacity/health, power rate, voltage, cycle count, and battery charge and discharge-power trend charts.
- **Processes** — searchable, sortable, paginated process list with a parent/child tree view, an inline details pane, multi-select batch termination behind one confirmation, and a user-defined protected-process list.
- **Diagnostics** — single-sample findings from profile-aware rules (CPU, memory, CPU thermal zone, GPU/drive temperature, unusual processes, low disk, outdated GPU drivers, battery health), one-click ignore for suspicious-process findings, and the sustained-alerts card with snooze controls.
- **Sustained alerts** — per-rule on/off switches, thresholds, and sustain windows; best-effort desktop notification, in-app banner, active list, recent history, and 15-minute / 1-hour snooze.
- **Session logging** — append-only CSV of every monitoring tick.
- **Reports** — live text report plus timestamped history copies, self-contained HTML, JSON, clipboard copy, and a shortcut to open the export folder.
- **Tray & startup** — hide to the notification area on close, optional launch with Windows, tray tooltip with live status, and tray alert snooze.
- **Settings** — diagnostic profile, sampling interval (live), alerts master switch and custom alert rules, session logging, tray/startup, accessibility & shortcuts, ignored processes, protected processes, export folder, open data folder, and reset to defaults.
- **Mini monitor** — a compact always-on-top window (468×360 logical) with CPU, memory, GPU load, and CPU thermal-zone tiles, live alert or snooze status, and CPU/memory charts; toggle it with Ctrl+M, the top-bar monitor icon, Settings, or the tray menu. **Esc** or **Full view** restores the full window at its previous position, size, and maximized state.
- **Keyboard shortcuts** — Ctrl+1–9 jump to the first nine pages, Ctrl+0 opens Settings, Ctrl+R opens Reports, Ctrl+M toggles the mini monitor, and Esc cancels a pending termination or leaves mini mode. Controls are keyboard-focusable with Tab / Shift+Tab and activated with Enter / Space.
- **High contrast & small screens** — the palette switches automatically when a Windows contrast theme is active, and can be forced from Settings; the layout narrows the sidebar, stacks the page header and dashboard health strip, and reflows other dense rows below 900 logical points wide, down to 760×520, so 1024×768 displays work at 100% and 125% scaling.

Everything is local: there is no telemetry, network access, account, or admin requirement.

## Requirements

- Windows 10 (64-bit) or Windows 11, x64.
- No installer and no administrator rights needed. A portable build (`vcruntime140.dll`) is included in the release zip.
- A display of at least 1024×768 is recommended (supported at 100% and 125% scaling). The window adapts to the available work area down to 760×520 logical points, uses compact sidebar spacing when short, and switches to a narrow sidebar with stacked headers below 900 logical points wide.

> The executable is not code-signed, so Windows SmartScreen may show a warning the first time you run it.

## Getting started

1. Download and extract `BloodSystemInspector-1.0.0-win64.zip`.
2. Run `BloodSystemInspector.exe` from the extracted folder.
3. Use the sidebar to move between pages. Starting the app again while it is open focuses the existing window instead of opening a second copy.
4. By default the window close button hides the app to the notification area while monitoring continues; change **Settings → Tray & startup → When I close the window** to `exit app` if you prefer the close button to quit. Right-click the tray icon for Open / Mini monitor / Hide / Snooze / Exit.
5. Press **Ctrl+M** (or click the monitor icon at the right of the top bar) for the compact always-on-top mini monitor; press **Esc** or click **Full view** to return.

![CPU per-core utilization and thermal-zone trend](docs/screenshot-cpu-cores.png)

### Keyboard shortcuts

| Keys | Action |
| --- | --- |
| `Ctrl+1` … `Ctrl+9` | Dashboard, CPU, Memory, GPU, Storage, Processes, Network, Power, Diagnostics |
| `Ctrl+0` | Settings |
| `Ctrl+R` | Reports |
| `Ctrl+M` | Toggle the always-on-top mini monitor |
| `Esc` | Cancel a pending process termination; otherwise leave mini mode |
| `Tab` / `Shift+Tab` | Move keyboard focus between controls |
| `Enter` / `Space` | Activate the focused control |

Shortcuts are listed in the app under **Settings → Accessibility & shortcuts**. Characters typed into search fields are not affected, and Ctrl shortcuts work on every page, including while a field is focused.

### Mini monitor

**Ctrl+M**, the top-bar monitor icon, **Settings → Accessibility & shortcuts**, or the tray menu **Mini monitor (always on top)** switch the main window into a compact 468×360 (logical) always-on-top panel. It shows:

- A status line for the most important current state: the first active sustained alert with its details (plus “(+N more)” when several are active), the snooze countdown, “Alerts paused”, or “No sustained alerts active”.
- Four live tiles: CPU usage (cores / threads), memory usage (installed RAM), primary GPU load (short adapter name), and the CPU ACPI thermal zone.
- Two compact 60-sample charts for CPU and memory usage.
- Footer hints and a **Full view** button.

The window is positioned at the bottom-right of the monitor that contains it, scaled for the monitor's DPI, clamped to the work area, and made topmost. Hiding to tray and reopening still works while in mini mode. Leaving mini mode restores the exact previous placement (including a maximized window). Mini mode is session-only and is not saved to `settings.txt`.

![Mini monitor](docs/screenshot-mini-monitor.png)

### High contrast & accessibility

- **Automatic high contrast** — when Windows reports an active contrast theme (`SPI_GETHIGHCONTRAST` / `HCF_HIGHCONTRASTON`), Inspector switches to a high-contrast palette automatically; the setting is re-checked on every monitoring tick so toggling the Windows theme takes effect live.
- **Manual toggle** — **Settings → Accessibility & shortcuts → High contrast palette** lets you enable the high-contrast palette on any Windows theme. It is stored as `high_contrast=on|off` in `settings.txt`; turning it off returns to the Blood dark palette unless a Windows contrast theme is active.
- **High-contrast palette** — pure black background and surfaces, white text and 1 px borders, muted text at `#D6D6D6`, a yellow accent (`#FFFF00`) with black text on accent stamps/buttons, bright red (`#FF5555`) critical, amber (`#FFB000`) warning, green (`#33FF99`) success, and chart bars that stay distinguishable from tracks. Status is always conveyed by text as well as color.
- **Keyboard focus** — every clickable control (pills, cards, nav items, top-bar icons, process rows, links) is focusable with **Tab / Shift+Tab** and activated with **Enter / Space**. A pending termination can be cancelled with **Esc**.
- **Readable targets** — buttons are 30 pt high, nav items 30–34 pt, tappable process checkboxes 22 pt, and the active alerts banner and confirm card use clear text labels alongside color.
- **Reduced motion** — no custom animations are added by the app; the toolkit's motion preference is respected.

![High contrast dashboard](docs/screenshot-high-contrast.png)

![High contrast mini monitor](docs/screenshot-high-contrast-mini.png)

### Small screens and display scaling

- **Window sizing** — `fit_window_size` now clamps between **760×520** (minimum) and **980×620** logical points. On 1024×768 at 100% the window opens at 980×620; at 125% scaling the logical work area is about 819×576, so the window opens at 787×530 and stays fully on-screen. The app is per-monitor DPI aware and the native mini-mode sizing uses the window's DPI and monitor work area.
- **Responsive layout** — below 900 logical points wide, the sidebar narrows to 176 pt and the top/bottom bars use 16 pt padding. Page headers stack their title/subtitle above the right-aligned links. The Dashboard replaces the tall Health card with a full-width Health strip above a full-width 2×2 gauge grid. Diagnostics wraps the snooze row into two lines, long trend-chart subtitles and titles shorten, and the keyboard-shortcut list uses a fixed key column with wrapping descriptions.
- **Live resize** — the app tracks window resize events, so resizing the window (or entering/leaving mini mode) updates the responsive breakpoints immediately.

![Narrow dashboard at 800×560 logical](docs/screenshot-narrow-dashboard.png)

![Narrow diagnostics page](docs/screenshot-narrow-diagnostics.png)

### Custom alerts and snooze

Alerts are evaluated continuously while **alerts on** is selected (Settings → Monitoring alerts, or the Diagnostics page). Each rule can be switched on or off and tuned in **Settings → Custom alert rules**; changes are saved immediately and apply from the next sample.

| Rule | Default threshold | Default sustain | Severity |
| --- | --- | --- | --- |
| CPU usage | ≥ 85% | 5 s | Medium, High at +7, Critical at +12 |
| Memory usage | ≥ 90% | 5 s | Medium, High at +7, Critical at +12 |
| CPU ACPI thermal zone | ≥ 90 °C | 10 s | Medium, High at +5, Critical at +10 |
| Drive used / low space | ≥ 90% or Windows Low/Critical | 10 s | Medium / Critical |
| Low battery on battery | ≤ 20% | 10 s | High, Critical at half the threshold |

Editable ranges: CPU, memory, and disk 5–99%; thermal zone 40–110 °C; battery 5–50%; sustain 1–300 s. Thresholds step by 5 and sustain by 1 second. Turning alerts off pauses evaluation; the rules are kept and take effect again when alerts are turned back on.

- **Snooze** — from the Diagnostics alerts card or the tray icon menu, choose **15 min** or **1 hour**. While snoozed, alert evaluation is suspended, the Diagnostics card shows the remaining time with a **Clear snooze** action, and evaluation resumes automatically when the timer expires. Snooze is session-only and is not written to `settings.txt`.
- Active alerts appear in a bordered banner on the Dashboard and in the Diagnostics card. Triggered alerts are kept in a session history (last 30, five most recent shown) that you can clear.
- Desktop notifications use the Windows notification area and are best effort — Focus Assist or notification settings can suppress them.

![Diagnostics sustained alerts with snooze](docs/screenshot-alerts-snooze.png)

![Custom alert rules in Settings](docs/screenshot-alert-rules.png)

### Diagnostic profiles

| Profile | CPU medium/high/critical | Memory medium/high/critical | CPU temp medium/high/critical (°C) | GPU temp medium/high/critical (°C) |
| --- | --- | --- | --- | --- |
| Balanced | 80 / 90 / 97% | 85 / 92 / 97% | 85 / 92 / 97 | 80 / 88 / 95 |
| Strict | 70 / 85 / 95% | 75 / 88 / 95% | 80 / 88 / 94 | 75 / 84 / 92 |
| Relaxed | 88 / 95 / 99% | 92 / 97 / 99% | 90 / 95 / 99 | 85 / 92 / 98 |

Profiles control the single-sample diagnostic findings and the health score. Sustained alert rules have their own configurable thresholds listed above. The default profile is **Balanced**.

### Processes: tree, details, batch termination, and protections

- **Tree view** — toggles a parent/child layout built from each process's parent PID; children are indented under their parent. Orphans and cycles are still shown as roots so nothing is hidden. Search and sort (CPU or Memory) apply before the tree layout.
- **Details pane** — click a process name (or its PID line) to expand details directly under its row: PID, parent PID, thread count, CPU usage, memory share, working set, private bytes, executable path, and termination status. Click **Close details** or select another row.
- **Batch selection** — tick the `SEL` box on rows, use **Select page / Unselect page** to toggle every selectable process on the current page, or use **Add to batch selection / Remove from batch** in the details pane. The selection toolbar shows the count, **Clear**, and **End selected (N)**. Selections survive paging, sorting, and searching; PIDs that have exited are dropped automatically on the next sample.
- **Confirmation** — **End** on a row or **End selected (N)** opens a single confirmation card naming up to four processes and the total count. Nothing is terminated until you press **End process** or **End N processes**. Windows `TerminateProcess` then runs for each PID and the result line reports how many ended and how many were refused or failed.
- **Protections** — processes with PID ≤ 4, Inspector's own process, and any process whose name matches **Settings → Protected processes** cannot be ticked, selected for a batch, or ended. They show a `-` box and a **Protected** / **Current** action label, and their details pane explains why. The protected list is comma-separated, case-insensitive, exact-name matching (for example `explorer.exe, lsass.exe`). The rules are enforced again in the request handlers, not only in the UI.

![Process tree view](docs/screenshot-processes-tree.png)

![Process details pane](docs/screenshot-process-details.png)

### Session CSV logging

Start and stop logging from **Settings → Session logging (CSV)**. Files are written to:

```
%APPDATA%\BloodSystemInspector\logs\session-YYYYMMDD-HHMMSS.csv
```

Each row is appended as it is sampled. Columns:

`timestamp_ms, unix_seconds, uptime_s, cpu_percent, cpu_temp_c, memory_percent, memory_available_gib, primary_gpu_percent, primary_gpu_temp_c, system_drive_free_gib, system_drive_used_percent, disk_read_bps, disk_write_bps, network_download_bps, network_upload_bps, battery_percent, power_rate_mw, active_alerts, finding_count`

Unavailable readings are written as empty fields. A session stops automatically after 250,000 rows. Logging is not resumed automatically on the next launch.

### Reports

The Diagnostics findings and the Reports page are regenerated every monitoring tick. From **Reports** you can:

- **Save text** — writes `BloodSystemInspector-report.txt` plus a timestamped copy in the export folder.
- **Save HTML** — writes a self-contained dark-themed report (`BloodSystemInspector-report-YYYYMMDD-HHMMSS.html`).
- **Save JSON** — writes machine-readable data with schema `blood-system-inspector/report/v1` (`...json`).
- **Copy** — puts the text report on the clipboard.
- **Open folder** — opens the export folder in File Explorer.

By default the export folder is your user profile folder. Set another folder in **Settings → Report export folder**; it is created automatically when needed.

Default report location: `%USERPROFILE%\BloodSystemInspector-report.txt`.

### Tray & startup

- The tray icon shows live CPU/RAM usage in its tooltip, or the number of active alerts. Double-click it to reopen the window.
- Tray menu: **Open**, **Mini monitor (always on top)**, **Hide to tray**, **Snooze alerts 15 min**, **Snooze alerts 1 hour**, **Exit**. Choosing **Mini monitor** while the window is hidden opens it directly in mini mode; choosing it again restores the full window. Snoozing from the tray updates the same session snooze shown on Diagnostics and in the mini monitor.
- **Start with Windows** registers the current executable path under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` as `"<path>" --minimized`. It does not require administrator rights. If you move the executable, toggle the setting off and on again.
- **Hide to tray** and close-to-tray keep the monitor task running; choose tray menu **Exit** (or disable close-to-tray and close the window) to stop the app.
- If the tray icon cannot be created in a session, closing the window exits normally instead of hiding it.

![Tray and startup settings](docs/screenshot-settings-tray.png)

### Trend charts

All history charts keep the last 60 samples (30 seconds at the 0.5 s interval, up to two minutes at 2 s). Readings that are unavailable are never charted; the card says **Unavailable - no readings collected in this session.** instead of drawing zero bars.

- **CPU** — CPU usage (0–100%) and CPU ACPI thermal zone (0–110 °C, peak shown).
- **GPU** — GPU load (0–100%) and GPU temperature (0–110 °C, peak shown).
- **Network** — primary adapter download and upload rates in MiB/s, auto-scaled to a round full-scale ceiling with the peak printed above the chart.
- **Power** — battery charge (0–100%) and battery discharge power in W (auto-scaled, 0 W while charging or on AC), shown when a battery is present.
- **Dashboard / Memory** — CPU usage and memory usage.

![Network download and upload trend charts](docs/screenshot-network-trends.png)

## Data and privacy

| What | Where |
| --- | --- |
| Settings | `%APPDATA%\BloodSystemInspector\settings.txt` |
| Session logs | `%APPDATA%\BloodSystemInspector\logs\` |
| Reports | Export folder (default `%USERPROFILE%`) |

`settings.txt` stores the diagnostic profile, sampling interval, ignore list, protected-process list, export folder, alerts master switch, close-to-tray preference, manual high-contrast flag (`high_contrast=on|off`), and one rule line per alert (`alert_cpu`, `alert_memory`, `alert_temp`, `alert_disk`, `alert_battery`, each as `on|off:threshold:seconds`). Tray snooze, alert snooze, mini-monitor mode, and logging state are session-only.

The app does not make network connections, send telemetry, or modify the system beyond the optional **Start with Windows** registry value you explicitly enable. Process termination only happens after an explicit confirmation and refuses Windows system processes (PID ≤ 4), Inspector itself, and names on your protected list. Settings and logs are managed with **Open data folder** / **Reset settings** in Settings.

## Sensor notes and limitations

Some readings depend on what Windows and the hardware expose; the app shows **Unavailable** rather than inventing values:

- **CPU temperature** is the Windows ACPI thermal zone (`Thermal Zone Information` PDH counter, typically `\_TZ.THRM`), a best-effort reading — not a direct Ryzen/Intel die sensor. It can be coarse, absent on some systems, or require firmware support.
- **Per-core CPU utilization** comes from `NtQuerySystemInformation(SystemProcessorPerformanceInformation)` idle/kernel/user time deltas per logical processor (no admin rights or driver). The first sample after launch establishes the baseline, so bars start at 0%.
- **GPU temperature/fan** come from NVML when an NVIDIA GPU is present; utilization and memory come from Windows PDH/DXGI. Other GPUs may not expose temperature. The GPU temperature chart uses the primary adapter (largest dedicated VRAM).
- **Network rates** come from IP Helper per-address byte counters; the trend charts follow the same primary adapter selection used by the Dashboard. A sample is only charted when both download and upload rates are reported.
- **Battery discharge power** is derived from the battery's signed power rate (negative on discharge); it reads 0 W while charging or on AC. Battery health/capacity depends on the driver exposing design/full-charge capacity and cycle count.
- **Storage health** uses NVMe SMART/IOCTLs where available with ATA predict-failure fallback.
- **Process details** such as the executable path and private bytes depend on the process being openable for query; protected processes may show Unavailable.
- Desktop notifications are best effort and may be suppressed by Focus Assist.
- UI is English-only and Windows-only. The application executable is not code-signed.

## Build from source

Requirements: Blood 0.0.22, LLVM/Clang, and the Windows SDK (the project was developed with the toolchain configured for MSVC 14.29 + Windows SDK 10.0.26100 headers/libraries).

```powershell
# check, test, lint and build
blood check
blood test
blood lint app alerts detect diagnostics logging monitor platform reports settings
.\scripts\build-release.ps1
```

`scripts\build-release.ps1` runs the checks (unless `-SkipTests`), builds an optimized release binary, switches the PE subsystem to Windows GUI (so no console window appears), stages `BloodSystemInspector.exe` with the documentation and `vcruntime140.dll`, and writes:

```
dist\BloodSystemInspector-1.0.0-win64\
dist\BloodSystemInspector-1.0.0-win64.zip
dist\SHA256SUMS.txt
```

For development only:

```powershell
blood build inspector.app.main -o inspector-ui.exe   # UI binary
blood run inspector.main                             # one-shot CLI monitor readout
```

## Project layout

| Path | Purpose |
| --- | --- |
| `app/` | UI state, theme (dark + high contrast), pages, widgets, mini monitor, charts (usage, trend, compact), gauges, icons, runner |
| `detect/` | Hardware detection (CPU, per-core CPU, memory, GPU, storage, network, power, thermal, processes, system) |
| `monitor/` | Snapshot model (including per-core readings) and async monitoring engine |
| `diagnostics/` | Rule engine and threshold profiles |
| `alerts/` | Sustained-threshold alert engine, custom-rule evaluation, and notification helper |
| `logging/` | CSV session logging |
| `reports/` | Text, HTML, and JSON report rendering and export helpers |
| `settings/` | Persistent settings, alert rule preferences, clamping, and parsing |
| `platform/`, `native/` | Minimal Windows FFI shims (PDH, DXGI, IP Helper, battery, thermal, per-core CPU counters, process tree/termination, Notification Area/clipboard, single-instance guard, mini-mode window placement/topmost, high-contrast detection) |
| `docs/` | Screenshots |
| `scripts/` | Release build script |

## License

MIT — see [LICENSE](LICENSE). Third-party components are noted in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
