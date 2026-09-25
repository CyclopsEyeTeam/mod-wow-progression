# Cyclops client release assets

The current working addon source is staged under
`client/addon/CyclopsRaidLeader/`. Its `.toc` carries both the independent UI
version and `X-WoW-Progression-Version`, the compatibility value the installer
compares with the combined server module.

## Cyclops item artwork

Two distinct generated PNG masters now live in `client/artwork/`:

- `cyclops-eye-icon-master.png` — the simple luminous blue mechanical iris;
- `cyclops-tool-icon-master.png` — the cyan navigation/scanner instrument.

They are intentionally source masters, not falsely renamed PNG-as-BLP files.
The future client release build must convert each to a real WoW-compatible BLP,
place it under `Interface/Icons/`, append dedicated ItemDisplayInfo rows, and
update item entries 990200/990204 to those dedicated display IDs. Until that
matched DBC+texture patch is produced, the server keeps the two valid stock
display IDs so an unpatched 3.3.5a client never sees a missing-icon tile.

Publish the client bundle to a `CyclopsEyeTeam/mod-wow-progression` release under a tag matching the
server module `VERSION` (a leading `v` is accepted). A dedicated repository can be selected later
with the installer's `WOW_PROGRESSION_RELEASE_REPO` setting; the owner remains `CyclopsEyeTeam`.

Required assets are `patch-Z.MPQ`, `CyclopsRaidLeader.zip`, and `SHA256SUMS`. The checksum file uses
the ordinary `sha256sum` format. The addon ZIP must have exactly one install root named
`CyclopsRaidLeader`, containing `CyclopsRaidLeader.toc` with `## Interface: 30300` and
`## X-WoW-Progression-Version: <version>`.
