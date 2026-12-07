# AGENTS.md

## Project purpose

OmaDrawr is a focused Qt 6 application for:

1. Find installed applications.
2. Rename an application's displayed name in the Omarchy app drawer.
3. Hide or show an application entry without installing or removing it, while
   reporting its actual Omarchy drawer eligibility.
4. Safely restore any user-level override to its matching lower-priority
   original entry after a preview, confirmation, and grouped backup.
5. Optionally assign one PNG, SVG, or Omarchy `.svg.tpl` icon to one
   application without creating an icon pack or changing the active Omarchy
   icon set.

Do not expand it into package management, desktop settings, theme management,
icon editing, startup management, application launching, or a general desktop
administrator.

## Supported environment

- Omarchy 4.6.0-1
- Wayland and Hyprland
- XDG desktop entries from `$XDG_DATA_HOME/applications` and
  `$XDG_DATA_DIRS/applications`
- GTK/XDG icon themes selected through
  `org.gnome.desktop.interface icon-theme`

Only claim compatibility with another Omarchy version after testing its actual
launcher parser, rendering, icon theme behavior, and desktop-entry precedence.

## Data ownership

The application writes only user-level desktop files under:

```text
$XDG_DATA_HOME/applications/
```

It must never write below `/usr/share/applications/`,
`/usr/local/share/applications/`, Flatpak exports, or another package-owned
directory.

A desktop file becomes eligible for modification only when it carries:

```ini
X-OmaDrawr-Managed=true
```

The legacy marker `X-Omarchy-App-Drawer-Manager-Managed=true` and legacy state
under `$XDG_STATE_HOME/omarchy-app-drawer-manager/` must remain readable. The
next write converts the marker and stores recovery metadata under OmaDrawr
without deleting legacy state or backups.

and has matching recovery metadata in:

```text
$XDG_STATE_HOME/omadrawr/entries/
```

External and manually created user overrides are read-only for ordinary rename
and visibility operations. They may be removed only by original-entry
restoration after its preview has been shown and the user confirms it.

Original-entry restoration must:

- compare the winning user file with the same-ID lower-priority file;
- back up every affected user override before deleting anything;
- write a grouped recovery manifest;
- remove only regular user overrides with a verified matching non-user entry;
- never remove a user-only launcher;
- roll back removed files where possible if a later removal fails;
- rescan and deduplicate by desktop ID afterward.

Never infer restoration eligibility from a third-party ownership marker.

A desktop entry that exists only in the user application directory and shadows
no package entry may be edited explicitly. This is still a destructive edit of
the only copy, so it requires a pre-write backup, an immutable saved original
snapshot, and restoration by writing the original bytes back in place. Do not
delete user-only entries during restore.

## Custom icon rules

- Use `org.freedesktop.portal.FileChooser` for PNG, SVG, and `.svg.tpl`
  selection. Do not use Qt's non-native file dialogs.
- Preview the staged image and require an explicit **Apply icon** action.
- Detect `.svg.tpl` by the complete suffix. Preserve the template source and
  render it through `omarchy-theme-set-templates`; never pass the rendered SVG
  back as a template source.
- Rerender applied templates from the preserved source on theme changes and
  when a theme changes during preview.
- Install the closed-app regeneration path through Omarchy's supported
  `omarchy hook install theme-set` mechanism. Never edit Omarchy core files or
  overwrite an unrelated hook with the same name.
- The theme-set hook must read OmaDrawr's schema-3 and schema-4 recovery state,
  regenerate registered `.svg.tpl` sources, and atomically replace their
  rendered SVGs. It must skip PNG/SVG-only state and unchanged theme palettes.
- Schema-4 template state records the managed desktop file. The hook updates
  only that file's `Icon=` to a file URL containing the same rendered path and
  the current theme hash, then refreshes `icons.revision` after successful
  writes so Omarchy reloads cached icon URLs.
- The same hook renders the installed OmaDrawr default template to the named
  `hicolor/scalable/apps/omadrawr.svg` launcher icon. It must work while
  OmaDrawr is closed.
- Copy accepted artwork into
  `$XDG_DATA_HOME/omadrawr/icons/`; never write into
  `/usr/share/icons`, Omarchy icon sets, or GTK icon themes.
- Change only `Icon=` in the user-level desktop entry.
- Store the exact original `Icon=` presence and value in recovery metadata.
- Restore the exact prior icon while preserving name, visibility, commands,
  categories, MIME associations, and unrelated keys.
- If the original had no `Icon=` key, remove the key instead of writing an empty
  value.
- Delete app-owned custom assets only when no recovery state references them.
- Custom artwork must not call, modify, or depend on `omarchy-icons-set`.

## Desktop-entry rules

- Discover the winning desktop file by desktop ID in XDG precedence order.
- Deduplicate by desktop ID; do not create a second visible row for one ID.
- Match Omarchy's visibility filters: `NoDisplay`, `Hidden`, the current
  `launcher.hides` file, `OnlyShowIn`, and `NotShowIn`.
- Report three distinct states: `visible`, `hidden`, and `excluded`.
- Do not assume a discovered desktop entry is visible.
- Disable a visibility toggle when an Omarchy-level exclusion would remain
  after `NoDisplay` changes.
- Keep the application ListView independently scrollable with a native
  vertical `ScrollBar`; preserve wheel, touchpad, and drag behavior.
- Render transient status/error banners as non-layout overlays. Use one
  four-second timer, restart it when a new message arrives, and stop it on
  manual or timed dismissal.
- Ignore non-application entries.
- Tolerate malformed entries without crashing; keep them read-only.
- Rename only the unlocalized `Name=` key.
- Preserve `Name[locale]`, `Exec`, `TryExec`, `Categories`, `MimeType`,
  `Actions`, comments, custom keys, action groups, and unrelated metadata.
- Hide with `NoDisplay=true`; show with `NoDisplay=false`, clearing
  `Hidden=false` only when the current file has `Hidden=true`.
- Never use `Hidden=true` as the normal hide mechanism.
- Never claim that changing `Name=` changes a localized name for every locale.
- A restoration operation may remove only a regular override inside the user
  application directory that this app created.

## File safety

- Never follow or write through a symbolic-link override.
- Back up the packaged source before the first managed write.
- Back up the existing managed override before every later write.
- Backups are timestamped and never overwritten.
- Use `QSaveFile` with `setDirectWriteFallback(false)`.
- Write recovery metadata after the desktop entry and roll back a newly created
  entry if metadata cannot be committed.
- A read-only directory, full disk, or interrupted write must leave the
  packaged desktop file unchanged.
- Original package-owned desktop files must remain byte-for-byte unchanged.

## Icon rules

- `icon/OmaDrawr.svg.tpl` is the primary in-app, window, application identity,
  and desktop-launcher artwork and must remain byte-for-byte unchanged.
- `icon/OmaDrawr.svg` is the fixed fallback and must remain byte-for-byte
  unchanged.
- Render the template through
  `omarchy-theme-set-templates --icons` into a private app cache. Never assume
  Qt can consume `.svg.tpl` directly.
- Update the application window and desktop launcher from the rendered cache.
  Publish only OmaDrawr's own user `hicolor/scalable/apps/omadrawr.svg`; never
  edit an active GTK/Qt icon theme or an Omarchy native icon set.
- Pick up a theme changed while the app was closed on the next launch; do not
  add a background daemon or modify Omarchy theme hooks.
- If native rendering is unavailable, use the static fallback.
- Never install the branded template into an Omarchy icon set.

Resolve icons from the desktop entry's `Icon=` field:

- absolute or `file://` image paths;
- Omarchy's currently rendered native icon set;
- theme names through the active GTK/XDG icon theme;
- inherited icon themes;
- `hicolor` and XDG pixmap fallbacks;
- compiled-in generic executable artwork when nothing resolves.

Do not hard-code Flat-Remix, Zeldacraft, Nord Zelda, an icon directory, or an
individual application icon. Never modify the selected theme or icon set.

## Omarchy integration

- Follow Omarchy's theme through the shared `Theme` object.
- Follow the selected language through the shared `Translator`.
- Refresh external desktop entries when the window becomes active.
- Watch icon theme and Omarchy icon revision changes instead of polling.
- Rely on Quickshell's desktop-entry watcher to refresh the real app drawer;
  there is no separate launcher refresh command.
- Do not edit shell, Hyprland, GTK, Qt, third-party tool, theme, hook, or
  icon-set configuration.

## Installation reconciliation

- The executable, package/CMake identity, desktop ID, window app ID, and icon
  name are `omadrawr`.
- Do not delete `omarchy-app-drawer-manager` during migration.
- `install.sh` must work without flags for fresh installation and routine
  updates.
- If the old launcher conflicts with the new desktop ID, back it up and move it
  aside automatically to avoid a duplicate drawer row.
- Uninstalling OmaDrawr restores the moved legacy launcher.
- Installation records the exact theme-set hook path. Uninstall removes only
  that regular, non-symbolic-link file when it still carries OmaDrawr's marker.
- Legacy per-entry state, custom assets, backups, and recovery manifests must
  remain accessible.

## Testing

Run:

```bash
bin/test
tests/install-smoke.sh
/usr/lib/qt6/bin/qmllint --unqualified disable src/*.qml
```

The only accepted `qmllint` warning is:

```text
Member "layoutDirection" not found on type "QQmlApplication"
```

Every bug fix needs a synthetic regression fixture. Tests must cover:

- discovery, precedence, and duplicate IDs;
- searches by displayed name, original name, and desktop filename;
- rename and restore;
- hide and show;
- preservation of commands, categories, MIME types, actions, custom keys, and
  localized names;
- creator-independent user overrides and confirmed original-entry restoration;
- matching-system restoration, user-only retention, grouped backups, and
  duplicate prevention;
- `NoDisplay`, `Hidden`, `OnlyShowIn`, `NotShowIn`, `launcher.hides`, missing
  launchers, and desktop-ID precedence;
- custom SVG/PNG apply and restore, restart persistence, invalid artwork,
  staged cancellation, exact missing-icon restoration, asset cleanup, and
  restored theme resolution;
- `.svg.tpl` detection, native rendering and preview, template-source
  preservation, theme-change regeneration, and render-failure safety;
- OmaDrawr identity, static fallback packaging, native template rendering, and
  legacy-state/launcher migration;
- absolute, themed, inherited, and missing icons;
- source-file hashes;
- backups and recovery;
- malformed files and failed writes.

Never use a real user's desktop entry as a write target in automated tests.

## Licensing

No project license has been selected. Do not add `LICENSE`, license metadata,
or an SPDX declaration until the maintainer explicitly chooses one.

Qt application templates adapted from Omarchy are attributed in
`THIRD_PARTY_NOTICES.md`; those third-party notices do not choose a license for
the application's original code.
