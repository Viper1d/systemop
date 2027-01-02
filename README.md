# SystemOP

One-click system maintenance, cache cleanup, package & firmware updates, and Snapper snapshot pruning for [Omarchy](https://omarchy.org/).

[![Release](https://img.shields.io/github/v/release/Viper1d/systemop)](https://github.com/Viper1d/systemop/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

![SystemOP Screenshot](docs/screenshot.png)

## Features

- **Live Telemetry:** Disk usage (`/` and `/boot`), pending official + AUR updates, cache sizes, systemd service health, and orphan count.
- **User & Browser Cache Cleanup:** Clears Chrome disk/code caches (without touching profiles), `tracker3`, Omarchy image-selector & stale keybindings temp files, `yay`, `mise`, `pip`, and thumbnail caches, and prunes old Omarchy `mise` tool versions without touching personal tools.
- **Omarchy-Safe Updates:** Acquires `omarchy-update-lock`, creates a pre-update Snapper snapshot (verifying the `systemd-boot` entry when managed), runs `omarchy-update-repo-priority` (Omarchy 4.7+), refreshes keyrings fail-closed via `omarchy-update-keyring`, runs `OMARCHY_UPDATE_PACMAN=1 pacman -Syu` in a systemd scope, removes orphaned packages, verifies the boot chain (`omarchy-update-boot` / `omarchy-boot-sync verify`), updates AUR packages (skipping repo-origin foreign packages) and `mise` tools, runs pending Omarchy migrations, re-verifies the final boot state via `--verify-boot` after AUR upgrades/migrations before clearing the update badge or recommending reboot, and checks firmware (`fwupdmgr`).
- **Pacman & Journal Cleanup:** Clears cached pacman packages (`paccache -rk0` / `paccache -ruk0`) and vacuums systemd journals (`7d` / `50 MB`).
- **Snapshot Pruning *(off by default)*:** Scoped to explicitly selected Snapper configurations (defaults to `root` only), prunes only older automatic (`number`/`timeline`) snapshots while preserving manual snapshots, `important=yes`, the booted snapshot, and the latest automatic snapshot. Requires a read-only preview and confirmation of the exact snapshot IDs before deletion, rechecks for plan drift at execution time, reports actual deletion results, and syncs managed boot entries (`systemd-boot` and/or Limine).
- **SSD TRIM & System Health:** Runs `fstrim -av` and verifies `btrfs device stats /`, `pacman -Dk`, and systemd units.
- **Omarchy Native & Hardened Privilege Boundary:** Live theme accent, Hyprland corner rounding, themed Papercraft app icon, live language switching (`en`, `sv`, `da`), and trusted root-owned helpers under `/usr/lib/systemop/` (`systemop-snapshot-preview` for read-only previews and `systemop-maintenance` for maintenance) — no user-writable temporary scripts are ever executed under `pkexec`.

## Requirements

Designed for **Omarchy** (Arch Linux + Hyprland).

- **Runtime dependencies:** `qt6-base`, `qt6-declarative`, `qt6-wayland`, `polkit`, `pacman-contrib`
- **Build dependencies (source install):** `gcc`, `make` (`base-devel`)

## Installation

### Option 1: Install from GitHub Release (`x86_64`)

Download the latest `.pkg.tar.zst` package from the [Releases](https://github.com/Viper1d/systemop/releases/latest) page and install it with `pacman`:

```sh
curl -fLO https://github.com/Viper1d/systemop/releases/latest/download/systemop-1.0.4-1-x86_64.pkg.tar.zst
sudo pacman -U systemop-1.0.4-1-x86_64.pkg.tar.zst
```

Verify the download with the published checksums if desired:

```sh
curl -fLO https://github.com/Viper1d/systemop/releases/latest/download/SHA256SUMS
sha256sum -c SHA256SUMS
```

### Option 2: Build & Install from Source (`x86_64` / `aarch64`)

This builds the binary with `qmake6`, installs the live-themed Papercraft icon template into `~/.config/omarchy/icons/papercraft/`, and installs the package via `makepkg`:

```sh
git clone https://github.com/Viper1d/systemop.git
cd systemop
./bin/install
```

### Build & Test Only

```sh
./bin/build
./bin/test
```

### Uninstall

```sh
sudo pacman -R systemop
rm -f ~/.config/omarchy/icons/papercraft/systemop.svg.tpl
```

## Usage

Launch **SystemOP** from your Omarchy app launcher or run `systemop` from a terminal.

### Keyboard Shortcuts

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

## Latest Changes & Updates

- **v1.0.4 — Post-Update Final Boot Verification (`SYSTEMOP_HELPER_API=4`):**
  - Bumped trusted helper API to `SYSTEMOP_HELPER_API=4` (in sync with `omarchy-systemop-plugin`) and extracted `verify_boot_state()` with a new `--verify-boot` flag in `helpers/systemop-maintenance`.
  - Updated `buildPostUpdateScript()` to log AUR upgrades and Omarchy migrations, check for boot-hook failure patterns, verify the trusted helper, and run `--verify-boot` before clearing `omarchy.system-update` or emitting `@@REBOOT_REQUIRED`.
  - Cleared `m_rebootRecommended` and marked `sys_update` as `error` whenever post-update verification fails, and re-verified boot state after combined snapshot pruning and system updates.
- **v1.0.3 — Omarchy 4.6.3/4.7 RC Hardening, PlainText Safety & i18n Parity:**
  - Hardened `helpers/systemop-maintenance` (synced with `omarchy-systemop-plugin` v1.0.5) to pass `OMARCHY_PATH` when invoking `omarchy-update-keyring` and `omarchy-update-boot` under `pkexec` (fixing `aarch64` keyring fallback) and expanded boot-hook failure detection to catch both `4.6.3-1` (`Boot hook ... failed`, `mkinitcpio failed for kernel`) and `4.7 RC` messages.
  - Added `Text.PlainText` / `TextEdit.PlainText` on dynamic UI fields in `Main.qml`, completed Danish/Swedish translations for helper trust/API error notices (and removed stale temporary-script keys), and added `isCompatibleHelper` unit tests.
- **v1.0.2 — Pacman Conflict Fix & Actionable Upgrade Errors:**
  - Removed the obsolete `pinta` -> `--needed dotnet-runtime-10.0` injection in `helpers/systemop-maintenance` that conflicted with `dotnet-runtime` (which provides and conflicts with `dotnet-runtime-10.0`) and caused `--noconfirm` upgrades to abort.
  - Pinned `LC_ALL=C` on `pacman -Syu` (matching `omarchy-update-system-pkgs`) and surfaced clearer error hints on failure (`pacman package conflict — run omarchy update`, `pacman file conflict — run omarchy update`, `pacman database locked — see Log`, or `pacman upgrade failed — see Log`).
  - Silenced shellcheck SC2329 on the `EXIT` trap helper in `helpers/systemop-maintenance`.
- **v1.0.1 — Omarchy 4.6.3 / 4.7 RC Compatibility & Boot Verification:**
  - Bumped trusted helper API to `SYSTEMOP_HELPER_API=3` (in sync with `omarchy-systemop-plugin` v1.0.3) and added full `systemd-boot` and dual-loader snapshot sync & verification (`omarchy-boot-sync sync` / `verify`).
  - Aligned updates with Omarchy `4.6.3` and upcoming `4.7 RC`: acquires `omarchy-update-lock`, fails fast on `/var/lib/pacman/db.lck`, pauses/resumes `archlinux-keyring-wkd-sync.timer`, runs `omarchy-update-repo-priority`, refreshes keyrings fail-closed via `omarchy-update-keyring`, verifies the boot chain via `omarchy-update-boot` before offering reboot, filters repo-origin foreign packages + checks `omarchy-pkg-aur-accessible` before AUR upgrades, restarts the shell ahead of pending migrations, and checks `pacman -Qo` + deleted `Hyprland` executables for reboot detection.
  - Added CSV quote stripping for `snapper --csvout list-configs` and Danish/Swedish translations for update-lock contention notices.
- **v1.0.0 — First Stable Release:** Consolidates the hardened root-owned helper architecture, mandatory Snapper preview & plan-drift protection, Omarchy-safe maintenance flow, live theme/language integration, and updated UI screenshot.
- **v0.2.4 — Trusted Root-Owned Helpers:** Removed temporary user-writable `pkexec` scripts and shipped separate root-owned helpers in `/usr/lib/systemop/` (`systemop-snapshot-preview` for read-only preview and `systemop-maintenance` for maintenance), verified via `lstat()` for `root:root` ownership and non-group/world-writable permissions before invoking `pkexec`.
- **v0.2.3 — Mandatory Preview & Plan Drift Recheck:** Blocked snapshot deletion until all selected configurations are previewed (adding **Load Preview (Admin)** for root-only configs), enforced deletion of approved snapshot IDs only, and aborted with a fresh confirmation request if the eligible snapshot set changes before execution.
- **v0.2.2 — Scoped Configs, Retention Policy & Result Reporting:** Added explicit Snapper configuration selector pills, preserved manual (`cleanup` unset) and `important=yes` snapshots alongside booted/latest snapshots, added pre-authorization cleanup plan review, and reported actual per-snapshot deletion results.
- **v0.2.1 — Safer Defaults:** Turned **Prune Snapper Snapshots** off by default.

## License

[MIT](LICENSE)
