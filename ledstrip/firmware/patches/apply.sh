#!/bin/sh
# Applies the patches in this folder to the Matter SDK of the current esp-matter checkout. Safe to repeat.
# Usage: patches/apply.sh   (after sourcing esp-matter/export.sh)
set -eu
dir=$(cd "$(dirname "$0")" && pwd)
sdk="${ESP_MATTER_PATH:?source esp-matter/export.sh first}/connectedhomeip/connectedhomeip"
for p in "$dir"/*.patch; do
    if git -C "$sdk" apply --reverse --check "$p" 2>/dev/null; then
        echo "already applied: $(basename "$p")"
    else
        git -C "$sdk" apply "$p"
        echo "applied: $(basename "$p")"
    fi
done
