# 16. The cloud is recreated, not moved; secrets are carried over

Date: 2026-11-12 · Status: proposed

## Context

On 2026-11-10 the owner found the first deployment in an Azure subscription he did not mean to use for it and decided to move.
Moving Flex Consumption apps, IoT Hub and Key Vault between subscriptions is slow and partial, and Cloud Shell lost its files and login halfway through.
The owner did not want to generate the GitHub App key and the service tokens again.
`scripts/deploy.sh` already creates everything from parameters and is idempotent.

## Decision

1. The cloud side is disposable: to move it, run `scripts/deploy.sh` in the target subscription to create a new resource group with a new cloud code.
2. Carry the secrets over (GitHub App private key, webhook secret, Bluebox and Dynatrace tokens) from the old Key Vault to the new one; do not regenerate them.
3. Point the GitHub App webhook at the new Function and set the same secret.
4. Factory-reset each cube (BOOT for 5 s), set up Wi-Fi, enter the new cloud code and pair again.
5. Delete the old resource group only after the new one works.
6. The owner deploys; agents never deploy to his Azure. Deploys run from a local shell, not Cloud Shell.

## Consequences

- Device identities and agent hook tokens do not move: cubes re-pair, and a new hook token comes from the pairing page.
- No subscription, host or resource names belong in the repository; docs say "the owner's Azure subscription" and `<code>`.
- `deploy.sh` must fail clearly when `az` is not logged in and must not invent a new code when a cloud exists (promised, not done).

## Evidence

The move of 2026-11-10 ([`docs/history/cloud-and-web.md`](../history/cloud-and-web.md)); PR #20 (Flex plan), #31 (soft-deleted secrets); `docs/deploy.md`.
