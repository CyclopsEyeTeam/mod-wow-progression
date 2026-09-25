# Cyclops WoW Progression preservation

This repository preserves the complete working **WoW Progression — Cyclops Edition** project as it existed in the native AzerothCore/Playerbots workspace. It combines two deliberately separate server subsystems:

- **Guild Progression** — persistent guild rosters, milestones, gearing, rewards, Cyclops items/NPCs and launcher status.
- **Raid Leader** — main-tank-led travel, formations, route semantics, pull/encounter activation and raid recovery while Playerbots remains responsible for combat.

The repository also contains the matching WoW 3.3.5a addon, the deployed custom client patch, Astra's complete desktop GUI source, native installation scripts, and the unpacked pre-merge module history.

## Repository structure

Everything belonging to this mod is kept under one top-level directory so another WoW mod can be added without mixing their files:

```text
wow-progression/
├── native/                         Preserved working relative layout
│   ├── source/modules/mod-wow-progression/
│   │   ├── client/addon/CyclopsRaidLeader/
│   │   ├── client/artwork/
│   │   ├── conf/, data/sql/, docs/
│   │   ├── src/, tests/
│   │   └── tools/
│   ├── desktop-launcher/           Complete Astra launcher source
│   │   ├── assets/
│   │   ├── native-scripts/
│   │   ├── packaging/
│   │   ├── runtime-bin/
│   │   └── tests/
│   ├── tests/
│   ├── cyclops.sh
│   ├── install-wow-native.sh
│   ├── uninstall-wow-native.sh
│   └── wowctl
├── client/
│   └── patches/
│       ├── patch-Z.MPQ
│       └── SHA256SUMS
└── history/
    └── legacy-modules-pre-wow-progression/
        ├── mod-playerbot-guild-progression/
        └── mod-playerbot-raid-leader/
```

The authoritative addon source is [wow-progression/native/source/modules/mod-wow-progression/client/addon/CyclopsRaidLeader](wow-progression/native/source/modules/mod-wow-progression/client/addon/CyclopsRaidLeader). The deployed client copy was byte-for-byte identical at preservation time, so it is not duplicated.

## Server module

The installable module is [wow-progression/native/source/modules/mod-wow-progression](wow-progression/native/source/modules/mod-wow-progression). It retains its original layout, versioning, configuration defaults, SQL migrations, documentation, tests, client-source contract and migration notes. The surrounding `native/source/modules` path is intentional: the preserved installer and its tests resolve the module there.

Prerequisites:

- AzerothCore WotLK (3.3.5a);
- `mod-playerbots`, either as an AzerothCore module or integrated Playerbots source;
- CMake/C++ toolchain supported by the selected AzerothCore revision;
- MySQL/MariaDB supported by that AzerothCore revision.

Manual source installation:

```bash
cp -a wow-progression/native/source/modules/mod-wow-progression /path/to/azerothcore/modules/mod-wow-progression
cd /path/to/azerothcore
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target worldserver
```

AzerothCore's module loader applies the SQL under `data/sql` and installs the `.conf.dist` file in the normal module workflow. Review [the module README](wow-progression/native/source/modules/mod-wow-progression/README.md) and [migration notes](wow-progression/native/source/modules/mod-wow-progression/MIGRATION.md) before replacing the two historical standalone modules; the combined module intentionally retains compatible commands, configuration keys and table names.

## WoW addon

Copy the whole addon directory into a 3.3.5a client:

```text
<WoW client>/Interface/AddOns/CyclopsRaidLeader/
```

Its TOC declares interface `30300` and carries the server compatibility version. Keep the directory name unchanged.

## Client patch

[patch-Z.MPQ](wow-progression/client/patches/patch-Z.MPQ) is the exact custom patch deployed with the preserved client. Place it at:

```text
<WoW client>/Data/patch-Z.MPQ
```

Back up or inspect any existing file at that path before replacing it. Verify the preserved artifact with:

```bash
cd wow-progression/client/patches
sha256sum -c SHA256SUMS
```

The module's `tools/build_cyclops_tool_client_patch.py` preserves the available DBC transformation source for the Cyclops Tool/profession requirement changes. Packaging those transformed DBCs into MPQ format depended on external client data and MPQ tooling that were not part of the live source tree; therefore the known-working MPQ itself is retained as an essential runtime artifact.

## Astra desktop GUI

The complete editable launcher is [wow-progression/native/desktop-launcher](wow-progression/native/desktop-launcher), not just the smaller installed runtime copy. It includes:

- Python GTK/WebKit application and local backend;
- HTML/JavaScript interface, styles embedded in the page, and all artwork;
- native operation bridge and read-only MySQL integration;
- account/guild management helpers;
- unit tests;
- DEB and AppImage builders plus AppRun metadata;
- native installer-script snapshots used by packaged builds;
- the small readline preload shim as both C source and the tested x86-64 runtime `.so`.

On Ubuntu/Zorin, install Python 3, PyGObject, GTK 3 and WebKitGTK 4.1, then either run it from source or integrate it with an existing native server:

```bash
cd wow-progression/native/desktop-launcher
./launch.sh

# Or install the launcher beside a server checkout:
python3 install.py /path/to/wow-server-playerbots-native
```

See [the GUI README](wow-progression/native/desktop-launcher/README.md) for read-only database setup, system integration, package builds and smoke testing. The AppImage/DEB files themselves are reproducible build outputs and are intentionally not committed.

## Native installer and launcher

[wow-progression/native](wow-progression/native) contains the exact live native scripts:

- `install-wow-native.sh`
- `uninstall-wow-native.sh`
- `cyclops.sh`
- `wowctl`
- `tests/test-wow-progression-installer.sh`

For a fresh/resumed native installation, use an explicit destination:

```bash
chmod +x wow-progression/native/install-wow-native.sh
wow-progression/native/install-wow-native.sh --install-dir /path/to/wow-server-playerbots-native
```

These are preserved working-machine snapshots. `cyclops.sh` and `wowctl` contain the original deployment defaults, while the installer supports `--install-dir`; review path defaults before using the launcher scripts on a different machine. The GUI also retains its own author-supplied native-script snapshots because its package builders consume those files directly.

## Historical source

The two standalone modules archived during the merge are preserved unpacked under [wow-progression/history/legacy-modules-pre-wow-progression](wow-progression/history/legacy-modules-pre-wow-progression). They are reference history, not modules to install alongside the combined module: doing so would register overlapping scripts and commands.

Generated legacy ZIPs and migrated live configuration copies are not included because equivalent source/default files are present and the live copies are machine state.

## Validation

Available checks include:

```bash
# Astra launcher
cd wow-progression/native/desktop-launcher
python3 -m unittest discover -s tests -v

# Installer syntax
bash -n ../install-wow-native.sh

# Client patch
cd ../../client/patches
sha256sum -c SHA256SUMS
```

The module registers its C++ tests when AzerothCore is configured with `BUILD_TESTING=ON`; build and run those through the host AzerothCore test target. `CustomRosterStandalone.cpp` is also retained as a standalone validation source.

The existing `native/tests/test-wow-progression-installer.sh` is preserved but is not safe as a standalone unprivileged check in this snapshot: it sources `install-wow-native.sh`, whose bottom-level dispatch immediately enters the installer and requests `sudo`. The preservation run therefore syntax-checked both scripts but did not alter either one to add a test-only guard.

## Preservation policy

Included files were selected from the current module, deployed client, Astra's full source workspace, live native launcher, and the installer's unpacked pre-merge source archive. No gameplay or GUI code was reformatted or redesigned during preservation.

Deliberately excluded:

- MySQL client credential files, server configs, installer state and local preferences;
- live databases, logs, process/FIFO/lock state and service data;
- AzerothCore/Playerbots third-party source outside this module;
- stock WoW client MPQs and other game-client files;
- CMake/server build output and installed server binaries;
- Python caches and test caches;
- generated AppImage/DEB packages, backup ZIPs and timestamped backups;
- unrelated projects and experiments elsewhere in the workspace.

No passwords, access tokens, private keys, database client credentials, character data or local account data are intended to be stored in this repository.
