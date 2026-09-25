#!/usr/bin/env bash
# Native AzerothCore WotLK + Playerbots installer for Ubuntu/Zorin OS
# No Docker, containers, bind mounts, or overlay filesystems.
#
# Usage:
#   chmod +x install-wow-native.sh
#   ./install-wow-native.sh             # install or safely resume
#   ./install-wow-native.sh --update    # backup, pull, rebuild, restart
#   ./install-wow-native.sh --backup    # databases + configuration
#   ./install-wow-native.sh --status    # service/database status
#   ./install-wow-native.sh --launcher-db # install/repair SELECT-only launcher DB access
#
# Supported upstream base: Ubuntu 24.04/26.04. Zorin must be based on one of
# those releases. AzerothCore no longer supports Ubuntu 22.04 or older.

set -Eeuo pipefail
IFS=$'\n\t'
umask 077

VERSION="2.2.2-native"
CORE_REPO="https://github.com/mod-playerbots/azerothcore-wotlk.git"
CORE_BRANCH="Playerbot"
PLAYERBOTS_REPO="https://github.com/mod-playerbots/mod-playerbots.git"
PLAYERBOTS_BRANCH="master"
MYSQL_APT_CONFIG_VERSION="${MYSQL_APT_CONFIG_VERSION:-0.8.40-1}"
CYCLOPS_DRIVE="/mnt/e0c1f9cf-dfe9-4135-9aa1-9697141a36d9"
DEFAULT_DIR="${CYCLOPS_DRIVE}/wow-server-playerbots-native"
MIN_FREE_GB=25
MODE="install"
ASSUME_YES=0
INSTALL_DIR=""
BUILD_JOBS="${BUILD_JOBS:-}"
UPDATE_SERVICES_STOPPED=0
MYSQL_REPO_CODENAME=""
MYSQL_INITIAL_VERSION=""
CURRENT_STAGE="startup"
BUILD_PERFORMED=0
SERVER_CONFIG_CHANGED=0

# Optional extra modules: "repository URL|branch". A blank branch uses master.
# Modules must be compatible with the Playerbot fork.
EXTRA_MODULES=(
  # "https://github.com/azerothcore/mod-ah-bot.git|master"
)

RED=$'\033[0;31m'; GREEN=$'\033[0;32m'; YELLOW=$'\033[1;33m'
BLUE=$'\033[0;34m'; BOLD=$'\033[1m'; RESET=$'\033[0m'

info() { printf '%sINFO:%s %s\n' "$BLUE" "$RESET" "$*"; }
ok() { printf '%sOK:%s %s\n' "$GREEN" "$RESET" "$*"; }
pass() { printf '%sPASS%s %s\n' "$GREEN" "$RESET" "$*"; }
skip() { printf '%sSKIP%s %s\n' "$BLUE" "$RESET" "$*"; }
resume() { printf '%sRESUME%s %s\n' "$YELLOW" "$RESET" "$*"; }
warn() { printf '%sWARNING:%s %s\n' "$YELLOW" "$RESET" "$*" >&2; }
die() {
  printf '%sERROR [%s]:%s %s\n' "$RED" "$CURRENT_STAGE" "$RESET" "$*" >&2
  [[ -n "${LOG_FILE:-}" ]] && printf 'Log: %s\n' "$LOG_FILE" >&2
  printf 'No database data was deleted. Correct the reported problem and rerun the same command to resume.\n' >&2
  exit 1
}
step() { CURRENT_STAGE="$*"; printf '\n%s== %s ==%s\n' "$BOLD" "$*" "$RESET"; }

on_error() {
  local rc=$?
  if [[ "${UPDATE_SERVICES_STOPPED:-0}" == "1" ]]; then
    warn "Update failed; attempting to restart the previously installed servers."
    sudo systemctl start ac-authserver ac-worldserver 2>/dev/null || true
  fi
  printf '\n%sInstaller stopped during [%s] at line %s (exit %s).%s\n' "$RED" "${CURRENT_STAGE:-unknown}" "${BASH_LINENO[0]:-?}" "$rc" "$RESET" >&2
  [[ -n "${LOG_FILE:-}" ]] && printf 'Log: %s\n' "$LOG_FILE" >&2
  printf 'It is safe to correct the problem and run the same command again.\n' >&2
  exit "$rc"
}
trap on_error ERR

usage() {
  sed -n '2,14p' "$0"
  cat <<'EOF'

Options:
  --install-dir PATH   Dedicated installation directory
  --jobs NUMBER        Parallel compile jobs (default: CPU count minus one)
  --yes                Accept prompts whose displayed default is Yes
  --help               Show this help

Environment override:
  MYSQL_APT_CONFIG_VERSION=...  MySQL APT config package version
  CLIENT_DATA_SOURCE=PATH       Existing data ZIP or extracted-data directory
EOF
}

while (($#)); do
  case "$1" in
    --update) MODE="update" ;;
    --backup) MODE="backup" ;;
    --status) MODE="status" ;;
    --launcher-db) MODE="launcher-db" ;;
    --install-dir) shift; (($#)) || die "--install-dir needs a path"; INSTALL_DIR="$1" ;;
    --jobs) shift; (($#)) || die "--jobs needs a number"; BUILD_JOBS="$1" ;;
    --yes|-y) ASSUME_YES=1 ;;
    --help|-h) usage; exit 0 ;;
    *) die "Unknown option: $1 (try --help)" ;;
  esac
  shift
done

ask() {
  local prompt="$1" default="${2:-yes}" answer
  if ((ASSUME_YES)) && [[ "$default" == "yes" ]]; then
    info "$prompt: yes (--yes)"
    return 0
  fi
  while true; do
    if [[ "$default" == "yes" ]]; then
      read -r -p "$prompt [Y/n]: " answer || return 1
      answer="${answer:-y}"
    else
      read -r -p "$prompt [y/N]: " answer || return 1
      answer="${answer:-n}"
    fi
    case "$answer" in [Yy]*) return 0;; [Nn]*) return 1;; *) echo "Please answer y or n.";; esac
  done
}

require_normal_user() {
  [[ ${EUID} -ne 0 ]] || die "Run this as your normal login user, not root. The script uses sudo only where needed."
  command -v sudo >/dev/null || die "sudo is required."
  sudo -v
}

detect_os() {
  [[ -r /etc/os-release ]] || die "Cannot read /etc/os-release."
  # shellcheck disable=SC1091
  source /etc/os-release
  case "${ID:-}" in ubuntu|zorin) ;; *) die "Supported systems are Ubuntu and Ubuntu-based Zorin OS (found ${PRETTY_NAME:-unknown}).";; esac

  local base_codename="${UBUNTU_CODENAME:-${VERSION_CODENAME:-}}"
  case "$base_codename" in
    noble) UBUNTU_BASE="24.04"; MYSQL_REPO_CODENAME="noble" ;;
    resolute) UBUNTU_BASE="26.04"; MYSQL_REPO_CODENAME="resolute" ;;
    *) die "${PRETTY_NAME:-This OS} is not based on supported Ubuntu 24.04/26.04 (codename: ${base_codename:-unknown})." ;;
  esac
  ok "Supported OS: ${PRETTY_NAME} (Ubuntu base ${UBUNTU_BASE})"
}

choose_install_dir() {
  if [[ -z "$INSTALL_DIR" ]]; then
    if [[ -t 0 ]]; then
      read -r -p "Install directory [${DEFAULT_DIR}]: " INSTALL_DIR
    fi
    INSTALL_DIR="${INSTALL_DIR:-$DEFAULT_DIR}"
  fi
  [[ "$INSTALL_DIR" == /* ]] || INSTALL_DIR="$(pwd)/${INSTALL_DIR}"
  INSTALL_DIR="$(realpath -m -- "$INSTALL_DIR")"
  [[ "$INSTALL_DIR" =~ ^[A-Za-z0-9._/-]+$ ]] || die "Use an install path containing only letters, numbers, dot, underscore, dash, and slash."
  case "$INSTALL_DIR" in /|/bin|/boot|/dev|/etc|/home|/lib|/lib64|/media|/mnt|/opt|/proc|/root|/run|/sbin|/srv|/sys|/tmp|/usr|/var|"$HOME")
    die "Choose a dedicated subdirectory, not ${INSTALL_DIR}.";; esac

  local parent="$INSTALL_DIR"
  while [[ ! -e "$parent" ]]; do parent="$(dirname "$parent")"; done
  [[ -d "$parent" && -w "$parent" ]] || die "The nearest existing parent is not writable: $parent"

  # A path under removable-drive conventions must really be on another mounted filesystem.
  if [[ "$INSTALL_DIR" == /mnt/* || "$INSTALL_DIR" == /media/* ]]; then
    local target opts fstype
    target="$(findmnt -T "$parent" -n -o TARGET 2>/dev/null || true)"
    opts="$(findmnt -T "$parent" -n -o OPTIONS 2>/dev/null || true)"
    fstype="$(findmnt -T "$parent" -n -o FSTYPE 2>/dev/null || true)"
    [[ -n "$target" && "$target" != "/" ]] || die "${INSTALL_DIR} is not on a mounted external filesystem. Mount the drive first."
    [[ ",$opts," == *,rw,* ]] || die "The target filesystem is not mounted read/write."
    case "$fstype" in ext4|xfs|btrfs) ;; *) die "Use ext4, xfs, or btrfs for a native build (found ${fstype:-unknown}).";; esac
    ok "Mounted drive verified at $target ($fstype, read/write)"
  fi

  local free_gb
  free_gb="$(df -Pk "$parent" | awk 'NR==2 {print int($4/1024/1024)}')"
  ((free_gb >= MIN_FREE_GB)) || die "Need at least ${MIN_FREE_GB} GB free; ${free_gb} GB is available."

  SOURCE_DIR="$INSTALL_DIR/source"
  BUILD_DIR="$INSTALL_DIR/build"
  DIST_DIR="$INSTALL_DIR/server"
  STATE_DIR="$INSTALL_DIR/.installer"
  BACKUP_DIR="$INSTALL_DIR/backups"
  LOG_DIR="$INSTALL_DIR/logs"
  INSTALL_LOG_DIR="$LOG_DIR/installer"
  SERVER_LOG_DIR="$LOG_DIR/server"
  SECRETS_FILE="$STATE_DIR/mysql-client.cnf"
  LAUNCHER_SECRETS_FILE="$STATE_DIR/mysql-launcher-readonly.cnf"
  INSTALL_MARKER="$STATE_DIR/native-playerbots-v2"
  SCHEMA_MARKER="$STATE_DIR/base-schema-imported"
  DATA_MARKER="$STATE_DIR/client-data-installed"
  COMPLETE_MARKER="$STATE_DIR/install-complete"
  MYSQL_MIGRATION_MARKER="$STATE_DIR/mysql-84-migration-in-progress"
  BUILD_FINGERPRINT="$STATE_DIR/build.fingerprint"
  SQL_IMPORT_LOG="$STATE_DIR/sql-imported.sha256"
  mkdir -p "$INSTALL_DIR" "$STATE_DIR" "$BACKUP_DIR" "$INSTALL_LOG_DIR" "$SERVER_LOG_DIR"
  chmod 700 "$STATE_DIR" "$BACKUP_DIR"
  LOG_FILE="$INSTALL_LOG_DIR/install-$(date +%Y%m%d-%H%M%S).log"
  exec > >(tee -a "$LOG_FILE") 2>&1
  ok "Install directory: $INSTALL_DIR (${free_gb} GB free)"
}

load_existing_location() {
  if [[ -z "$INSTALL_DIR" && -f "$DEFAULT_DIR/.installer/native-playerbots-v2" ]]; then INSTALL_DIR="$DEFAULT_DIR"; fi
  choose_install_dir
  [[ -f "$INSTALL_MARKER" ]] || die "No native installation marker found at $INSTALL_DIR. Run without ${MODE/backup/--backup} first."
}

check_existing_safety() {
  if [[ -f "$INSTALL_MARKER" ]]; then
    resume "existing native installation detected"
    return
  fi
  if [[ -d "$INSTALL_DIR" ]] && find "$INSTALL_DIR" -mindepth 1 -maxdepth 1 ! -name logs ! -name backups ! -name .installer -print -quit | grep -q .; then
    die "${INSTALL_DIR} is non-empty and was not created by this installer. Choose another directory."
  fi
  printf '%s\n' "$VERSION" > "$INSTALL_MARKER"
}

package_installed() {
  [[ "$(dpkg-query -W -f='${db:Status-Status}' "$1" 2>/dev/null || true)" == "installed" ]]
}

dpkg_needs_recovery() {
  local audit=""
  audit="$(dpkg --audit 2>/dev/null || true)"
  [[ -n "$audit" ]] && return 0
  if [[ -d /var/lib/dpkg/updates ]] && find /var/lib/dpkg/updates -mindepth 1 -maxdepth 1 -type f -print -quit 2>/dev/null | grep -q .; then
    return 0
  fi
  sudo apt-get -o DPkg::Lock::Timeout=120 check >/dev/null 2>&1 || return 0
  return 1
}

recover_package_manager() {
  step "Checking package-manager state"
  if ! dpkg_needs_recovery; then
    pass "dpkg/APT state healthy"
    return
  fi

  local policy="--force-confold"
  if [[ -f "$MYSQL_MIGRATION_MARKER" && "$(<"$MYSQL_MIGRATION_MARKER")" == "confnew" ]]; then
    policy="--force-confnew"
  fi
  resume "interrupted package configuration ($policy); no lock files will be deleted"
  if ! sudo env DEBIAN_FRONTEND=noninteractive dpkg "$policy" --configure -a; then
    warn "dpkg needs dependency repair; continuing with APT's supported fix workflow."
  fi
  sudo env DEBIAN_FRONTEND=noninteractive apt-get \
    -o DPkg::Lock::Timeout=120 -o "Dpkg::Options::=$policy" -f install -y
  sudo env DEBIAN_FRONTEND=noninteractive dpkg "$policy" --configure -a
  dpkg_needs_recovery && die "dpkg/APT still reports an incomplete state. Review the package error above, then rerun the installer."
  pass "dpkg/APT recovery complete"
}

install_packages() {
  step "Installing native build requirements"
  local packages=(git curl ca-certificates cmake make gcc g++ clang libssl-dev libbz2-dev
    libreadline-dev libncurses-dev libboost-all-dev lsb-release gnupg wget unzip jq rsync screen python3)
  if [[ "$UBUNTU_BASE" == "26.04" ]]; then packages+=(libstdc++-16-dev default-libmysqlclient-dev); fi
  local missing=() package
  for package in "${packages[@]}"; do package_installed "$package" || missing+=("$package"); done
  if ((${#missing[@]} == 0)); then
    pass "native compiler and build libraries already installed"
    return
  fi
  resume "installing ${#missing[@]} missing native build package(s)"
  sudo apt-get -o DPkg::Lock::Timeout=120 update
  sudo env DEBIAN_FRONTEND=noninteractive apt-get -o DPkg::Lock::Timeout=120 \
    -o Dpkg::Options::=--force-confold install -y "${missing[@]}"
  for package in "${packages[@]}"; do package_installed "$package" || die "Required build package is not installed: $package"; done
  pass "compiler and build libraries installed"
}

mysql_server_version() {
  local v=""
  if command -v mysql >/dev/null && sudo mysql -NBe 'SELECT VERSION();' >/dev/null 2>&1; then
    v="$(sudo mysql -NBe 'SELECT VERSION();' | head -1)"
  elif command -v mysqld >/dev/null; then
    v="$(mysqld --version | sed -nE 's/.*Ver ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p')"
  fi
  printf '%s\n' "$v"
}

mysql_version_ok() {
  local v major minor
  v="$(mysql_server_version)"
  v="$(sed -nE 's/^([0-9]+\.[0-9]+).*/\1/p' <<< "$v")"
  [[ "$v" =~ ^[0-9]+\.[0-9]+$ ]] || return 1
  major="${v%%.*}"; minor="${v#*.}"
  ((major > 8 || (major == 8 && minor >= 4)))
}

detect_mysql_before_changes() {
  step "Detecting MySQL before package changes"
  MYSQL_INITIAL_VERSION="$(mysql_server_version)"
  if [[ -z "$MYSQL_INITIAL_VERSION" ]]; then
    info "No installed MySQL server detected"
  elif mysql_version_ok; then
    if systemctl is-active --quiet mysql 2>/dev/null \
        && command -v mysqladmin >/dev/null \
        && sudo mysqladmin --protocol=socket ping --silent >/dev/null 2>&1; then
      pass "MySQL $MYSQL_INITIAL_VERSION already installed and running"
    else
      info "MySQL $MYSQL_INITIAL_VERSION is installed; service health will be repaired and verified"
    fi
  else
    info "Detected MySQL $MYSQL_INITIAL_VERSION (AzerothCore requires 8.4 or newer)"
  fi
}

mysql_datadir_has_files() {
  [[ -d /var/lib/mysql ]] || return 1
  sudo find /var/lib/mysql -mindepth 1 -maxdepth 2 -type f -print -quit 2>/dev/null | grep -q .
}

mysql_contains_data() {
  command -v mysql >/dev/null || return 1
  sudo mysql -NBe 'SELECT 1;' >/dev/null 2>&1 || return 1
  local other_schemas table_count
  other_schemas="$(sudo mysql -NBe "SELECT COUNT(*) FROM information_schema.SCHEMATA
    WHERE SCHEMA_NAME NOT IN ('information_schema','performance_schema','mysql','sys','acore_auth','acore_characters','acore_world','acore_playerbots');")"
  table_count="$(sudo mysql -NBe "SELECT COUNT(*) FROM information_schema.TABLES
    WHERE TABLE_SCHEMA IN ('acore_auth','acore_characters','acore_world','acore_playerbots');")"
  ((other_schemas > 0 || table_count > 0))
}

backup_mysql_before_upgrade() {
  step "Backing up existing MySQL before replacement"
  local dest="$BACKUP_DIR/pre-mysql-8.4-upgrade-$(date +%Y%m%d-%H%M%S)"
  mkdir -p "$dest"
  sudo mysqldump --all-databases --single-transaction --routines --events --triggers \
    --set-gtid-purged=OFF > "$dest/all-databases.sql"
  sudo mysql -NBe 'SELECT VERSION();' > "$dest/original-version.txt"
  dpkg-query -W -f='${binary:Package}\t${Version}\n' 'mysql*' 2>/dev/null > "$dest/original-packages.txt" || true
  chmod -R go-rwx "$dest"
  [[ -s "$dest/all-databases.sql" ]] || die "Pre-upgrade database backup is empty."
  ok "Existing databases backed up to $dest"
}

configure_mysql_84_repository() {
  step "Configuring Oracle MySQL APT repository for MySQL 8.4 LTS"
  local tmp_deb="/tmp/mysql-apt-config_${MYSQL_APT_CONFIG_VERSION}_all.deb"
  local tmp_list=""
  [[ "$MYSQL_REPO_CODENAME" == "noble" ]] \
    || die "Oracle MySQL 8.4 repository setup is only expected on Ubuntu 24.04/Noble."

  if grep -RqsE '^[^#].*[[:space:]]mysql-8\.4-lts([[:space:]]|$)' \
      /etc/apt/sources.list.d/mysql.list /etc/apt/sources.list.d/mysql.sources 2>/dev/null; then
    sudo apt-get -o DPkg::Lock::Timeout=120 update
    local existing_candidate
    existing_candidate="$(apt-cache policy mysql-community-server | sed -n 's/^[[:space:]]*Candidate:[[:space:]]*//p')"
    if [[ "$existing_candidate" =~ ^8\.4\. ]]; then
      pass "Oracle MySQL 8.4 LTS repository already configured ($existing_candidate)"
      return
    fi
  fi

  curl --proto '=https' --tlsv1.2 -fL --retry 3 \
    "https://dev.mysql.com/get/mysql-apt-config_${MYSQL_APT_CONFIG_VERSION}_all.deb" -o "$tmp_deb"
  dpkg-deb --info "$tmp_deb" >/dev/null || die "Downloaded MySQL repository package is invalid."

  # Zorin identifies itself as "zorin" to mysql-apt-config. Explicitly select
  # its Ubuntu base as well as the server series or the package silently skips
  # creating /etc/apt/sources.list.d/mysql.list on unsupported derivatives.
  printf '%s\n' \
    'mysql-apt-config mysql-apt-config/repo-distro select ubuntu' \
    "mysql-apt-config mysql-apt-config/repo-codename select $MYSQL_REPO_CODENAME" \
    "mysql-apt-config mysql-apt-config/unsupported-platform select ubuntu $MYSQL_REPO_CODENAME" \
    'mysql-apt-config mysql-apt-config/select-server select mysql-8.4-lts' \
    'mysql-apt-config mysql-apt-config/select-connectors select Disabled' \
    | sudo debconf-set-selections
  sudo env DEBIAN_FRONTEND=noninteractive dpkg --force-confnew -i "$tmp_deb"
  printf '%s\n' \
    'mysql-apt-config mysql-apt-config/repo-distro select ubuntu' \
    "mysql-apt-config mysql-apt-config/repo-codename select $MYSQL_REPO_CODENAME" \
    "mysql-apt-config mysql-apt-config/unsupported-platform select ubuntu $MYSQL_REPO_CODENAME" \
    'mysql-apt-config mysql-apt-config/select-server select mysql-8.4-lts' \
    'mysql-apt-config mysql-apt-config/select-connectors select Disabled' \
    | sudo debconf-set-selections
  sudo env DEBIAN_FRONTEND=noninteractive dpkg-reconfigure -f noninteractive mysql-apt-config
  rm -f "$tmp_deb"

  # Some mysql-apt-config releases still decline to write a source on an
  # Ubuntu derivative. Use the keyring installed by Oracle's package and write
  # the exact Noble/8.4 entries its post-install script would have generated.
  if ! grep -RqsE '^[^#].*[[:space:]]mysql-8\.4-lts([[:space:]]|$)' \
      /etc/apt/sources.list.d/mysql.list /etc/apt/sources.list.d/mysql.sources 2>/dev/null; then
    warn "mysql-apt-config did not create the repository entry; applying the Ubuntu Noble entry directly."
    [[ -s /usr/share/keyrings/mysql-apt-config.gpg ]] \
      || die "Oracle's mysql-apt-config keyring was not installed; refusing to add an unsigned repository."
    tmp_list="$(mktemp)"
    printf '%s\n' \
      '### Configured by install-wow-native.sh for Zorin/Ubuntu 24.04 ###' \
      "deb [signed-by=/usr/share/keyrings/mysql-apt-config.gpg] http://repo.mysql.com/apt/ubuntu/ $MYSQL_REPO_CODENAME mysql-apt-config" \
      "deb [signed-by=/usr/share/keyrings/mysql-apt-config.gpg] http://repo.mysql.com/apt/ubuntu/ $MYSQL_REPO_CODENAME mysql-8.4-lts" \
      "deb-src [signed-by=/usr/share/keyrings/mysql-apt-config.gpg] http://repo.mysql.com/apt/ubuntu/ $MYSQL_REPO_CODENAME mysql-8.4-lts" \
      > "$tmp_list"
    sudo install -o root -g root -m 0644 "$tmp_list" /etc/apt/sources.list.d/mysql.list
    rm -f "$tmp_list"
  fi
  sudo apt-get -o DPkg::Lock::Timeout=120 update

  grep -RqsE '^[^#].*[[:space:]]mysql-8\.4(-lts)?([[:space:]]|$)' \
    /etc/apt/sources.list.d/mysql.list /etc/apt/sources.list.d/mysql.sources 2>/dev/null \
    || die "Oracle repository was added, but its MySQL 8.4 LTS component is not enabled."

  local candidate
  candidate="$(apt-cache policy mysql-community-server | sed -n 's/^[[:space:]]*Candidate:[[:space:]]*//p')"
  [[ "$candidate" =~ ^8\.4\. ]] || die "Oracle MySQL 8.4 candidate not found (candidate: ${candidate:-none}). The installed MySQL server was not replaced."
  pass "Oracle repository candidate verified: mysql-community-server $candidate"
}

ensure_mysql_development_files() {
  if package_installed libmysqlclient-dev \
      && [[ -f /usr/include/mysql/mysql.h ]] \
      && command -v mysql_config >/dev/null; then
    pass "MySQL development headers and libraries installed"
    return
  fi
  resume "installing MySQL development headers and libraries"
  sudo env DEBIAN_FRONTEND=noninteractive apt-get -o DPkg::Lock::Timeout=120 \
    -o Dpkg::Options::=--force-confold install -y libmysqlclient-dev
  package_installed libmysqlclient-dev || die "libmysqlclient-dev did not finish installing."
  [[ -f /usr/include/mysql/mysql.h ]] || die "MySQL development header /usr/include/mysql/mysql.h is missing."
  command -v mysql_config >/dev/null || die "mysql_config is missing after installing development files."
  pass "MySQL development headers and libraries installed"
}

verify_mysql() {
  step "Verifying MySQL dependency"
  mysql_version_ok || die "AzerothCore requires MySQL 8.4 or newer; server found: $(mysql_server_version || echo none)"
  if ! systemctl is-active --quiet mysql; then
    resume "starting installed MySQL service"
    sudo systemctl enable --now mysql
  fi
  systemctl is-active --quiet mysql || die "mysql.service is not active. Inspect: sudo journalctl -u mysql -n 100"
  pass "MySQL service active"
  command -v mysqladmin >/dev/null || die "mysqladmin is missing even though MySQL is installed."
  sudo mysqladmin --protocol=socket ping --silent >/dev/null 2>&1 \
    || die "mysqladmin ping failed through the local socket. Inspect: sudo journalctl -u mysql -n 100"
  pass "mysqladmin ping succeeded"
  ensure_mysql_development_files
  pass "MySQL $(mysql_server_version) satisfies AzerothCore"
}

install_mysql() {
  step "Installing MySQL server"
  if mysql_version_ok; then
    pass "MySQL $(mysql_server_version) already installed; server packages left unchanged"
    verify_mysql
    rm -f -- "$MYSQL_MIGRATION_MARKER"
    return
  elif command -v mariadb >/dev/null || package_installed mariadb-server; then
    die "MariaDB is installed, but current AzerothCore does not support it. Back it up/remove it, then rerun. This script will not replace it automatically."
  elif [[ "$UBUNTU_BASE" == "26.04" ]]; then
    sudo env DEBIAN_FRONTEND=noninteractive apt-get -o DPkg::Lock::Timeout=120 \
      -o Dpkg::Options::=--force-confold install -y mysql-server libmysqlclient-dev
  else
    local old_version migration_policy="--force-confnew" marker_policy="confnew"
    old_version="$(mysql_server_version)"
    warn "Ubuntu 24.04's default MySQL 8.0 is unsupported; Oracle MySQL 8.4 LTS is required."
    ask "Configure Oracle's official MySQL APT repository for MySQL 8.4 LTS?" yes || die "MySQL installation declined."

    if [[ -n "$old_version" ]]; then
      if ! command -v mysql >/dev/null || ! sudo mysql -NBe 'SELECT 1;' >/dev/null 2>&1; then
        sudo systemctl start mysql 2>/dev/null || true
      fi
      sudo mysql -NBe 'SELECT 1;' >/dev/null 2>&1 \
        || die "MySQL $old_version is installed but cannot be inspected through local root/socket authentication. It was not modified."
      if mysql_contains_data; then
        warn "MySQL $old_version contains user databases. They will be backed up and the package migration will preserve existing configuration files."
        backup_mysql_before_upgrade
        migration_policy="--force-confold"
        marker_policy="confold"
      else
        info "Detected disposable fresh MySQL $old_version with no user databases; missing package configuration files will be replaced noninteractively."
      fi
    elif mysql_datadir_has_files; then
      die "MySQL's data directory exists but its server version/data cannot be inspected. It has been preserved. Restore/start MySQL or explicitly back it up before retrying."
    fi

    printf '%s\n' "$marker_policy" > "$MYSQL_MIGRATION_MARKER"
    configure_mysql_84_repository
    # Oracle's supported replacement path is an APT upgrade. Do not purge the
    # Ubuntu packages first; Oracle warns that purging can damage the replacement.
    sudo env DEBIAN_FRONTEND=noninteractive apt-get -o DPkg::Lock::Timeout=120 \
      -o "Dpkg::Options::=$migration_policy" install -y mysql-server libmysqlclient-dev
  fi
  verify_mysql
  sudo mysql -NBe 'SELECT VERSION();' >/dev/null || die "Cannot access MySQL through local sudo/socket authentication."
  rm -f -- "$MYSQL_MIGRATION_MARKER"
}

create_credentials() {
  if [[ -s "$SECRETS_FILE" ]]; then
    chmod 600 "$SECRETS_FILE"
    DB_PASSWORD="$(sed -n 's/^password=//p' "$SECRETS_FILE")"
    [[ -n "$DB_PASSWORD" ]] || die "Password missing from $SECRETS_FILE"
    pass "existing restricted database credentials preserved"
    return
  fi
  DB_PASSWORD="$(openssl rand -hex 24)"
  cat > "$SECRETS_FILE" <<EOF
[client]
user=acore
password=$DB_PASSWORD
host=127.0.0.1
port=3306
protocol=tcp
EOF
  chmod 600 "$SECRETS_FILE"
  ok "Generated a strong database password (stored only in $SECRETS_FILE)"
}

setup_launcher_database_reader() {
  local launcher_password
  if [[ -s "$LAUNCHER_SECRETS_FILE" ]]; then
    launcher_password="$(sed -n 's/^password=//p' "$LAUNCHER_SECRETS_FILE")"
    [[ -n "$launcher_password" ]] || die "Password missing from $LAUNCHER_SECRETS_FILE"
  else
    launcher_password="$(openssl rand -hex 24)"
    cat > "$LAUNCHER_SECRETS_FILE" <<EOF
[client]
user=cyclops_launcher
password=$launcher_password
host=127.0.0.1
port=3306
protocol=tcp
database=acore_characters
EOF
  fi
  chmod 600 "$LAUNCHER_SECRETS_FILE"

  sudo mysql <<EOF
CREATE USER IF NOT EXISTS 'cyclops_launcher'@'localhost' IDENTIFIED BY '$launcher_password';
ALTER USER 'cyclops_launcher'@'localhost' IDENTIFIED BY '$launcher_password';
CREATE USER IF NOT EXISTS 'cyclops_launcher'@'127.0.0.1' IDENTIFIED BY '$launcher_password';
ALTER USER 'cyclops_launcher'@'127.0.0.1' IDENTIFIED BY '$launcher_password';
REVOKE ALL PRIVILEGES, GRANT OPTION FROM 'cyclops_launcher'@'localhost';
REVOKE ALL PRIVILEGES, GRANT OPTION FROM 'cyclops_launcher'@'127.0.0.1';
GRANT SELECT ON \`acore_characters\`.* TO 'cyclops_launcher'@'localhost';
GRANT SELECT ON \`acore_characters\`.* TO 'cyclops_launcher'@'127.0.0.1';
GRANT SELECT (id, username) ON \`acore_auth\`.\`account\` TO 'cyclops_launcher'@'localhost';
GRANT SELECT (id, username) ON \`acore_auth\`.\`account\` TO 'cyclops_launcher'@'127.0.0.1';
FLUSH PRIVILEGES;
EOF
  mysql --defaults-extra-file="$LAUNCHER_SECRETS_FILE" -NBe 'SELECT 1;' | grep -qx 1 \
    || die "The launcher read-only database account could not connect."
  pass "launcher database reader is restricted to SELECT on acore_characters"
}

setup_databases() {
  step "Creating local databases and restricted application user"
  create_credentials
  local db all_ready=1
  for db in acore_auth acore_characters acore_world acore_playerbots; do
    mysql --defaults-extra-file="$SECRETS_FILE" "$db" -NBe 'SELECT 1;' >/dev/null 2>&1 || all_ready=0
  done
  if ((all_ready)); then
    setup_launcher_database_reader
    pass "required databases and restricted application user already configured"
    return
  fi
  resume "creating or repairing required database schemas and grants"
  sudo mysql <<EOF
CREATE DATABASE IF NOT EXISTS \`acore_auth\` DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
CREATE DATABASE IF NOT EXISTS \`acore_characters\` DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
CREATE DATABASE IF NOT EXISTS \`acore_world\` DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
CREATE DATABASE IF NOT EXISTS \`acore_playerbots\` DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
CREATE USER IF NOT EXISTS 'acore'@'localhost' IDENTIFIED BY '$DB_PASSWORD';
ALTER USER 'acore'@'localhost' IDENTIFIED BY '$DB_PASSWORD';
CREATE USER IF NOT EXISTS 'acore'@'127.0.0.1' IDENTIFIED BY '$DB_PASSWORD';
ALTER USER 'acore'@'127.0.0.1' IDENTIFIED BY '$DB_PASSWORD';
GRANT ALL PRIVILEGES ON \`acore_auth\`.* TO 'acore'@'localhost';
GRANT ALL PRIVILEGES ON \`acore_characters\`.* TO 'acore'@'localhost';
GRANT ALL PRIVILEGES ON \`acore_world\`.* TO 'acore'@'localhost';
GRANT ALL PRIVILEGES ON \`acore_playerbots\`.* TO 'acore'@'localhost';
GRANT ALL PRIVILEGES ON \`acore_auth\`.* TO 'acore'@'127.0.0.1';
GRANT ALL PRIVILEGES ON \`acore_characters\`.* TO 'acore'@'127.0.0.1';
GRANT ALL PRIVILEGES ON \`acore_world\`.* TO 'acore'@'127.0.0.1';
GRANT ALL PRIVILEGES ON \`acore_playerbots\`.* TO 'acore'@'127.0.0.1';
FLUSH PRIVILEGES;
EOF
  mysql --defaults-extra-file="$SECRETS_FILE" -NBe 'SELECT 1;' >/dev/null
  setup_launcher_database_reader
  pass "created acore_auth, acore_characters, acore_world, and acore_playerbots"
}

offer_mysql_tuning() {
  step "Checking optional MySQL tuning"
  local tune=/etc/mysql/mysql.conf.d/90-azerothcore-playerbots.cnf
  [[ -f "$tune" ]] && { pass "existing Playerbots MySQL tuning preserved"; return; }
  warn "Optional local-server tuning disables binary logging, reducing disk writes but also disabling replication and point-in-time binary-log recovery."
  ask "Apply Playerbots-oriented MySQL tuning for this single-machine server?" yes || { skip "optional MySQL tuning"; return; }
  local ram_mb pool_mb tmp
  ram_mb="$(awk '/MemTotal/ {print int($2/1024)}' /proc/meminfo)"
  pool_mb=$((ram_mb / 2)); ((pool_mb < 512)) && pool_mb=512; ((pool_mb > 8192)) && pool_mb=8192
  tmp="$(mktemp)"
  cat > "$tmp" <<EOF
[mysqld]
# Installed by install-wow-native.sh. Remove this file if using replication/PITR.
skip-log-bin
innodb_buffer_pool_size=${pool_mb}M
innodb_io_capacity=500
EOF
  sudo install -m 0644 "$tmp" "$tune"
  rm -f "$tmp"
  sudo systemctl restart mysql
  sudo mysqladmin --protocol=socket ping --silent >/dev/null 2>&1 || die "MySQL did not recover after applying optional tuning. Remove $tune and restart mysql."
  pass "MySQL tuned with a ${pool_mb} MB InnoDB buffer pool"
}

clone_or_update_repo() {
  local url="$1" branch="$2" dir="$3" label="$4"
  if [[ ! -d "$dir/.git" ]]; then
    [[ ! -e "$dir" ]] || die "$dir exists but is not a Git checkout."
    local partial="${dir}.clone-part"
    if [[ -e "$partial" ]]; then
      [[ "$partial" == "$INSTALL_DIR"/* && -d "$partial" ]] || die "Unsafe partial-clone path: $partial"
      resume "discarding installer-owned partial clone for $label"
      rm -rf -- "$partial"
    fi
    git clone --branch "$branch" --single-branch "$url" "$partial"
    mv -- "$partial" "$dir"
    pass "$label source present ($(git -C "$dir" rev-parse --short HEAD))"
  else
    [[ "$(git -C "$dir" remote get-url origin)" == "$url" ]] || die "$label origin does not match the expected repository: $dir"
    git -C "$dir" rev-parse --verify HEAD >/dev/null || die "$label checkout is incomplete: $dir"
    [[ "$(git -C "$dir" branch --show-current)" == "$branch" ]] || die "$label is on a different branch; expected $branch at $dir"
    if [[ "$MODE" == "update" ]]; then
      [[ -z "$(git -C "$dir" status --porcelain)" ]] || die "$label has local changes. Commit/stash them before updating: $dir"
      git -C "$dir" fetch origin "$branch"
      git -C "$dir" checkout "$branch"
      git -C "$dir" merge --ff-only "origin/$branch"
      pass "$label updated ($(git -C "$dir" rev-parse --short HEAD))"
    else
      pass "$label source present ($(git -C "$dir" rev-parse --short HEAD))"
    fi
  fi
}

trim_container_scaffolding() {
  step "Removing unused container scaffolding from the native source tree"
  [[ -d "$SOURCE_DIR/.git" ]] || die "AzerothCore source checkout is missing: $SOURCE_DIR"

  # Keep upstream's files recorded in Git, but omit container-only paths from
  # this native working tree. Unlike deleting tracked files, sparse checkout
  # keeps `git status` clean and remains safe for installer updates/reruns.
  git -C "$SOURCE_DIR" sparse-checkout init --no-cone
  git -C "$SOURCE_DIR" sparse-checkout set --no-cone \
    '/*' \
    '!/.devcontainer/' \
    '!/.dockerignore' \
    '!/docker-compose.yml' \
    '!/apps/docker/' \
    '!/conf/dist/docker-compose.override.yml' \
    '!/conf/dist/env.docker' \
    '!/var/docker/' \
    '!/.github/actions/docker-tag-and-build/' \
    '!/.github/workflows/docker_build.yml'

  local remaining
  remaining="$(find "$SOURCE_DIR" -path "$SOURCE_DIR/.git" -prune -o \
    \( -iname '*docker*' -o -iname 'Dockerfile*' \) -print -quit)"
  [[ -z "$remaining" ]] || die "Container-only file remains after source cleanup: $remaining"
  pass "container-only source files omitted; native checkout remains update-safe"
}

get_sources() {
  step "Getting the Playerbots-compatible AzerothCore source"
  clone_or_update_repo "$CORE_REPO" "$CORE_BRANCH" "$SOURCE_DIR" "AzerothCore"
  trim_container_scaffolding
  mkdir -p "$SOURCE_DIR/modules"
  clone_or_update_repo "$PLAYERBOTS_REPO" "$PLAYERBOTS_BRANCH" "$SOURCE_DIR/modules/mod-playerbots" "mod-playerbots"
  local entry url branch name
  for entry in "${EXTRA_MODULES[@]}"; do
    [[ -n "$entry" ]] || continue
    IFS='|' read -r url branch <<< "$entry"
    name="$(basename "$url" .git)"; branch="${branch:-master}"
    clone_or_update_repo "$url" "$branch" "$SOURCE_DIR/modules/$name" "$name"
  done
}

build_core() {
  step "Building AzerothCore and Playerbots"
  if [[ -z "$BUILD_JOBS" ]]; then BUILD_JOBS=$(( $(nproc) > 1 ? $(nproc) - 1 : 1 )); fi
  [[ "$BUILD_JOBS" =~ ^[1-9][0-9]*$ ]] || die "Build jobs must be a positive integer."
  local fingerprint module_git
  fingerprint="$({
    printf '%s\n' "native-relwithdebinfo-clang-static-v1" "$(git -C "$SOURCE_DIR" rev-parse HEAD)" "$(git -C "$SOURCE_DIR" status --porcelain)"
    while IFS= read -r -d '' module_git; do
      printf '%s\n' "${module_git%/.git}" "$(git -C "${module_git%/.git}" rev-parse HEAD)" "$(git -C "${module_git%/.git}" status --porcelain)"
    done < <(find "$SOURCE_DIR/modules" -mindepth 2 -maxdepth 2 -type d -name .git -print0 | sort -z)
  } | sha256sum | awk '{print $1}')"
  if [[ -s "$BUILD_FINGERPRINT" \
      && "$(<"$BUILD_FINGERPRINT")" == "$fingerprint" \
      && -x "$DIST_DIR/bin/authserver" && -x "$DIST_DIR/bin/worldserver" ]]; then
    skip "completed build; installed server binaries match current source"
    return
  fi
  if [[ -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    resume "build from existing CMake state"
  else
    info "Starting first build"
  fi
  mkdir -p "$BUILD_DIR" "$DIST_DIR"
  cmake -S "$SOURCE_DIR" -B "$BUILD_DIR" \
    -DCMAKE_INSTALL_PREFIX="$DIST_DIR" \
    -DCMAKE_C_COMPILER=/usr/bin/clang \
    -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DWITH_WARNINGS=0 -DTOOLS_BUILD=all -DSCRIPTS=static -DMODULES=static
  cmake --build "$BUILD_DIR" --parallel "$BUILD_JOBS"
  cmake --install "$BUILD_DIR"
  [[ -x "$DIST_DIR/bin/authserver" && -x "$DIST_DIR/bin/worldserver" ]] || die "Build finished without server binaries."
  printf '%s\n' "$fingerprint" > "$BUILD_FINGERPRINT"
  BUILD_PERFORMED=1
  pass "AzerothCore and Playerbots built and installed to $DIST_DIR"
}

copy_if_missing() {
  local src="$1" dst="$2"
  [[ -f "$dst" ]] || { cp -- "$src" "$dst"; chmod 600 "$dst"; }
}

set_config() {
  local file="$1" key="$2" value="$3"
  grep -Eq "^[[:space:]]*${key//./\\.}[[:space:]]*=" "$file" || die "Expected setting '$key' not found in $file"
  grep -Fqx -- "$key = $value" "$file" && return
  if ((existing_configs)) && [[ -z "${CONFIG_BACKUP_DEST:-}" ]]; then
    CONFIG_BACKUP_DEST="$BACKUP_DIR/pre-configure-$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$CONFIG_BACKUP_DEST"
    rsync -a "$DIST_DIR/etc/" "$CONFIG_BACKUP_DEST/"
    chmod -R go-rwx "$CONFIG_BACKUP_DEST"
    info "Existing configuration backed up to $CONFIG_BACKUP_DEST"
  fi
  sed -i -E "s|^[[:space:]]*${key//./\\.}[[:space:]]*=.*|${key} = ${value}|" "$file"
  CONFIG_CHANGED=1
  SERVER_CONFIG_CHANGED=1
}

configure_server() {
  step "Installing and configuring server files"
  create_credentials
  local etc="$DIST_DIR/etc" modules="$DIST_DIR/etc/modules" db="127.0.0.1;3306;acore;$DB_PASSWORD"
  local existing_configs=0 CONFIG_CHANGED=0 CONFIG_BACKUP_DEST=""
  [[ -f "$DIST_DIR/etc/authserver.conf" && -f "$DIST_DIR/etc/worldserver.conf" ]] && existing_configs=1
  mkdir -p "$modules"
  copy_if_missing "$etc/authserver.conf.dist" "$etc/authserver.conf"
  copy_if_missing "$etc/worldserver.conf.dist" "$etc/worldserver.conf"
  local player_dist
  player_dist="$(find "$modules" -maxdepth 1 -type f -name 'playerbots.conf.dist' -print -quit)"
  [[ -n "$player_dist" ]] || die "playerbots.conf.dist was not installed; verify the module build."
  copy_if_missing "$player_dist" "${player_dist%.dist}"
  local player_conf="${player_dist%.dist}"
  set_config "$etc/authserver.conf" LoginDatabaseInfo "\"$db;acore_auth\""
  set_config "$etc/worldserver.conf" LoginDatabaseInfo "\"$db;acore_auth\""
  set_config "$etc/worldserver.conf" WorldDatabaseInfo "\"$db;acore_world\""
  set_config "$etc/worldserver.conf" CharacterDatabaseInfo "\"$db;acore_characters\""
  set_config "$etc/worldserver.conf" DataDir "\"$DIST_DIR/bin\""
  set_config "$etc/worldserver.conf" LogsDir "\"$SERVER_LOG_DIR\""
  set_config "$etc/authserver.conf" LogsDir "\"$SERVER_LOG_DIR\""
  set_config "$player_conf" PlayerbotsDatabaseInfo "\"$db;acore_playerbots\""
  local map_threads=$(( $(nproc) > 6 ? 6 : ($(nproc) > 2 ? $(nproc) - 2 : 1) ))
  set_config "$etc/worldserver.conf" MapUpdate.Threads "$map_threads"
  chmod 600 "$etc/authserver.conf" "$etc/worldserver.conf" "$player_conf"
  cat > "$STATE_DIR/layout.conf" <<EOF
# Canonical Cyclops native layout v1. Generated by install-wow-native.sh.
LAYOUT_VERSION=1
WOW_ROOT=$INSTALL_DIR
SOURCE_DIR=$SOURCE_DIR
BUILD_DIR=$BUILD_DIR
DIST_DIR=$DIST_DIR
CONFIG_DIR=$DIST_DIR/etc
MODULE_CONFIG_DIR=$DIST_DIR/etc/modules
BACKUP_DIR=$BACKUP_DIR
INSTALL_LOG_DIR=$INSTALL_LOG_DIR
SERVER_LOG_DIR=$SERVER_LOG_DIR
DB_SERVICE=mysql.service
AUTH_SERVICE=ac-authserver.service
WORLD_SERVICE=ac-worldserver.service
EOF
  chmod 600 "$STATE_DIR/layout.conf"
  if ((existing_configs && CONFIG_CHANGED)); then
    pass "existing server configuration backed up, updated, and verified"
  elif ((existing_configs)); then
    pass "existing server configuration preserved and verified"
  else
    pass "server configuration installed"
  fi
}

import_sql_dir() {
  local database="$1" dir="$2" file checksum key imported=0 skipped=0
  [[ -d "$dir" ]] || return 0
  touch "$SQL_IMPORT_LOG"
  chmod 600 "$SQL_IMPORT_LOG"
  while IFS= read -r -d '' file; do
    checksum="$(sha256sum "$file" | awk '{print $1}')"
    key="$database $checksum ${file#"$SOURCE_DIR"/}"
    if grep -Fqx -- "$key" "$SQL_IMPORT_LOG"; then
      ((++skipped))
      continue
    fi
    mysql --defaults-extra-file="$SECRETS_FILE" "$database" < "$file"
    printf '%s\n' "$key" >> "$SQL_IMPORT_LOG"
    ((++imported))
  done < <(find "$dir" -maxdepth 1 -type f -name '*.sql' -print0 | sort -z)
  info "$database: imported $imported base file(s), skipped $skipped completed file(s)"
}

base_schemas_have_tables() {
  local database count
  for database in acore_auth acore_characters acore_world; do
    count="$(mysql --defaults-extra-file="$SECRETS_FILE" -NBe \
      "SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA='$database';" 2>/dev/null || echo 0)"
    [[ "$count" =~ ^[0-9]+$ ]] && ((count > 0)) || return 1
  done
}

import_base_schemas() {
  if [[ -f "$SCHEMA_MARKER" ]] && base_schemas_have_tables; then
    skip "completed database initialization"
    return
  fi
  if [[ ! -e "$SCHEMA_MARKER" && ! -s "$SQL_IMPORT_LOG" ]] && base_schemas_have_tables; then
    warn "Existing populated AzerothCore schemas have no installer import journal; preserving them rather than replaying destructive base SQL."
    touch "$SCHEMA_MARKER"
    skip "existing database initialization adopted; built-in updater will validate it at startup"
    return
  fi
  step "Importing database base schemas"
  resume "database initialization from the first unrecorded SQL file"
  import_sql_dir acore_auth "$SOURCE_DIR/data/sql/base/db_auth"
  import_sql_dir acore_characters "$SOURCE_DIR/data/sql/base/db_characters"
  import_sql_dir acore_world "$SOURCE_DIR/data/sql/base/db_world"
  local root="$SOURCE_DIR/modules/mod-playerbots" d db
  for d in "$root/data/sql/characters/base" "$root/sql/characters/base"; do import_sql_dir acore_characters "$d"; done
  for d in "$root/data/sql/world/base" "$root/sql/world/base"; do import_sql_dir acore_world "$d"; done
  for d in "$root/data/sql/playerbots/base" "$root/sql/playerbots/base"; do import_sql_dir acore_playerbots "$d"; done
  base_schemas_have_tables || die "Base SQL import completed without expected auth/characters/world tables. The successful-file log was preserved for the next run."
  touch "$SCHEMA_MARKER"
  pass "database initialization completed; the built-in updater will apply later updates at startup"
}

client_data_valid() {
  local root="$1" directory
  for directory in dbc maps vmaps mmaps; do
    [[ -d "$root/$directory" ]] || return 1
    [[ -n "$(find "$root/$directory" -type f -print -quit 2>/dev/null)" ]] || return 1
  done
}

find_client_data_root() {
  local search_root="$1" candidate parent
  if client_data_valid "$search_root"; then
    printf '%s\n' "$search_root"
    return
  fi
  while IFS= read -r -d '' candidate; do
    parent="${candidate%/dbc}"
    if client_data_valid "$parent"; then
      printf '%s\n' "$parent"
      return
    fi
  done < <(find "$search_root" -mindepth 1 -maxdepth 4 -type d -name dbc -print0 2>/dev/null)
  return 1
}

supported_client_data_tag_from_file() {
  local file="$1" line tag
  [[ -r "$file" ]] || return 1
  line="$(sed -n '/function[[:space:]]\+inst_download_client_data[[:space:]]*{/,/^[[:space:]]*}/ {
    /^[[:space:]]*local[[:space:]]\+VERSION[[:space:]]*=/ { p; q; }
  }' "$file")"
  [[ -n "$line" ]] || return 1
  tag="${line#*=}"
  tag="$(printf '%s' "$tag" | tr -d '[:space:]' | tr -d "\"'")"
  [[ "$tag" =~ ^v[0-9]+([.][0-9]+)*$ ]] || return 1
  printf '%s\n' "$tag"
}

resolve_supported_client_data_tag() {
  local upstream_file="$SOURCE_DIR/apps/installer/includes/functions.sh" tmp tag=""
  tag="$(supported_client_data_tag_from_file "$upstream_file" || true)"
  if [[ -n "$tag" ]]; then
    printf '%s\n' "$tag"
    return
  fi

  # The local Playerbot checkout is authoritative. This network fallback is
  # only for an older fork that omitted AzerothCore's downloader function.
  tmp="$(mktemp)"
  if curl --proto '=https' --tlsv1.2 -fsSL --retry 3 \
      https://raw.githubusercontent.com/azerothcore/azerothcore-wotlk/master/apps/installer/includes/functions.sh \
      -o "$tmp"; then
    tag="$(supported_client_data_tag_from_file "$tmp" || true)"
  fi
  rm -f -- "$tmp"
  [[ -n "$tag" ]] || return 1
  printf '%s\n' "$tag"
}

resolve_client_data_asset() {
  local tag="$1" api asset=""
  api="$(curl --proto '=https' --tlsv1.2 -fsSL --retry 3 \
    "https://api.github.com/repos/wowgaming/client-data/releases/tags/$tag" 2>/dev/null || true)"
  if [[ -n "$api" ]]; then
    asset="$(jq -r '[.assets[]? | select(((.name // "") | ascii_downcase) == "data.zip")][0].browser_download_url // empty' \
      <<< "$api" 2>/dev/null || true)"
  fi
  if [[ "$asset" == https://github.com/wowgaming/client-data/releases/download/* ]]; then
    printf '%s\n' "$asset"
    return
  fi

  # Avoid making the GitHub API a single point of failure. This is the URL
  # pattern used by AzerothCore's own downloader for its selected release.
  # GitHub resolves it to the release asset even when its display name is Data.zip.
  printf 'https://github.com/wowgaming/client-data/releases/download/%s/data.zip\n' "$tag"
}

archive_is_safe_zip() {
  local archive="$1"
  [[ -s "$archive" ]] || return 1
  unzip -tq "$archive" >/dev/null 2>&1 || return 1
  unzip -Z1 "$archive" | awk '
    /(^\/|(^|\/)\.\.(\/|$))/ { unsafe=1 }
    END { exit unsafe }
  '
}

install_client_data_directory() {
  local source_root="$1" destination="$2" directory
  client_data_valid "$source_root" || return 1
  mkdir -p "$destination"
  for directory in dbc maps vmaps mmaps; do
    rsync -a "$source_root/$directory/" "$destination/$directory/"
  done
  for directory in Cameras cameras; do
    [[ -d "$source_root/$directory" ]] && rsync -a "$source_root/$directory/" "$destination/$directory/"
  done
  client_data_valid "$destination"
}

install_client_data_archive() {
  local archive="$1" destination="$2" tmpdir data_root=""
  archive_is_safe_zip "$archive" || return 1
  tmpdir="$(mktemp -d "$INSTALL_DIR/.data-extract.XXXXXX")"
  if ! unzip -q "$archive" -d "$tmpdir"; then
    rm -rf -- "$tmpdir"
    return 1
  fi
  data_root="$(find_client_data_root "$tmpdir" || true)"
  if [[ -z "$data_root" ]] || ! install_client_data_directory "$data_root" "$destination"; then
    rm -rf -- "$tmpdir"
    return 1
  fi
  rm -rf -- "$tmpdir"
}

install_client_data_fallback() {
  local destination="$1" fallback="${CLIENT_DATA_SOURCE:-}" data_root=""
  warn "Automatic client-data resolution/download was unavailable. The rest of the installation can continue safely."
  if [[ -z "$fallback" && -t 0 ]]; then
    read -r -p "Local data ZIP or extracted-data directory (leave blank to skip): " fallback || fallback=""
  fi
  if [[ -z "$fallback" ]]; then
    skip "client data; rerun later with CLIENT_DATA_SOURCE=/path/to/Data.zip or an extracted-data directory"
    return 1
  fi
  fallback="$(realpath -m -- "$fallback")"
  if [[ -f "$fallback" ]] && archive_is_safe_zip "$fallback"; then
    install_client_data_archive "$fallback" "$destination" || return 1
  elif [[ -d "$fallback" ]]; then
    data_root="$(find_client_data_root "$fallback" || true)"
    [[ -n "$data_root" ]] && install_client_data_directory "$data_root" "$destination" || return 1
  else
    warn "Fallback is not a valid ZIP or extracted directory: $fallback"
    return 1
  fi
  printf '%s\n' "LOCAL_SOURCE=$fallback" > "$DATA_MARKER"
  pass "client data installed from local fallback: $fallback"
}

install_client_data() {
  step "WoW 3.3.5a server data"
  local bin="$DIST_DIR/bin" world_conf="$DIST_DIR/etc/worldserver.conf"
  local tag="" asset="" archive="$STATE_DIR/data.zip.part"

  grep -Fqx -- "DataDir = \"$bin\"" "$world_conf" \
    || die "worldserver.conf DataDir does not match the canonical client-data directory: $bin"
  pass "worldserver.conf DataDir points to $bin"

  if client_data_valid "$bin"; then
    [[ -f "$DATA_MARKER" ]] || printf '%s\n' "adopted-existing $(date --iso-8601=seconds)" > "$DATA_MARKER"
    skip "completed WoW client-data installation; dbc/maps/vmaps/mmaps are valid"
    return
  fi

  if archive_is_safe_zip "$archive"; then
    resume "installing previously completed client-data download from $archive"
    if install_client_data_archive "$archive" "$bin"; then
      rm -f -- "$archive"
      printf '%s\n' "INSTALLED_FROM_CACHED_ARCHIVE=1" > "$DATA_MARKER"
      pass "cached enUS client data installed and verified"
      return
    fi
  fi

  if ! ask "Download the current AzerothCore-supported enUS pre-extracted data now?" yes; then
    install_client_data_fallback "$bin" || true
  else
    tag="$(resolve_supported_client_data_tag || true)"
    if [[ -n "$tag" ]]; then
      pass "AzerothCore source selects client data $tag"
      asset="$(resolve_client_data_asset "$tag" || true)"
    fi
    if [[ -n "$asset" ]]; then
      info "Downloading $tag client data; an interrupted download will resume from $archive"
      if curl --proto '=https' --tlsv1.2 -fL --retry 5 --retry-all-errors -C - "$asset" -o "$archive" \
          && install_client_data_archive "$archive" "$bin"; then
        rm -f -- "$archive"
        printf '%s\n' "INSTALLED_VERSION=$tag" > "$DATA_MARKER"
        pass "AzerothCore-supported enUS $tag data installed and verified"
      else
        warn "The automatic $tag archive could not be downloaded or validated; the partial archive was preserved at $archive."
        install_client_data_fallback "$bin" || true
      fi
    else
      warn "Could not resolve a data.zip/Data.zip asset for the version selected by the current AzerothCore source."
      install_client_data_fallback "$bin" || true
    fi
  fi

  if client_data_valid "$bin"; then
    [[ -f "$DATA_MARKER" ]] || printf '%s\n' "local-fallback $(date --iso-8601=seconds)" > "$DATA_MARKER"
    pass "verified required client-data directories: dbc, maps, vmaps, mmaps"
  else
    warn "Client-data stage remains incomplete. The installer will not start worldserver; rerun with a working download or CLIENT_DATA_SOURCE."
  fi
}

backup_all() {
  step "Backing up databases and configuration"
  create_credentials
  local stamp dest db
  stamp="$(date +%Y%m%d-%H%M%S)"; dest="$BACKUP_DIR/$stamp"
  mkdir -p "$dest/databases" "$dest/config"
  for db in acore_auth acore_characters acore_world acore_playerbots; do
    if command -v mysqlpump >/dev/null 2>&1; then
      mysqlpump --defaults-extra-file="$SECRETS_FILE" --single-transaction --skip-definer "$db" > "$dest/databases/$db.sql"
    else
      mysqldump --defaults-extra-file="$SECRETS_FILE" --single-transaction --routines --events "$db" > "$dest/databases/$db.sql"
    fi
  done
  [[ -d "$DIST_DIR/etc" ]] && rsync -a "$DIST_DIR/etc/" "$dest/config/"
  git -C "$SOURCE_DIR" rev-parse HEAD > "$dest/core-commit.txt" 2>/dev/null || true
  git -C "$SOURCE_DIR/modules/mod-playerbots" rev-parse HEAD > "$dest/playerbots-commit.txt" 2>/dev/null || true
  chmod -R go-rwx "$dest"
  ok "Backup complete: $dest"
}

install_services() {
  step "Installing native system services"
  local services_exist=0
  [[ -f /etc/systemd/system/ac-authserver.service && -f /etc/systemd/system/ac-worldserver.service ]] && services_exist=1
  if ((!services_exist)) && ! ask "Install and enable systemd services for authserver/worldserver?" yes; then
    skip "systemd services; run binaries from $DIST_DIR/bin"
    return
  fi
  local auth_tmp world_tmp user group units_changed=0
  user="$(id -un)"; group="$(id -gn)"; auth_tmp="$(mktemp)"; world_tmp="$(mktemp)"
  cat > "$auth_tmp" <<EOF
[Unit]
Description=AzerothCore authentication server (native Playerbots build)
After=network-online.target mysql.service
Wants=network-online.target
Requires=mysql.service

[Service]
Type=simple
User=$user
Group=$group
WorkingDirectory=$DIST_DIR/bin
ExecStart=$DIST_DIR/bin/authserver -c $DIST_DIR/etc/authserver.conf
Restart=on-failure
RestartSec=5
LimitNOFILE=65535

[Install]
WantedBy=multi-user.target
EOF
  cat > "$world_tmp" <<EOF
[Unit]
Description=AzerothCore world server (native Playerbots build)
After=network-online.target mysql.service ac-authserver.service
Wants=network-online.target
Requires=mysql.service

[Service]
Type=simple
User=$user
Group=$group
WorkingDirectory=$DIST_DIR/bin
ExecStart=$DIST_DIR/bin/worldserver -c $DIST_DIR/etc/worldserver.conf
Restart=on-failure
RestartSec=10
TimeoutStopSec=120
KillSignal=SIGINT
LimitNOFILE=65535

[Install]
WantedBy=multi-user.target
EOF
  if ! cmp -s "$auth_tmp" /etc/systemd/system/ac-authserver.service; then
    sudo install -m 0644 "$auth_tmp" /etc/systemd/system/ac-authserver.service
    units_changed=1
  fi
  if ! cmp -s "$world_tmp" /etc/systemd/system/ac-worldserver.service; then
    sudo install -m 0644 "$world_tmp" /etc/systemd/system/ac-worldserver.service
    units_changed=1
  fi
  rm -f "$auth_tmp" "$world_tmp"
  ((units_changed)) && sudo systemctl daemon-reload
  sudo systemctl enable ac-authserver.service ac-worldserver.service >/dev/null
  if [[ -f "$DATA_MARKER" ]]; then
    if ((services_exist && (units_changed || BUILD_PERFORMED || SERVER_CONFIG_CHANGED))); then
      resume "restarting native services after an installed change"
      sudo systemctl restart ac-authserver.service ac-worldserver.service
      pass "native services enabled and active"
    elif systemctl is-active --quiet ac-authserver.service && systemctl is-active --quiet ac-worldserver.service; then
      pass "native authserver/worldserver services already enabled and active"
    else
      resume "starting native authserver/worldserver services"
      sudo systemctl start ac-authserver.service ac-worldserver.service
      pass "native services enabled and active"
    fi
    systemctl is-active --quiet ac-authserver.service \
      && systemctl is-active --quiet ac-worldserver.service \
      || die "One or both native server services failed to become active. Inspect them with: systemctl status ac-authserver ac-worldserver"
  else
    warn "Services enabled but not started because client data is missing."
  fi
}

install_control_tool() {
  local ctl="$INSTALL_DIR/wowctl" script_dir launcher_src="" uninstaller_src=""
  cat > "$ctl" <<EOF
#!/usr/bin/env bash
set -euo pipefail
case "\${1:-status}" in
  start) sudo systemctl start ac-authserver ac-worldserver ;;
  stop) sudo systemctl stop ac-worldserver ac-authserver ;;
  restart) sudo systemctl restart ac-authserver ac-worldserver ;;
  status) systemctl --no-pager --full status ac-authserver ac-worldserver || true ;;
  logs) sudo journalctl -u ac-authserver -u ac-worldserver -f ;;
  console)
    sudo systemctl stop ac-worldserver
    echo "Interactive worldserver console. Type 'server shutdown 0' to exit cleanly."
    (cd "$DIST_DIR/bin" && "$DIST_DIR/bin/worldserver" -c "$DIST_DIR/etc/worldserver.conf")
    sudo systemctl start ac-worldserver
    ;;
  backup) exec "$INSTALL_DIR/install-wow-native.sh" --backup --install-dir "$INSTALL_DIR" ;;
  *) echo "Usage: \$0 {start|stop|restart|status|logs|console|backup}"; exit 2 ;;
esac
EOF
  chmod 700 "$ctl"
  if [[ "$(realpath -m -- "$0")" != "$(realpath -m -- "$INSTALL_DIR/install-wow-native.sh")" ]]; then
    cp -f -- "$0" "$INSTALL_DIR/install-wow-native.sh"
  fi
  chmod 700 "$INSTALL_DIR/install-wow-native.sh"
  script_dir="$(cd "$(dirname "$0")" && pwd)"
  if [[ -f "$script_dir/cyclops.sh" ]]; then launcher_src="$script_dir/cyclops.sh"
  elif [[ -f "$script_dir/cyclops-native.sh" ]]; then launcher_src="$script_dir/cyclops-native.sh"; fi
  if [[ -n "$launcher_src" && "$(realpath -m -- "$launcher_src")" != "$(realpath -m -- "$INSTALL_DIR/cyclops.sh")" ]]; then
    cp -f -- "$launcher_src" "$INSTALL_DIR/cyclops.sh"
    chmod 755 "$INSTALL_DIR/cyclops.sh"
    ok "Cyclops native launcher installed at $INSTALL_DIR/cyclops.sh"
  fi
  if [[ -f "$script_dir/uninstall-wow-native.sh" ]]; then uninstaller_src="$script_dir/uninstall-wow-native.sh"; fi
  if [[ -n "$uninstaller_src" && "$(realpath -m -- "$uninstaller_src")" != "$(realpath -m -- "$INSTALL_DIR/uninstall-wow-native.sh")" ]]; then
    cp -f -- "$uninstaller_src" "$INSTALL_DIR/uninstall-wow-native.sh"
    chmod 700 "$INSTALL_DIR/uninstall-wow-native.sh"
    ok "Complete uninstaller installed at $INSTALL_DIR/uninstall-wow-native.sh"
  fi
}

show_status() {
  printf '\nInstallation: %s\nCore: %s\nServer files: %s\n' "$INSTALL_DIR" "$SOURCE_DIR" "$DIST_DIR"
  mysql --defaults-extra-file="$SECRETS_FILE" -NBe 'SELECT VERSION();' 2>/dev/null | sed 's/^/MySQL: /' || true
  systemctl --no-pager --full status ac-authserver ac-worldserver 2>/dev/null || true
}

main_install() {
  require_normal_user; detect_os; choose_install_dir; check_existing_safety
  printf '\nThis will install a native Playerbots server at:\n  %s\nNo Docker components will be installed or changed.\n' "$INSTALL_DIR"
  ask "Continue?" yes || exit 0
  detect_mysql_before_changes; recover_package_manager; install_packages
  install_mysql; offer_mysql_tuning; setup_databases
  get_sources; build_core; configure_server; import_base_schemas; install_client_data
  install_services; install_control_tool
  printf '%s\n' "$VERSION" > "$INSTALL_MARKER"
  printf '%s\n' "completed $(date --iso-8601=seconds)" > "$COMPLETE_MARKER"
  printf '\n%sInstallation complete.%s\n' "$GREEN" "$RESET"
  printf 'Control tool: %s/wowctl\n' "$INSTALL_DIR"
  printf 'Logs:         %s logs\n' "$INSTALL_DIR/wowctl"
  printf 'Console:      %s console  (create accounts here)\n' "$INSTALL_DIR/wowctl"
  printf 'Client: set realmlist 127.0.0.1 (or this machine\047s LAN IP)\n'
  printf 'Open TCP ports 3724 and 8085 only if LAN clients need access.\n'
}

main_update() {
  require_normal_user; detect_os; load_existing_location
  detect_mysql_before_changes; recover_package_manager; verify_mysql
  backup_all
  local have_services=0
  if [[ -f /etc/systemd/system/ac-authserver.service && -f /etc/systemd/system/ac-worldserver.service ]]; then
    sudo systemctl stop ac-worldserver ac-authserver
    UPDATE_SERVICES_STOPPED=1
    have_services=1
  fi
  get_sources; build_core; configure_server; install_control_tool
  if ((have_services)); then sudo systemctl restart ac-authserver ac-worldserver; fi
  UPDATE_SERVICES_STOPPED=0
  ok "Updated both core and Playerbots together and rebuilt successfully"
}

case "$MODE" in
  install) main_install ;;
  update) main_update ;;
  backup) require_normal_user; load_existing_location; backup_all ;;
  status) load_existing_location; show_status ;;
  launcher-db)
    require_normal_user
    load_existing_location
    verify_mysql
    setup_launcher_database_reader
    ;;
esac
