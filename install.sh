#!/usr/bin/env bash

set -euo pipefail

usage() {
  cat <<'EOF'
Usage:
  ./install.sh [--prefix DIR] [--check] [--dry-run]
  ./install.sh [--prefix DIR] --uninstall [--dry-run]

Install or update OmaDrawr below DIR (default: ~/.local):

  DIR/bin/omadrawr
  DIR/share/applications/omadrawr.desktop
  DIR/share/icons/hicolor/scalable/apps/omadrawr.svg

On Arch Linux, missing build and runtime packages are listed and can be
installed with pacman after confirmation. Other systems receive manual
installation guidance. --dry-run never installs packages. --uninstall never
checks or installs build dependencies.

The current Omarchy theme renders OmaDrawr's template into the launcher icon.
If the renderer or theme palette is unavailable, the packaged static SVG
remains in place as the fallback.

If an old omarchy-app-drawer-manager launcher would create a duplicate drawer
entry, it is backed up and moved aside automatically. Its executable, icon,
application state, entry backups, and recovery manifests are left untouched.
Uninstall restores that launcher when it was moved aside.

Installation also registers a namespaced Omarchy theme-set hook so custom
application template icons are regenerated after a theme switch even when
OmaDrawr is closed. Existing theme-set hooks are never overwritten.

The installer never changes Omarchy themes, native icon sets, GTK/Qt icon
themes, existing theme hooks, Zeldacraft, or Flat-Remix configuration.
EOF
}

die() {
  printf 'install.sh: %s\n' "$*" >&2
  exit 1
}

warn() {
  printf 'install.sh: %s\n' "$*" >&2
}

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
prefix="${HOME}/.local"
check_only=false
uninstall=false
dry_run=false
arch_linux=false
pacman_available=false
dependency_install_required=false
missing_packages=()
declare -A missing_package_seen=()
declare -A missing_package_reason=()

add_missing_package() {
  local package=$1
  local reason=$2

  if [[ -z ${missing_package_seen[$package]+set} ]]; then
    missing_packages+=("$package")
    missing_package_seen[$package]=1
    missing_package_reason[$package]=$reason
  fi
}

check_command_dependency() {
  local command=$1
  local package=$2
  local reason=$3

  if ! command -v "$command" >/dev/null 2>&1; then
    add_missing_package "$package" "$reason ($command)"
  fi
}

has_qt_component() {
  local component=$1
  local directory
  local -a roots=(
    /usr/lib/cmake
    /usr/lib64/cmake
    /usr/local/lib/cmake
    /usr/lib/*/cmake
  )

  for directory in "${roots[@]}"; do
    [[ -f "$directory/$component/${component}Config.cmake" ]] && return 0
  done
  return 1
}

check_qt_component() {
  local component=$1
  local package=$2
  local reason=$3

  if ! has_qt_component "$component"; then
    add_missing_package "$package" "$reason ($component)"
  fi
}

check_arch_package() {
  local package=$1
  local reason=$2

  if ! pacman -Qq "$package" >/dev/null 2>&1; then
    add_missing_package "$package" "$reason"
  fi
}

collect_missing_dependencies() {
  missing_packages=()
  missing_package_seen=()
  missing_package_reason=()

  # These are the packages selected by CMakeLists.txt's required Qt
  # components, plus the Wayland platform plugin OmaDrawr runs on.
  check_qt_component Qt6Core qt6-base \
    "Qt 6 Core, GUI, D-Bus, and Test development files"
  check_qt_component Qt6Gui qt6-base \
    "Qt 6 Core, GUI, D-Bus, and Test development files"
  check_qt_component Qt6DBus qt6-base \
    "Qt 6 Core, GUI, D-Bus, and Test development files"
  check_qt_component Qt6Test qt6-base \
    "Qt 6 Core, GUI, D-Bus, and Test development files"
  check_qt_component Qt6Qml qt6-declarative \
    "Qt 6 QML, Quick, and Quick Controls 2 development files"
  check_qt_component Qt6Quick qt6-declarative \
    "Qt 6 QML, Quick, and Quick Controls 2 development files"
  check_qt_component Qt6QuickControls2 qt6-declarative \
    "Qt 6 QML, Quick, and Quick Controls 2 development files"
  check_qt_component Qt6Svg qt6-svg "Qt 6 SVG development files"

  if $arch_linux && $pacman_available; then
    check_arch_package qt6-wayland "Qt 6 Wayland platform plugin"
  fi

  # Build tools from bin/build and CMakeLists.txt.
  check_command_dependency cmake cmake "CMake 3.21 or newer"
  check_command_dependency c++ gcc "C++17 compiler"
  check_command_dependency make make "Make build tool"

  # Omarchy integration and the installed theme hook.
  check_command_dependency omarchy omarchy \
    "Omarchy CLI used to install the theme hook"
  check_command_dependency omarchy-theme-set-templates omarchy \
    "Omarchy icon-template renderer"
  check_command_dependency jq jq "JSON parser used by the theme hook"
  check_command_dependency python3 python \
    "Python 3 used by the theme hook"
  check_command_dependency gsettings glib2 \
    "GTK icon-theme query used at runtime"

  # Shell tools used by the installer and installed hook.
  check_command_dependency awk gawk "awk used by the theme hook"
  check_command_dependency bash bash "Bash scripts"
  check_command_dependency find findutils "find used by the theme hook"
  check_command_dependency xargs findutils "xargs used by the theme hook"
  check_command_dependency grep grep "grep used by the theme hook"
  check_command_dependency sed sed "sed used by the theme hook"
  check_command_dependency flock util-linux "flock used by the theme hook"
  check_command_dependency realpath coreutils "coreutils used by the theme hook"
  check_command_dependency sha256sum coreutils \
    "coreutils checksum tools used by the installer"

  if [[ -n ${HYPRLAND_INSTANCE_SIGNATURE:-} ]]; then
    check_command_dependency hyprctl hyprland \
      "Hyprland runtime command"
  fi
}

show_missing_dependencies() {
  local package

  printf 'Missing build/runtime dependencies:\n'
  for package in "${missing_packages[@]}"; do
    printf '  %s - %s\n' "$package" "${missing_package_reason[$package]}"
  done
}

show_manual_dependency_help() {
  local package

  if $arch_linux && ! $pacman_available; then
    warn "Arch Linux was detected, but pacman is unavailable."
  else
    warn "automatic dependency installation is supported on Arch Linux only."
  fi
  printf 'Install the equivalents of these dependencies with your package manager:\n'
  for package in "${missing_packages[@]}"; do
    printf '  %s - %s\n' "$package" "${missing_package_reason[$package]}"
  done
  printf 'On Arch Linux these are provided by:\n  %s\n' \
    "${missing_packages[*]}"
}

resolve_dependencies() {
  local answer
  local -a still_missing

  collect_missing_dependencies
  if (( ${#missing_packages[@]} == 0 )); then
    printf 'Dependencies: OK\n'
    return 0
  fi

  show_missing_dependencies
  if $dry_run; then
    if $arch_linux && $pacman_available; then
      printf 'Would install missing Arch Linux packages with:\n'
      printf '  sudo pacman -S --needed %s\n' "${missing_packages[*]}"
      dependency_install_required=true
      return 0
    fi
    show_manual_dependency_help
    dependency_install_required=true
    return 1
  fi

  if ! $arch_linux || ! $pacman_available; then
    show_manual_dependency_help
    return 1
  fi
  if ! command -v sudo >/dev/null 2>&1; then
    warn "sudo is unavailable; the packages cannot be installed automatically."
    printf 'Install them manually as an administrator with:\n  pacman -S --needed %s\n' \
      "${missing_packages[*]}"
    return 1
  fi

  printf 'Install these Arch Linux packages now with pacman? [y/N] '
  if ! IFS= read -r answer; then
    answer=""
  fi
  case "${answer,,}" in
    y | yes) ;;
    *)
      warn "dependency installation declined; no packages were installed."
      return 1
      ;;
  esac

  printf 'Installing missing Arch Linux packages:\n'
  printf '  sudo pacman -S --needed --noconfirm %s\n' \
    "${missing_packages[*]}"
  if ! sudo pacman -S --needed --noconfirm "${missing_packages[@]}"; then
    warn "pacman could not install the missing packages."
    return 1
  fi

  collect_missing_dependencies
  if (( ${#missing_packages[@]} > 0 )); then
    still_missing=("${missing_packages[@]}")
    warn "dependencies are still unavailable after package installation: ${still_missing[*]}"
    return 1
  fi
  printf 'Dependencies installed.\n'
}

while (( $# )); do
  case "$1" in
    --prefix)
      (( $# >= 2 )) || die "--prefix needs a directory"
      prefix=$2
      shift
      ;;
    --check)
      check_only=true
      ;;
    --uninstall)
      uninstall=true
      ;;
    --dry-run)
      dry_run=true
      ;;
    --migrate-legacy)
      # Kept as a compatibility alias for the previous installer.
      ;;
    -h | --help)
      usage
      exit 0
      ;;
    *)
      die "unknown option: $1 (use --help)"
      ;;
  esac
  shift
done

[[ $prefix == /* ]] || die "--prefix must be an absolute path"

if [[ -r /etc/arch-release ]]; then
  arch_linux=true
fi
if command -v pacman >/dev/null 2>&1; then
  pacman_available=true
fi

manifest="$prefix/share/omadrawr/install-manifest.txt"
backup_root="$prefix/state/omadrawr/installer-backups"
targets=(
  "$prefix/bin/omadrawr"
  "$prefix/share/applications/omadrawr.desktop"
  "$prefix/share/icons/hicolor/scalable/apps/omadrawr.svg"
  "$prefix/share/omadrawr/OmaDrawr.svg.tpl"
  "$prefix/share/omadrawr/theme-set-hook"
)
legacy_binary="$prefix/bin/omarchy-app-drawer-manager"
legacy_desktop="$prefix/share/applications/omarchy-app-drawer-manager.desktop"
legacy_icon="$prefix/share/icons/hicolor/scalable/apps/omarchy-app-drawer-manager.svg"
legacy_desktop_aside="$legacy_desktop.omadrawr-legacy"
theme_hook_source="$root/share/90-omadrawr-template-icons"
theme_hook_root="$HOME/.config/omarchy/hooks/theme-set.d"
theme_hook_record="$prefix/share/omadrawr/theme-set-hook-path"
hyprland_config="$HOME/.config/hypr/hyprland.lua"
hyprland_rule_source="$root/share/omadrawr-hyprland.lua"
hyprland_rule_record="$prefix/state/omadrawr/hyprland-rule-path"
hyprland_rule_start="-- BEGIN OmaDrawr native blur"
hyprland_rule_end="-- END OmaDrawr native blur"

new_backup_directory() {
  local base="$backup_root/$(date -u +%Y%m%dT%H%M%SZ)"
  local candidate="$base"
  local suffix=1
  while [[ -e $candidate ]]; do
    candidate="$base-$suffix"
    (( ++suffix ))
  done
  mkdir -p -- "$candidate"
  printf '%s\n' "$candidate"
}

render_launcher_icon() {
  local destination="$1"
  local renderer theme_directory work rendered temporary
  renderer=$(command -v omarchy-theme-set-templates 2>/dev/null || true)
  theme_directory="${XDG_STATE_HOME:-$HOME/.local/state}/omarchy/current/theme"
  [[ -n $renderer && -x $renderer ]] || return 1
  [[ -f $theme_directory/colors.toml ]] || return 1

  work=$(mktemp -d "${TMPDIR:-/tmp}/omadrawr-icon.XXXXXX") || return 1
  if ! mkdir -p -- "$work/set" "$work/out" ||
      ! cp -- "$root/icon/OmaDrawr.svg.tpl" \
        "$work/set/OmaDrawr.svg.tpl"; then
    rm -rf -- "$work"
    return 1
  fi
  if ! OMARCHY_PATH="${OMARCHY_PATH:-/usr/share/omarchy}" \
      "$renderer" --icons "$theme_directory" "$work/out" "$work/set"; then
    rm -rf -- "$work"
    return 1
  fi
  rendered="$work/out/OmaDrawr.svg"
  if [[ ! -s $rendered ]]; then
    rm -rf -- "$work"
    return 1
  fi

  temporary=$(mktemp "$destination.new.XXXXXX") || {
    rm -rf -- "$work"
    return 1
  }
  if ! cp -- "$rendered" "$temporary"; then
    rm -f -- "$temporary"
    rm -rf -- "$work"
    return 1
  fi
  if ! chmod --reference="$destination" "$temporary" 2>/dev/null; then
    chmod 0644 "$temporary" || {
      rm -f -- "$temporary"
      rm -rf -- "$work"
      return 1
    }
  fi
  if ! mv -- "$temporary" "$destination"; then
    rm -f -- "$temporary"
    rm -rf -- "$work"
    return 1
  fi
  rm -rf -- "$work"
}

select_theme_hook_path() {
  local recorded recorded_hash candidate suffix source_hash
  source_hash=$(sha256sum "$theme_hook_source" | cut -d' ' -f1)
  if [[ -f $theme_hook_record ]]; then
    {
      IFS= read -r recorded
      IFS= read -r recorded_hash || recorded_hash=""
    } <"$theme_hook_record"
    if [[ $recorded == "$theme_hook_root/"* && -f $recorded &&
          $(head -n 3 "$recorded") == *"Managed by OmaDrawr"* &&
          $(sha256sum "$recorded" | cut -d' ' -f1) == "$recorded_hash" ]]; then
      printf '%s\n' "$recorded"
      return
    fi
  fi
  for suffix in {90..99}; do
    candidate="$theme_hook_root/$suffix-omadrawr-template-icons"
    if [[ ! -e $candidate ]] ||
        [[ -f $candidate &&
          $(head -n 3 "$candidate") == *"Managed by OmaDrawr"* &&
          $(sha256sum "$candidate" | cut -d' ' -f1) == "$source_hash" ]]; then
      printf '%s\n' "$candidate"
      return
    fi
  done
  return 1
}

install_theme_hook() {
  local destination="$1"
  local temporary source
  [[ -x $(command -v omarchy 2>/dev/null || true) ]] || {
    die "the omarchy command is required to install the theme-set hook"
  }
  [[ -f $theme_hook_source ]] || die "theme-set hook source is missing"

  temporary=$(mktemp -d "${TMPDIR:-/tmp}/omadrawr-hook.XXXXXX")
  source="$temporary/${destination##*/}"
  cp -- "$theme_hook_source" "$source"
  if ! omarchy hook install theme-set "$source" >/dev/null; then
    rm -rf -- "$temporary"
    die "failed to install the OmaDrawr theme-set hook"
  fi
  rm -rf -- "$temporary"

  mkdir -p -- "$(dirname -- "$theme_hook_record")"
  {
    printf '%s\n' "$destination"
    sha256sum "$destination" | cut -d' ' -f1
  } >"$theme_hook_record"
  printf 'Installed OmaDrawr theme-set hook: %s\n' "$destination"
}

remove_theme_hook() {
  local recorded recorded_hash
  [[ -f $theme_hook_record ]] || return
  {
    IFS= read -r recorded
    IFS= read -r recorded_hash || recorded_hash=""
  } <"$theme_hook_record"
  if [[ $recorded == "$theme_hook_root/"* && -f $recorded &&
        ! -L $recorded &&
        $(head -n 3 "$recorded") == *"Managed by OmaDrawr"* &&
        $(sha256sum "$recorded" | cut -d' ' -f1) == "$recorded_hash" ]]; then
    mkdir -p -- "$backup_directory/hook"
    cp -p -- "$recorded" "$backup_directory/hook/"
    rm -f -- "$recorded"
    printf 'Removed OmaDrawr theme-set hook: %s\n' "$recorded"
  fi
  rm -f -- "$theme_hook_record"
}

hyprland_block_hash() {
  awk -v start="$hyprland_rule_start" -v finish="$hyprland_rule_end" '
    $0 == start { inside = 1 }
    inside { print }
    inside && $0 == finish { found = 1; exit }
    END { exit(found ? 0 : 1) }
  ' "$1" | sha256sum | cut -d' ' -f1
}

hyprland_rule_status() {
  local recorded recorded_hash actual_hash source_hash

  [[ -f $hyprland_config ]] || {
    printf 'missing\n'
    return
  }
  grep -Fqx -- "$hyprland_rule_start" "$hyprland_config" ||
    {
      printf 'absent\n'
      return
    }
  actual_hash=$(hyprland_block_hash "$hyprland_config") || {
    printf 'modified\n'
    return
  }
  source_hash=$(sha256sum "$hyprland_rule_source" | cut -d' ' -f1)

  if [[ -f $hyprland_rule_record ]]; then
    {
      IFS= read -r recorded
      IFS= read -r recorded_hash || recorded_hash=""
    } <"$hyprland_rule_record"
    if [[ $recorded != "$hyprland_config" || $recorded_hash != "$actual_hash" ]]; then
      printf 'modified\n'
      return
    fi
  elif [[ $actual_hash != "$source_hash" ]]; then
    printf 'modified\n'
    return
  fi

  if [[ $actual_hash == "$source_hash" ]]; then
    printf 'current\n'
  else
    printf 'update\n'
  fi
}

record_hyprland_rule() {
  local hash

  hash=$(hyprland_block_hash "$hyprland_config") || return 1
  mkdir -p -- "$(dirname -- "$hyprland_rule_record")"
  {
    printf '%s\n' "$hyprland_config"
    printf '%s\n' "$hash"
  } >"$hyprland_rule_record"
}

install_hyprland_rule() {
  local status temporary

  [[ -f $hyprland_rule_source ]] || {
    warn "Hyprland rule source is missing; native blur integration was not installed."
    return
  }
  if [[ -L $hyprland_config ]]; then
    warn "the Hyprland config is a symbolic link; leaving it untouched."
    return
  fi
  status=$(hyprland_rule_status)
  case "$status" in
    missing)
      printf 'Hyprland config not found; skipped the OmaDrawr window rule.\n'
      return
      ;;
    current)
      record_hyprland_rule ||
        warn "could not record the existing OmaDrawr Hyprland rule."
      return
      ;;
    modified)
      warn "an existing OmaDrawr Hyprland rule was modified; it was left untouched."
      return
      ;;
  esac

  temporary=$(mktemp "$hyprland_config.new.XXXXXX") || {
    warn "could not prepare the OmaDrawr Hyprland rule."
    return
  }
  if ! awk -v start="$hyprland_rule_start" -v finish="$hyprland_rule_end" '
      $0 == start { inside = 1; next }
      inside && $0 == finish { inside = 0; next }
      inside { next }
      { print }
    ' "$hyprland_config" >"$temporary" ||
      ! cat -- "$hyprland_rule_source" >>"$temporary"; then
    rm -f -- "$temporary"
    warn "could not prepare the OmaDrawr Hyprland rule."
    return
  fi
  if ! chmod --reference="$hyprland_config" "$temporary" 2>/dev/null; then
    chmod 0644 "$temporary" || {
      rm -f -- "$temporary"
      warn "could not set permissions on the OmaDrawr Hyprland rule."
      return
    }
  fi
  if ! mv -f -- "$temporary" "$hyprland_config"; then
    rm -f -- "$temporary"
    warn "could not install the OmaDrawr Hyprland rule."
    return
  fi
  record_hyprland_rule ||
    warn "could not record the OmaDrawr Hyprland rule."
  printf 'Installed OmaDrawr Hyprland blur rule: %s\n' "$hyprland_config"
}

remove_hyprland_rule() {
  local recorded recorded_hash actual_hash temporary

  [[ -f $hyprland_rule_record ]] || return 0
  {
    IFS= read -r recorded
    IFS= read -r recorded_hash || recorded_hash=""
  } <"$hyprland_rule_record"

  if [[ $recorded != "$hyprland_config" || ! -f $hyprland_config ||
        -L $hyprland_config ]]; then
    warn "the recorded OmaDrawr Hyprland config is unavailable or unsafe; leaving it untouched."
    rm -f -- "$hyprland_rule_record"
    return
  fi
  actual_hash=$(hyprland_block_hash "$hyprland_config" 2>/dev/null || true)
  if [[ -z $actual_hash || $actual_hash != "$recorded_hash" ]]; then
    warn "the OmaDrawr Hyprland rule was modified; leaving it untouched."
    rm -f -- "$hyprland_rule_record"
    return
  fi

  mkdir -p -- "$backup_directory/config/hypr"
  cp -p -- "$hyprland_config" "$backup_directory/config/hypr/hyprland.lua"
  temporary=$(mktemp "$hyprland_config.new.XXXXXX") || {
    warn "could not remove the OmaDrawr Hyprland rule."
    return
  }
  if ! awk -v start="$hyprland_rule_start" -v finish="$hyprland_rule_end" '
      $0 == start { inside = 1; next }
      inside && $0 == finish { inside = 0; next }
      inside { next }
      { print }
    ' "$hyprland_config" >"$temporary"; then
    rm -f -- "$temporary"
    warn "could not remove the OmaDrawr Hyprland rule."
    return
  fi
  if ! chmod --reference="$hyprland_config" "$temporary" 2>/dev/null; then
    chmod 0644 "$temporary" || {
      rm -f -- "$temporary"
      warn "could not set permissions after removing the OmaDrawr Hyprland rule."
      return
    }
  fi
  if ! mv -f -- "$temporary" "$hyprland_config"; then
    rm -f -- "$temporary"
    warn "could not remove the OmaDrawr Hyprland rule."
    return
  fi
  rm -f -- "$hyprland_rule_record"
  printf 'Removed OmaDrawr Hyprland blur rule: %s\n' "$hyprland_config"
}

if $uninstall; then
  [[ -f $manifest ]] || die "installation manifest not found: $manifest"
  while IFS= read -r file; do
    [[ -z $file ]] && continue
    [[ $file == "$prefix/"* ]] || die "refusing manifest path outside prefix: $file"
  done < "$manifest"

  if $dry_run; then
    printf 'Would back up and remove:\n'
    sed 's/^/  /' "$manifest"
    if [[ -e $legacy_desktop_aside && ! -e $legacy_desktop ]]; then
      printf 'Would restore the moved legacy launcher:\n  %s\n' "$legacy_desktop"
    fi
    if [[ -f $theme_hook_record ]]; then
      printf 'Would remove the recorded OmaDrawr theme-set hook:\n  %s\n' \
        "$(head -n 1 "$theme_hook_record")"
    fi
    if [[ -f $hyprland_rule_record ]]; then
      printf 'Would remove the OmaDrawr Hyprland blur rule from:\n  %s\n' \
        "$(head -n 1 "$hyprland_rule_record")"
    fi
    exit 0
  fi

  backup_directory=$(new_backup_directory)
  while IFS= read -r file; do
    [[ -z $file || ! -e $file ]] && continue
    relative=${file#"$prefix"/}
    mkdir -p -- "$backup_directory/$(dirname -- "$relative")"
    cp -p -- "$file" "$backup_directory/$relative"
    printf 'Backed up: %s\n' "$file"
  done < "$manifest"

  while IFS= read -r file; do
    [[ -z $file || ! -e $file ]] && continue
    rm -f -- "$file"
    printf 'Removed: %s\n' "$file"
  done < "$manifest"
  remove_hyprland_rule
  rm -f -- "$manifest"
  remove_theme_hook

  if [[ -e $legacy_desktop_aside && ! -e $legacy_desktop ]]; then
    mv -- "$legacy_desktop_aside" "$legacy_desktop"
    printf 'Restored legacy launcher: %s\n' "$legacy_desktop"
  fi

  rmdir -- "$prefix/share/omadrawr" 2>/dev/null || true
  printf 'Uninstalled. Installer backups are in %s\n' "$backup_directory"
  printf 'Legacy executable and application recovery data were left intact.\n'
  exit 0
fi

resolve_dependencies || exit 1

if $check_only; then
  if $dry_run; then
    if $dependency_install_required; then
      printf 'Dry run: build check skipped because dependencies are missing.\n'
    else
      "$root/bin/build"
      echo "Build check: OK"
    fi
    exit 0
  fi
  "$root/bin/build"
  echo "Build check: OK"
  exit 0
fi

legacy_present=false
[[ -e $legacy_binary || -e $legacy_desktop || -e $legacy_icon ]] &&
  legacy_present=true
hyprland_rule_state=$(hyprland_rule_status)

if $dry_run; then
  if $dependency_install_required; then
    printf 'After those dependencies are installed, the installer would:\n'
  else
    printf 'Would build and install:\n'
  fi
  if $legacy_present; then
    printf 'Would back up legacy installation files:\n'
    for file in "$legacy_binary" "$legacy_desktop" "$legacy_icon"; do
      [[ -e $file ]] && printf '  %s\n' "$file"
    done
    if [[ -e $legacy_desktop ]]; then
      printf 'Would move the conflicting legacy launcher aside:\n  %s\n' \
        "$legacy_desktop"
    fi
  fi
  if $dependency_install_required; then
    printf '  Build OmaDrawr and install:\n'
  fi
  for target in "${targets[@]}"; do
    printf '  %s\n' "$target"
  done
  printf 'Would install a namespaced Omarchy theme-set hook under:\n  %s\n' \
    "$theme_hook_root"
  case "$hyprland_rule_state" in
    absent | update)
      printf 'Would install the OmaDrawr native blur rule in:\n  %s\n' \
        "$hyprland_config"
      ;;
    modified)
      printf 'Would preserve the modified OmaDrawr blur rule in:\n  %s\n' \
        "$hyprland_config"
      ;;
  esac
  exit 0
fi

"$root/bin/build"
hook_destination=$(select_theme_hook_path) ||
  die "no free OmaDrawr theme-set hook name is available"

needs_backup=false
for file in "${targets[@]}" "$legacy_binary" "$legacy_desktop" \
    "$legacy_icon" "$hook_destination"; do
  [[ -e $file ]] && needs_backup=true
done
if [[ -f $hyprland_config &&
      ( $hyprland_rule_state == absent ||
        $hyprland_rule_state == update ) ]]; then
  needs_backup=true
fi

backup_directory=""
if $needs_backup; then
  backup_directory=$(new_backup_directory)
  for file in "${targets[@]}"; do
    [[ -e $file ]] || continue
    relative=${file#"$prefix"/}
    mkdir -p -- "$backup_directory/current/$(dirname -- "$relative")"
    cp -p -- "$file" "$backup_directory/current/$relative"
    printf 'Backed up: %s\n' "$file"
  done
  for file in "$legacy_binary" "$legacy_desktop" "$legacy_icon"; do
    [[ -e $file ]] || continue
    relative=${file#"$prefix"/}
    mkdir -p -- "$backup_directory/legacy/$(dirname -- "$relative")"
    cp -p -- "$file" "$backup_directory/legacy/$relative"
    printf 'Backed up legacy file: %s\n' "$file"
  done
  if [[ -f $hook_destination ]]; then
    mkdir -p -- "$backup_directory/hook"
    cp -p -- "$hook_destination" "$backup_directory/hook/"
    printf 'Backed up: %s\n' "$hook_destination"
  fi
  if [[ -f $hyprland_config &&
        ( $hyprland_rule_state == absent ||
          $hyprland_rule_state == update ) ]]; then
    mkdir -p -- "$backup_directory/config/hypr"
    cp -p -- "$hyprland_config" "$backup_directory/config/hypr/hyprland.lua"
    printf 'Backed up: %s\n' "$hyprland_config"
  fi
  printf 'Installer backups: %s\n' "$backup_directory"
fi

if [[ -e $legacy_desktop ]]; then
  moved_desktop="$legacy_desktop_aside"
  if [[ -e $moved_desktop ]]; then
    moved_desktop="$legacy_desktop.omadrawr-legacy.$(date -u +%Y%m%dT%H%M%SZ)"
  fi
  mv -- "$legacy_desktop" "$moved_desktop"
  printf 'Moved conflicting legacy launcher aside: %s\n' "$moved_desktop"
fi

cmake --install "$root/build" --prefix "$prefix"
mkdir -p -- "$(dirname -- "$manifest")"
printf '%s\n' "${targets[@]}" > "$manifest"
install_hyprland_rule
install_theme_hook "$hook_destination"

if render_launcher_icon \
    "$prefix/share/icons/hicolor/scalable/apps/omadrawr.svg"; then
  printf 'Installed rendered Omarchy icon.\n'
else
  printf 'Using the static icon fallback for the launcher.\n'
fi

printf '\nInstalled OmaDrawr.\n'
if $legacy_present; then
  printf 'Legacy executable retained: %s\n' "$legacy_binary"
fi
case ":${PATH:-}:" in
  *":$prefix/bin:"*) ;;
  *) printf 'Add %s to PATH to run it directly.\n' "$prefix/bin" ;;
esac
