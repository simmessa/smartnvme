# SmartNVMe

A small Linux Qt 5 GUI for checking the health of NVMe drives, using
[nvme-cli](https://github.com/linux-nvme/nvme-cli) behind the scenes.

![SmartNVMe screenshot](screenshots/Screenshot_20261219_120451.png)

## Features

- **Dashboard cards** ("Option A" design): one card per drive with a health ring
  (available spare), temperature with session sparkline, life-used %, written-TB
  bar, power-on stats, and a colored OK / Caution / Critical status pill
- Dark theme styled after the mockups (`mockups/mockups.html`)
- **Auto-refresh** with configurable interval (off / 10 s / 30 s / 1 min /
  5 min / 1 hour / custom, max 1 hour), default 5 minutes, persisted via QSettings
- **KDE status-bar (system tray) integration**:
  - Stylized M.2 icon with a health-colored dot (worst drive health)
  - Hover tooltip summarizing every drive
  - Context menu: show/hide, refresh interval, refresh now, sudo toggle, quit
  - Closing the window minimizes to the tray instead of quitting
- Data via `nvme list -o json` + `nvme smart-log <dev> -o json`
- **Root authentication on launch**: SMART log reads need root, so the app
  asks for the root password at startup (skipped if already running as root).
  The password is validated via `sudo -S -v`, kept in memory only (never on
  disk), and every nvme call runs through `sudo -S`. Cancel to continue in
  limited mode (drive list only); re-authenticate later via tray menu →
  "Enter root password…".

## Dependencies

- Qt 5 Widgets (`qt5-qtbase-devel` on Fedora)
- nvme-cli (`nvme-cli` on Fedora)
- CMake + a C++17 compiler

## Build & Run

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/smartnvme
```

### AppImage

```sh
./packaging/build-appimage.sh   # outputs dist/SmartNVMe-x86_64.AppImage
```

Bundles the Qt 5 runtime; `nvme-cli` and `sudo` remain system dependencies
(the app invokes `nvme` through sudo for SMART access).

Note: `nvme list` usually works as a normal user, but `nvme smart-log` requires
root on most systems — tick the sudo checkbox in the app (configure passwordless
sudo for nvme if you don't want a terminal prompt), or run the app with sudo.

## Layout

- `src/nvme.h/.cpp` — async nvme-cli wrapper (QProcess) + SMART verdict logic
- `src/mainwindow.h/.cpp` — Qt UI: drive list + colored health report
- `src/main.cpp` — entry point
## License

MIT — see [LICENSE](LICENSE).
