# SmartNVMe

A small Linux Qt 5 GUI for checking the health of NVMe drives, using
[nvme-cli](https://github.com/linux-nvme/nvme-cli) behind the scenes.

## Features

- Lists all NVMe controllers via `nvme list -o json`
- Shows SMART/health data per drive via `nvme smart-log <dev> -o json`:
  - Overall health verdict (OK / Caution / Critical) with plain-language explanation
  - Critical warning bits, temperature, life used %, available spare vs threshold
  - Data read/written, media errors, error-log entries
  - Power-on hours, power cycles, unsafe shutdowns, time above warning temp
  - Raw smart-log JSON for full details
- Optional "Run nvme via sudo" toggle (SMART log reads need root)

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

Note: `nvme list` usually works as a normal user, but `nvme smart-log` requires
root on most systems — tick the sudo checkbox in the app (configure passwordless
sudo for nvme if you don't want a terminal prompt), or run the app with sudo.

## Layout

- `src/nvme.h/.cpp` — async nvme-cli wrapper (QProcess) + SMART verdict logic
- `src/mainwindow.h/.cpp` — Qt UI: drive list + colored health report
- `src/main.cpp` — entry point