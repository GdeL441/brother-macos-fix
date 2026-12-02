#!/bin/bash
set -euo pipefail

if [[ $EUID -ne 0 ]]; then
    echo "Please run with sudo: sudo ./install.sh"
    exit 1
fi

ORIG_FILTER="/Library/Printers/Brother/Filter/rastertobrother145.bundle/Contents/MacOS/rastertobrother145"
if [[ ! -x "$ORIG_FILTER" ]]; then
    echo "ERROR: Base Brother driver not found at $ORIG_FILTER"
    echo "Please install Brother_PrinterDrivers_Inkjet09_1_5_0.dmg first."
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUNDLE_SRC="$SCRIPT_DIR/build/rastertobrother145-fast.bundle"
PPD_SRC="$SCRIPT_DIR/build/Brother_MFC-295CN_Fast_CUPS.gz"

if [[ ! -d "$BUNDLE_SRC" || ! -f "$PPD_SRC" ]]; then
    echo "Build artifacts missing; running make all..."
    make -C "$SCRIPT_DIR" all
fi

FILTER_DST="/Library/Printers/Brother/Filter/rastertobrother145-fast.bundle"
PPD_DST="/Library/Printers/PPDs/Contents/Resources/Brother MFC-295CN Fast CUPS.gz"

rm -rf "$FILTER_DST"
cp -R "$BUNDLE_SRC" "$FILTER_DST"
chown -R root:wheel "$FILTER_DST"
chmod 0755 "$FILTER_DST" "$FILTER_DST/Contents" "$FILTER_DST/Contents/MacOS" "$FILTER_DST/Contents/MacOS/rastertobrother145-fast"
chmod 0644 "$FILTER_DST/Contents/Info.plist"

cp "$PPD_SRC" "$PPD_DST"
chown root:admin "$PPD_DST"
chmod 0644 "$PPD_DST"

if lpstat -p Brother_MFC_295CN >/dev/null 2>&1; then
    echo "Updating Brother_MFC_295CN queue to use Fast PPD..."
    lpadmin -p Brother_MFC_295CN -P "$PPD_DST" -E
    echo "Queue updated."
else
    echo "No existing 'Brother_MFC_295CN' queue found."
    echo "Select 'Brother MFC-295CN Fast CUPS' when adding the printer in System Settings."
fi

echo "Installation complete."
