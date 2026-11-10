#!/bin/bash
# Runs once as root on the runner VM (cloud-init custom data, rendered by setup-runner.sh).
# Installs what the CI jobs expect from a GitHub-hosted ubuntu-latest image and registers
# @RUNNERS@ GitHub Actions runners for @REPO@ as systemd services, label "bbcube".
set -euxo pipefail
export DEBIAN_FRONTEND=noninteractive
REPO='@REPO@'
TOKEN='@TOKEN@' # registration token: single purpose, expires one hour after it was issued
RUNNERS=@RUNNERS@

apt-get update
apt-get install -y docker.io python3-pip python3-venv pipx jq git curl unzip zip ca-certificates gnupg lsb-release
curl -sL https://aka.ms/InstallAzureCLIDeb | bash

useradd -m -s /bin/bash runner || true
usermod -aG docker runner
# Jobs install system packages (playwright --with-deps) and fix workspace ownership, as on hosted runners.
echo 'runner ALL=(ALL) NOPASSWD:ALL' > /etc/sudoers.d/runner
chmod 440 /etc/sudoers.d/runner
sudo -u runner -H az bicep install

# Docker actions (ESP-IDF build) write files as root into the workspace; give them back before each job,
# or the next checkout fails with "permission denied".
install -d /opt/runner-hooks
cat > /opt/runner-hooks/job-started.sh <<'HOOK'
#!/bin/bash
[ -n "${GITHUB_WORKSPACE:-}" ] && [ -d "$GITHUB_WORKSPACE" ] && sudo chown -R runner:runner "$GITHUB_WORKSPACE" || true
HOOK
chmod 755 /opt/runner-hooks/job-started.sh

# Old images and build cache, weekly.
cat > /etc/cron.weekly/docker-prune <<'CRON'
#!/bin/sh
docker system prune -af --filter until=168h >/dev/null 2>&1 || true
CRON
chmod 755 /etc/cron.weekly/docker-prune

VERSION=$(curl -fsSL https://api.github.com/repos/actions/runner/releases/latest | jq -r .tag_name | sed 's/^v//')
for i in $(seq 1 "$RUNNERS"); do
    dir=/home/runner/r$i
    install -d -o runner -g runner "$dir"
    curl -fsSL "https://github.com/actions/runner/releases/download/v${VERSION}/actions-runner-linux-x64-${VERSION}.tar.gz" |
        sudo -u runner tar xz -C "$dir"
    sudo -u runner -H bash -c "cd $dir && ./config.sh --unattended --replace --url https://github.com/$REPO \
        --token $TOKEN --name $(hostname)-$i --labels bbcube --work _work"
    cat >> "$dir/.env" <<ENV
ACTIONS_RUNNER_HOOK_JOB_STARTED=/opt/runner-hooks/job-started.sh
DOTNET_INSTALL_DIR=/home/runner/.dotnet
ENV
    echo "/home/runner/.local/bin:/home/runner/.dotnet:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin" > "$dir/.path"
    chown runner:runner "$dir/.env" "$dir/.path"
    (cd "$dir" && ./svc.sh install runner && ./svc.sh start)
done
