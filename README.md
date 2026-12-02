# Brother MFC-295CN Fast Driver for Modern macOS

Fixes multi-minute inter-page/inter-job transfer stalls and manual double-sided page-order swaps on the Brother MFC-295CN (`Brother_PrinterDrivers_Inkjet09_1_5_0.dmg`) on modern macOS (e.g. macOS 27).

> **Note on Licensing**: This repository contains only original wrapper code, build scripts, and a PPD patcher. Brother's proprietary `.dmg` and `.ppd` files are **not** included and are excluded via `.gitignore`. You must install Brother's official driver package first; `make` patches your locally installed PPD at build time.

## Root Causes Fixed

1. **Per-page PJL backchannel polling stalls**: When `DEVICE_URI` starts with `usb://`, `rastertobrother145` enables PJL backchannel mode, injects `@PJL USTATUS DEVICE=ON` / `@PJL INFO STATUS`, arms a `SIGALRM` `setitimer()`, and runs `cupsBackChannelRead()` with `sleep(3)`/`sleep(2)` retry loops after every page.
2. **Inter-job `commandtobrother` queries**: The original PPD declares `commandtobrother` (`ReportLevels PJLBidirectional PJLWrite PJLRead`), causing CUPS to queue 1 KB USB backchannel jobs around print jobs.
3. **Swapped pages during manual double-sided printing**: The original PPD sets `*DefaultOutputOrder: Reverse`. When macOS Paper Handling **Page Order** is left on **Automatic**, CUPS reverses the pages (`4, 2` instead of `2, 4`), swapping backs during manual duplexing.
4. **PPD validation & legacy PDE**: The original PPD fails `cupstestppd` due to 5 broken `HagakiAtena`/`HagakiUra` `cupsUIConstraints`/`cupsUIResolver` rules and references an `x86_64`-only `BRSendFax.bundle` PDE.

## What This Project Provides

- **`src/rastertobrother145_fast.c`**: Native `arm64` CUPS raster filter wrapper that runs Brother's `rastertobrother145` with `DEVICE_URI=file:///dev/null` and CUPS backchannel/sidechannel FDs (`3` and `4`) closed. Preserves 100% of Brother's `.bcm` color LUTs, `.icm` ColorSync profiles, halftoning, paper sizes, and HBP output.
- **`scripts/patch_ppd.py`**: Patches your locally installed `Brother MFC-295CN CUPS.gz` PPD into `build/Brother_MFC-295CN_Fast_CUPS.gz` (`rastertobrother145-fast`, `*DefaultOutputOrder: Normal`, `commandtobrother` and broken constraints removed).
- **`src/brother_usb_bench.c`**: Native `arm64` IOKit USB unidirectional diagnostic tool (`--list`, `--send <file.prn>`).

## Prerequisites

Install Brother's official driver package (`Brother_PrinterDrivers_Inkjet09_1_5_0.dmg`) so `/Library/Printers/Brother/Filter/rastertobrother145.bundle` and `/Library/Printers/PPDs/Contents/Resources/Brother MFC-295CN CUPS.gz` exist.

## Build, Verify & Install

```bash
make all
make pkg
make test
sudo ./install.sh
```

To revert to the original Brother driver:

```bash
sudo ./uninstall.sh
```
