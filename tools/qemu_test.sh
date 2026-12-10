#!/usr/bin/env bash
# Boot the real bootloader binary on an emulated Cortex-M4 (QEMU netduinoplus2,
# an STM32F405 board with the same flash geometry as the F411) and check what
# it does with good, tampered and foreign-key images.
#
# Requires: a semihost build in build-arm (see README), qemu-system-arm and
# python3 with `cryptography`. A raw image passed with -kernel is loaded at
# address 0, which the STM32 aliases to flash, exactly like a real boot.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
B=${1:-$ROOT/build-arm}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
SIGN="python3 $ROOT/tools/ironsign.py"

$SIGN sign --key "$ROOT/keys/dev_signing_key.pem" --version 1.0.0+42 --counter 1 "$B/demo_app.bin" -o "$OUT/app_v1.bin" >/dev/null
$SIGN sign --key "$ROOT/keys/dev_rotation_key.pem" --version 1.1.0+43 --counter 1 "$B/demo_app.bin" -o "$OUT/app_rot.bin" >/dev/null
python3 - "$OUT" <<'PY'
# A key the bootloader does not trust.
import sys, pathlib
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
k = Ed25519PrivateKey.generate()
pathlib.Path(sys.argv[1], "evil.pem").write_bytes(k.private_bytes(
    serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
PY
$SIGN sign --key "$OUT/evil.pem" --version 6.6.6 --counter 99 "$B/demo_app.bin" -o "$OUT/app_evil.bin" >/dev/null

run() { # name, expected exit code, expected text, make_flash args...
    local name=$1 want_rc=$2 want_txt=$3; shift 3
    python3 "$ROOT/tools/make_flash.py" --boot "$B/ironboot.bin" "$@" -o "$OUT/$name.bin" >/dev/null
    set +e
    timeout 30 qemu-system-arm -M netduinoplus2 -nographic -monitor none -serial none \
        -semihosting-config enable=on,target=native -kernel "$OUT/$name.bin" >"$OUT/$name.log" 2>&1
    local rc=$?
    set -e
    if [[ $rc -eq $want_rc ]] && grep -q "$want_txt" "$OUT/$name.log"; then
        echo "PASS  $name"
    else
        echo "FAIL  $name (exit $rc, wanted $want_rc and '$want_txt')"; cat "$OUT/$name.log"; exit 1
    fi
    sed 's/^/        | /' "$OUT/$name.log"
}

run valid_image          0 "app: hello from firmware v1.0.0+42" --primary "$OUT/app_v1.bin"
run rotation_key         0 "app: hello from firmware v1.1.0+43" --primary "$OUT/app_rot.bin"
run tampered_payload     1 "payload hash mismatch" --primary "$OUT/app_v1.bin" --tamper-primary 0x400
run tampered_header      1 "bad signature" --primary "$OUT/app_v1.bin" --tamper-primary 0x10
run untrusted_key        1 "bad signature or untrusted key" --primary "$OUT/app_evil.bin"
run empty_flash          1 "no image"
# QEMU does not emulate the STM32 flash controller, so restoring the backup
# cannot write. The point of this case: an unverifiable write fails CLOSED.
run restore_without_flash_controller_fails_closed 1 "flash write/verify failed" --primary "$OUT/app_v1.bin" --tamper-primary 0x400 --backup "$OUT/app_v1.bin"
echo "all QEMU scenarios passed"
