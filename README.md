# SystemOP

One-click system maintenance, cache cleanup, package & firmware updates, and Snapper snapshot pruning for [Omarchy](https://omarchy.org/).

## Features

- **Live Telemetry:** Disk usage (`/` and `/boot`), pending official + AUR updates, cache sizes, systemd service health, and orphan count.
- **User Cache & Tool Cleanup:** Clears `yay`, `mise`, `pip`, and thumbnail caches and prunes old Omarchy `mise` tool versions without touching personal tools.
- **Updates:** Runs `omarchy-update-mise`, `pacman -Syu`, and `fwupdmgr` metadata/update checks.
- **Pacman & Journal Cleanup:** Prunes old and uninstalled packages (`paccache -rk2` / `paccache -ruk0`) and vacuums systemd journals to 50 MB.
- **Snapshot Pruning:** Deletes all Snapper snapshots except the latest and syncs Limine boot entries (`limine-snapper-sync`).
- **SSD TRIM & Health Check:** Runs `fstrim -av` and verifies systemd units.
- **Omarchy Native:** Live theme accent, Hyprland corner rounding, single `pkexec` prompt, and live language switching (`en`, `sv`, `da`).

## Keyboard Shortcuts

| Key | Action |
| --- | --- |
| `Space` | Run or cancel maintenance |
| `R` | Refresh system diagnostics |
| `A` | Toggle all tasks |
| `1`–`6` | Toggle individual task |
| `L` | Show or hide live output log |
| `?` | Show or hide shortcuts |
| `Esc` | Close overlay or log |
| `Q` | Quit SystemOP |

## Build & Install

```sh
./bin/build
./bin/test
./bin/install
```
