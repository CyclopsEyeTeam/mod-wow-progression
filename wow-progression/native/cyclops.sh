#!/usr/bin/env bash
set -Eeuo pipefail
IFS=$'\n\t'

# ============================================================
#  WoW Progression Launcher — Native Edition
#  Cyclops Team
#
#  AzerothCore WotLK + Playerbots, controlled directly through
#  systemd and the local database. No container runtime required.
# ============================================================

VERSION="3.0.0-native"
CYCLOPS_DRIVE="/mnt/e0c1f9cf-dfe9-4135-9aa1-9697141a36d9"
DEFAULT_SERVER_DIR="$CYCLOPS_DRIVE/wow-server-playerbots-native"
SERVER_DIR="${WOW_ROOT:-$DEFAULT_SERVER_DIR}"

# Canonical layout shared with install-wow-native.sh.
SOURCE_DIR="$SERVER_DIR/source"
BUILD_DIR="$SERVER_DIR/build"
DIST_DIR="$SERVER_DIR/server"
BIN_DIR="$DIST_DIR/bin"
CONFIG_DIR="$DIST_DIR/etc"
MODULE_CONFIG_DIR="$CONFIG_DIR/modules"
STATE_DIR="$SERVER_DIR/.installer"
BACKUP_DIR="$SERVER_DIR/backups"
INSTALL_LOG_DIR="$SERVER_DIR/logs/installer"
SERVER_LOG_DIR="$SERVER_DIR/logs/server"
DB_CNF="$STATE_DIR/mysql-client.cnf"
LAUNCHER_DB_CNF="$STATE_DIR/mysql-launcher-readonly.cnf"
INSTALLER="$SERVER_DIR/install-wow-native.sh"
UNINSTALLER="$SERVER_DIR/uninstall-wow-native.sh"
AUTH_SERVICE="ac-authserver.service"
WORLD_SERVICE="ac-worldserver.service"
LAUNCHER_STATE_FILE="$STATE_DIR/cyclops-state.env"
WORLD_READY_SIGNAL="(worldserver-daemon) ready..."
WORLD_READY_TIMEOUT="${CYCLOPS_READY_TIMEOUT:-900}"

LAUNCHER_SETTINGS="${XDG_CONFIG_HOME:-$HOME/.config}/cyclops-wow-progression/launcher.conf"
WOW_GAME_DIR=""
WOW_EXE="Wow.exe"
MAIN_CHARACTER_GUID=""

RST=$'\033[0m'; BOLD=$'\033[1m'; DIM=$'\033[2m'; RED=$'\033[0;31m'
GREEN=$'\033[0;32m'; YELLOW=$'\033[1;33m'; CYAN=$'\033[0;36m'
WHITE=$'\033[1;37m'; MAGENTA=$'\033[0;35m'

die() { echo -e "${RED}Error:${RST} $*" >&2; exit 1; }
pause() { echo; read -r -p "Press ENTER to continue..." _; }
clear_screen() { printf '\033[2J\033[H'; }

load_launcher_settings() {
    if [[ -f "$LAUNCHER_SETTINGS" ]]; then
        # shellcheck disable=SC1090
        source "$LAUNCHER_SETTINGS"
    fi
}

save_launcher_settings() {
    mkdir -p "$(dirname "$LAUNCHER_SETTINGS")"
    { printf 'WOW_GAME_DIR=%q\n' "$WOW_GAME_DIR"; printf 'WOW_EXE=%q\n' "$WOW_EXE"; printf 'MAIN_CHARACTER_GUID=%q\n' "$MAIN_CHARACTER_GUID"; } > "$LAUNCHER_SETTINGS"
    chmod 600 "$LAUNCHER_SETTINGS"
}

ensure_server_dir() {
    SERVER_DIR="$(realpath -m -- "$SERVER_DIR")"
    SOURCE_DIR="$SERVER_DIR/source"; BUILD_DIR="$SERVER_DIR/build"; DIST_DIR="$SERVER_DIR/server"
    BIN_DIR="$DIST_DIR/bin"; CONFIG_DIR="$DIST_DIR/etc"; MODULE_CONFIG_DIR="$CONFIG_DIR/modules"
    STATE_DIR="$SERVER_DIR/.installer"; BACKUP_DIR="$SERVER_DIR/backups"
    INSTALL_LOG_DIR="$SERVER_DIR/logs/installer"; SERVER_LOG_DIR="$SERVER_DIR/logs/server"
    DB_CNF="$STATE_DIR/mysql-client.cnf"; LAUNCHER_DB_CNF="$STATE_DIR/mysql-launcher-readonly.cnf"; INSTALLER="$SERVER_DIR/install-wow-native.sh"; UNINSTALLER="$SERVER_DIR/uninstall-wow-native.sh"
    LAUNCHER_STATE_FILE="$STATE_DIR/cyclops-state.env"
    [[ -f "$STATE_DIR/native-playerbots-v2" ]] || die "Native Cyclops installation not found at $SERVER_DIR. Run install-wow-native.sh there first, or set WOW_ROOT."
    [[ -f "$STATE_DIR/layout.conf" ]] || die "Canonical layout marker is missing: $STATE_DIR/layout.conf. Rerun the installer to repair it."
    [[ -x "$BIN_DIR/authserver" && -x "$BIN_DIR/worldserver" ]] || die "Native server binaries are missing from $BIN_DIR."
    [[ -d "$MODULE_CONFIG_DIR" ]] || die "Module configuration directory is missing: $MODULE_CONFIG_DIR"
}

service_active() { systemctl is-active --quiet "$1" 2>/dev/null; }
server_is_online() { service_active "$WORLD_SERVICE"; }

database_service() {
    if systemctl cat mysql.service >/dev/null 2>&1; then echo mysql.service
    elif systemctl cat mariadb.service >/dev/null 2>&1; then echo mariadb.service
    else echo mysql.service
    fi
}

database_name() {
    local svc; svc="$(database_service)"
    [[ "$svc" == mariadb.service ]] && echo MariaDB || echo MySQL
}

database_is_online() {
    # Server lifecycle must depend only on the managed database service. The optional launcher
    # reader exists solely for dashboard data and must never prevent authserver/worldserver from
    # starting. mysql.service reaches active only after mysqld has completed its startup notify.
    service_active "$(database_service)"
}

launcher_database_is_online() {
    database_is_online || return 1
    [[ -r "$LAUNCHER_DB_CNF" ]] || return 1
    mysql --defaults-extra-file="$LAUNCHER_DB_CNF" -NBe 'SELECT 1' 2>/dev/null | grep -qx 1
}

resolve_main_character_guid() {
    if [[ "$MAIN_CHARACTER_GUID" =~ ^[1-9][0-9]*$ ]] &&
       mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
         "SELECT 1 FROM characters WHERE guid=$MAIN_CHARACTER_GUID AND deleteDate IS NULL LIMIT 1" 2>/dev/null | grep -qx 1; then
        printf '%s\n' "$MAIN_CHARACTER_GUID"
        return
    fi

    local guid
    guid="$(mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
      "SELECT c.guid FROM characters c
       LEFT JOIN wow_progression_launcher_status s ON s.ownerGuid=c.guid
       WHERE c.deleteDate IS NULL
       ORDER BY (s.ownerGuid IS NOT NULL) DESC,c.online DESC,
                COALESCE(s.updatedAt,0) DESC,c.logout_time DESC LIMIT 1" \
      2>/dev/null | head -1 || true)"
    if [[ "$guid" =~ ^[1-9][0-9]*$ ]]; then
        printf '%s\n' "$guid"
    else
        mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
          "SELECT guid FROM characters WHERE deleteDate IS NULL ORDER BY online DESC,logout_time DESC LIMIT 1" \
          2>/dev/null | head -1
    fi
}

progression_dashboard_status() {
    launcher_database_is_online || return
    local guid character progression
    guid="$(resolve_main_character_guid)"
    [[ "$guid" =~ ^[1-9][0-9]*$ ]] || return
    character="$(mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
      "SELECT CONCAT(name,' • level ',level,IF(online=1,' • online',' • offline')) FROM characters WHERE guid=$guid" \
      2>/dev/null | head -1 || true)"
    progression="$(mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
      "SELECT CONCAT('bracket ',bracket,
              IF(currentRaidName='','',CONCAT(' • ',currentRaidName)),
              IF(bossRequired=0,'',CONCAT(' • bosses ',bossCount,'/',bossRequired)),
              IF(requiredClears=0,'',CONCAT(' • clears ',clearCount,'/',requiredClears)))
       FROM wow_progression_launcher_status WHERE ownerGuid=$guid" \
      2>/dev/null | head -1 || true)"
    [[ -n "$character" ]] && printf "  ${CYAN}${BOLD}%-12s ● %s${RST}\n" "CHARACTER" "$character"
    if [[ -n "$progression" ]]; then
        printf "  ${MAGENTA}${BOLD}%-12s ● %s${RST}\n" "PROGRESSION" "$progression"
    else
        printf "  ${DIM}%-12s ○ no managed progression snapshot${RST}\n" "PROGRESSION"
    fi
}

show_progression_status() {
    echo -e "${WHITE}${BOLD}Character & progression status${RST}"; echo
    launcher_database_is_online || { echo -e "${YELLOW}The read-only launcher database connection is unavailable. Rerun the installer to repair it.${RST}"; return 1; }
    local guid row
    guid="$(resolve_main_character_guid)"
    [[ "$guid" =~ ^[1-9][0-9]*$ ]] || { echo "No character is available."; return 1; }

    mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
      "SELECT CONCAT('Character: ',c.name,' (GUID ',c.guid,')'),
              CONCAT('Level / XP: ',c.level,' / ',c.xp),
              CONCAT('Class / race: ',CASE c.class WHEN 1 THEN 'Warrior' WHEN 2 THEN 'Paladin' WHEN 3 THEN 'Hunter' WHEN 4 THEN 'Rogue' WHEN 5 THEN 'Priest' WHEN 6 THEN 'Death Knight' WHEN 7 THEN 'Shaman' WHEN 8 THEN 'Mage' WHEN 9 THEN 'Warlock' WHEN 11 THEN 'Druid' ELSE CONCAT('#',c.class) END,
                     ' / ',CASE c.race WHEN 1 THEN 'Human' WHEN 2 THEN 'Orc' WHEN 3 THEN 'Dwarf' WHEN 4 THEN 'Night Elf' WHEN 5 THEN 'Undead' WHEN 6 THEN 'Tauren' WHEN 7 THEN 'Gnome' WHEN 8 THEN 'Troll' WHEN 10 THEN 'Blood Elf' WHEN 11 THEN 'Draenei' ELSE CONCAT('#',c.race) END),
              CONCAT('Money: ',FLOOR(c.money/10000),'g ',FLOOR((c.money%10000)/100),'s ',c.money%100,'c'),
              CONCAT('Played: ',FLOOR(c.totaltime/86400),'d ',FLOOR((c.totaltime%86400)/3600),'h ',FLOOR((c.totaltime%3600)/60),'m'),
              CONCAT('State: ',IF(c.online=1,'online','offline')),
              CONCAT('Guild: ',COALESCE(g.name,'none'),IF(g.guildid IS NULL,'',CONCAT(' (',(SELECT COUNT(*) FROM guild_member gm2 WHERE gm2.guildid=g.guildid),' members)')))
       FROM characters c LEFT JOIN guild_member gm ON gm.guid=c.guid
       LEFT JOIN guild g ON g.guildid=gm.guildid WHERE c.guid=$guid" \
      2>/dev/null | tr '\t' '\n'

    row="$(mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
      "SELECT CONCAT('Bracket: ',bracket),
              CONCAT('Current raid: ',IF(currentRaidName='','none',currentRaidName),IF(raidActive=1,CONCAT(' (',raidPhase,')'),' (planned)')),
              CONCAT('Bosses: ',bossCount,'/',bossRequired,'  Clears: ',clearCount,'/',requiredClears),
              CONCAT('Next objective: ',nextObjective),CONCAT('Next unlock: ',nextUnlock),
              CONCAT('Guild gear: ',guildGearTier,' (stage ',guildGearStage,')'),
              CONCAT('Roster: ',rosterTotal,' total • ',rosterActive,' active • ',rosterBench,' bench • ',rosterVeteran,' veteran'),
              CONCAT('Roster now: ',rosterOnline,' online • ',rosterAlive,' alive • ',rosterGrouped,' grouped'),
              CONCAT('Snapshot age: ',GREATEST(0,UNIX_TIMESTAMP()-updatedAt),' seconds')
       FROM wow_progression_launcher_status WHERE ownerGuid=$guid" 2>/dev/null || true)"
    if [[ -n "$row" ]]; then echo; tr '\t' '\n' <<< "$row"
    else echo; echo -e "${DIM}No mod-wow-progression snapshot exists for this character yet.${RST}"; fi
}

select_main_character() {
    echo -e "${WHITE}${BOLD}Select main character${RST}"; echo
    launcher_database_is_online || { echo -e "${YELLOW}The read-only launcher database connection is unavailable.${RST}"; return 1; }
    local saved_guid="${MAIN_CHARACTER_GUID:-0}" name guid
    [[ "$saved_guid" =~ ^[0-9]+$ ]] || saved_guid=0
    mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
      "SELECT CONCAT(LPAD(c.guid,6,' '),'  ',RPAD(c.name,12,' '),' level ',LPAD(c.level,2,' '),IF(c.online=1,'  online','  offline'),IF(s.ownerGuid IS NULL,'','  progression owner'))
       FROM characters c LEFT JOIN wow_progression_launcher_status s ON s.ownerGuid=c.guid
       WHERE c.deleteDate IS NULL AND (s.ownerGuid IS NOT NULL OR c.guid=$saved_guid)
       ORDER BY (s.ownerGuid IS NOT NULL) DESC,c.name" 2>/dev/null || true
    echo; echo "Enter the exact character name (any character in acore_characters)."
    read -r -p "Character: " name
    [[ -n "$name" ]] || return
    [[ "$name" =~ ^[[:alpha:]]{2,12}$ ]] || { echo -e "${YELLOW}Use the character's exact in-game name.${RST}"; return 1; }
    guid="$(mysql --defaults-extra-file="$LAUNCHER_DB_CNF" acore_characters -NBe \
      "SELECT guid FROM characters WHERE name='$name' AND deleteDate IS NULL LIMIT 1" 2>/dev/null | head -1 || true)"
    [[ "$guid" =~ ^[1-9][0-9]*$ ]] || { echo -e "${YELLOW}Character not found.${RST}"; return 1; }
    MAIN_CHARACTER_GUID="$guid"; save_launcher_settings
    echo -e "${GREEN}Main character saved.${RST}"
}

setup_launcher_database_reader() {
    "$INSTALLER" --launcher-db --install-dir "$SERVER_DIR"
}

state_field() {
    local key="$1"
    [[ -r "$LAUNCHER_STATE_FILE" ]] || return 1
    sed -n "s/^${key}=//p" "$LAUNCHER_STATE_FILE" | head -1
}

service_invocation_id() {
    systemctl show "$1" --property=InvocationID --value 2>/dev/null || true
}

write_launcher_state() {
    local state="$1" detail="${2:-none}" invocation="${3:-}" tmp world_pid=0
    [[ "$state" =~ ^(STOPPED|STARTING|READY|FAILED)$ ]] || return 1
    detail="${detail//[^A-Za-z0-9_.:-]/_}"
    [[ -n "$invocation" ]] || invocation="$(service_invocation_id "$WORLD_SERVICE")"
    world_pid="$(systemctl show "$WORLD_SERVICE" --property=MainPID --value 2>/dev/null || true)"
    [[ "$world_pid" =~ ^[0-9]+$ ]] || world_pid=0
    mkdir -p "$STATE_DIR"
    tmp="$(mktemp "$STATE_DIR/.cyclops-state.XXXXXX")"
    printf '%s\n' \
      'CYCLOPS_STATE_VERSION=1' \
      "STATE=$state" \
      "DETAIL=$detail" \
      "UPDATED_AT=$(date --iso-8601=seconds)" \
      "MYSQL_ACTIVE=$(database_is_online && echo 1 || echo 0)" \
      "AUTHSERVER_ACTIVE=$(service_active "$AUTH_SERVICE" && echo 1 || echo 0)" \
      "WORLDSERVER_ACTIVE=$(service_active "$WORLD_SERVICE" && echo 1 || echo 0)" \
      "WORLD_PID=$world_pid" \
      "WORLD_INVOCATION_ID=$invocation" \
      "READY_SIGNAL=worldserver-daemon_ready" \
      > "$tmp"
    chmod 600 "$tmp"
    mv -f -- "$tmp" "$LAUNCHER_STATE_FILE"
}

invocation_has_ready_signal() {
    local invocation="$1"
    [[ -n "$invocation" ]] || return 1
    journalctl "_SYSTEMD_INVOCATION_ID=$invocation" -o cat --no-pager 2>/dev/null \
      | awk -v signal="$WORLD_READY_SIGNAL" '
          index($0, signal) { found=1 }
          END { exit !found }
        '
}

refresh_launcher_state() {
    local saved_state saved_invocation current_invocation
    saved_state="$(state_field STATE 2>/dev/null || true)"
    saved_invocation="$(state_field WORLD_INVOCATION_ID 2>/dev/null || true)"
    if ! service_active "$WORLD_SERVICE"; then
        if [[ "$saved_state" == "STARTING" || "$saved_state" == "READY" ]]; then
            write_launcher_state FAILED worldserver_not_running "$saved_invocation"
            echo FAILED
        elif [[ "$saved_state" == "FAILED" ]]; then
            echo FAILED
        else
            [[ "$saved_state" == "STOPPED" ]] || write_launcher_state STOPPED not_started
            echo STOPPED
        fi
        return
    fi

    current_invocation="$(service_invocation_id "$WORLD_SERVICE")"
    if ! database_is_online || ! service_active "$AUTH_SERVICE"; then
        write_launcher_state FAILED required_dependency_not_running "$current_invocation"
        echo FAILED
        return
    fi
    if [[ "$saved_state" == "READY" && -n "$current_invocation" && "$saved_invocation" == "$current_invocation" ]]; then
        echo READY
    elif [[ "$saved_state" == "FAILED" && "$saved_invocation" == "$current_invocation" ]]; then
        echo FAILED
    elif invocation_has_ready_signal "$current_invocation"; then
        write_launcher_state READY ready_signal_observed "$current_invocation"
        echo READY
    else
        write_launcher_state STARTING awaiting_ready_signal "$current_invocation"
        echo STARTING
    fi
}

active_modules_dir() { echo "$MODULE_CONFIG_DIR"; }

playerbots_status_text() {
    local logpath latest count conf target
    for logpath in "$SERVER_LOG_DIR/player_location.csv" "$BIN_DIR/player_location.csv"; do
        if [[ -s "$logpath" ]]; then
            latest="$(tail -n 5000 "$logpath" | awk -F, '$2=="RND" {t=$1} END{print t}')"
            if [[ -n "$latest" ]]; then
                count="$(tail -n 5000 "$logpath" | awk -F, -v t="$latest" '$1==t && $2=="RND" {c++} END{print c+0}')"
                [[ "$count" =~ ^[0-9]+$ ]] && ((count > 0)) && { echo "$count online"; return; }
            fi
        fi
    done
    conf="$MODULE_CONFIG_DIR/playerbots.conf"
    if [[ -f "$conf" ]]; then
        target="$(sed -nE 's/^[[:space:]]*AiPlayerbot\.MaxRandomBots[[:space:]]*=[[:space:]]*"?([0-9]+)"?.*/\1/p' "$conf" | tail -1)"
        [[ "$target" =~ ^[0-9]+$ ]] && { echo "runtime ? / target $target"; return; }
    fi
    echo "runtime ?"
}

service_pid() {
    local pid
    pid="$(systemctl show "$1" --property=MainPID --value 2>/dev/null || true)"
    [[ "$pid" =~ ^[1-9][0-9]*$ ]] && printf '%s\n' "$pid" || printf '%s\n' "--"
}

service_enabled_text() {
    local state
    state="$(systemctl is-enabled "$1" 2>/dev/null || true)"
    case "$state" in
      enabled) echo "enabled at boot" ;;
      disabled) echo "disabled at boot" ;;
      static) echo "static unit" ;;
      *) echo "unit: ${state:-not found}" ;;
    esac
}

runtime_status_row() {
    local label="$1" service="$2" detail="${3:-}" pid
    if service_active "$service"; then
        pid="$(service_pid "$service")"
        [[ -n "$detail" ]] && detail=" • $detail"
        printf "  ${GREEN}${BOLD}%-12s ● RUNNING${RST}${DIM}  PID %s%s${RST}\n" "$label" "$pid" "$detail"
    else
        detail="$(service_enabled_text "$service")${detail:+ • $detail}"
        printf "  ${DIM}%-12s ○ STOPPED  %s${RST}\n" "$label" "$detail"
    fi
}

worldserver_state_row() {
    local state="$1" pid detail
    pid="$(service_pid "$WORLD_SERVICE")"
    detail="PID $pid • TCP 8085"
    case "$state" in
      READY) printf "  ${GREEN}${BOLD}%-12s ● READY${RST}${DIM}    %s${RST}\n" "WORLDSERVER" "$detail" ;;
      STARTING) printf "  ${YELLOW}${BOLD}%-12s ◐ STARTING${RST}${DIM} %s${RST}\n" "WORLDSERVER" "$detail" ;;
      FAILED) printf "  ${RED}${BOLD}%-12s ✖ FAILED${RST}${DIM}   %s${RST}\n" "WORLDSERVER" "$(state_field DETAIL 2>/dev/null || echo startup_failed)" ;;
      *) printf "  ${DIM}%-12s ○ STOPPED  %s${RST}\n" "WORLDSERVER" "$(service_enabled_text "$WORLD_SERVICE") • TCP 8085" ;;
    esac
}

launcher_dashboard() {
    local bots="--" db_version="" db_detail="" launcher_state
    launcher_state="$(refresh_launcher_state)"
    if launcher_database_is_online; then
        db_version="$(mysql --defaults-extra-file="$LAUNCHER_DB_CNF" -NBe 'SELECT VERSION();' 2>/dev/null | head -1 || true)"
        [[ -n "$db_version" ]] && db_detail="MySQL $db_version"
        runtime_status_row "MYSQL" "$(database_service)" "$db_detail"
    elif service_active "$(database_service)"; then
        if [[ -f "$LAUNCHER_DB_CNF" ]]; then
            runtime_status_row "MYSQL" "$(database_service)" "read-only database ping failed"
        else
            runtime_status_row "MYSQL" "$(database_service)" "rerun installer to add launcher reader"
        fi
    else
        runtime_status_row "MYSQL" "$(database_service)"
    fi
    runtime_status_row "AUTHSERVER" "$AUTH_SERVICE" "TCP 3724"
    worldserver_state_row "$launcher_state"
    if [[ "$launcher_state" == READY ]]; then
        bots="$(playerbots_status_text)"
        printf "  ${CYAN}${BOLD}%-12s ● ACTIVE${RST}${DIM}   %s${RST}\n" "PLAYERBOTS" "$bots"
    elif [[ "$launcher_state" == STARTING ]]; then
        printf "  ${YELLOW}%-12s ◐ WAITING   worldserver startup in progress${RST}\n" "PLAYERBOTS"
    else
        printf "  ${DIM}%-12s ○ WAITING   worldserver is not ready${RST}\n" "PLAYERBOTS"
    fi
    progression_dashboard_status || true
    local drift; drift="$(config_drift_summary 2>/dev/null || echo 0)"
    if [[ "$drift" =~ ^[0-9]+$ ]] && ((drift > 0)); then
        printf "${YELLOW}${BOLD}  ! %s module config(s) need new keys — MODULES > Sync module configs${RST}\n" "$drift"
    fi
}

header() {
    clear_screen
    echo
    echo -e "${CYAN}${BOLD}  +--------------------------------------------------------------------------+${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}                                                                          ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}          ${WHITE}${BOLD}C Y C L O P S   •   W O W   P R O G R E S S I O N${RST}          ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}                                                                          ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}                               ${CYAN}.-===-.${RST}                                    ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}                              ${CYAN}<  [O]  >${RST}                                   ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}                               ${CYAN}'-===-'${RST}                                    ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}                 ${DIM}Persistent Guild • Playerbots • Raids${RST}                  ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  |${RST}                         ${GREEN}Native Linux Edition${RST}                         ${CYAN}${BOLD}|${RST}"
    echo -e "${CYAN}${BOLD}  +--------------------------------------------------------------------------+${RST}"
    echo
    launcher_dashboard
    echo
}

open_text_file() {
    local file="$1"
    [[ -f "$file" ]] || { echo -e "${YELLOW}Not found:${RST} $file"; return 1; }
    if command -v xdg-open >/dev/null 2>&1; then xdg-open "$file" >/dev/null 2>&1 &
    elif command -v nano >/dev/null 2>&1; then nano "$file"
    else "${EDITOR:-vi}" "$file"; fi
}

# ------------------------------------------------------------
# WoW client
# ------------------------------------------------------------

set_wow_directory() {
    echo -e "${WHITE}${BOLD}WoW client directory${RST}"; echo
    [[ -n "$WOW_GAME_DIR" ]] && echo -e "Current: ${CYAN}$WOW_GAME_DIR${RST}"
    echo "Enter the folder containing Wow.exe."; echo
    local dir; read -r -e -p "WoW directory: " dir; [[ -n "$dir" ]] || return
    dir="${dir%/}"; dir="${dir#\'}"; dir="${dir%\'}"; dir="${dir#\"}"; dir="${dir%\"}"
    if [[ -f "$dir/Wow.exe" ]]; then WOW_GAME_DIR="$dir"; WOW_EXE="Wow.exe"
    elif [[ -f "$dir/WoW.exe" ]]; then WOW_GAME_DIR="$dir"; WOW_EXE="WoW.exe"
    else echo -e "${YELLOW}No Wow.exe found in:${RST} $dir"; return 1; fi
    save_launcher_settings; echo -e "${GREEN}Saved:${RST} $WOW_GAME_DIR"
}

launch_wow() {
    if [[ -z "$WOW_GAME_DIR" || ! -f "$WOW_GAME_DIR/$WOW_EXE" ]]; then
        echo -e "${YELLOW}WoW directory has not been configured yet.${RST}"; set_wow_directory || return
    fi
    local wine_bin; wine_bin="$(command -v wine || command -v wine64 || true)"
    [[ -n "$wine_bin" ]] || { echo -e "${RED}Wine was not found in PATH.${RST}"; return 1; }
    (cd "$WOW_GAME_DIR" && nohup "$wine_bin" "$WOW_EXE" 9>&- >/dev/null 2>&1 &)
    echo -e "${GREEN}WoW launch requested.${RST}"
}

start_and_play() {
    echo -e "${CYAN}${BOLD}START & PLAY${RST}"
    if ! server_start; then
        echo -e "${RED}WoW was not launched because the native server did not reach READY.${RST}"
        return 1
    fi
    [[ "$(refresh_launcher_state)" == READY ]] || {
        echo -e "${RED}WoW was not launched because Cyclops could not confirm READY.${RST}"
        return 1
    }
    launch_wow
}

show_wow_directory() {
    [[ -n "$WOW_GAME_DIR" ]] && echo -e "WoW client: ${CYAN}$WOW_GAME_DIR/$WOW_EXE${RST}" || echo -e "WoW client: ${DIM}not configured${RST}"
}

# ------------------------------------------------------------
# Native services, logs, and console
# ------------------------------------------------------------

server_status() {
    echo -e "${CYAN}${BOLD}Native service status${RST}"; echo
    printf 'Cyclops state: %s\nState file:    %s\n\n' "$(refresh_launcher_state)" "$LAUNCHER_STATE_FILE"
    systemctl --no-pager --full status "$AUTH_SERVICE" "$WORLD_SERVICE" "$(database_service)" || true
}

stop_ready_log_follower() {
    local pid="$1"
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
}

wait_for_world_ready() {
    local invocation pid log_pid log_fd line="" result deadline monitor_interrupted=0
    [[ "$WORLD_READY_TIMEOUT" =~ ^[1-9][0-9]*$ ]] || WORLD_READY_TIMEOUT=900
    invocation="$(service_invocation_id "$WORLD_SERVICE")"
    pid="$(service_pid "$WORLD_SERVICE")"
    if [[ -z "$invocation" || "$pid" == "--" ]]; then
        write_launcher_state FAILED missing_worldserver_invocation "$invocation"
        echo -e "${RED}FAILED${RST} Worldserver has no live systemd invocation."
        return 1
    fi

    write_launcher_state STARTING awaiting_worldserver_ready "$invocation"
    echo -e "${YELLOW}STARTING${RST} Consuming worldserver output until the current build emits:"
    echo -e "  ${CYAN}$WORLD_READY_SIGNAL${RST}"
    echo -e "${DIM}HDD-safe failure timeout: ${WORLD_READY_TIMEOUT}s. Worldserver must remain alive.${RST}"; echo

    coproc CYCLOPS_READY_LOG {
        sudo journalctl "_SYSTEMD_INVOCATION_ID=$invocation" -n all -f -o cat --no-pager
    }
    log_pid="$CYCLOPS_READY_LOG_PID"
    log_fd="${CYCLOPS_READY_LOG[0]}"
    deadline=$((SECONDS + WORLD_READY_TIMEOUT))
    trap 'monitor_interrupted=1' INT

    while ((SECONDS < deadline)); do
        if IFS= read -r -t 1 -u "$log_fd" line; then
            printf '%s\n' "$line"
            if [[ "$line" == *"$WORLD_READY_SIGNAL"* ]]; then
                if service_active "$WORLD_SERVICE" \
                    && database_is_online \
                    && service_active "$AUTH_SERVICE" \
                    && [[ "$(service_invocation_id "$WORLD_SERVICE")" == "$invocation" ]] \
                    && [[ "$(service_pid "$WORLD_SERVICE")" != "--" ]]; then
                    write_launcher_state READY ready_signal_observed "$invocation"
                    stop_ready_log_follower "$log_pid"
                    trap - INT
                    echo; echo -e "${GREEN}${BOLD}READY${RST} Worldserver emitted its final readiness signal and remains alive."
                    return 0
                fi
                write_launcher_state FAILED exited_at_ready_signal "$invocation"
                stop_ready_log_follower "$log_pid"
                trap - INT
                echo -e "${RED}${BOLD}FAILED${RST} Worldserver exited as readiness was being confirmed."
                return 1
            fi
        fi

        if ((monitor_interrupted)); then
            write_launcher_state FAILED startup_monitor_interrupted "$invocation"
            stop_ready_log_follower "$log_pid"
            trap - INT
            echo; echo -e "${YELLOW}${BOLD}FAILED${RST} Readiness monitoring was interrupted; worldserver was left running for inspection."
            return 1
        fi

        if ! service_active "$WORLD_SERVICE" \
            || [[ "$(service_invocation_id "$WORLD_SERVICE")" != "$invocation" ]] \
            || [[ "$(service_pid "$WORLD_SERVICE")" == "--" ]]; then
            result="$(systemctl show "$WORLD_SERVICE" --property=Result --value 2>/dev/null || echo unknown)"
            write_launcher_state FAILED "worldserver_exited_${result:-unknown}" "$invocation"
            stop_ready_log_follower "$log_pid"
            trap - INT
            echo; echo -e "${RED}${BOLD}FAILED${RST} Worldserver exited before readiness (result: ${result:-unknown})."
            sudo journalctl -u "$WORLD_SERVICE" -n 40 --no-pager || true
            return 1
        fi

        if ! database_is_online || ! service_active "$AUTH_SERVICE"; then
            write_launcher_state FAILED required_dependency_stopped "$invocation"
            stop_ready_log_follower "$log_pid"
            trap - INT
            echo; echo -e "${RED}${BOLD}FAILED${RST} MySQL or authserver stopped before worldserver became ready."
            return 1
        fi

        if ! kill -0 "$log_pid" 2>/dev/null; then
            write_launcher_state FAILED journal_stream_ended "$invocation"
            wait "$log_pid" 2>/dev/null || true
            trap - INT
            echo -e "${RED}${BOLD}FAILED${RST} The worldserver output stream ended before readiness could be verified."
            return 1
        fi
    done

    write_launcher_state FAILED startup_timeout_worldserver_alive "$invocation"
    stop_ready_log_follower "$log_pid"
    trap - INT
    echo; echo -e "${RED}${BOLD}FAILED${RST} Worldserver remained alive but did not emit the readiness signal within ${WORLD_READY_TIMEOUT}s."
    echo -e "${YELLOW}The process was left running for inspection. Use Live logs or Stop server.${RST}"
    return 1
}

server_start() {
    sync_module_configs auto
    local db_service current_state; db_service="$(database_service)"
    current_state="$(refresh_launcher_state)"
    if [[ "$current_state" == READY ]]; then
        echo -e "${GREEN}${BOLD}READY${RST} Native server is already ready."
        return 0
    fi
    write_launcher_state STARTING starting_dependencies
    echo -e "${CYAN}Starting MySQL...${RST}"
    if ! sudo systemctl start "$db_service"; then
        write_launcher_state FAILED mysql_start_failed
        return 1
    fi
    if ! database_is_online; then
        write_launcher_state FAILED mysql_service_not_ready
        echo -e "${RED}MySQL did not reach its active service state; authserver and worldserver were not started.${RST}"
        sudo systemctl --no-pager --full status "$db_service" || true
        return 1
    fi
    echo -e "${GREEN}PASS${RST} MySQL service is active"

    echo -e "${CYAN}Starting authserver...${RST}"
    sudo systemctl reset-failed "$AUTH_SERVICE" >/dev/null 2>&1 || true
    if ! sudo systemctl start "$AUTH_SERVICE"; then
        write_launcher_state FAILED authserver_start_failed
        return 1
    fi
    if ! service_active "$AUTH_SERVICE"; then
        write_launcher_state FAILED authserver_exited
        echo -e "${RED}Authserver failed to remain active; worldserver was not started.${RST}"
        sudo systemctl --no-pager --full status "$AUTH_SERVICE" || true
        return 1
    fi
    echo -e "${GREEN}PASS${RST} Authserver running (TCP 3724)"

    echo -e "${CYAN}Starting worldserver...${RST}"
    sudo systemctl reset-failed "$WORLD_SERVICE" >/dev/null 2>&1 || true
    if ! sudo systemctl start "$WORLD_SERVICE"; then
        write_launcher_state FAILED worldserver_start_failed
        echo -e "${RED}Worldserver systemd start request failed.${RST}"
        sudo journalctl -u "$WORLD_SERVICE" -n 40 --no-pager || true
        return 1
    fi
    if ! service_active "$WORLD_SERVICE"; then
        write_launcher_state FAILED worldserver_exited_immediately
        echo -e "${RED}Worldserver exited during startup.${RST}"
        sudo systemctl --no-pager --full status "$WORLD_SERVICE" || true
        echo -e "${YELLOW}Recent worldserver log:${RST}"
        sudo journalctl -u "$WORLD_SERVICE" -n 40 --no-pager || true
        return 1
    fi
    wait_for_world_ready
}

server_stop() {
    echo -e "${YELLOW}Stopping world and authentication services...${RST}"
    if sudo systemctl stop "$WORLD_SERVICE" "$AUTH_SERVICE"; then
        write_launcher_state STOPPED user_requested_stop
        echo -e "${GREEN}STOPPED${RST} Native game services are stopped."
    else
        write_launcher_state FAILED stop_request_failed
        return 1
    fi
}

server_restart() {
    sync_module_configs auto
    echo -e "${CYAN}Restarting the managed native server...${RST}"
    server_stop || return 1
    server_start
}

database_restart() {
    local was_auth=0 was_world=0 svc; svc="$(database_service)"
    service_active "$AUTH_SERVICE" && was_auth=1
    service_active "$WORLD_SERVICE" && was_world=1
    echo -e "${YELLOW}Stopping game services before restarting $(database_name)...${RST}"
    sudo systemctl stop "$WORLD_SERVICE" "$AUTH_SERVICE" || true
    write_launcher_state STOPPED database_restart
    sudo systemctl restart "$svc"
    ((was_auth)) && sudo systemctl start "$AUTH_SERVICE"
    ((was_world)) && server_start
}

server_logs() {
    echo -e "${DIM}Ctrl+C returns to the launcher.${RST}"; echo
    set +e; sudo journalctl -u "$WORLD_SERVICE" -n 120 -f; set -e
}

database_logs() {
    echo -e "${DIM}Ctrl+C returns to the launcher.${RST}"; echo
    set +e; sudo journalctl -u "$(database_service)" -n 120 -f; set -e
}

world_console() {
    local was_running=0 rc=0 stop_rc=0 console_interrupted=0
    # Protect the launcher before any service transition. A Playerbots shutdown
    # can take close to a minute, and Ctrl+C during that wait must not kill
    # Cyclops or strand worldserver in the stopped state.
    trap 'console_interrupted=1' INT
    sync_module_configs auto
    if ! database_is_online; then
        echo -e "${YELLOW}MySQL is not ready; starting it before opening worldserver...${RST}"
        if ! sudo systemctl start "$(database_service)" || ! database_is_online; then
            echo -e "${RED}MySQL did not become ready. Worldserver console was not started.${RST}"
            trap - INT
            pause
            return 0
        fi
    fi
    server_is_online && was_running=1
    if ((was_running)); then
        echo -e "${YELLOW}Stopping the worldserver service cleanly; Playerbots shutdown may take up to two minutes...${RST}"
        set +e
        sudo systemctl stop "$WORLD_SERVICE"
        stop_rc=$?
        set -e
        if ((console_interrupted)); then
            echo -e "${YELLOW}Console transition interrupted. Restoring the worldserver service before returning to Cyclops...${RST}"
            trap - INT
            server_start || true
            pause
            return 0
        elif ((stop_rc != 0)); then
            echo -e "${RED}Could not stop the managed worldserver service; interactive console was not started.${RST}"
            trap - INT
            pause
            return 0
        fi
        write_launcher_state STOPPED interactive_console_transition
    fi
    clear_screen
    echo -e "${CYAN}${BOLD}CYCLOPS • INTERACTIVE WORLDSERVER CONSOLE${RST}"
    echo -e "${DIM}Use 'server shutdown 0' to close the console cleanly.${RST}"
    echo -e "${DIM}When worldserver exits, Cyclops will loop back to the main menu.${RST}"; echo
    # Restore the default handler only in the child that becomes worldserver,
    # so Ctrl+C stops the console process but not the parent Cyclops launcher.
    set +e
    (
        trap - INT
        cd "$BIN_DIR" || exit 1
        exec "$BIN_DIR/worldserver" -c "$CONFIG_DIR/worldserver.conf"
    )
    rc=$?
    set -e
    write_launcher_state STOPPED interactive_console_closed
    if ((was_running)); then
        echo -e "${CYAN}Restoring the worldserver system service...${RST}"
        trap - INT
        server_start || echo -e "${RED}Could not restore the managed server to READY.${RST}"
    else
        trap - INT
    fi
    if ((console_interrupted || rc == 130)); then
        echo -e "${YELLOW}Worldserver console interrupted with Ctrl+C; Cyclops is still running.${RST}"
    elif ((rc == 0)); then
        echo -e "${GREEN}Worldserver console closed cleanly.${RST}"
    else
        echo -e "${YELLOW}Worldserver console exited with status $rc. Check live logs if this was unexpected.${RST}"
    fi
    echo -e "${CYAN}Returning to the Cyclops main menu...${RST}"
    pause
    return 0
}

# ------------------------------------------------------------
# Config helpers — preserve tuned values, append only new keys
# ------------------------------------------------------------

sync_one_conf() {
    local dist="$1" active="$2" mode="${3:-interactive}" name added
    [[ -f "$dist" ]] || return 1; name="$(basename "$active")"
    if [[ ! -f "$active" ]]; then cp "$dist" "$active"; chmod 600 "$active"; echo -e "${GREEN}Created:${RST} $name"; return 0; fi
    added="$(python3 - "$dist" "$active" <<'PY'
import re, sys
dist_path, active_path = sys.argv[1:]
pat = re.compile(r"^\s*([A-Za-z0-9_.]+)\s*=\s*(.*)$")
def keys(path):
    out = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            m = pat.match(line)
            if m: out[m.group(1)] = line.rstrip("\n")
    return out
d, a = keys(dist_path), keys(active_path)
missing = [k for k in d if k not in a]
if missing:
    with open(active_path, "a", encoding="utf-8") as f:
        f.write("\n# --- added by Cyclops native launcher config sync ---\n")
        for k in missing: f.write(d[k] + "\n")
    print(",".join(missing))
PY
)"
    if [[ -n "$added" ]]; then echo -e "${YELLOW}Updated:${RST} $name — added: ${CYAN}$added${RST}"; return 0; fi
    [[ "$mode" == interactive ]] && echo -e "${DIM}Up to date:${RST} $name"; return 1
}

sync_module_configs() {
    local mode="${1:-interactive}" dist active found=0 changed=0
    while IFS= read -r dist; do
        found=1; active="${dist%.dist}"; sync_one_conf "$dist" "$active" "$mode" && changed=1 || true
    done < <(find "$MODULE_CONFIG_DIR" -maxdepth 1 -type f -name '*.conf.dist' | sort)
    if [[ "$mode" == interactive ]]; then
        ((found)) || { echo -e "${YELLOW}No module templates found.${RST}"; return 1; }
        if ((changed)); then read -r -p "Restart worldserver now? [y/N]: " ans; [[ "${ans,,}" == y ]] && server_restart || true; fi
    elif ((changed)); then echo -e "${YELLOW}New module configuration keys were added.${RST}"; fi
}

config_drift_summary() {
    python3 - "$MODULE_CONFIG_DIR" <<'PY'
import glob, os, re, sys
root=sys.argv[1]; pat=re.compile(r"^\s*([A-Za-z0-9_.]+)\s*=")
def keys(p):
    with open(p, encoding="utf-8") as f: return {m.group(1) for line in f if (m:=pat.match(line))}
n=0
for dist in glob.glob(os.path.join(root, "*.conf.dist")):
    active=dist[:-5]
    if not os.path.isfile(active) or keys(dist)-keys(active): n+=1
print(n)
PY
}

ensure_active_conf() {
    local active="$MODULE_CONFIG_DIR/$1" dist="$MODULE_CONFIG_DIR/$1.dist"
    [[ -f "$dist" ]] && sync_one_conf "$dist" "$active" auto >&2 || true
    [[ -f "$active" ]] || return 1; echo "$active"
}

edit_config_value() {
    local conf="$1" key current value backup
    [[ -f "$conf" ]] || return 1; read -r -p "Config key (exact name): " key; [[ -n "$key" ]] || return
    current="$(grep -E "^[[:space:]]*${key//./\\.}[[:space:]]*=" "$conf" | tail -1 || true)"
    [[ -n "$current" ]] && echo -e "Current: ${CYAN}$current${RST}" || echo -e "${YELLOW}Key is not present and will be added.${RST}"
    read -r -p "New value: " value; [[ -n "$value" ]] || return
    backup="$conf.bak.$(date +%Y%m%d-%H%M%S)"; cp "$conf" "$backup"
    python3 - "$conf" "$key" "$value" <<'PY'
import re, sys
p,key,value=sys.argv[1:]; lines=open(p,encoding="utf-8").readlines(); pat=re.compile(r"^(\s*)"+re.escape(key)+r"\s*=.*$"); done=False; out=[]
for line in lines:
    m=pat.match(line)
    if m and not done: out.append(f"{m.group(1)}{key} = {value}\n"); done=True
    else: out.append(line)
if not done: out.append(f"\n{key} = {value}\n")
open(p,"w",encoding="utf-8").writelines(out)
PY
    chmod 600 "$conf"; echo -e "${GREEN}Updated.${RST} Backup: $backup"
    read -r -p "Restart worldserver now? [y/N]: " ans; [[ "${ans,,}" == y ]] && server_restart || true
}

pick_module_conf() {
    mapfile -t files < <(find "$MODULE_CONFIG_DIR" -maxdepth 1 -type f -name '*.conf' ! -name '*.conf.dist' -printf '%f\n' | sort)
    ((${#files[@]})) || { echo -e "${YELLOW}No active module configs found.${RST}"; return 1; }
    local i n; for i in "${!files[@]}"; do printf "  %2d) %s\n" "$((i+1))" "${files[$i]}"; done
    read -r -p "Choose config: " n; [[ "$n" =~ ^[0-9]+$ ]] && ((n>=1 && n<=${#files[@]})) || return 1
    PICKED_CONF="$MODULE_CONFIG_DIR/${files[$((n-1))]}"
}

# ------------------------------------------------------------
# Progression, Playerbots, and native development
# ------------------------------------------------------------

show_progression_design() {
    local design="$SERVER_DIR/WOW-PROGRESSION-DESIGN.md"
    [[ -f "$design" ]] && less "$design" || echo -e "${YELLOW}Design file not found:${RST} $design"
}

raidleader_conf() {
    local conf; conf="$(ensure_active_conf mod_playerbot_raid_leader.conf)" || { echo -e "${YELLOW}Raid Leader module config not found.${RST}"; return; }
    open_text_file "$conf"
}

raidleader_logs() {
    echo -e "${DIM}Showing Raid Leader lines only. Ctrl+C returns.${RST}"; echo
    set +e; sudo journalctl -u "$WORLD_SERVICE" -n 300 -f | grep --line-buffered -Ei '\[RaidLeader\]|raidleader'; set -e
}

raid_test_target() {
    cat <<'EOF'
Current Raid Leader development target:

  1. Molten Core autonomous clear
     GO -> TRAVERSAL -> MT PULL -> COMBAT -> RECOVERY -> NEXT

  2. Blackwing Lair autonomous clear
     Proves the controller is reusable beyond MC.

Recommended test: assemble the raid, enter the instance, stage bots,
run .raidleader on followed by .raidleader go, and watch filtered logs.
EOF
}

list_modules() {
    echo -e "${CYAN}${BOLD}Installed source modules${RST}"; echo
    find "$SOURCE_DIR/modules" -mindepth 1 -maxdepth 1 -type d -printf '  %f\n' | sort
}

native_rebuild() {
    local jobs was_running=0
    [[ -d "$SOURCE_DIR/.git" && -d "$BUILD_DIR" ]] || { echo -e "${RED}Source/build tree is incomplete.${RST}"; return 1; }
    jobs=$(( $(nproc) > 1 ? $(nproc)-1 : 1 )); server_is_online && was_running=1
    echo -e "${CYAN}Rebuilding native core and every module with $jobs jobs...${RST}"
    ((was_running)) && sudo systemctl stop "$WORLD_SERVICE"
    if ! cmake -S "$SOURCE_DIR" -B "$BUILD_DIR" -DCMAKE_INSTALL_PREFIX="$DIST_DIR" -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo -DWITH_WARNINGS=0 -DTOOLS_BUILD=all -DSCRIPTS=static -DMODULES=static \
      || ! cmake --build "$BUILD_DIR" --parallel "$jobs" \
      || ! cmake --install "$BUILD_DIR"; then
        echo -e "${RED}${BOLD}Native rebuild failed; installed server files were retained where possible.${RST}"
        ((was_running)) && sudo systemctl start "$WORLD_SERVICE" || true
        return 1
    fi
    sync_module_configs auto
    ((was_running)) && sudo systemctl start "$WORLD_SERVICE"
    echo -e "${GREEN}${BOLD}Native rebuild complete.${RST}"
}

run_installer_action() {
    local action="$1"
    [[ -x "$INSTALLER" ]] || { echo -e "${YELLOW}Installer not found:${RST} $INSTALLER"; return 1; }
    "$INSTALLER" "$action" --install-dir "$SERVER_DIR"
}

native_overview() {
    echo -e "${CYAN}${BOLD}Native installation overview${RST}"; echo
    printf 'Root:          %s\nSource:        %s\nBuild:         %s\nBinaries:      %s\nConfigs:       %s\nServer logs:   %s\nBackups:       %s\n' \
      "$SERVER_DIR" "$SOURCE_DIR" "$BUILD_DIR" "$BIN_DIR" "$CONFIG_DIR" "$SERVER_LOG_DIR" "$BACKUP_DIR"
    echo; systemctl --no-pager --full status "$AUTH_SERVICE" "$WORLD_SERVICE" "$(database_service)" || true
    echo; git -C "$SOURCE_DIR" status --short --branch || true
    git -C "$SOURCE_DIR/modules/mod-playerbots" status --short --branch || true
}

set_conf_key() {
    local conf="$1" key="$2" value="$3"
    python3 - "$conf" "$key" "$value" <<'PY'
import re,sys
p,key,value=sys.argv[1:]; lines=open(p,encoding="utf-8").readlines(); pat=re.compile(r"^(\s*)"+re.escape(key)+r"\s*=.*$"); found=False; out=[]
for line in lines:
    m=pat.match(line)
    if m and not found: out.append(f"{m.group(1)}{key} = {value}\n"); found=True
    else: out.append(line)
if not found: out.append(f"\n{key} = {value}\n")
open(p,"w",encoding="utf-8").writelines(out)
PY
}

bot_population_summary() {
    local conf; conf="$(ensure_active_conf playerbots.conf)" || return 1
    echo -e "${CYAN}${BOLD}Current bot population settings${RST}"; echo
    grep -E '^[[:space:]]*AiPlayerbot\.(MinRandomBots|MaxRandomBots|RandomBotMinLevel|RandomBotMaxLevel|RandomBotFixedLevel|DisableRandomLevels|RandombotStartingLevel|SyncLevelWithPlayers)[[:space:]]*=' "$conf" || true
}

apply_bot_level_preset() {
    local level="$1" conf backup answer
    conf="$(ensure_active_conf playerbots.conf)" || return 1; backup="$conf.cyclops-normal"
    echo -e "${YELLOW}${BOLD}Bot Test Pool: Level $level${RST}"; read -r -p "Apply this preset? [y/N]: " answer; [[ "${answer,,}" == y ]] || return
    [[ -f "$backup" ]] || cp "$conf" "$backup"; cp "$conf" "$conf.before-level-$level.bak"
    set_conf_key "$conf" AiPlayerbot.RandomBotMinLevel "$level"
    set_conf_key "$conf" AiPlayerbot.RandomBotMaxLevel "$level"
    set_conf_key "$conf" AiPlayerbot.RandomBotFixedLevel 1
    set_conf_key "$conf" AiPlayerbot.DisableRandomLevels 1
    set_conf_key "$conf" AiPlayerbot.RandombotStartingLevel "$level"
    set_conf_key "$conf" AiPlayerbot.SyncLevelWithPlayers 0
    server_is_online && server_restart || true
    echo; echo "In the worldserver console run:"
    echo -e "  ${CYAN}playerbot rndbot reload${RST}\n  ${CYAN}playerbot rndbot init${RST}\n  ${CYAN}playerbot rndbot stats${RST}"
}

restore_normal_bot_population() {
    local conf backup answer; conf="$(ensure_active_conf playerbots.conf)" || return 1; backup="$conf.cyclops-normal"
    [[ -f "$backup" ]] || { echo -e "${YELLOW}No saved normal population config exists.${RST}"; return; }
    read -r -p "Restore normal bot population config? [y/N]: " answer; [[ "${answer,,}" == y ]] || return
    cp "$conf" "$conf.before-restore.bak"; cp "$backup" "$conf"; server_is_online && server_restart || true
}

# ------------------------------------------------------------
# Menus
# ------------------------------------------------------------

playerbots_conf_menu() {
    local conf c; conf="$(ensure_active_conf playerbots.conf)" || return
    while true; do header; echo -e "${WHITE}${BOLD}BOTS > PLAYERBOTS CONFIG${RST}"; echo
        echo "  1) Open full Playerbots config"; echo "  2) Edit one config value"; echo "  3) Show RandomBot-related values"; echo "  4) Restart worldserver"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in 1) open_text_file "$conf"; pause;; 2) edit_config_value "$conf"; pause;; 3) grep -Ei 'RandomBot|Randombot|Random.*Level|SyncLevel' "$conf" | grep -v '^[[:space:]]*#' | head -100 || true; pause;; 4) server_restart || true; pause;; "") return;; esac
    done
}

menu_bot_population() {
    local c
    while true; do header; echo -e "${WHITE}${BOLD}BOTS > POPULATION PRESETS${RST}"; echo
        echo "  1) Level 60 test pool   (Vanilla raids)"; echo "  2) Level 70 test pool   (TBC raids)"; echo "  3) Level 80 test pool   (Wrath)"; echo "  4) Restore normal population config"; echo "  5) Show current population values"; echo "  6) Worldserver console"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in 1) apply_bot_level_preset 60; pause;; 2) apply_bot_level_preset 70; pause;; 3) apply_bot_level_preset 80; pause;; 4) restore_normal_bot_population; pause;; 5) bot_population_summary; pause;; 6) world_console; return;; "") return;; esac
    done
}

menu_server() {
    local c
    while true; do header; echo -e "${WHITE}${BOLD}1. PLAY / SERVER${RST}"; echo
        echo "  1) Start & Play (waits for READY)"; echo "  2) Native service status"; echo "  3) Start server and wait for READY"; echo "  4) Stop server"; echo "  5) Restart server and wait for READY"; echo "  6) Live worldserver logs"; echo "  7) Worldserver console"; echo "  8) Restart $(database_name) safely"; echo "  9) Live database logs"; echo " 10) Set WoW directory"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in 1) start_and_play || true; pause;; 2) server_status; pause;; 3) server_start || true; pause;; 4) server_stop || true; pause;; 5) server_restart || true; pause;; 6) server_logs;; 7) world_console; return;; 8) database_restart || true; pause;; 9) database_logs;; 10) set_wow_directory || true; pause;; "") return;; esac
    done
}

menu_progression() {
    local c
    while true; do header; echo -e "${WHITE}${BOLD}2. PROGRESSION${RST}"; echo
        echo "  1) Character & progression status"; echo "  2) Select main character"; echo "  3) Install/repair read-only launcher access"; echo "  4) Read WoW Progression design"; echo "  5) Raid Leader config"; echo "  6) Current raid test target"; echo "  7) Raid Leader live logs"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in 1) show_progression_status; pause;; 2) select_main_character; pause;; 3) setup_launcher_database_reader || true; pause;; 4) show_progression_design; pause;; 5) raidleader_conf; pause;; 6) raid_test_target; pause;; 7) raidleader_logs;; "") return;; esac
    done
}

menu_bots() {
    local c
    while true; do header; echo -e "${WHITE}${BOLD}3. BOTS${RST}"; echo
        echo "  1) Population presets (60 / 70 / 80)"; echo "  2) Playerbots configuration"; echo "  3) Worldserver console (rndbot commands)"; echo "  4) Show current population values"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in 1) menu_bot_population;; 2) playerbots_conf_menu;; 3) world_console; return;; 4) bot_population_summary; pause;; "") return;; esac
    done
}

menu_modules() {
    local c
    while true; do header; echo -e "${WHITE}${BOLD}4. MODULES${RST}"; echo
        echo "  1) List installed modules"; echo "  2) Open active module config"; echo "  3) Edit one module config value"; echo "  4) Sync module configs from templates"; echo; echo "  ${DIM}Sync appends newly introduced keys without changing tuned values.${RST}"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in 1) list_modules; pause;; 2) PICKED_CONF=""; pick_module_conf && open_text_file "$PICKED_CONF"; pause;; 3) PICKED_CONF=""; pick_module_conf && edit_config_value "$PICKED_CONF"; pause;; 4) sync_module_configs interactive; pause;; "") return;; esac
    done
}

menu_development() {
    local c
    while true; do header; echo -e "${WHITE}${BOLD}5. DEVELOPMENT${RST}"; echo
        echo "  1) Rebuild native core + modules"; echo "  2) Update sources, backup, rebuild, restart"; echo "  3) Raid Leader test target"; echo "  4) Raid Leader filtered logs"; echo "  5) Full worldserver logs"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in 1) native_rebuild || true; pause;; 2) run_installer_action --update || true; pause;; 3) raid_test_target; pause;; 4) raidleader_logs;; 5) server_logs;; "") return;; esac
    done
}

menu_advanced() {
    local c
    while true; do header; echo -e "${YELLOW}${BOLD}6. ADVANCED${RST}"; echo
        echo "  1) Native installation overview"; echo "  2) Back up all four databases + configs"; echo "  3) Open server root"; echo "  4) Open active module config"; echo "  5) Edit exact config key/value"; echo "  6) Open newest installer log"; echo -e "  ${RED}7) Complete native uninstaller${RST}"; echo; echo "  ENTER) Back"; echo
        read -r -p "Choice: " c
        case "$c" in
          1) native_overview; pause;;
          2) run_installer_action --backup || true; pause;;
          3) command -v xdg-open >/dev/null && xdg-open "$SERVER_DIR" >/dev/null 2>&1 & pause;;
          4) PICKED_CONF=""; pick_module_conf && open_text_file "$PICKED_CONF"; pause;;
          5) PICKED_CONF=""; pick_module_conf && edit_config_value "$PICKED_CONF"; pause;;
          6) local newest; newest="$(find "$INSTALL_LOG_DIR" -maxdepth 1 -type f -name '*.log' -printf '%T@ %p\n' 2>/dev/null | sort -nr | cut -d' ' -f2- | head -1)"; [[ -n "$newest" ]] && open_text_file "$newest" || echo "No installer logs found."; pause;;
          7) [[ -x "$UNINSTALLER" ]] && exec "$UNINSTALLER" --install-dir "$SERVER_DIR" || { echo -e "${YELLOW}Uninstaller not found:${RST} $UNINSTALLER"; pause; };;
          "") return;;
        esac
    done
}

main_menu() {
    ensure_server_dir; load_launcher_settings
    while true; do
        header; echo -e "${DIM}  Server root: $SERVER_DIR${RST}"; show_wow_directory; echo
        echo -e "${WHITE}${BOLD}  MAIN CONSOLE${RST}"; echo
        echo -e "  ${CYAN}${BOLD}1)${RST} PLAY / SERVER"; echo -e "  ${CYAN}${BOLD}2)${RST} PROGRESSION"; echo -e "  ${CYAN}${BOLD}3)${RST} BOTS"
        echo -e "  ${CYAN}${BOLD}4)${RST} MODULES"; echo -e "  ${CYAN}${BOLD}5)${RST} DEVELOPMENT"; echo -e "  ${YELLOW}${BOLD}6)${RST} ADVANCED"; echo
        echo -e "${DIM}  Quick actions${RST}"; echo -e "  ${WHITE}${BOLD}P${RST}) Start & Play (waits for READY)"; echo -e "  ${GREEN}S${RST}) Start server (waits for READY)"; echo -e "  ${RED}D${RST}) Stop server"
        echo -e "  ${YELLOW}R${RST}) Restart worldserver"; echo -e "  ${CYAN}L${RST}) Live logs"; echo -e "  ${MAGENTA}C${RST}) Worldserver console"
        echo -e "  ${YELLOW}${BOLD}B${RST}) Rebuild native server"; echo -e "  ${RED}Q${RST}) Quit"; echo
        local choice; read -r -p "  Choice: " choice
        case "${choice,,}" in 1) menu_server;; 2) menu_progression;; 3) menu_bots;; 4) menu_modules;; 5) menu_development;; 6) menu_advanced;; p) start_and_play || true; pause;; s) server_start || true; pause;; d) server_stop || true; pause;; r) server_restart || true; pause;; l) server_logs;; c) world_console;; b) native_rebuild || true; pause;; q) clear_screen; exit 0;; esac
    done
}

# Cyclops desktop bridge v1. Keep lifecycle authority in these existing functions.
case "${1:-}" in
  --gui-state)
    ensure_server_dir
    load_launcher_settings
    exec 9>"$STATE_DIR/cyclops-gui.lock"
    if flock -n 9; then
      refresh_launcher_state >/dev/null
    fi
    [[ -r "$LAUNCHER_STATE_FILE" ]] && cat "$LAUNCHER_STATE_FILE"
    exit 0
    ;;
  --gui-action)
    action="${2:-}"
    case "$action" in start|stop|restart|play|start-play|backup|update|rebuild|population|database-restart|repair-reader|account-console) ;; *) die "Unknown desktop action";; esac
    ensure_server_dir
    load_launcher_settings
    exec 9>"$STATE_DIR/cyclops-gui.lock"
    flock -n 9 || die "Another Cyclops desktop operation is running."
    case "$action" in
      start) server_start ;;
      stop)
        echo "Requesting world and authentication shutdown…"
        sudo systemctl --no-block stop "$WORLD_SERVICE" "$AUTH_SERVICE" || exit 1
        stop_started=$SECONDS
        while true; do
          stop_complete=1
          stop_summary=""
          for stop_unit in "$WORLD_SERVICE" "$AUTH_SERVICE"; do
            stop_info="$(systemctl show "$stop_unit" --property=ActiveState --property=MainPID)" || { echo "Cannot read shutdown status."; exit 1; }
            stop_state="$(sed -n 's/^ActiveState=//p' <<< "$stop_info")"
            stop_pid="$(sed -n 's/^MainPID=//p' <<< "$stop_info")"
            if [[ "$stop_pid" != 0 || ! "$stop_state" =~ ^(inactive|failed)$ ]]; then stop_complete=0; fi
            stop_summary+="${stop_unit}: ${stop_state} · "
          done
          if ((stop_complete)); then
            write_launcher_state STOPPED user_requested_stop
            echo "World and authentication services are stopped."
            break
          fi
          if ((SECONDS-stop_started >= 150)); then
            echo "Shutdown is still pending after 150 seconds. The launcher wait has ended; live service cards show the current state."
            exit 1
          fi
          echo "Stopping · $((SECONDS-stop_started))s elapsed · ${stop_summary}Saving the world may take up to two minutes."
          sleep 2
        done
        ;;
      restart) server_restart ;;
      play|start-play)
        WOW_GAME_DIR="${3:-$WOW_GAME_DIR}"
        if [[ -f "$WOW_GAME_DIR/Wow.exe" ]]; then WOW_EXE=Wow.exe
        elif [[ -f "$WOW_GAME_DIR/WoW.exe" ]]; then WOW_EXE=WoW.exe
        else die "Choose the folder containing Wow.exe in Settings."; fi
        if [[ "$action" == start-play ]]; then start_and_play
        else
          [[ "$(refresh_launcher_state)" == READY ]] || die "Server is not READY; WoW was not launched."
          if [[ -n "${CYCLOPS_CLIENT_LOG:-}" ]]; then
            wine_bin="$(command -v wine || command -v wine64 || true)"
            [[ -n "$wine_bin" ]] || die "Wine is not installed."
            cd "$WOW_GAME_DIR"
            setsid "$wine_bin" "$WOW_EXE" 9>&- </dev/null >"$CYCLOPS_CLIENT_LOG" 2>&1 &
            client_pid=$!
            sleep 2
            if ! kill -0 "$client_pid" 2>/dev/null; then
              wait "$client_pid" || { echo "WoW could not start. See the client launch log in Settings → Logs."; exit 1; }
            fi
            echo "WoW launch requested."
          else
            launch_wow
          fi
        fi
        ;;
      backup) run_installer_action --backup ;;
      update) run_installer_action --update ;;
      rebuild) native_rebuild ;;
      database-restart) database_restart ;;
      repair-reader) setup_launcher_database_reader ;;
      account-console)
        [[ "$(refresh_launcher_state)" == READY ]] || die "Start the server and wait for READY before creating an account."
        # GUI jobs must never wait for the terminal menu's Enter prompt.
        pause() { :; }
        world_console
        ;;
      population)
        target="${3:-}"
        [[ "$target" =~ ^[0-9]{1,4}$ ]] || die "Population must be a whole number from 0 to 5000."
        target=$((10#$target))
        ((target <= 5000)) || die "Population exceeds 5000."
        conf="$(ensure_active_conf playerbots.conf)"
        cp -p -- "$conf" "$(mktemp "$conf.before-population.XXXXXX")"
        set_conf_key "$conf" AiPlayerbot.MinRandomBots "$target"
        set_conf_key "$conf" AiPlayerbot.MaxRandomBots "$target"
        if server_is_online; then server_restart; fi
        echo "World population target saved: $target. The bot runtime will converge on the new target."
        ;;
    esac
    exit $?
    ;;
  *) main_menu ;;
esac
