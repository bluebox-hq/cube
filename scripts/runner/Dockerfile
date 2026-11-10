# GitHub Actions runner image for Azure Container Apps jobs (docs/ci-runner.md).
# ESP-IDF 5.5 is the base, so the firmware builds without Docker (Container Apps cannot run Docker);
# the rest is what the jobs expect from ubuntu-latest. Each container runs one job (--ephemeral).
FROM espressif/idf:v5.5

# Empty = the latest release at build time. GitHub stops sending jobs to runners that fall too far
# behind, so rebuild the image now and then (setup-runner.sh again); start.sh also lets it self-update.
ARG RUNNER_VERSION=
ARG GITLEAKS_VERSION=8.24.3
ARG PLAYWRIGHT_VERSION=1.65.0
ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        curl jq git ca-certificates unzip zip gnupg lsb-release python3-venv pipx \
        libicu-dev libkrb5-3 zlib1g libssl3 util-linux \
    && curl -fsSL https://deb.nodesource.com/setup_22.x | bash - \
    && apt-get install -y --no-install-recommends nodejs \
    && curl -fsSL https://cli.github.com/packages/githubcli-archive-keyring.gpg -o /usr/share/keyrings/githubcli.gpg \
    && echo "deb [signed-by=/usr/share/keyrings/githubcli.gpg] https://cli.github.com/packages stable main" > /etc/apt/sources.list.d/github-cli.list \
    && apt-get update && apt-get install -y --no-install-recommends gh \
    && curl -fsSL https://aka.ms/InstallAzureCLIDeb | bash \
    && npx -y "playwright@${PLAYWRIGHT_VERSION}" install-deps chromium \
    && rm -rf /var/lib/apt/lists/*

RUN curl -fsSL "https://github.com/gitleaks/gitleaks/releases/download/v${GITLEAKS_VERSION}/gitleaks_${GITLEAKS_VERSION}_linux_x64.tar.gz" \
        | tar xz -C /usr/local/bin gitleaks

# Jobs run as "runner", not root, and never see the GitHub token used for registration (start.sh).
# A few workflow steps call sudo (written for hosted runners); this sudo only runs the command as
# the same user.
RUN useradd -m -s /bin/bash runner \
    && printf '#!/bin/sh\nexec "$@"\n' > /usr/local/bin/sudo && chmod 755 /usr/local/bin/sudo \
    && mkdir /actions-runner \
    && v="${RUNNER_VERSION:-$(curl -fsSLI -o /dev/null -w '%{url_effective}' https://github.com/actions/runner/releases/latest | sed 's|.*/tag/v||')}" \
    && echo "Actions runner $v" \
    && curl -fsSL "https://github.com/actions/runner/releases/download/v${v}/actions-runner-linux-x64-${v}.tar.gz" \
        | tar xz -C /actions-runner \
    && /actions-runner/bin/installdependencies.sh \
    && chown -R runner:runner /actions-runner \
    # python3 on PATH is ESP-IDF's venv; jobs pip-install into it (contract schema check), so it is theirs.
    && chown -R runner:runner /opt/esp/python_env \
    && setpriv --reuid=runner --regid=runner --init-groups env HOME=/home/runner az bicep install

ENV DOTNET_INSTALL_DIR=/home/runner/.dotnet \
    PATH=/home/runner/.local/bin:/home/runner/.dotnet:$PATH

COPY start.sh /start.sh
RUN chmod 755 /start.sh
# The ESP-IDF entrypoint exports the IDF environment, then runs /start.sh.
CMD ["/start.sh"]
