#!/usr/bin/env bash
set -Eeuo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck disable=SC1091
source "$ROOT/install-wow-native.sh"

TEST_ROOT="$(mktemp -d)"
trap 'rm -rf -- "$TEST_ROOT"' EXIT

CLIENT="$TEST_ROOT/WoW 3.3.5a"
mkdir -p "$CLIENT/Data" "$CLIENT/Interface/AddOns/CyclopsRaidLeader"
touch "$CLIENT/Wow.exe" "$CLIENT/Data/common.MPQ" "$CLIENT/Data/expansion.MPQ" \
  "$CLIENT/Data/lichking.MPQ"
wow_client_valid "$CLIENT"

TOC="$CLIENT/Interface/AddOns/CyclopsRaidLeader/CyclopsRaidLeader.toc"
cat > "$TOC" <<'EOF'
## Interface: 30300
## Version: 0.2.1
## X-WoW-Progression-Version: 0.2.1
EOF
[[ "$(installed_addon_version "$TOC")" == "0.2.1" ]]

printf 'payload\n' > "$TEST_ROOT/patch-Z.MPQ"
HASH="$(sha256sum "$TEST_ROOT/patch-Z.MPQ" | awk '{print $1}')"
printf '%s  patch-Z.MPQ\n' "$HASH" > "$TEST_ROOT/SHA256SUMS"
[[ "$(checksum_for_asset "$TEST_ROOT/SHA256SUMS" patch-Z.MPQ)" == "$HASH" ]]
[[ "$(directory_tree_hash "$CLIENT/Interface/AddOns/CyclopsRaidLeader")" =~ ^[0-9a-f]{64}$ ]]

# Exercise the complete client-release path without network access.
rm -rf -- "$CLIENT/Interface/AddOns/CyclopsRaidLeader"
RELEASE_ROOT="$TEST_ROOT/release"
ADDON_STAGE="$TEST_ROOT/addon-stage"
mkdir -p "$RELEASE_ROOT" "$ADDON_STAGE/CyclopsRaidLeader"
cp "$TEST_ROOT/patch-Z.MPQ" "$RELEASE_ROOT/patch-Z.MPQ"
cat > "$ADDON_STAGE/CyclopsRaidLeader/CyclopsRaidLeader.toc" <<'EOF'
## Interface: 30300
## Version: 0.2.1
## X-WoW-Progression-Version: 0.2.1
EOF
printf 'local Cyclops addon fixture\n' > "$ADDON_STAGE/CyclopsRaidLeader/CyclopsRaidLeader.lua"
(
  cd "$ADDON_STAGE"
  zip -qr "$RELEASE_ROOT/CyclopsRaidLeader-0.2.1.zip" CyclopsRaidLeader
)
PATCH_HASH="$(sha256sum "$RELEASE_ROOT/patch-Z.MPQ" | awk '{print $1}')"
ADDON_HASH="$(sha256sum "$RELEASE_ROOT/CyclopsRaidLeader-0.2.1.zip" | awk '{print $1}')"
printf '%s  patch-Z.MPQ\n%s  CyclopsRaidLeader-0.2.1.zip\n' \
  "$PATCH_HASH" "$ADDON_HASH" > "$RELEASE_ROOT/SHA256SUMS"
cat > "$RELEASE_ROOT/latest.json" <<'EOF'
{
  "tag_name": "v0.2.1",
  "assets": [
    {"name": "patch-Z.MPQ", "browser_download_url": "mock://patch-Z.MPQ"},
    {"name": "CyclopsRaidLeader-0.2.1.zip", "browser_download_url": "mock://CyclopsRaidLeader-0.2.1.zip"},
    {"name": "SHA256SUMS", "browser_download_url": "mock://SHA256SUMS"}
  ]
}
EOF
github_download() {
  local url="$1" output="$2" name
  if [[ "$url" == https://api.github.com/* ]]; then
    cp "$RELEASE_ROOT/latest.json" "$output"
  else
    name="${url#mock://}"
    cp "$RELEASE_ROOT/$name" "$output"
  fi
}
SOURCE_DIR="$ROOT/source"
STATE_DIR="$TEST_ROOT/client-state"
INSTALL_DIR="$TEST_ROOT/install"
CLIENT_DIR="$CLIENT"
WOW_CLIENT_CONFIG="$STATE_DIR/wow-client.conf"
WOW_CLIENT_RECEIPT="$STATE_DIR/wow-client-assets.conf"
SKIP_CLIENT=0
mkdir -p "$STATE_DIR" "$INSTALL_DIR"
install_wow_client_integration
[[ "$(sha256sum "$CLIENT/Data/patch-Z.MPQ" | awk '{print $1}')" == "$PATCH_HASH" ]]
[[ "$(installed_addon_version "$CLIENT/Interface/AddOns/CyclopsRaidLeader/CyclopsRaidLeader.toc")" == "0.2.1" ]]
[[ "$(sed -n 's/^VERSION=//p' "$WOW_CLIENT_RECEIPT")" == "0.2.1" ]]
install_wow_client_integration
[[ -z "$(find "$CLIENT" -name '*.cyclops-backup-*' -print -quit)" ]]

DIST_DIR="$TEST_ROOT/server"
STATE_DIR="$TEST_ROOT/state"
mkdir -p "$DIST_DIR/etc/modules" "$STATE_DIR"
cp "$ROOT/source/modules/mod-wow-progression/conf/mod_wow_progression.conf.dist" \
  "$DIST_DIR/etc/modules/mod_wow_progression.conf.dist"
cat > "$DIST_DIR/etc/modules/mod_playerbot_guild_progression.conf" <<'EOF'
GuildProgression.Debug = 1
GuildProgression.DefaultBracket = 70
EOF
cat > "$DIST_DIR/etc/modules/mod_playerbot_raid_leader.conf" <<'EOF'
RaidLeader.Debug = 1
RaidLeader.UpdateIntervalMs = 750
EOF
migrate_wow_progression_config
grep -Fqx 'GuildProgression.DefaultBracket = 70' \
  "$DIST_DIR/etc/modules/mod_wow_progression.conf"
grep -Fqx 'RaidLeader.UpdateIntervalMs = 750' \
  "$DIST_DIR/etc/modules/mod_wow_progression.conf"
[[ -f "$STATE_DIR/legacy-module-configs/mod_playerbot_guild_progression.conf" ]]
[[ -f "$STATE_DIR/legacy-module-configs/mod_playerbot_raid_leader.conf" ]]

echo "WoW Progression installer helper tests passed"
