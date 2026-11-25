#!/usr/bin/env bash
# Prints the setup QR for one cube: scan it with the phone that is joined to the
# cube's Bluebox-Cube-XXXX network; the setup page opens with the device identity
# filled in (in the URL fragment, which never leaves the phone).
#
#   bash scripts/cube-setup-qr.sh [device-id]      (reads ~/bbcube.env)
#
# Needs RG, DPS, SCOPE, FUNC, HOST (written by the deployment steps in docs/manual-setup.md).
set -euo pipefail
if [ -f "$HOME/bbcube.env" ] && [ -z "${RG:-}" ]; then
  set -a
  # shellcheck disable=SC1091
  . "$HOME/bbcube.env"
  set +a
fi
DEVICE="${1:-${DEVICE:-cube-01}}"
: "${RG:?}" "${DPS:?}" "${SCOPE:?}" "${FUNC:?}" "${HOST:?}"

if ! az iot dps enrollment show -g "$RG" --dps-name "$DPS" --enrollment-id "$DEVICE" -o none 2>/dev/null; then
  az iot dps enrollment create -g "$RG" --dps-name "$DPS" --enrollment-id "$DEVICE" --device-id "$DEVICE" \
    --attestation-type symmetrickey --provisioning-status enabled -o none
fi
KEY=$(az iot dps enrollment show -g "$RG" --dps-name "$DPS" --enrollment-id "$DEVICE" --show-keys \
  --query attestation.symmetricKey.primaryKey -o tsv)
FKEY=$(az functionapp function keys list -g "$RG" -n "$FUNC" --function-name PairingStart --query default -o tsv 2>/dev/null || true)

python3 -c 'import qrcode' 2>/dev/null || python3 -m pip install --user --quiet qrcode
SCOPE="$SCOPE" DEVICE="$DEVICE" KEY="$KEY" HOST="$HOST" FKEY="$FKEY" python3 - <<'PY'
import os, urllib.parse, qrcode
q = lambda v: urllib.parse.quote(v, safe="")
pair = f"https://{os.environ['HOST']}/api/pair/start?code={os.environ['FKEY']}" if os.environ["FKEY"] else ""
url = f"http://192.168.4.1/#s={q(os.environ['SCOPE'])}&d={q(os.environ['DEVICE'])}&k={q(os.environ['KEY'])}&p={q(pair)}"
code = qrcode.QRCode(border=2)
code.add_data(url)
code.print_ascii(invert=True)
print(f"Setup QR for {os.environ['DEVICE']}: join the cube's Wi-Fi first, then scan this with the camera.")
if not pair:
    print("Note: PairingStart has no key yet (Functions not published?) - the cube will pair without the QR on its screen.")
PY
