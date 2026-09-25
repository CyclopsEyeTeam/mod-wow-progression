# Cyclops desktop launcher

A local GTK 3 / WebKitGTK 4.1 application using the approved Cyclops design. There is no HTTP listener and no remote web content.

## Run

Launch `launch.sh` as your normal Linux user. The system Python needs `python3-gi`, GTK 3, and WebKitGTK 4.1; these are already present on the development machine. Server operations run in a hidden worker. Linux authentication uses a native password dialog through sudo askpass; installer questions use normal launcher dialogs. No external or embedded terminal is shown.

To install alongside your existing server and add an application-menu entry:

    python3 install.py /path/to/wow-server-playerbots-native

This copies the app to `desktop-launcher`, saves a timestamped backup of `cyclops.sh`, and replaces only its final menu entry point with the desktop dispatcher. It also prevents Wine from inheriting the operation lock. The original terminal menu remains available when running `cyclops.sh` normally. It does not run an installation, update, rebuild, database migration, or server start.

## Play and stop

**Start Server** starts dependencies and waits for the current worldserver invocation's final READY signal. **Play WoW** remains disabled until READY, then launches only the selected client. Starting the server never automatically launches the game, including when an older auto-play preference is saved. **Create Account** is also gated on READY, both in the GUI and again in the guarded server command. **Stop Server** remains directly on Play.

Four front-page service cards refresh with the app's five-second polling: MySQL, authentication, worldserver, and playerbots. Service process state, PID, boot setting, and configured ports are read directly from systemd/configuration; the MySQL version uses the read-only database account. Worldserver process activity does not imply full readiness. Playerbot counts are labelled as reported data and considered recent for 30 seconds; missing reports remain unavailable. Stale app status disables Play and Create Account.

Only `cyclops.sh` writes lifecycle state. The desktop dispatcher refreshes state under a shared operation lock; during an operation it reads that operation's reported state without independently changing it. Password prompts and installer questions appear as normal dialogs. The launcher shows a concise progress line and outcome. Keep it open until a running operation finishes.

## Game data

The GUI uses `.installer/mysql-launcher-readonly.cnf`, never the root account. If missing, select Settings → Advanced settings → Repair read-only access. This runs the existing installer's `--launcher-db` action with a normal sudo prompt. It does not recreate the game databases.

Character and guild membership come from AzerothCore. Progression comes directly from `wow_progression_launcher_status`. Missing data is unavailable; no sample characters or made-up progress are shipped in the app. The module's snapshot age is shown. Refreshes run every five seconds without overlap, and on returning to Play. Client addon discovery is cached until explicitly refreshed or the client folder changes.

## Images, addons, patch

Images are chosen using native file dialogs and stored per character or guild in `~/.config/cyclops-wow-progression/images`. Desktop preferences live in `desktop.json` beside the existing terminal launcher settings. Original selected images are not altered. The app normalises its saved copy to a bounded PNG.

The Addons page reads TOC metadata from the selected client’s `Interface/AddOns` directory. It does not infer enabled state or execute addon code. Patch-Z appears only in Settings. File presence is separate from SHA-256 verification against a trusted checksum supplied by the repack author. Verification is explicit because MPQ files can be large. No updater fabricates a “current” status.

Progression artwork is illustrative environment art, not progression authority. The UI highlights only the bracket explicitly reported by the module; it does not invent unlock rules for the other brackets.

## Supported boundaries and remaining integrations

- Guild Headquarters displays the canonical progression roster with recorded roles, Main Tank, live levels, gear stage and online status. Guild images remain local and keyed by stable guild identity.
- Gear My Guild and Assemble Guild/Roster use a dedicated console-only module interface through the private local connection. Gear reconciles earned rewards; assembly waits for actual group confirmation. The owner must be logged into WoW for these gameplay actions.
- Create Custom Roster saves separate formations with exact class counts and optional roles. Sizes include your selected character. Eligible online guild members or guildless world Playerbots are reused; shortages are reported. Custom runs cannot earn canonical progression credit until explicit canonical assembly is ready.
- Guild and offline canonical member rename use validated module/core operations and wait for persistence confirmation. Online member rename is rejected safely.
- World Population changes only MinRandomBots and MaxRandomBots, backs up the config, and restarts a running server. Progression-owned level settings remain untouched. Supported UI target range is 0–5000.
- Modules distinguishes binary/source presence from a claim that a module is loaded. The existing installer handles updates. An optional-module catalogue and automatic installs are not invented.
- The supplied installer does not install/update the client addon or Patch-Z. Use the repack's distribution process; the GUI provides discovery and verification only.
- Settings → Install / Resume runs the existing native server installer invisibly and instructs the user to start the server, wait for Ready, then create the first account. A new server can use an empty selected folder. The installer does not download a WoW game client; choose your existing client folder. Full uninstallation remains the existing script’s responsibility.
- If a future update replaces `cyclops.sh`, rerun this app's `install.py` to restore the dispatcher after reviewing the new script.

## Validation

Run backend tests with:

    python3 -m unittest discover -s tests -v

The GTK smoke test loads the actual window and runs only read operations:

    ./launch.sh --config-dir /path/to/scratch-config --smoke-test

It writes a screenshot into the specified scratch directory and prints UI inspection results. It never starts or stops services.

## Accounts and characters

Choose an account in the header, then one of its characters. Random-bot accounts using the configured account prefix are omitted. Every character lookup is restricted to that account and excludes deleted characters. Each account remembers its last selected character. Player, guild, progression, roster, and pictures update when selection changes; responses for an earlier selection are discarded. This is a local management selector, not a WoW login or ownership authentication system.

The database reader has column-restricted access to `acore_auth.account.id` and `username`, in addition to its existing character database read permission. It cannot read account password verifiers or salts. An account with no characters shows an empty state instead of falling back to another account.

## Create Account

Create Account requires a READY server. Commands go through a user-private FIFO attached to the managed worldserver at startup. The service keeps the same process and stays online. A small local readline shim prevents piped command/password echo; interactive terminal readline is unchanged. Replies are observed from the current worldserver journal cursor and PID, without saving raw console output. Creation must be acknowledged before a GM command can be sent; an existing name is never promoted as a fallback.

Requests time out after 45 seconds and release the controls. Stop Server can cancel the pending request and then stop worldserver and authentication. If the account command was already processed, cancellation does not roll it back; check the account list before retrying.

The one-time system integration takes effect at the next normal server start. An already-running server without the connection must be stopped and started once. Account creation itself never starts, stops, or replaces worldserver. `setup-system.py` installs a service drop-in and identifier-only reader grants without restarting services. New server installations run this setup through `finish-install.sh`.

## Native menu package

Install `cyclops-wow-progression_0.4.0_amd64.deb` by double-clicking it. The installed app appears as **WoW Progression — Cyclops** with the eye icon and can be pinned through the normal desktop menu. Application files are installed under `/opt/cyclops-launcher`. Editable sources stay in this folder; rebuild with `python3 build-deb.py` after editing. System GTK/WebKit dependencies are declared in the package.

Play uses the saved Wine prefix, the inherited prefix, or a recognised `WineGames` folder alongside the client. Launch diagnostics are saved separately in the operation folder; launch errors no longer disappear into `/dev/null`. Startup feedback pulses green; connected feedback remains green, respecting reduced-motion preferences.

## Portable AppImage

Double-click **Cyclops-WoW-Progression-x86_64.AppImage**. This local copy is already executable. Its first normal launch adds an application-menu entry with the Cyclops eye; opening it again after moving the file updates that entry. No terminal or package installation is required on the tested Zorin OS 18.1 machine.

The AppImage bundles Python 3.12, GTK 3, WebKitGTK 4.1, and their application libraries. This build targets x86_64 Zorin 18 / Ubuntu 24.04-class systems, not every Linux distribution. It retains the host's display, graphics drivers, glibc, and FUSE support. WoW, Wine, MySQL, and the native server remain separate; the existing native installer handles server dependencies. Existing server scripts take precedence over the bundled snapshots. No game client, accounts, database credentials, or personal settings are included in the AppImage.

All editable application sources and artwork remain in this folder. `native-scripts/` contains the supplied script snapshots; packaging adds only the desktop dispatch integration to the packaged Cyclops copy. To build after editing, use the system Python to run `build-appimage.py /path/to/runtime-x86_64`, with the official AppImage type-2 runtime and `mksquashfs` available. The builder writes the AppImage and SHA-256 checksum beside this folder, and keeps its AppDir in the workspace's `work/appimage-build/` directory. Bundled dependency copyright notices are retained inside the image. The AppImage is a snapshot: source edits take effect after rebuilding.

The package restores the original environment for server, database, file-manager, and Wine operations, so bundled GUI libraries do not leak into those processes.

The legacy terminal console is separate from the new managed account connection.
