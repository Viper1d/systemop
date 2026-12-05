# SystemOP

One-click system maintenance, cache cleanup, package & firmware updates, and Snapper snapshot pruning for [Omarchy](https://omarchy.org/).

[![Release](https://img.shields.io/github/v/release/Viper1d/systemop)](https://github.com/Viper1d/systemop/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

![SystemOP Screenshot](docs/screenshot.png)

## Features

- **Live Telemetry:** Disk usage (`/` and `/boot`), pending official + AUR updates, cache sizes, systemd service health, and orphan count.
- **User & Browser Cache Cleanup:** Clears Chrome disk/code caches (without touching profiles), `tracker3`, Omarchy image-selector & stale keybindings temp files, `yay`, `mise`, `pip`, and thumbnail caches, and prunes old Omarchy `mise` tool versions without touching personal tools.
- **Omarchy-Safe Updates:** Creates a pre-update Snapper snapshot, refreshes keyrings (`omarchy-keyring` & `archlinux-keyring`), runs `OMARCHY_UPDATE_PACMAN=1 pacman -Syu` in a systemd scope, removes orphaned packages, updates AUR packages and `mise` tools, runs pending Omarchy migrations, and checks firmware (`fwupdmgr`).
- **Pacman & Journal Cleanup:** Clears cached pacman packages (`paccache -rk0` / `paccache -ruk0`) and vacuums systemd journals (`7d` / `50 MB`).
- **Snapshot Pruning:** Deletes all Snapper snapshots except the latest (preserving any booted snapshot) and syncs Limine boot entries (`limine-snapper-sync`).
- **SSD TRIM & System Health:** Runs `fstrim -av` and verifies `btrfs device stats /`, `pacman -Dk`, and systemd units.
- **Omarchy Native:** Live theme accent, Hyprland corner rounding, themed Papercraft app icon, single `pkexec` prompt with Polkit reason, and live language switching (`en`, `sv`, `da`).

## Requirements

Designed for **Omarchy** (Arch Linux + Hyprland).

- **Runtime dependencies:** `qt6-base`, `qt6-declarative`, `qt6-wayland`, `polkit`, `pacman-contrib`
- **Build dependencies (source install):** `gcc`, `make` (`base-devel`)

## Installation

### Option 1: Install from GitHub Release (`x86_64`)

Download the latest `.pkg.tar.zst` package from the [Releases](https://github.com/Viper1d/systemop/releases/latest) page and install it with `pacman`:

```sh
curl -fLO https://github.com/Viper1d/systemop/releases/latest/download/systemop-0.2.2-1-x86_64.pkg.tar.zst
sudo pacman -U systemop-0.2.2-1-x86_64.pkg.tar.zst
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

## License

[MIT](LICENSE)
