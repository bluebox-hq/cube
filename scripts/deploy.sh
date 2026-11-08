#!/usr/bin/env bash
# Deploys (or updates) the Bluebox Cube cloud into one resource group and prints the
# three-character cloud code you type into the cube once. Safe to run again: the code,
# the app registration and the secrets already in Key Vault are kept.
#
#   bash scripts/deploy.sh                      # first run picks a free cloud code
#   GH_APP_ID=123 GH_PEM=~/app.pem bash scripts/deploy.sh
#
# Settings live in ~/bbcube.env (SUB, RG, LOC, NAME, CODE, GH_APP_ID, ...). Run in Azure
# Cloud Shell (Bash) from a clone of the repository.
set -euo pipefail
cd "$(dirname "$0")/.."

ENV_FILE="$HOME/bbcube.env"
# shellcheck disable=SC1090
[ -f "$ENV_FILE" ] && { set -a; . "$ENV_FILE"; set +a; }

SUB="${SUB:-$(az account show --query id -o tsv)}"
RG="${RG:-rg-bbcube}"
LOC="${LOC:-northeurope}"
NAME="${NAME:-bbcube}"
ALPHABET="abcdefghjkmnpqrstuvwxyz23456789" # no i, l, o, 0, 1: nothing to confuse on the cube
say() { printf '\n== %s\n' "$*"; }

az account set --subscription "$SUB"
az extension add --upgrade -n azure-iot -y -o none 2>/dev/null || true

# ---- .NET 10 SDK for the Functions build ---------------------------------------------------
if ! dotnet --list-sdks 2>/dev/null | grep -q '^10\.'; then
  say "installing .NET 10 SDK into ~/.dotnet"
  curl -sSL https://dot.net/v1/dotnet-install.sh | bash -s -- --channel 10.0 > /dev/null
fi
export PATH="$HOME/.dotnet:$PATH" DOTNET_ROOT="$HOME/.dotnet"

# ---- cloud code ----------------------------------------------------------------------------
free() {
  az rest --method post \
    --url "https://management.azure.com/subscriptions/$SUB/providers/Microsoft.Web/checknameavailability?api-version=2024-04-01" \
    --body "{\"name\":\"$NAME-$1\",\"type\":\"Microsoft.Web/sites\"}" --query nameAvailable -o tsv
}
exists() { az functionapp show -g "$RG" -n "$NAME-$1" -o none 2>/dev/null; }
if [ -z "${CODE:-}" ]; then
  for _ in $(seq 1 30); do
    candidate=""
    for _ in 1 2 3; do candidate+="${ALPHABET:RANDOM % ${#ALPHABET}:1}"; done
    if [ "$(free "$candidate")" = "true" ]; then CODE="$candidate"; break; fi
  done
  [ -n "${CODE:-}" ] || { echo "no free cloud code found, run again" >&2; exit 1; }
elif ! exists "$CODE" && [ "$(free "$CODE")" != "true" ]; then
  echo "cloud code $CODE is taken by someone else in Azure; remove CODE from $ENV_FILE and run again" >&2
  exit 1
fi

# ---- app registration for the pairing page -------------------------------------------------
APPID="${APPID:-$(az ad app list --display-name "$NAME-pairing" --query "[0].appId" -o tsv)}"
if [ -z "$APPID" ]; then
  say "creating the app registration $NAME-pairing"
  APPID=$(az ad app create --display-name "$NAME-pairing" --sign-in-audience AzureADMyOrg --query appId -o tsv)
  az ad app update --id "$APPID" --identifier-uris "api://$APPID"
  az ad sp create --id "$APPID" -o none
fi

# ---- GitHub App id: argument, saved, or from an earlier Functions app -----------------------
if [ -z "${GH_APP_ID:-}" ]; then
  for app in $(az functionapp list -g "$RG" --query "[].name" -o tsv 2>/dev/null); do
    GH_APP_ID=$(az functionapp config appsettings list -g "$RG" -n "$app" --query "[?name=='GitHub__AppId'].value | [0]" -o tsv 2>/dev/null || true)
    [ -n "$GH_APP_ID" ] && break
  done
fi

cat > "$ENV_FILE" <<EOF
SUB=$SUB
RG=$RG
LOC=$LOC
NAME=$NAME
CODE=$CODE
APPID=$APPID
GH_APP_ID=${GH_APP_ID:-}
EOF

# ---- infrastructure ------------------------------------------------------------------------
say "deploying $NAME-$CODE in $RG ($LOC)"
az group create -n "$RG" -l "$LOC" -o none
CUBE_CLOUD_CODE="$CODE" az deployment group create -g "$RG" -f infra/main.bicep -p infra/main.bicepparam \
  -p name="$NAME" cloudCode="$CODE" pairingClientId="$APPID" gitHubAppId="${GH_APP_ID:-}" \
  --query properties.outputs -o json > /tmp/bbcube-outputs.json
out() { jq -r ".$1.value" /tmp/bbcube-outputs.json; }
FUNC=$(out functionsName); HOST=$(out functionsHostName); KV=$(out keyVaultName); SCOPE=$(out dpsIdScope)
DPS=$(az iot dps list -g "$RG" --query "[0].name" -o tsv)
cat >> "$ENV_FILE" <<EOF
FUNC=$FUNC
HOST=$HOST
KV=$KV
SCOPE=$SCOPE
DPS=$DPS
DEVICE=\${DEVICE:-cube-01}
EOF

az ad app update --id "$APPID" --web-redirect-uris "https://$HOST/.auth/login/aad/callback" --enable-id-token-issuance true

# ---- secrets -------------------------------------------------------------------------------
ME=$(az ad signed-in-user show --query id -o tsv)
KVID=$(az keyvault show -n "$KV" --query id -o tsv)
if ! az role assignment list --assignee "$ME" --scope "$KVID" --query "[?roleDefinitionName=='Key Vault Secrets Officer']" -o tsv | grep -q .; then
  az role assignment create --role "Key Vault Secrets Officer" --assignee "$ME" --scope "$KVID" -o none
  say "waiting a minute for the Key Vault role"; sleep 60
fi
secret_exists() { az keyvault secret show --vault-name "$KV" -n "$1" -o none 2>/dev/null; }

PEM="${GH_PEM:-$(ls "$HOME"/*bluebox-cube*.private-key.pem 2>/dev/null | head -1 || true)}"
if [ -n "$PEM" ] && [ -f "$PEM" ]; then
  az keyvault secret set --vault-name "$KV" -n github-app-private-key -f "$PEM" -o none && rm -f "$PEM"
  say "GitHub App private key stored in Key Vault, local file removed"
fi
WEBHOOK_SECRET_NEW=""
if ! secret_exists github-webhook-secret; then
  WEBHOOK_SECRET_NEW=$(openssl rand -hex 32)
  az keyvault secret set --vault-name "$KV" -n github-webhook-secret --value "$WEBHOOK_SECRET_NEW" -o none
  printf '%s\n' "$WEBHOOK_SECRET_NEW" > "$HOME/webhook.secret"
fi

# ---- Functions code ------------------------------------------------------------------------
say "building and publishing the Functions"
rm -rf /tmp/bbcube-pub /tmp/bbcube-app.zip
dotnet publish src/Cube.Functions -c Release -o /tmp/bbcube-pub -v q -nologo
(cd /tmp/bbcube-pub && zip -qr /tmp/bbcube-app.zip .)
az functionapp deployment source config-zip -g "$RG" -n "$FUNC" --src /tmp/bbcube-app.zip -o none || true

say "checking the cloud"
ok=""
for _ in $(seq 1 12); do
  status=$(curl -s -o /dev/null -w '%{http_code}' -X POST "https://$HOST/api/devices/hello" -H 'Content-Type: application/json' -d '{}')
  if [ "$status" = "400" ]; then ok=yes; break; fi
  sleep 10
done

OLD=$(az functionapp list -g "$RG" --query "[?name!='$FUNC'].name" -o tsv)
CODE_UP=$(echo "$CODE" | tr '[:lower:]' '[:upper:]')
cat <<EOF

  ┌──────────────────────────────┐
  │   CLOUD CODE:   $CODE_UP          │
  └──────────────────────────────┘
  Type it into the cube when it asks (or set the repository variable CUBE_CLOUD_URL
  to $CODE so release builds have it built in).

  Functions      https://$HOST   $( [ -n "$ok" ] && echo "(answering)" || echo "(NOT answering yet - check the app in the portal)" )
  Pairing page   https://$HOST/api/pair
  Webhook URL    https://$HOST/api/webhooks/github   <- set it in the GitHub App settings
EOF
[ -n "$WEBHOOK_SECRET_NEW" ] && echo "  Webhook secret (new, also in ~/webhook.secret): copy it into the GitHub App now"
[ -z "${GH_APP_ID:-}" ] && echo "  GitHub App id not set yet: run again with GH_APP_ID=<id> GH_PEM=<file.pem>"
if [ -n "$OLD" ]; then
  echo "  Older Functions apps in $RG that the cube no longer uses: $OLD"
  echo "  Remove them with: az functionapp delete -g $RG -n <name>"
fi
