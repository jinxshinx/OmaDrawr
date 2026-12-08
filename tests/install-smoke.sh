#!/usr/bin/env bash

set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
work=$(mktemp -d "${TMPDIR:-/tmp}/omadrawr-install.XXXXXX")
home="$work/home"
prefix="$work/prefix"
cleanup() {
  if [[ ${OMADRAWR_KEEP_TEST_WORK:-0} == 1 ]]; then
    printf 'Kept installer smoke-test work directory: %s\n' "$work"
  else
    rm -rf -- "$work"
  fi
}
trap cleanup EXIT

mkdir -p "$home/.local/state/omarchy/current/theme" \
  "$home/.local/share/applications" "$home/system/share/applications" \
  "$home/.config/omarchy/hooks/theme-set.d" "$home/.config/hypr"
printf '%s\n' \
  'mode = "dark"' \
  'background = "#101010"' \
  'foreground = "#f0f0f0"' \
  'accent = "#124488"' \
  > "$home/.local/state/omarchy/current/theme/colors.toml"
unrelated_hook="$home/.config/omarchy/hooks/theme-set.d/90-omadrawr-template-icons"
printf '#!/bin/bash\nexit 0\n' > "$unrelated_hook"
chmod 755 "$unrelated_hook"
hyprland_config="$home/.config/hypr/hyprland.lua"
printf '%s\n' \
  '-- User Hyprland configuration sentinel.' \
  '-- Keep this line after install and uninstall.' \
  >"$hyprland_config"

run_installer() {
  HOME="$home" \
  XDG_DATA_HOME="$home/.local/share" \
  XDG_DATA_DIRS="$home/system/share" \
  XDG_STATE_HOME="$home/.local/state" \
    "$root/install.sh" --prefix "$prefix" "$@"
}

verify_installation() {
  local target="$prefix/bin/omadrawr"
  local desktop="$prefix/share/applications/omadrawr.desktop"
  local icon="$prefix/share/icons/hicolor/scalable/apps/omadrawr.svg"
  [[ -x $target ]]
  [[ -f $desktop ]]
  [[ -s $icon ]]
  [[ -f "$prefix/share/omadrawr/theme-set-hook" ]]
  [[ -f "$prefix/share/omadrawr/omadrawr-hyprland.lua" ]]
  cmp -s "$prefix/share/omadrawr/OmaDrawr.svg.tpl" \
    "$root/icon/OmaDrawr.svg.tpl"
  grep -qx 'Name=OmaDrawr' "$desktop"
  grep -qx 'Exec=omadrawr' "$desktop"
  grep -qx 'Icon=omadrawr' "$desktop"
  grep -qx 'StartupWMClass=omadrawr' "$desktop"
  ! grep -q '{{' "$icon"
  ! cmp -s "$icon" "$root/icon/OmaDrawr.svg"
  command -v omarchy-theme-set-templates >/dev/null
  [[ $(grep -l 'Managed by OmaDrawr' \
    "$home/.config/omarchy/hooks/theme-set.d"/* | wc -l) -eq 1 ]]
  cmp -s "$unrelated_hook" <(printf '#!/bin/bash\nexit 0\n')
  grep -Fqx -- '-- BEGIN OmaDrawr native blur' "$hyprland_config"
  grep -Fqx -- 'o.window("^omadrawr$", {' "$hyprland_config"
  grep -Fqx -- '-- END OmaDrawr native blur' "$hyprland_config"
  [[ $(grep -Fxc -- '-- BEGIN OmaDrawr native blur' "$hyprland_config") -eq 1 ]]
  [[ -f "$prefix/state/omadrawr/hyprland-rule-path" ]]
}

initial_hyprland_hash=$(sha256sum "$hyprland_config" | cut -d' ' -f1)
run_installer --check >"$work/check.log"
grep -q '^Dependencies: OK$' "$work/check.log"
grep -q '^Build check: OK$' "$work/check.log"
[[ ! -e $prefix/bin/omadrawr ]]
[[ $(sha256sum "$hyprland_config" | cut -d' ' -f1) == "$initial_hyprland_hash" ]]

run_installer --dry-run >/dev/null
[[ $(sha256sum "$hyprland_config" | cut -d' ' -f1) == "$initial_hyprland_hash" ]]
run_installer >/dev/null
verify_installation

target="$prefix/bin/omadrawr"
icon="$prefix/share/icons/hicolor/scalable/apps/omadrawr.svg"
printf '%s\n' \
  '[Desktop Entry]' \
  'Type=Application' \
  'Name=Install Smoke Test' \
  'Exec=true' \
  'Icon=application-x-executable' \
  'Categories=Utility;' \
  > "$home/system/share/applications/install-smoke.desktop"

HOME="$home" \
XDG_DATA_HOME="$prefix/share" \
XDG_DATA_DIRS="$home/system/share" \
XDG_STATE_HOME="$home/.local/state" \
QT_QPA_PLATFORM=offscreen \
OMARCHY_LOOK_SCREENSHOT="$work/install-smoke.png" \
OMARCHY_LOOK_DELAY_MS=400 \
  "$target" >"$work/run.stdout" 2>"$work/run.stderr"
[[ -s $work/install-smoke.png ]]
[[ -s $prefix/share/icons/hicolor/scalable/apps/omadrawr.svg ]]
! grep -q '{{' "$icon"

run_installer >/dev/null
verify_installation
update_backup_count=$(
  find "$prefix/state/omadrawr/installer-backups" \
    -path '*/current/*' -type f | wc -l
)
[[ $update_backup_count -eq 5 ]]
[[ $(find "$prefix/state/omadrawr/installer-backups" \
  -path '*/hook/*' -type f | wc -l) -eq 1 ]]
[[ $(find "$prefix/state/omadrawr/installer-backups" \
  -path '*/config/hypr/hyprland.lua' -type f | wc -l) -eq 1 ]]

run_installer --uninstall --dry-run >/dev/null
verify_installation
run_installer --uninstall >/dev/null
[[ ! -e $target ]]
[[ ! -e $prefix/share/applications/omadrawr.desktop ]]
[[ ! -e $icon ]]
[[ ! -e $prefix/share/omadrawr/theme-set-hook ]]
[[ ! -e $prefix/share/omadrawr/OmaDrawr.svg.tpl ]]
[[ -f $unrelated_hook ]]
grep -Fqx -- '-- User Hyprland configuration sentinel.' "$hyprland_config"
grep -Fqx -- '-- Keep this line after install and uninstall.' "$hyprland_config"
! grep -Fq -- '-- BEGIN OmaDrawr native blur' "$hyprland_config"
[[ ! -e $prefix/state/omadrawr/hyprland-rule-path ]]
! grep -R -q 'Managed by OmaDrawr' \
  "$home/.config/omarchy/hooks/theme-set.d"

run_installer >/dev/null
verify_installation
run_installer --uninstall >/dev/null

printf 'Fresh, update, uninstall, and reinstall smoke tests: OK\n'

fallback_prefix="$work/static-fallback"
fallback_state="$work/no-omarchy-theme"
mkdir -p "$fallback_state"
HOME="$home" \
XDG_DATA_HOME="$home/.local/share" \
XDG_STATE_HOME="$fallback_state" \
  "$root/install.sh" --prefix "$fallback_prefix" >/dev/null
cmp -s "$fallback_prefix/share/icons/hicolor/scalable/apps/omadrawr.svg" \
  "$root/icon/OmaDrawr.svg"
HOME="$home" \
XDG_DATA_HOME="$home/.local/share" \
XDG_STATE_HOME="$fallback_state" \
  "$root/install.sh" --prefix "$fallback_prefix" --uninstall >/dev/null

printf 'Static icon fallback without a theme palette: OK\n'

modified_prefix="$work/modified-prefix"
modified_home="$work/modified-home"
mkdir -p "$modified_home/.local/state/omarchy/current/theme"
cp -p "$home/.local/state/omarchy/current/theme/colors.toml" \
  "$modified_home/.local/state/omarchy/current/theme/colors.toml"
run_modified_installer() {
  HOME="$modified_home" \
  XDG_DATA_HOME="$modified_home/.local/share" \
  XDG_STATE_HOME="$modified_home/.local/state" \
    "$root/install.sh" --prefix "$modified_prefix" "$@"
}
run_modified_installer >/dev/null
modified_hook=$(grep -R -l 'Managed by OmaDrawr' \
  "$modified_home/.config/omarchy/hooks/theme-set.d" | head -n 1)
printf '\n# User modification\n' >> "$modified_hook"
modified_hash=$(sha256sum "$modified_hook" | cut -d' ' -f1)
run_modified_installer >/dev/null
[[ -f $modified_hook ]]
[[ $(sha256sum "$modified_hook" | cut -d' ' -f1) == "$modified_hash" ]]
[[ $(grep -R -l 'Managed by OmaDrawr' \
  "$modified_home/.config/omarchy/hooks/theme-set.d" | wc -l) -eq 2 ]]
run_modified_installer --uninstall >/dev/null
[[ -f $modified_hook ]]
[[ $(sha256sum "$modified_hook" | cut -d' ' -f1) == "$modified_hash" ]]

printf 'Modified user hook protection: OK\n'

legacy_prefix="$work/legacy"
legacy_home="$work/legacy-home"
mkdir -p "$legacy_home/.local/state/omarchy/current/theme"
cp -p "$home/.local/state/omarchy/current/theme/colors.toml" \
  "$legacy_home/.local/state/omarchy/current/theme/colors.toml"
legacy_bin="$legacy_prefix/bin/omarchy-app-drawer-manager"
legacy_desktop="$legacy_prefix/share/applications/omarchy-app-drawer-manager.desktop"
legacy_icon="$legacy_prefix/share/icons/hicolor/scalable/apps/omarchy-app-drawer-manager.svg"
legacy_state="$legacy_prefix/state/omarchy-app-drawer-manager/entries/alpha.json"
legacy_backup="$legacy_prefix/state/omarchy-app-drawer-manager/backups/alpha/old.desktop"
mkdir -p "$(dirname "$legacy_bin")" "$(dirname "$legacy_desktop")" \
  "$(dirname "$legacy_icon")" "$(dirname "$legacy_state")" \
  "$(dirname "$legacy_backup")"
printf 'legacy executable\n' > "$legacy_bin"
printf '[Desktop Entry]\nName=Legacy OmaDrawr\nExec=omarchy-app-drawer-manager\n' \
  > "$legacy_desktop"
printf '<svg xmlns="http://www.w3.org/2000/svg"/>\n' > "$legacy_icon"
printf '{"schema":2,"id":"alpha"}\n' > "$legacy_state"
printf 'legacy backup\n' > "$legacy_backup"
legacy_bin_hash=$(sha256sum "$legacy_bin")
legacy_state_hash=$(sha256sum "$legacy_state")
legacy_backup_hash=$(sha256sum "$legacy_backup")

run_legacy_installer() {
  HOME="$legacy_home" \
  XDG_DATA_HOME="$legacy_home/.local/share" \
  XDG_STATE_HOME="$legacy_home/.local/state" \
    "$root/install.sh" --prefix "$legacy_prefix" "$@"
}

run_legacy_installer >/dev/null
[[ -x "$legacy_prefix/bin/omadrawr" ]]
[[ -f "$legacy_prefix/share/applications/omadrawr.desktop" ]]
[[ -f $legacy_bin ]]
[[ ! -e $legacy_desktop ]]
[[ -f "$legacy_desktop.omadrawr-legacy" ]]
[[ $(find "$legacy_prefix/share/applications" -maxdepth 1 \
  -type f -name '*.desktop' | wc -l) -eq 1 ]]
[[ $legacy_bin_hash == "$(sha256sum "$legacy_bin")" ]]
[[ $legacy_state_hash == "$(sha256sum "$legacy_state")" ]]
[[ $legacy_backup_hash == "$(sha256sum "$legacy_backup")" ]]

run_legacy_installer >/dev/null
run_legacy_installer --uninstall >/dev/null
[[ -f $legacy_desktop ]]
[[ ! -e "$legacy_desktop.omadrawr-legacy" ]]
[[ -f $legacy_bin ]]
[[ -f $legacy_state ]]
[[ -f $legacy_backup ]]
[[ $legacy_bin_hash == "$(sha256sum "$legacy_bin")" ]]

printf 'Legacy launcher reconciliation and recovery preservation: OK\n'

binary_only_prefix="$work/binary-only"
mkdir -p "$binary_only_prefix/bin"
printf 'legacy executable only\n' \
  > "$binary_only_prefix/bin/omarchy-app-drawer-manager"
binary_hash=$(sha256sum "$binary_only_prefix/bin/omarchy-app-drawer-manager")
run_binary_only_installer() {
  HOME="$home" \
  XDG_DATA_HOME="$home/.local/share" \
  XDG_STATE_HOME="$home/.local/state" \
    "$root/install.sh" --prefix "$binary_only_prefix" "$@"
}
run_binary_only_installer >/dev/null
[[ -x "$binary_only_prefix/bin/omadrawr" ]]
[[ $binary_hash == \
  "$(sha256sum "$binary_only_prefix/bin/omarchy-app-drawer-manager")" ]]
run_binary_only_installer --uninstall >/dev/null

printf 'Legacy executable-only installation: OK\n'

dependency_home="$work/dependency-home"
dependency_prefix="$work/dependency-prefix"
dependency_bin="$work/dependency-bin"
dependency_state="$work/dependency-pacman-state"
no_pacman_bin="$work/no-pacman-bin"
uninstall_bin="$work/uninstall-bin"
mkdir -p \
  "$dependency_home/.local/state/omarchy/current/theme" \
  "$dependency_home/.local/share/applications" \
  "$dependency_home/.config/omarchy/hooks/theme-set.d" \
  "$dependency_bin" "$no_pacman_bin" "$uninstall_bin"
printf '%s\n' \
  'mode = "dark"' \
  'background = "#101010"' \
  'foreground = "#f0f0f0"' \
  'accent = "#124488"' \
  >"$dependency_home/.local/state/omarchy/current/theme/colors.toml"
printf '%s\n' \
  cmake gcc make qt6-base qt6-declarative qt6-svg qt6-wayland \
  omarchy python glib2 gawk bash findutils grep sed util-linux coreutils \
  hyprland \
  >"$dependency_state"

cat >"$dependency_bin/pacman" <<'MOCK'
#!/bin/bash
set -euo pipefail
state=${OMADRAWR_TEST_PACMAN_STATE:?}
case "${1:-}" in
  -Qq)
    [[ -n ${2:-} ]] || exit 2
    grep -Fxq -- "$2" "$state"
    ;;
  -S)
    shift
    packages=()
    for argument in "$@"; do
      case "$argument" in
        --*) ;;
        *) packages+=("$argument") ;;
      esac
    done
    (( ${#packages[@]} > 0 )) || exit 2
    printf 'Installing fake Arch packages: %s\n' "${packages[*]}"
    for package in "${packages[@]}"; do
      grep -Fxq -- "$package" "$state" ||
        printf '%s\n' "$package" >>"$state"
      sort -u -o "$state" "$state"
      if [[ $package == jq && ! -e $(dirname "$0")/jq ]]; then
        ln -s /usr/bin/jq "$(dirname "$0")/jq"
      fi
    done
    ;;
  *)
    exit 2
    ;;
esac
MOCK
cat >"$dependency_bin/sudo" <<'MOCK'
#!/bin/bash
set -euo pipefail
if [[ -n ${OMADRAWR_TEST_SUDO_DENY:-} ]]; then
  echo "fake sudo: permission denied" >&2
  exit 1
fi
[[ ${1:-} == pacman ]] || exit 2
shift
exec "$(dirname "$0")/pacman" "$@"
MOCK
chmod 755 "$dependency_bin/pacman" "$dependency_bin/sudo"

# Build a controlled PATH that behaves like a complete Arch installation
# except for jq. This lets the smoke tests exercise dependency detection
# without consulting or changing the host package database.
populate_test_path() {
  local destination=$1
  local directory source name blocked
  shift

  for directory in /usr/bin /usr/local/bin; do
    [[ -d $directory ]] || continue
    for source in "$directory"/*; do
      name=${source##*/}
      for blocked in "$@"; do
        [[ $name == "$blocked" ]] && continue 2
      done
      if [[ ! -e $destination/$name && ! -L $destination/$name ]]; then
        ln -s "$source" "$destination/$name"
      fi
    done
  done
}

populate_test_path "$dependency_bin" jq pacman sudo
populate_test_path "$no_pacman_bin" jq pacman sudo
populate_test_path "$uninstall_bin" c++ cmake jq make pacman sudo

run_dependency_installer() {
  HOME="$dependency_home" \
  XDG_CONFIG_HOME="$dependency_home/.config" \
  XDG_DATA_HOME="$dependency_home/.local/share" \
  XDG_STATE_HOME="$dependency_home/.local/state" \
  OMADRAWR_TEST_PACMAN_STATE="$dependency_state" \
  PATH="$dependency_bin" \
    "$root/install.sh" --prefix "$dependency_prefix" "$@"
}

dependency_state_hash=$(sha256sum "$dependency_state" | cut -d' ' -f1)

set +e
printf 'n\n' | run_dependency_installer \
  >"$work/dependency-declined.log" 2>&1
declined_status=$?
set -e
[[ $declined_status -ne 0 ]]
grep -q 'Missing build/runtime dependencies:' \
  "$work/dependency-declined.log"
grep -q 'jq - JSON parser used by the theme hook' \
  "$work/dependency-declined.log"
grep -q 'dependency installation declined; no packages were installed' \
  "$work/dependency-declined.log"
[[ ! -e $dependency_prefix/bin/omadrawr ]]
[[ ! -e $dependency_bin/jq ]]

run_dependency_installer --dry-run >"$work/dependency-dry-run.log"
grep -q 'Would install missing Arch Linux packages with:' \
  "$work/dependency-dry-run.log"
grep -q 'sudo pacman -S --needed jq' \
  "$work/dependency-dry-run.log"
grep -q 'After those dependencies are installed, the installer would:' \
  "$work/dependency-dry-run.log"
[[ ! -e $dependency_prefix/bin/omadrawr ]]
[[ ! -e $dependency_bin/jq ]]

run_dependency_installer --check --dry-run \
  >"$work/dependency-check-dry-run.log"
grep -q 'Would install missing Arch Linux packages with:' \
  "$work/dependency-check-dry-run.log"
grep -q 'Dry run: build check skipped because dependencies are missing' \
  "$work/dependency-check-dry-run.log"
[[ ! -e $dependency_prefix/bin/omadrawr ]]
[[ ! -e $dependency_bin/jq ]]
[[ $(sha256sum "$dependency_state" | cut -d' ' -f1) == "$dependency_state_hash" ]]

set +e
printf 'y\n' | OMADRAWR_TEST_SUDO_DENY=1 \
  run_dependency_installer >"$work/dependency-sudo-denied.log" 2>&1
sudo_denied_status=$?
set -e
[[ $sudo_denied_status -ne 0 ]]
grep -q 'pacman could not install the missing packages' \
  "$work/dependency-sudo-denied.log"
[[ ! -e $dependency_prefix/bin/omadrawr ]]
[[ ! -e $dependency_bin/jq ]]

set +e
no_pacman_status=0
HOME="$dependency_home" \
XDG_CONFIG_HOME="$dependency_home/.config" \
XDG_DATA_HOME="$dependency_home/.local/share" \
XDG_STATE_HOME="$dependency_home/.local/state" \
PATH="$no_pacman_bin" \
  "$root/install.sh" --prefix "$dependency_prefix" --dry-run \
  >"$work/dependency-no-pacman.log" 2>&1 || no_pacman_status=$?
set -e
[[ $no_pacman_status -ne 0 ]]
grep -q 'Arch Linux was detected, but pacman is unavailable' \
  "$work/dependency-no-pacman.log"
grep -q '^On Arch Linux these are provided by:' \
  "$work/dependency-no-pacman.log"
[[ ! -e $dependency_prefix/bin/omadrawr ]]

printf 'y\n' | run_dependency_installer \
  >"$work/dependency-installed.log" 2>&1
grep -q 'Installing missing Arch Linux packages:' \
  "$work/dependency-installed.log"
grep -q 'Installing fake Arch packages: jq' \
  "$work/dependency-installed.log"
grep -q '^Dependencies installed.$' \
  "$work/dependency-installed.log"
[[ -x $dependency_prefix/bin/omadrawr ]]
[[ -x $dependency_bin/jq ]]

HOME="$dependency_home" \
XDG_CONFIG_HOME="$dependency_home/.config" \
XDG_DATA_HOME="$dependency_home/.local/share" \
XDG_STATE_HOME="$dependency_home/.local/state" \
PATH="$uninstall_bin" \
  "$root/install.sh" --prefix "$dependency_prefix" \
  --uninstall --dry-run >"$work/dependency-uninstall-dry-run.log"
grep -q '^Would back up and remove:$' \
  "$work/dependency-uninstall-dry-run.log"
[[ -x $dependency_prefix/bin/omadrawr ]]

HOME="$dependency_home" \
XDG_CONFIG_HOME="$dependency_home/.config" \
XDG_DATA_HOME="$dependency_home/.local/share" \
XDG_STATE_HOME="$dependency_home/.local/state" \
PATH="$uninstall_bin" \
  "$root/install.sh" --prefix "$dependency_prefix" --uninstall >/dev/null
[[ ! -e $dependency_prefix/bin/omadrawr ]]
[[ ! -e $dependency_home/.config/omarchy/hooks/theme-set.d/90-omadrawr-template-icons ]]

printf 'Dependency detection, confirmation, dry-run, and uninstall isolation: OK\n'
