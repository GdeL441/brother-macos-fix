#!/bin/bash
set -euo pipefail

if [[ $EUID -ne 0 ]]; then
    echo "Please run with sudo: sudo ./uninstall.sh"
    exit 1
fi

ORIG_PPD="/Library/Printers/PPDs/Contents/Resources/Brother MFC-295CN CUPS.gz"
FAST_PPD="/Library/Printers/PPDs/Contents/Resources/Brother MFC-295CN Fast CUPS.gz"
FAST_BUNDLE="/Library/Printers/Brother/Filter/rastertobrother145-fast.bundle"

if lpstat -p Brother_MFC_295CN >/dev/null 2>&1 && [[ -f "$ORIG_PPD" ]]; then
    echo "Reverting Brother_MFC_295CN queue to original Brother PPD..."
    lpadmin -p Brother_MFC_295CN -P "$ORIG_PPD" -E
fi

rm -rf "$FAST_BUNDLE"
rm -f "$FAST_PPD"

echo "Uninstall complete."
