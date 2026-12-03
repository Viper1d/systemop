# SystemOP

One-click system maintenance, cache cleanup, package & firmware updates, and Snapper snapshot pruning for [Omarchy](https://omarchy.org/).

## Features

- **Live Telemetry:** Disk usage (`/` and `/boot`), pending official + AUR updates, cache sizes, systemd service health, and orphan count.
- **User & Browser Cache Cleanup:** Clears Chrome disk/code caches (without touching profiles), `tracker3`, Omarchy image-selector & stale keybindings temp files, `yay`, `mise`, `pip`, and thumbnail caches, and prunes old Omarchy `mise` tool versions without touching personal tools.
- **Omarchy-Safe Updates:** Creates a pre-update Snapper snapshot, refreshes keyrings (`omarchy-keyring` & `archlinux-keyring`), runs `OMARCHY_UPDATE_PACMAN=1 pacman -Syu` in a systemd scope, removes orphaned packages, updates AUR packages and `mise` tools, runs pending Omarchy migrations, and checks firmware (`fwupdmgr`).
- **Pacman & Journal Cleanup:** Clears cached pacman packages (`paccache -rk0` / `paccache -ruk0`) and vacuums systemd journals (`7d` / `50 MB`).
- **Snapshot Pruning:** Deletes all Snapper snapshots except the latest (preserving any booted snapshot) and syncs Limine boot entries (`limine-snapper-sync`).
- **SSD TRIM & System Health:** Runs `fstrim -av` and verifies `btrfs device stats /`, `pacman -Dk`, and systemd units.
- **Omarchy Native:** Live theme accent, Hyprland corner rounding, themed Papercraft app icon, single `pkexec` prompt with Polkit reason, and live language switching (`en`, `sv`, `da`).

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
