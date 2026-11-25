#!/usr/bin/env bash
# Deploys (or updates) the Bluebox Cube cloud into one resource group and prints the
# three-character cloud code you type into the cube once. Safe to run again: the code,
# the app registration and the secrets already in Key Vault are kept.
#
#   bash scripts/deploy.sh                      # first run picks a free cloud code
#   GH_APP_ID=123 GH_PEM=~/app.pem bash scripts/deploy.sh
#
# It asks once for every install parameter, so pairing a cube later needs only its code:
#   GitHub App id and private key, your GitHub login and the App's installation id,
#   the Bluebox MCP URL, access token and (optional) workspace, and (optional) your
#   Dynatrace environment URL, platform token, and the ingest token and OTLP endpoint
#   for the cloud's own logs, metrics and spans (ADR 0025).
# Tokens are typed hidden and go straight to Key Vault (bluebox-token, dynatrace-url,
# dynatrace-credential, dynatrace-ingest-token, dynatrace-otlp-endpoint): never on a
# command line, never in ~/bbcube.env or Bicep.
# On a re-run each stored token is kept unless you answer "n" to "keep it?".
# Without a terminal (CI) the values come from the environment: BLUEBOX_TOKEN,
# DYNATRACE_URL, DYNATRACE_TOKEN, DYNATRACE_INGEST_TOKEN, DYNATRACE_OTLP_ENDPOINT;
# anything missing is skipped.
#
# Re-deploying next to an older Functions app (e.g. bbcube-func-<suffix>): a Flex Consumption
# plan holds one site only, so before the deployment the script reads GitHub__AppId from the
# old app, then asks "Delete <app>? [y/N]" and stops with the az command if you say no (or if
# there is no terminal). Key Vault, IoT Hub, DPS and the secrets are never touched.
#
# Settings live in ~/bbcube.env (SUB, RG, LOC, NAME, CODE, GH_APP_ID, OWNER_LOGIN, ...).
# Run in Azure Cloud Shell (Bash) from a clone of the repository.
set -euo pipefail
cd "$(dirname "$0")/.."

ENV_FILE="$HOME/bbcube.env"
VOICE_LOCATION_ARG="${VOICE_LOCATION:-}" # given on the command line: wins over the saved value
# shellcheck disable=SC1090
[ -f "$ENV_FILE" ] && { set -a; . "$ENV_FILE"; set +a; }

SUB="${SUB:-$(az account show --query id -o tsv)}"
RG="${RG:-rg-bbcube}"
LOC="${LOC:-northeurope}"
NAME="${NAME:-bbcube}"
# Region of the Azure AI Services resource for talking to the cube (ADR 0008); default: the same as everything else.
VOICE_LOCATION="${VOICE_LOCATION_ARG:-${VOICE_LOCATION:-$LOC}}"
ALPHABET="abcdefghjkmnpqrstuvwxyz23456789" # no i, l, o, 0, 1: nothing to confuse on the cube
say() { printf '\n== %s\n' "$*"; }
interactive() { [ -t 0 ]; }
# ask VAR "question" [default]: keeps a value already set (environment or ~/bbcube.env).
ask() {
  local var=$1 question=$2 default=${3:-} answer=""
  [ -n "${!var:-}" ] && return 0
  if interactive; then
    read -rp "$question${default:+ [$default]}: " answer
  fi
  printf -v "$var" '%s' "${answer:-$default}"
}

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

# ---- install parameters (not secret) --------------------------------------------------------
say "install parameters (Enter = default or leave empty; asked only once, kept in $ENV_FILE)"
ask GH_APP_ID "GitHub App id (empty = set it later)"
ask OWNER_LOGIN "Your GitHub login (for 'Assigned to me' and merge comments; empty = ask on the pairing page)"
ask OWNER_INSTALLATION_ID "GitHub App installation id (github.com/settings/installations/<id>; empty = ask on the pairing page)"
ask BLUEBOX_MCP_URL "Bluebox MCP URL" "https://app.bluebox.ai/v1/mcp"
ask BLUEBOX_WORKSPACE_ID "Bluebox workspace id (optional, empty = the token's default)"
ask BLUEBOX_WORKSPACE_NAME "Bluebox workspace name shown on the cube (optional)"
case "${OWNER_INSTALLATION_ID:-}" in
  '' | *[!0-9]*) [ -n "${OWNER_INSTALLATION_ID:-}" ] && echo "  installation id must be a number; ignored" >&2; OWNER_INSTALLATION_ID="" ;;
esac

{
  printf 'SUB=%q\nRG=%q\nLOC=%q\nNAME=%q\nCODE=%q\nAPPID=%q\nGH_APP_ID=%q\n' \
    "$SUB" "$RG" "$LOC" "$NAME" "$CODE" "$APPID" "${GH_APP_ID:-}"
  printf 'VOICE_LOCATION=%q\n' "$VOICE_LOCATION"
  printf 'OWNER_LOGIN=%q\nOWNER_INSTALLATION_ID=%q\nBLUEBOX_MCP_URL=%q\nBLUEBOX_WORKSPACE_ID=%q\nBLUEBOX_WORKSPACE_NAME=%q\n' \
    "${OWNER_LOGIN:-}" "${OWNER_INSTALLATION_ID:-}" "$BLUEBOX_MCP_URL" "${BLUEBOX_WORKSPACE_ID:-}" "${BLUEBOX_WORKSPACE_NAME:-}"
} > "$ENV_FILE"

# ---- one site per Flex Consumption plan ----------------------------------------------------
# A Flex Consumption plan accepts exactly one site. An older Functions app (e.g. bbcube-func-<suffix>)
# still on $NAME-plan would make the deployment of $NAME-$CODE fail, so it has to go first. Its
# GitHub App id was read above and is already in $ENV_FILE; Key Vault, IoT Hub, DPS and the secrets
# stay as they are. Nothing is deleted without a "y" at the prompt.
PLAN_ID="/subscriptions/$SUB/resourceGroups/$RG/providers/Microsoft.Web/serverfarms/$NAME-plan"
ON_PLAN=$(az functionapp list -g "$RG" -o json 2>/dev/null \
  | jq -r --arg plan "$PLAN_ID" --arg new "$NAME-$CODE" \
      '.[] | select(((.appServicePlanId // "") | ascii_downcase) == ($plan | ascii_downcase)
                    and (.name | ascii_downcase) != ($new | ascii_downcase)) | .name' \
  || true) # no resource group yet = nothing on the plan
for app in $ON_PLAN; do
  echo
  echo "Function App $app uses the Flex Consumption plan $NAME-plan, which the new app $NAME-$CODE needs."
  echo "A Flex Consumption plan can hold only one site."
  answer=""
  if interactive; then
    read -rp "Delete $app (the plan, Key Vault, IoT Hub, DPS and secrets are kept)? [y/N] " answer
  fi
  case "$answer" in
    y | Y | yes | Yes)
      say "deleting $app"
      az functionapp delete -g "$RG" -n "$app" --keep-empty-plan -o none
      ;;
    *)
      echo "Not deleting $app. Remove it yourself and run again:" >&2
      echo "  az functionapp delete -g $RG -n $app --keep-empty-plan" >&2
      exit 1
      ;;
  esac
done

# ---- infrastructure ------------------------------------------------------------------------
# The account running this install owns the install-time defaults and the install-level secrets:
# only it may pair a cube with them (PairingClaim), and only its cubes read them (SourceFactory).
ME=$(az ad signed-in-user show --query id -o tsv)
say "deploying $NAME-$CODE in $RG ($LOC)"
az group create -n "$RG" -l "$LOC" -o none
CUBE_CLOUD_CODE="$CODE" az deployment group create -g "$RG" -f infra/main.bicep -p infra/main.bicepparam \
  -p name="$NAME" cloudCode="$CODE" pairingClientId="$APPID" gitHubAppId="${GH_APP_ID:-}" \
  -p blueboxMcpUrl="$BLUEBOX_MCP_URL" blueboxWorkspaceId="${BLUEBOX_WORKSPACE_ID:-}" \
     blueboxWorkspaceName="${BLUEBOX_WORKSPACE_NAME:-}" ownerObjectId="$ME" ownerGitHubLogin="${OWNER_LOGIN:-}" \
     ownerGitHubInstallationId="${OWNER_INSTALLATION_ID:-0}" voiceLocation="$VOICE_LOCATION" \
  --query properties.outputs -o json > /tmp/bbcube-outputs.json
out() { jq -r ".$1.value" /tmp/bbcube-outputs.json; }
FUNC=$(out functionsName); HOST=$(out functionsHostName); KV=$(out keyVaultName); SCOPE=$(out dpsIdScope); VOICE=$(out voiceName)
DPS=$(az iot dps list -g "$RG" --query "[0].name" -o tsv)
{
  printf 'FUNC=%q\nHOST=%q\nKV=%q\nSCOPE=%q\nDPS=%q\n' "$FUNC" "$HOST" "$KV" "$SCOPE" "$DPS"
  echo 'DEVICE=${DEVICE:-cube-01}'
} >> "$ENV_FILE"

az ad app update --id "$APPID" --web-redirect-uris "https://$HOST/.auth/login/aad/callback" --enable-id-token-issuance true

# ---- secrets -------------------------------------------------------------------------------
KVID=$(az keyvault show -n "$KV" --query id -o tsv)
if ! az role assignment list --assignee "$ME" --scope "$KVID" --query "[?roleDefinitionName=='Key Vault Secrets Officer']" -o tsv | grep -q .; then
  az role assignment create --role "Key Vault Secrets Officer" --assignee "$ME" --scope "$KVID" -o none
  say "waiting a minute for the Key Vault role"; sleep 60
fi
secret_exists() { az keyvault secret show --vault-name "$KV" -n "$1" -o none 2>/dev/null; }

PEM="${GH_PEM:-$(ls "$HOME"/*bluebox-cube*.private-key.pem 2>/dev/null | head -1 || true)}"
if [ -z "$PEM" ] && ! secret_exists github-app-private-key && interactive; then
  read -rp "Path to the GitHub App private key .pem (empty = later): " PEM
  PEM="${PEM/#\~/$HOME}"
fi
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

# Writes a value to Key Vault through a private temp file: never on a command line, never echoed.
# Returns az's status; the file is removed either way.
put_secret() {
  local name=$1 tmp status=0
  tmp=$(mktemp)
  chmod 600 "$tmp"
  printf '%s' "$2" > "$tmp"
  az keyvault secret set --vault-name "$KV" -n "$name" -f "$tmp" -o none || status=$?
  shred -u "$tmp" 2>/dev/null || rm -f "$tmp"
  return $status
}
# install_secret NAME "question" ENVVAR hidden|visible: asks once, keeps a stored value unless told not to.
install_secret() {
  local name=$1 question=$2 envvar=$3 mode=$4 value="${!3:-}" keep=""
  if secret_exists "$name"; then
    [ -z "$value" ] && { interactive || return 0; read -rp "$question is stored in Key Vault. Keep it? [Y/n] " keep; }
    case "$keep" in n | N | no | No) ;; *) [ -z "$value" ] && return 0 ;; esac
  fi
  if [ -z "$value" ] && interactive; then
    if [ "$mode" = hidden ]; then read -rsp "$question (input hidden, empty = skip): " value; echo; else read -rp "$question (empty = skip): " value; fi
  fi
  if [ -n "$value" ]; then
    if put_secret "$name" "$value"; then
      echo "  $name stored in Key Vault"
    else
      echo "  $name could NOT be stored in Key Vault (see the error above); nothing was changed. Fix it and run again." >&2
      exit 1
    fi
  fi
  printf -v "$envvar" '%s' ""
}

say "tokens (stored in Key Vault only)"
install_secret bluebox-token "Bluebox access token (Bluebox > Account > Access tokens)" BLUEBOX_TOKEN hidden
install_secret dynatrace-url "Dynatrace environment URL, e.g. https://abc12345.apps.dynatrace.com (optional)" DYNATRACE_URL visible
if secret_exists dynatrace-url; then
  install_secret dynatrace-credential "Dynatrace platform token (scopes: storage:buckets:read, storage:events:read, storage:metrics:read, storage:entities:read, storage:logs:read)" DYNATRACE_TOKEN hidden
fi
# Independent of the source URL above: telemetry export needs only the ingest token and the OTLP endpoint.
install_secret dynatrace-ingest-token "Dynatrace ingest token for the cloud's logs, metrics and spans, optional (Access tokens; scopes: logs.ingest, metrics.ingest, openTelemetryTrace.ingest)" DYNATRACE_INGEST_TOKEN hidden

# The OTLP endpoint of an environment: the apps host becomes the classic API host
# (abc12345.apps.dynatrace.com -> abc12345.live.dynatrace.com, *.apps.dynatracelabs.com -> *.dynatracelabs.com).
otlp_endpoint() {
  local host
  host=$(printf '%s' "$1" | sed -E 's#^https?://##; s#/.*##; s#\.apps\.dynatrace\.com$#.live.dynatrace.com#; s#\.apps\.dynatracelabs\.com$#.dynatracelabs.com#')
  printf 'https://%s/api/v2/otlp' "$host"
}
# Asked once, with the endpoint derived from dynatrace-url as the default when that is stored;
# DYNATRACE_OTLP_ENDPOINT replaces a stored one.
if secret_exists dynatrace-ingest-token && { [ -n "${DYNATRACE_OTLP_ENDPOINT:-}" ] || ! secret_exists dynatrace-otlp-endpoint; }; then
  OTLP_DEFAULT=""
  if [ -z "${DYNATRACE_OTLP_ENDPOINT:-}" ] && secret_exists dynatrace-url; then
    OTLP_DEFAULT=$(otlp_endpoint "$(az keyvault secret show --vault-name "$KV" -n dynatrace-url --query value -o tsv)")
  fi
  ask DYNATRACE_OTLP_ENDPOINT "Dynatrace OTLP endpoint, e.g. https://abc12345.live.dynatrace.com/api/v2/otlp" "$OTLP_DEFAULT"
  if [ -z "$DYNATRACE_OTLP_ENDPOINT" ]; then
    echo "  dynatrace-otlp-endpoint not set: telemetry export stays off. Set DYNATRACE_OTLP_ENDPOINT and run again." >&2
  elif put_secret dynatrace-otlp-endpoint "${DYNATRACE_OTLP_ENDPOINT%/}"; then
    echo "  dynatrace-otlp-endpoint stored in Key Vault"
  else
    echo "  dynatrace-otlp-endpoint could NOT be stored in Key Vault (see the error above). Fix it and run again." >&2
    exit 1
  fi
fi

# Checks a token without putting it on a command line: curl reads the header from a private file.
# check_token NAME URL BODY [SCHEME [CONTENT-TYPE]]
check_token() {
  local name=$1 url=$2 body=$3 scheme=${4:-Bearer} type=${5:-application/json} tmp status
  tmp=$(mktemp)
  chmod 600 "$tmp"
  printf 'Authorization: %s %s\n' "$scheme" "$(az keyvault secret show --vault-name "$KV" -n "$name" --query value -o tsv)" > "$tmp"
  status=$(curl -s -o /dev/null -w '%{http_code}' -X POST "$url" -H @"$tmp" -H "Content-Type: $type" \
    -H 'Accept: application/json, text/event-stream' -H 'MCP-Protocol-Version: 2025-06-18' -d "$body" || true)
  shred -u "$tmp" 2>/dev/null || rm -f "$tmp"
  echo "$status"
}
BLUEBOX_OK="not set"
if secret_exists bluebox-token; then
  s=$(check_token bluebox-token "$BLUEBOX_MCP_URL" '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"bluebox-cube-deploy","version":"1"}}}')
  case "$s" in 2??) BLUEBOX_OK="stored, accepted by Bluebox" ;; *) BLUEBOX_OK="stored, but Bluebox answered $s - check the token" ;; esac
fi
DYNATRACE_OK="not set (optional)"
if secret_exists dynatrace-url && secret_exists dynatrace-credential; then
  DT_HOST=$(az keyvault secret show --vault-name "$KV" -n dynatrace-url --query value -o tsv | sed -E 's#^https?://##; s#/.*##; s#\.live\.dynatrace\.com$#.apps.dynatrace.com#')
  s=$(check_token dynatrace-credential "https://$DT_HOST/platform/storage/query/v1/query:execute" '{"query":"fetch dt.entity.service | limit 1","requestTimeoutMilliseconds":5000}')
  case "$s" in 2??) DYNATRACE_OK="stored, query accepted by $DT_HOST" ;; *) DYNATRACE_OK="stored, but $DT_HOST answered $s - check the URL and the token scopes" ;; esac
fi
TELEMETRY_OK="off: no Dynatrace ingest token (optional)"
if secret_exists dynatrace-ingest-token && secret_exists dynatrace-otlp-endpoint; then
  OTLP=$(az keyvault secret show --vault-name "$KV" -n dynatrace-otlp-endpoint --query value -o tsv)
  # An empty protobuf body is a valid, empty export request.
  s=$(check_token dynatrace-ingest-token "$OTLP/v1/logs" '' Api-Token application/x-protobuf)
  case "$s" in
    2??) TELEMETRY_OK="logs, metrics and spans to $OTLP" ;;
    401 | 403) TELEMETRY_OK="stored, but $OTLP refused the ingest token ($s) - check its scopes" ;;
    *) TELEMETRY_OK="stored, but $OTLP answered $s - check the OTLP endpoint" ;;
  esac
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
  Type it into the cube when it asks (or build the firmware yourself with
  CONFIG_CUBE_CLOUD_URL=$CODE to skip the question).

  Functions      https://$HOST   $( [ -n "$ok" ] && echo "(answering)" || echo "(NOT answering yet - check the app in the portal)" )
  Pairing page   https://$HOST/api/pair
  Webhook URL    https://$HOST/api/webhooks/github   <- set it in the GitHub App settings

  Install parameters (change: edit $ENV_FILE or delete a line, then run again)
    GitHub App id        ${GH_APP_ID:-not set}
    GitHub private key   $(secret_exists github-app-private-key && echo "in Key Vault" || echo "not set")
    Install owner        $ME (only this account pairs with the defaults below)
    Owner login          ${OWNER_LOGIN:-asked on the pairing page}
    Installation id      ${OWNER_INSTALLATION_ID:-asked on the pairing page}
    Bluebox MCP          $BLUEBOX_MCP_URL
    Bluebox workspace    ${BLUEBOX_WORKSPACE_NAME:-${BLUEBOX_WORKSPACE_ID:-token default}}
    Bluebox token        $BLUEBOX_OK
    Dynatrace            $DYNATRACE_OK
    Telemetry            $TELEMETRY_OK
    Voice                ${VOICE:-off} (${VOICE_LOCATION}; ADR 0008)
EOF
[ -n "$WEBHOOK_SECRET_NEW" ] && echo "  Webhook secret (new, also in ~/webhook.secret): copy it into the GitHub App now"
[ -z "${GH_APP_ID:-}" ] && echo "  GitHub App id not set yet: run again with GH_APP_ID=<id> GH_PEM=<file.pem>"
if [ -n "$OLD" ]; then
  echo "  Older Functions apps in $RG that the cube no longer uses: $OLD"
  echo "  Remove them with: az functionapp delete -g $RG -n <name>"
fi
