#!/usr/bin/env bash
# Complete uninstaller for the Cyclops native AzerothCore + Playerbots setup.
# Removes the native services, four AzerothCore databases/users, MySQL packages
# and data, launcher settings, and the canonical installation directory.

set -Eeuo pipefail
IFS=$'\n\t'
umask 077

VERSION="1.0.0"
CYCLOPS_DRIVE="/mnt/e0c1f9cf-dfe9-4135-9aa1-9697141a36d9"
DEFAULT_INSTALL_DIR="$CYCLOPS_DRIVE/wow-server-playerbots-native"
INSTALL_DIR="${WOW_ROOT:-$DEFAULT_INSTALL_DIR}"
MAKE_BACKUP=1
DRY_RUN=0
REMOVE_LAUNCHER_SETTINGS=1
ALLOW_UNINSPECTED_DB_PURGE=0
AUTH_SERVICE="ac-authserver.service"
WORLD_SERVICE="ac-worldserver.service"
ACORE_DATABASES=(acore_auth acore_characters acore_world acore_playerbots)

RED=$'\033[0;31m'; GREEN=$'\033[0;32m'; YELLOW=$'\033[1;33m'
CYAN=$'\033[0;36m'; BOLD=$'\033[1m'; RESET=$'\033[0m'

info() { printf '%sINFO:%s %s\n' "$CYAN" "$RESET" "$*"; }
ok() { printf '%sOK:%s %s\n' "$GREEN" "$RESET" "$*"; }
warn() { printf '%sWARNING:%s %s\n' "$YELLOW" "$RESET" "$*" >&2; }
die() { printf '%sERROR:%s %s\n' "$RED" "$RESET" "$*" >&2; exit 1; }
step() { printf '\n%s== %s ==%s\n' "$BOLD" "$*" "$RESET"; }

usage() {
  cat <<'EOF'
Usage: ./uninstall-wow-native.sh [options]

Options:
  --install-dir PATH   Installation to remove
  --no-backup          Do not create the default database/config backup
  --keep-settings      Keep ~/.config/cyclops-wow-progression
  --dry-run            Inspect and describe; remove nothing
  --help               Show this help

This tool is intentionally interactive. The final confirmation cannot be
bypassed with a command-line flag.
EOF
}

while (($#)); do
  case "$1" in
    --install-dir) shift; (($#)) || die "--install-dir needs a path"; INSTALL_DIR="$1" ;;
    --no-backup) MAKE_BACKUP=0 ;;
    --keep-settings) REMOVE_LAUNCHER_SETTINGS=0 ;;
    --dry-run) DRY_RUN=1 ;;
    --help|-h) usage; exit 0 ;;
    *) die "Unknown option: $1" ;;
  esac
  shift
done

require_normal_user() {
  [[ ${EUID} -ne 0 ]] || die "Run as your normal login user, not root. The script uses sudo where required."
  command -v sudo >/dev/null || die "sudo is required."
  sudo -v
}

resolve_and_verify_target() {
  [[ "$INSTALL_DIR" == /* ]] || INSTALL_DIR="$(pwd)/$INSTALL_DIR"
  INSTALL_DIR="$(realpath -m -- "$INSTALL_DIR")"
  [[ "$INSTALL_DIR" =~ ^[A-Za-z0-9._/-]+$ ]] || die "Unexpected characters in install path."
  case "$INSTALL_DIR" in
    /|/bin|/boot|/dev|/etc|/home|/lib|/lib64|/media|/mnt|/opt|/proc|/root|/run|/sbin|/srv|/sys|/tmp|/usr|/var|"$HOME")
      die "Refusing unsafe removal target: $INSTALL_DIR" ;;
  esac
  [[ -d "$INSTALL_DIR" ]] || die "Installation directory does not exist: $INSTALL_DIR"
  [[ -f "$INSTALL_DIR/.installer/native-playerbots-v2" ]] || die "Native Cyclops ownership marker is missing. Refusing to remove this directory."
  [[ -f "$INSTALL_DIR/.installer/layout.conf" ]] || die "Canonical layout marker is missing. Refusing to remove this directory."

  STATE_DIR="$INSTALL_DIR/.installer"
  DIST_DIR="$INSTALL_DIR/server"
  CONFIG_DIR="$DIST_DIR/etc"
  DB_CNF="$STATE_DIR/mysql-client.cnf"
  BACKUP_PARENT="$(dirname "$INSTALL_DIR")"
  BACKUP_ARCHIVE="$BACKUP_PARENT/cyclops-native-uninstall-backup-$(date +%Y%m%d-%H%M%S).tar.gz"
  EXTERNAL_LAUNCHER=""
  if [[ "$BACKUP_PARENT" == "$CYCLOPS_DRIVE" && -f "$CYCLOPS_DRIVE/cyclops.sh" ]] && grep -Fq 'VERSION="2.0.0-native"' "$CYCLOPS_DRIVE/cyclops.sh"; then
    EXTERNAL_LAUNCHER="$CYCLOPS_DRIVE/cyclops.sh"
  fi
}

database_service() {
  if systemctl cat mysql.service >/dev/null 2>&1; then echo mysql.service
  elif systemctl cat mariadb.service >/dev/null 2>&1; then echo mariadb.service
  else echo mysql.service
  fi
}

mysql_root_works() { sudo mysql -NBe 'SELECT 1;' >/dev/null 2>&1; }

list_unrelated_databases() {
  mysql_root_works || return 0
  sudo mysql -NBe "SELECT SCHEMA_NAME FROM information_schema.SCHEMATA
    WHERE SCHEMA_NAME NOT IN ('information_schema','performance_schema','mysql','sys','acore_auth','acore_characters','acore_world','acore_playerbots')
    ORDER BY SCHEMA_NAME;" 2>/dev/null || true
}

service_belongs_to_install() {
  local unit="$1" fragment
  fragment="$(systemctl show -p FragmentPath --value "$unit" 2>/dev/null || true)"
  [[ -z "$fragment" || ! -f "$fragment" ]] && return 0
  grep -Fq "$INSTALL_DIR/" "$fragment"
}

show_plan() {
  local db_service unrelated mysql_packages disk_usage
  db_service="$(database_service)"
  unrelated="$(list_unrelated_databases)"
  mysql_packages="$(database_packages_to_remove)"
  disk_usage="$(du -sh -- "$INSTALL_DIR" 2>/dev/null | awk '{print $1}' || echo unknown)"

  printf '\n%sCyclops native uninstall plan%s\n\n' "$BOLD" "$RESET"
  printf 'Installation:       %s (%s)\n' "$INSTALL_DIR" "$disk_usage"
  printf 'Services:           %s, %s\n' "$AUTH_SERVICE" "$WORLD_SERVICE"
  printf 'Game databases:     %s\n' "${ACORE_DATABASES[*]}"
  printf 'Database service:   %s\n' "$db_service"
  printf 'DB configuration:   /etc/mysql\n'
  printf 'DB data:            /var/lib/mysql and database logs\n'
  printf 'Launcher settings:  %s\n' "$([[ $REMOVE_LAUNCHER_SETTINGS -eq 1 ]] && echo remove || echo keep)"
  printf 'Drive launcher:     %s\n' "${EXTERNAL_LAUNCHER:-not managed by this installation}"
  printf 'Safety backup:      %s\n' "$([[ $MAKE_BACKUP -eq 1 ]] && echo "$BACKUP_ARCHIVE" || echo disabled)"
  if [[ -n "$mysql_packages" ]]; then printf '\nInstalled MySQL packages selected for purge:\n%s\n' "$mysql_packages"; fi
  if [[ -n "$unrelated" ]]; then
    printf '\n%sUnrelated databases detected:%s\n%s\n' "$RED" "$RESET" "$unrelated"
    warn "Removing MySQL completely will also permanently delete those unrelated databases."
  else
    printf '\nNo unrelated user databases were detected.\n'
  fi
}

create_backup() {
  ((MAKE_BACKUP)) || { warn "Backup explicitly disabled."; return; }
  step "Creating recovery backup outside the installation directory"
  local temp db
  temp="$(mktemp -d "$BACKUP_PARENT/.cyclops-uninstall-backup.XXXXXX")"
  mkdir -p "$temp/databases" "$temp/config"

  if mysql_root_works; then
    for db in "${ACORE_DATABASES[@]}"; do
      if sudo mysql -NBe "SELECT SCHEMA_NAME FROM information_schema.SCHEMATA WHERE SCHEMA_NAME='$db';" | grep -qx "$db"; then
        sudo mysqldump --single-transaction --routines --events --databases "$db" > "$temp/databases/$db.sql"
      fi
    done
  else
    warn "Database root/socket access is unavailable; database contents cannot be backed up."
    rm -rf -- "$temp"
    ((ALLOW_UNINSPECTED_DB_PURGE)) || die "Database inspection was not authorized."
    return
  fi

  [[ -d "$CONFIG_DIR" ]] && cp -a -- "$CONFIG_DIR/." "$temp/config/"
  [[ -f "$INSTALL_DIR/WOW-PROGRESSION-DESIGN.md" ]] && cp -a -- "$INSTALL_DIR/WOW-PROGRESSION-DESIGN.md" "$temp/"
  [[ -f "$STATE_DIR/layout.conf" ]] && cp -a -- "$STATE_DIR/layout.conf" "$temp/"
  if [[ -d "$INSTALL_DIR/source" ]]; then
    git -C "$INSTALL_DIR/source" diff > "$temp/local-core-changes.patch" 2>/dev/null || true
    if [[ -d "$INSTALL_DIR/source/modules" ]]; then
      while IFS= read -r module; do
        git -C "$module" diff > "$temp/$(basename "$module")-changes.patch" 2>/dev/null || true
      done < <(find "$INSTALL_DIR/source/modules" -mindepth 1 -maxdepth 1 -type d -name 'mod-*' | sort)
    fi
  fi
  tar -C "$temp" -czf "$BACKUP_ARCHIVE" .
  rm -rf -- "$temp"
  chmod 600 "$BACKUP_ARCHIVE"
  tar -tzf "$BACKUP_ARCHIVE" >/dev/null || die "Backup archive validation failed."
  ok "Recovery backup created: $BACKUP_ARCHIVE"
}

remove_services() {
  step "Removing native AzerothCore services"
  service_belongs_to_install "$AUTH_SERVICE" || die "$AUTH_SERVICE does not point into $INSTALL_DIR; refusing to remove an unrelated unit."
  service_belongs_to_install "$WORLD_SERVICE" || die "$WORLD_SERVICE does not point into $INSTALL_DIR; refusing to remove an unrelated unit."
  sudo systemctl disable --now "$WORLD_SERVICE" "$AUTH_SERVICE" 2>/dev/null || true
  local unit fragment
  for unit in "$AUTH_SERVICE" "$WORLD_SERVICE"; do
    fragment="$(systemctl show -p FragmentPath --value "$unit" 2>/dev/null || true)"
    case "$fragment" in
      /etc/systemd/system/ac-authserver.service|/etc/systemd/system/ac-worldserver.service)
        sudo rm -f -- "$fragment" ;;
      "") ;;
      *) die "Unexpected service unit location: $fragment" ;;
    esac
  done
  sudo systemctl daemon-reload
  sudo systemctl reset-failed "$AUTH_SERVICE" "$WORLD_SERVICE" 2>/dev/null || true
  ok "AzerothCore services removed"
}

drop_game_databases() {
  step "Dropping AzerothCore and Playerbots databases"
  if ! mysql_root_works; then
    warn "Database server is unavailable; package/data removal will still erase its on-disk databases."
    return
  fi
  sudo mysql <<'SQL'
DROP DATABASE IF EXISTS `acore_auth`;
DROP DATABASE IF EXISTS `acore_characters`;
DROP DATABASE IF EXISTS `acore_world`;
DROP DATABASE IF EXISTS `acore_playerbots`;
DROP USER IF EXISTS 'acore'@'localhost';
DROP USER IF EXISTS 'acore'@'127.0.0.1';
FLUSH PRIVILEGES;
SQL
  ok "Four game databases and local acore accounts removed"
}

database_packages_to_remove() {
  dpkg-query -W -f='${binary:Package}\n' 2>/dev/null |
    grep -E '^(mysql-(apt-config|client|client-core|common|community-.*|server|server-core)(:.*)?|mariadb-(client|client-core|common|server|server-core)(:.*)?|libmysqlclient[^:]*(:.*)?|libmariadb[^:]*(:.*)?|default-(libmysqlclient-dev|mysql-client|mysql-server)(:.*)?)$' || true
}

purge_mysql() {
  step "Purging MySQL/MariaDB server, packages, configuration, and data"
  local packages=()
  mapfile -t packages < <(database_packages_to_remove)
  sudo systemctl disable --now "$(database_service)" 2>/dev/null || true
  if ((${#packages[@]})); then
    sudo DEBIAN_FRONTEND=noninteractive apt-get purge -y "${packages[@]}"
  fi

  # These exact paths are owned by the dedicated MySQL installation. This is
  # only reached after two explicit confirmations when unrelated DBs exist.
  sudo rm -rf -- /var/lib/mysql /var/log/mysql /var/log/mariadb /etc/mysql
  sudo rm -f -- /etc/apt/sources.list.d/mysql.list /etc/apt/sources.list.d/mysql.sources /etc/apt/sources.list.d/mariadb.list /etc/apt/sources.list.d/mariadb.sources
  sudo rm -f -- /etc/apt/trusted.gpg.d/mysql.gpg /etc/apt/trusted.gpg.d/mariadb.gpg /usr/share/keyrings/mysql-apt-config.gpg /usr/share/keyrings/mariadb-keyring.gpg
  sudo apt-get update || warn "Package index refresh failed; run 'sudo apt-get update' later."
  ok "Database-server packages and data removed"
}

remove_installation() {
  step "Removing Cyclops native files"
  local settings="${XDG_CONFIG_HOME:-$HOME/.config}/cyclops-wow-progression"
  [[ -f "$INSTALL_DIR/.installer/native-playerbots-v2" ]] || die "Ownership marker disappeared; refusing directory removal."
  rm -rf -- "$INSTALL_DIR"
  [[ -n "$EXTERNAL_LAUNCHER" ]] && rm -f -- "$EXTERNAL_LAUNCHER"
  if ((REMOVE_LAUNCHER_SETTINGS)) && [[ -d "$settings" ]]; then rm -rf -- "$settings"; fi
  ok "Cyclops native installation removed"
}

main() {
  require_normal_user
  resolve_and_verify_target
  show_plan
  if ((DRY_RUN)); then
    printf '\n%sDry run complete; nothing was changed.%s\n' "$GREEN" "$RESET"
    exit 0
  fi

  echo
  warn "This permanently removes the server, characters, world state, Playerbots data, MySQL, and local database files."
  local answer unrelated purge_all_mysql=1
  read -r -p "Type REMOVE CYCLOPS to continue: " answer
  [[ "$answer" == "REMOVE CYCLOPS" ]] || die "Confirmation did not match; nothing was removed."

  if ! mysql_root_works; then
    echo
    warn "The database server cannot be inspected. It may contain unrelated databases, and no SQL backup can be created."
    read -r -p "Type PURGE UNINSPECTED MYSQL to erase its packages and data anyway: " answer
    [[ "$answer" == "PURGE UNINSPECTED MYSQL" ]] || die "Uninstall cancelled before any changes."
    ALLOW_UNINSPECTED_DB_PURGE=1
    unrelated=""
  else
    unrelated="$(list_unrelated_databases)"
  fi
  if [[ -n "$unrelated" ]]; then
    echo
    warn "Unrelated databases will be destroyed if MySQL is purged:"
    printf '%s\n' "$unrelated"
    read -r -p "Type PURGE SHARED MYSQL to delete them too, or press ENTER to keep MySQL: " answer
    if [[ "$answer" != "PURGE SHARED MYSQL" ]]; then
      purge_all_mysql=0
      warn "MySQL packages and unrelated databases will be kept; only Cyclops databases will be dropped."
    fi
  fi

  create_backup
  remove_services
  drop_game_databases
  ((purge_all_mysql)) && purge_mysql
  remove_installation

  printf '\n%sCyclops native WoW Progression has been uninstalled.%s\n' "$GREEN" "$RESET"
  ((MAKE_BACKUP)) && printf 'Recovery backup retained at: %s\n' "$BACKUP_ARCHIVE"
  ((purge_all_mysql)) || printf 'MySQL was retained because unrelated databases were present.\n'
}

main
