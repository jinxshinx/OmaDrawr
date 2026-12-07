# Desktop-entry research and safety

## Omarchy's launcher path

Omarchy 4.6.0-1 obtains application rows from Quickshell's `DesktopEntries`
model through `shell/services/AppLibrary.qml`. The application grid and menu
both use that shared library.

The lookup order is:

```text
$XDG_DATA_HOME/applications
each $XDG_DATA_DIRS/applications
```

The first desktop file for an ID wins. Hidden and no-display entries are
filtered by the launcher. Quickshell watches desktop entries and application
directories, so no external refresh command is required after adding or
replacing a file.

## Names

The effective name is selected from `Name[locale]` using standard desktop
locale fallback and then `Name`. This app shows that effective name, while
rename editing intentionally targets only the base `Name=` key. Localized names
remain untouched.

## Visibility

Omarchy treats `NoDisplay=true` and `Hidden=true` as hidden. This app hides with
`NoDisplay=true` because it leaves the installed entry reversible. Showing a
file that currently has `Hidden=true` also writes `Hidden=false` in the
user-level copy. `Hidden=true` is not used as the normal hide mechanism.

## Precedence and duplicates

A same-ID file in the user application directory normally shadows every
same-ID file in data directories. This app deduplicates by ID, so editing an
entry cannot make it appear twice.

Nested desktop files use the standard ID rule: the relative path with `/`
replaced by `-`. User overrides use the same relative path as the packaged file.

## User-level overrides

A winning file in `$XDG_DATA_HOME/applications` is treated as a user-level
override whenever the same desktop-entry ID also exists in a lower-priority
data directory. The application does not inspect ownership markers or guess
which program created the override.

The original-entry restoration preview shows every safe override that has a
matching original. On confirmation, all affected overrides are backed up
before any are removed.

The grouped recovery set is written to:

```text
${XDG_STATE_HOME:-~/.local/state}/omadrawr/backups/restore-original/<timestamp>/
```

Its `manifest.json` records each previous user path, matching original path,
action, and copied backup file. Copying a recorded backup file back to its
recorded `userPath` restores the previous override.

An entry with no lower-priority original is user-only. It is never deleted by
restoration and is reported as having no original system entry.

OmaDrawr accepts the legacy marker
`X-Omarchy-App-Drawer-Manager-Managed=true` and recovery metadata under
`omarchy-app-drawer-manager/`. Existing state and backup directories are never
deleted by branding migration.

## External overrides

An unmarked user file that shadows a lower-priority packaged file may contain
user customizations or may belong to another desktop tool. It is read-only.

An unmarked user file with no lower-priority copy is a user-only application
entry. It can be changed explicitly, but the manager first stores a complete
original snapshot. Restoration writes those original bytes back to the same
path; it never deletes the application.

## Omarchy drawer eligibility

The manager mirrors Omarchy's actual filters rather than equating file
discovery with visibility:

- the `DesktopEntries` winner and desktop-ID precedence;
- a nonempty displayed name;
- `NoDisplay`;
- `Hidden`;
- Omarchy's `launcher.hides`;
- `OnlyShowIn`;
- `NotShowIn`;
- a missing `Exec` or unresolved `TryExec`.

`cmake-gui` is the reference regression: its desktop file has no direct hide
keys, but Omarchy's `launcher.hides` contains `cmake-gui`, so the manager
reports it as excluded.

## Atomic operations

All desktop and metadata writes use `QSaveFile` with direct-write fallback
disabled. Backups are copied before the replacement. If recovery metadata
cannot be committed after a first write, the original content is restored or a
newly created override is removed.

Symbolic-link overrides are not written through and remain read-only.

## Custom icon assets

Custom PNG, SVG, and Omarchy `.svg.tpl` files are copied into
`$XDG_DATA_HOME/omadrawr/icons/`, outside every Omarchy and
GTK icon theme. For an ordinary PNG or SVG, the user-level desktop entry
receives that absolute path.

Template sources remain separate from their rendered SVG. Rendering uses
`omarchy-theme-set-templates --icons`; `Icon=` points to the rendered SVG.
Applied templates are regenerated from the preserved source after a theme
change, not from the previous rendered output.

Closed-app regeneration runs through one OmaDrawr-owned `theme-set` hook in
`~/.config/omarchy/hooks/theme-set.d/`. Temporary output is renamed over the
existing SVG only after a complete valid render. A failed render leaves the
working icon in place. Installer and uninstaller records make the hook path
reversible, and a non-OmaDrawr file is never overwritten or removed.

For template icons, schema 4 records the managed user desktop file. The hook
changes only the `[Desktop Entry]` `Icon=` line from the rendered absolute path
to a revision-qualified `file://` URL for that same path. The query changes with
the theme palette so Omarchy's image cache reloads; the underlying rendered path
does not. The hook refuses to update an unmarked, symlinked, or subsequently
customized desktop entry.

Custom assets referenced by legacy recovery state remain usable from the old
application-data directory.

Recovery metadata records both the original `Icon=` value and whether the key
was present. Restoring the icon edits only that key, then removes the app-owned
asset if no other recovery state references it.

The application never runs `omarchy-icons-set`, edits an icon set, or changes
the active GTK/native icon selection.

## Application identity artwork

`OmaDrawr.svg.tpl` is the primary in-app, window, application identity, and
launcher artwork. It is rendered by `omarchy-theme-set-templates --icons` into
a private cache so Qt never consumes the `.svg.tpl` file directly. The window
uses that rendered file, and a mirror is published only to OmaDrawr's own user
`hicolor/scalable/apps/omadrawr.svg` path for `Icon=omadrawr`.

The static `OmaDrawr.svg` remains the fallback when native rendering is
unavailable. Neither mechanism edits the selected GTK/Qt icon theme or an
Omarchy native icon set.

## Icons

Icon resolution checks:

1. absolute paths and `file://` URLs;
2. Omarchy's currently rendered native icon directory;
3. the active GTK/XDG icon theme and inheritance chain;
4. all XDG icon roots, including user `hicolor`;
5. XDG pixmaps;
6. compiled-in generic application artwork.

The icon set is only read. No theme or icon configuration is changed.
