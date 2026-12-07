#!/usr/bin/env bash

set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
work=$(mktemp -d "${TMPDIR:-/tmp}/omadrawr-install.XXXXXX")
home="$work/home"
prefix="$work/prefix"
trap 'rm -rf -- "$work"' EXIT

mkdir -p "$home/.local/state/omarchy/current/theme" \
  "$home/.local/share/applications" "$home/system/share/applications" \
  "$home/.config/omarchy/hooks/theme-set.d"
printf '%s\n' \
  'mode = "dark"' \
  'background = "#101010"' \
  'foreground = "#f0f0f0"' \
  'accent = "#124488"' \
  > "$home/.local/state/omarchy/current/theme/colors.toml"
unrelated_hook="$home/.config/omarchy/hooks/theme-set.d/90-omadrawr-template-icons"
printf '#!/bin/bash\nexit 0\n' > "$unrelated_hook"
chmod 755 "$unrelated_hook"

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
}

run_installer --dry-run >/dev/null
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

run_installer --uninstall --dry-run >/dev/null
run_installer --uninstall >/dev/null
[[ ! -e $target ]]
[[ ! -e $prefix/share/applications/omadrawr.desktop ]]
[[ ! -e $icon ]]
[[ ! -e $prefix/share/omadrawr/theme-set-hook ]]
[[ ! -e $prefix/share/omadrawr/OmaDrawr.svg.tpl ]]
[[ -f $unrelated_hook ]]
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
