#!/usr/bin/env bash
# Generates one Matter factory partition (fctry, NVS) per board: unique passcode, discriminator,
# serial number, QR code and DAC. Test credentials only (VID 0xFFF1, test PAA from the SDK), so
# controllers show "uncertified accessory".
#
# Usage: factory/gen_factory.sh [count] [first serial number]   (default: 6 boards, LK2-001..)
# Output: factory/out/ (git-ignored: passcodes and DAC keys). Back it up, it holds the QR codes.
#
# Requirements: esp-matter-mfg-tool (pip install esp-matter-mfg-tool; default venv ~/esp/mfg-venv)
#               chip-cert (built in esp-matter: connectedhomeip/out/host/chip-cert)
set -euo pipefail

COUNT=${1:-6}
FIRST=${2:-1}
VID=0xFFF1
PID=0x8002          # = CONFIG_DEVICE_PRODUCT_ID in sdkconfig.defaults
DEVICE_TYPE=${DEVICE_TYPE:-0x0101}  # Dimmable Light; 0x010C = Colour Temperature Light (LK_COLOR_TEMPERATURE_LIGHT)
HW_VER=2

HERE=$(cd "$(dirname "$0")" && pwd)
OUT="$HERE/out"
ESP_MATTER_PATH=${ESP_MATTER_PATH:-$HOME/esp/esp-matter}
CHIP="$ESP_MATTER_PATH/connectedhomeip/connectedhomeip"
CHIP_CERT=${CHIP_CERT:-$CHIP/out/host/chip-cert}
MFG_TOOL=${MFG_TOOL:-$(command -v esp-matter-mfg-tool || echo "$HOME/esp/mfg-venv/bin/esp-matter-mfg-tool")}
PAA_CERT="$CHIP/credentials/test/attestation/Chip-Test-PAA-FFF1-Cert.pem"
PAA_KEY="$CHIP/credentials/test/attestation/Chip-Test-PAA-FFF1-Key.pem"
CD_CERT="$CHIP/credentials/test/certification-declaration/Chip-Test-CD-Signing-Cert.pem"
CD_KEY="$CHIP/credentials/test/certification-declaration/Chip-Test-CD-Signing-Key.pem"

mkdir -p "$OUT"

# Certification declaration for exactly this VID/PID, signed with the SDK test CD key.
CD="$OUT/CD-${VID}-${PID}.der"
if [ ! -f "$CD" ]; then
    "$CHIP_CERT" gen-cd --key "$CD_KEY" --cert "$CD_CERT" --out "$CD" --format-version 1 \
        --vendor-id "$VID" --product-id "$PID" --device-type-id "$DEVICE_TYPE" \
        --certificate-id ZIG20142ZB330003-24 --security-level 0 --security-info 0 \
        --version-number 1 --certification-type 0
fi

# One PAI for all boards (VID-scoped, no PID), signed by the SDK test PAA. The PAA is in
# connectedhomeip/credentials/development/paa-root-certs, so chip-tool trusts the chain.
PAI_CERT="$OUT/PAI-Cert.pem"
PAI_KEY="$OUT/PAI-Key.pem"
if [ ! -f "$PAI_CERT" ]; then
    "$CHIP_CERT" gen-att-cert --type i --subject-cn "LED strip Test PAI" --subject-vid "$VID" \
        --valid-from "2026-11-30 00:00:00" --lifetime 4294967295 \
        --ca-key "$PAA_KEY" --ca-cert "$PAA_CERT" --out-key "$PAI_KEY" --out "$PAI_CERT"
fi

for ((i = FIRST; i < FIRST + COUNT; i++)); do
    SERIAL=$(printf "LK2-%03d" "$i")
    if [ -d "$OUT/$SERIAL" ]; then
        echo "$SERIAL exists, skipped (delete $OUT/$SERIAL to regenerate)"
        continue
    fi
    TMP="$OUT/.tmp-$SERIAL"
    rm -rf "$TMP"
    "$MFG_TOOL" --target esp32h2 --size 0x6000 --no-secure-cert-bin \
        --pai -c "$PAI_CERT" -k "$PAI_KEY" -cd "$CD" -cn "LED strip" \
        -v "$VID" --vendor-name "Markus Heiden" -p "$PID" --product-name "LED strip" \
        --hw-ver "$HW_VER" --hw-ver-str "rev $HW_VER" --serial-num "$SERIAL" \
        --mfg-date "$(date +%Y-%m-%d)" --outdir "$TMP" --log-level error
    # out/.tmp-<serial>/<vid>_<pid>/<uuid>/ (holds the partition) -> out/<serial>/
    mv "$(dirname "$(find "$TMP" -name '*-partition.bin' | head -1)")" "$OUT/$SERIAL"
    rm -rf "$TMP"
    echo "$SERIAL: $(grep -h -o 'MT:[A-Z0-9.-]*' "$OUT/$SERIAL"/*-onb_codes.csv 2>/dev/null | head -1)"
done

echo
echo "Flash a board's factory partition (once, does not touch the app):"
echo "  esptool --chip esp32h2 -p <port> write-flash 0x3E0000 $OUT/<serial>/<uuid>-partition.bin"
