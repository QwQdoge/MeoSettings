# Meo System Diagnostics — Planned Placement

Status: **Planned (not implemented yet)**

This note records where the future **Meo System Diagnostics** capability belongs across **Meo System Monitor (Performance Manager)** and **Meo Settings** so responsibilities stay separated and no duplicate monitoring UI is introduced.

## 1. Meo System Monitor (`meo-kde`, Performance Manager)

Owner of live telemetry, per-process inspection, and trend graphs (`qml/MeoKDE/PerformanceManager.qml`, `native/system/performancecontroller.*`, `native/system/taskmanagercontroller.*`):

- **Performance tab (`Ctrl+2`)**: Add a **Resource Trends & Leak Watch** card tracking sustained memory growth and abnormal file-descriptor (`/proc/<pid>/fd`) or thread growth over time (distinguishing allocator retention from continuous monotonic leaks).
- **User Services tab (`Ctrl+4`)**: Surface unit failure state, restart count, and last exit reason alongside active/inactive status.
- **Process Details tab (`Ctrl+6`)**: Show open FD count, thread count, and cgroup/unit association for the selected PID.
- **Optional Diagnostics tab (`Ctrl+7`)**: Aggregate live System Health status, flagged leaking processes, failed systemd units (`systemctl --failed`), active shutdown inhibitors (`systemd-inhibit --list`), and previous-boot shutdown/journal warnings (`journalctl -b -1 -p warning`).

## 2. Meo Settings (`MeoSettings`)

Owner of lightweight health summaries, policy controls, and repair handoffs—never duplicating heavy live charts from System Monitor:

- **Services & logs (`qml/pages/SystemCenterPage.qml`)**: Primary Settings entry for system stability diagnostics:
  - **System Health summary card**: Overall status (Normal / Attention), failed unit count, and recent boot warning count.
  - **Shutdown Health row**: Last shutdown duration and any unit/inhibitor that delayed power-off.
  - **Quick actions**: Open **Meo System Monitor** for live per-process inspection, or launch **Quick Repair** (`RepairEntry`) for guided remediation.
- **Performance (`qml/pages/PerformancePage.qml`)**: Keep lightweight live CPU/Memory/GPU/power-profile summary plus a direct action to open **Meo System Monitor** for deep leak/process diagnostics.

## 3. Data & Authority Rules

- Read all health, service, inhibitor, and journal facts from authoritative runtime APIs (`systemd` D-Bus / `Meo.System` / `org.meo.SystemTransaction1`), never guessed or hard-coded values.
- Keep privileged or destructive service actions behind `org.meo.SystemTransaction1` / `org.meo.Repair1` with explicit confirmation and post-action verification.
