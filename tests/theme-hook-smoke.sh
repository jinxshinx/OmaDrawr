#!/usr/bin/env bash

set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
work=$(mktemp -d "${TMPDIR:-/tmp}/omadrawr-theme-hook.XXXXXX")
trap 'rm -rf -- "$work"' EXIT

hash() {
  sha256sum "$1" | cut -d' ' -f1
}

home="$work/home"
data="$home/.local/share"
state="$home/.local/state"
current="$state/omarchy/current"
theme="$current/theme"
entries="$state/omadrawr/entries"
icons="$data/omadrawr/icons"
apps="$data/applications"
launcher_icons="$data/icons/hicolor/scalable/apps"
runtime="$work/runtime"
test_bin="$work/test-bin"
mkdir -p "$theme" "$entries" "$icons" "$apps" "$launcher_icons" "$runtime" "$test_bin"

# Minimal Omarchy CLI and renderer fakes. This exercises OmaDrawr's real hook
# while keeping the test independent of an installed Omarchy system.
export OMADRAWR_TEST_HOOK_FILE="$work/installed-theme-hook"
cat >"$test_bin/omarchy" <<'MOCK'
#!/usr/bin/env bash
set -euo pipefail
[[ ${1:-} == hook ]] || exit 2
case "${2:-}" in
  install)
    [[ ${3:-} == theme-set && -n ${4:-} ]] || exit 2
    printf '%s\n' "$4" >"$OMADRAWR_TEST_HOOK_FILE"
    ;;
  theme-set)
    [[ -s $OMADRAWR_TEST_HOOK_FILE && -n ${3:-} ]] || exit 2
    hook=$(<"$OMADRAWR_TEST_HOOK_FILE")
    if ! "$hook" "$3"; then
      printf 'Hook failed: %s\n' "$hook" >&2
      exit 1
    fi
    ;;
  *) exit 2 ;;
esac
MOCK
cat >"$test_bin/omarchy-theme-set-templates" <<'MOCK'
#!/usr/bin/env bash
set -euo pipefail
[[ ${1:-} == --icons && $# == 4 ]] || exit 2
theme_dir=$2
out_dir=$3
set_dir=$4
accent=$(sed -n 's/^[[:space:]]*accent[[:space:]]*=[[:space:]]*"\([^"]*\)".*/\1/p' "$theme_dir/colors.toml")
[[ -n $accent ]]
mkdir -p "$out_dir"
sed -E "s/\{\{[[:space:]]*[[:alnum:]_]+[[:space:]]*\}\}/$accent/g" \
  "$set_dir/custom.svg.tpl" >"$out_dir/custom.svg"
MOCK
chmod +x "$test_bin/omarchy" "$test_bin/omarchy-theme-set-templates"
PATH="$test_bin:$PATH" HOME="$home" omarchy hook install theme-set \
  "$root/share/90-omadrawr-template-icons" >/dev/null
printf 'test-theme\n' >"$current/theme.name"
printf '11\t11\n' >"$current/icons.revision"
printf '%s\n' \
  'mode = "dark"' \
  'background = "#101010"' \
  'foreground = "#f0f0f0"' \
  'accent = "#3366cc"' \
  >"$theme/colors.toml"

template_one="$icons/alpha-source.svg.tpl"
template_two="$icons/beta-source.svg.tpl"
rendered_one="$icons/alpha-rendered.svg"
rendered_two="$icons/beta-rendered.svg"
regular_svg="$icons/static.svg"
regular_png="$icons/static.png"
printf '%s' '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><path fill="{{ icon_main }}" d="M2 2h28v28H2z"/></svg>' >"$template_one"
printf '%s' '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><circle fill="{{ icon_main }}" cx="16" cy="16" r="14"/></svg>' >"$template_two"
printf '%s' '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><path fill="#123456" d="M0 0h32v32H0z"/></svg>' >"$regular_svg"
printf 'png sentinel\n' >"$regular_png"
regular_svg_hash=$(hash "$regular_svg")
regular_png_hash=$(hash "$regular_png")

alpha_desktop="$apps/alpha.desktop"
beta_desktop="$apps/beta.desktop"
regular_desktop="$apps/regular.desktop"
printf '%s\n' \
  '[Desktop Entry]' \
  'Type=Application' \
  'Name=Alpha' \
  'Exec=true' \
  "Icon=$rendered_one" \
  'X-OmaDrawr-Managed=true' \
  >"$alpha_desktop"
printf '%s\n' \
  '[Desktop Entry]' \
  'Type=Application' \
  'Name=Beta' \
  'Exec=true' \
  "Icon=$rendered_two" \
  'X-OmaDrawr-Managed=true' \
  >"$beta_desktop"
printf '%s\n' \
  '[Desktop Entry]' \
  'Type=Application' \
  'Name=Regular' \
  'Exec=true' \
  "Icon=$regular_svg" \
  'X-OmaDrawr-Managed=true' \
  >"$regular_desktop"
regular_desktop_hash=$(hash "$regular_desktop")

printf '%s\n' \
  "{\"schema\":4,\"id\":\"alpha\",\"customIconTemplatePath\":\"$template_one\",\"customIconPath\":\"$rendered_one\",\"customIconDesktopFile\":\"$alpha_desktop\"}" \
  >"$entries/alpha.json"
printf '%s\n' \
  "{\"schema\":4,\"id\":\"beta\",\"customIconTemplatePath\":\"$template_two\",\"customIconPath\":\"$rendered_two\",\"customIconDesktopFile\":\"$beta_desktop\"}" \
  >"$entries/beta.json"
printf '%s\n' \
  "{\"schema\":4,\"id\":\"regular-svg\",\"customIconPath\":\"$regular_svg\"}" \
  >"$entries/regular-svg.json"
printf '%s\n' \
  "{\"schema\":4,\"id\":\"regular-png\",\"customIconPath\":\"$regular_png\"}" \
  >"$entries/regular-png.json"

run_hook() {
  HOME="$home" \
  XDG_DATA_HOME="$data" \
  XDG_STATE_HOME="$state" \
  XDG_RUNTIME_DIR="$runtime" \
  OMADRAWR_DEFAULT_TEMPLATE="$root/icon/OmaDrawr.svg.tpl" \
  PATH="$test_bin:$PATH" \
    omarchy hook theme-set test-theme
}

run_hook
grep -q '#3366cc' "$rendered_one"
grep -q '#3366cc' "$rendered_two"
grep -q '#3366cc' "$launcher_icons/omadrawr.svg"
! grep -q '{{' "$rendered_one"
! grep -q '{{' "$rendered_two"
! grep -q '{{' "$launcher_icons/omadrawr.svg"
grep -q "^Icon=file://$rendered_one?theme=" "$alpha_desktop"
grep -q "^Icon=file://$rendered_two?theme=" "$beta_desktop"
[[ $(hash "$regular_svg") == "$regular_svg_hash" ]]
[[ $(hash "$regular_png") == "$regular_png_hash" ]]
[[ $(hash "$regular_desktop") == "$regular_desktop_hash" ]]

first_one_size=$(stat -c '%s' "$rendered_one")
first_one_mtime=$(stat -c '%Y' "$rendered_one")
first_desktop_hash=$(hash "$alpha_desktop")
first_revision_inode=$(stat -c '%i' "$current/icons.revision")
sleep 1
run_hook
[[ $(stat -c '%s' "$rendered_one") == "$first_one_size" ]]
[[ $(stat -c '%Y' "$rendered_one") == "$first_one_mtime" ]]
[[ $(hash "$alpha_desktop") == "$first_desktop_hash" ]]
[[ $(stat -c '%i' "$current/icons.revision") == "$first_revision_inode" ]]

printf '%s\n' \
  'mode = "dark"' \
  'background = "#101010"' \
  'foreground = "#f0f0f0"' \
  'accent = "#ff3300"' \
  >"$theme/colors.toml"
run_hook
grep -q '#ff3300' "$rendered_one"
grep -q '#ff3300' "$rendered_two"
grep -q '#ff3300' "$launcher_icons/omadrawr.svg"
grep -q '^Icon=file://.*?theme=' "$alpha_desktop"
grep -q '^Icon=file://.*?theme=' "$beta_desktop"
[[ $(stat -c '%i' "$current/icons.revision") != "$first_revision_inode" ]]

previous_one=$(hash "$rendered_one")
previous_default=$(hash "$launcher_icons/omadrawr.svg")
previous_desktop=$(hash "$alpha_desktop")
fake_bin="$work/fake-bin"
mkdir -p "$fake_bin"
printf '#!/bin/bash\nexit 1\n' >"$fake_bin/omarchy-theme-set-templates"
chmod +x "$fake_bin/omarchy-theme-set-templates"
printf '%s\n' \
  'mode = "dark"' \
  'background = "#101010"' \
  'foreground = "#f0f0f0"' \
  'accent = "#22aa55"' \
  >"$theme/colors.toml"
failure_log="$work/failure.log"
HOME="$home" XDG_DATA_HOME="$data" XDG_STATE_HOME="$state" \
  XDG_RUNTIME_DIR="$runtime" \
  OMADRAWR_DEFAULT_TEMPLATE="$root/icon/OmaDrawr.svg.tpl" \
  PATH="$fake_bin:$test_bin:$PATH" \
  omarchy hook theme-set test-theme >"$failure_log" 2>&1 || true
grep -q 'Hook failed:.*90-omadrawr-template-icons' "$failure_log"
[[ $(hash "$rendered_one") == "$previous_one" ]]
[[ $(hash "$launcher_icons/omadrawr.svg") == "$previous_default" ]]
[[ $(hash "$alpha_desktop") == "$previous_desktop" ]]

find "$icons" "$launcher_icons" -maxdepth 1 -type f -name '*.new.*' \
  -print -quit | grep -q . && {
    echo "Hook left temporary rendered files behind" >&2
    exit 1
  }

printf 'OmaDrawr theme-set hook smoke test: OK\n'
