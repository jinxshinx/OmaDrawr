# Architecture

## Discovery

`Backend` scans application directories in XDG precedence order:

```text
$XDG_DATA_HOME/applications
$XDG_DATA_DIRS/*/applications
```

It walks subdirectories because desktop-file IDs include the relative path with
slashes replaced by hyphens. The first file for an ID wins, and later copies are
kept only for original-name comparison. Non-application entries are ignored.

## Desktop parser

`desktopentry.cpp` parses only `[Desktop Entry]`, preserving the full original
text and extracting fields without normalizing unrelated lines. It supports
desktop-string escapes and locale fallback from
`Name[lang_COUNTRY@MODIFIER]` through `Name[lang_COUNTRY]`, `Name[lang]`, and
`Name`.

Writers replace only the requested key and retain action groups, comments,
localized fields, commands, MIME types, categories, and custom keys.

## Ownership

The app owns only regular user override files carrying
`X-OmaDrawr-Managed=true` with matching JSON recovery data.

The legacy marker and state directory from Omarchy App Drawer Manager are
accepted as compatible inputs. A later managed write moves metadata forward to
the OmaDrawr state root without deleting the legacy copy.

Any winning user-level file that shadows a lower-priority same-ID desktop file
is an override. Ordinary rename and visibility edits do not touch it. Bulk
original-entry restoration first backs up every safe affected override, writes
a grouped manifest, then removes those overrides. User-only files remain
untouched and are reported as having no original system entry.

Restoration does not inspect or depend on third-party ownership markers.

An unmarked file that is the only copy in the user directory is treated as a
user-owned application entry, not an override. Its first edit stores a backup
and uses that backup as an immutable original snapshot. Restoration writes the
snapshot back to the same path instead of deleting the application.

## Mutations

The first mutation:

1. reads the winning packaged or user-only entry;
2. backs it up;
3. writes a user copy with the requested change and manager marker;
4. writes recovery metadata;
5. rolls back the new copy if metadata cannot be committed.

Later mutations back up the managed override first, then atomically replace it.
For a package-backed override, restoration removes only the managed regular
file and its matching metadata. For a user-only entry, restoration atomically
writes the saved original content back to the same path.

## Icons

`IconResolver` searches icon roots derived from XDG directories. It follows the
active theme's `Inherits=` chain and caches file candidates by basename.
Absolute paths are used directly. The generic executable icon is the final
fallback.

The active theme comes from `gsettings get org.gnome.desktop.interface
icon-theme`. The dconf file and Omarchy's `icons.revision` file are watched so
icons refresh without polling.

### Custom application icons

`IconChooser` calls `org.freedesktop.portal.FileChooser.OpenFile`
asynchronously. The selected file is validated as a readable PNG, SVG, or
Omarchy `.svg.tpl` template up to 16 MB and copied byte-for-byte into the
application's own data directory:

```text
$XDG_DATA_HOME/omadrawr/icons/
```

Custom assets referenced by legacy state under
`$XDG_DATA_HOME/omarchy-app-drawer-manager/icons/` remain readable and are
eligible for safe cleanup after restoration.

Applying an icon changes only the user-level desktop entry's `Icon=` field to
that absolute path. Recovery state records whether the original `Icon=` key
existed and its exact value.

For `.svg.tpl` input, the private source and rendered output have separate
paths. The template is rendered with
`omarchy-theme-set-templates --icons` and the preview is shown only after the
renderer returns a valid SVG. Recovery state records both paths. Applied
templates are rerendered from the source when `Theme` emits `changed`; the
rendered file is never reused as template input.

Omarchy 4.6.0-1 calls `omarchy-hook theme-set "$THEME_NAME"` after it has
swapped the staged theme into `~/.local/state/omarchy/current/theme` and after
its built-in retints. OmaDrawr installs one hook through the supported
`omarchy hook install theme-set` command. The hook scans schema-3 recovery
files, renders each registered template against the now-current theme, and
renames each completed SVG beside its previous output. This path works without
OmaDrawr running and does not need a watcher, daemon, or polling timer.

The hook records the theme slug and `colors.toml` hash after a successful pass,
so reapplying an unchanged palette is a no-op. A render failure leaves the
working output and omits the success stamp. Installer collision handling picks
the next free namespaced `90`–`99` hook filename instead of overwriting another
user's hook.

Schema 4 records the exact managed desktop file for template icons. After
rendering, the hook changes only that file's `Icon=` to a `file://` URL for the
same rendered path with a theme-hash query. Omarchy's app library keeps absolute
paths unchanged across switches, so this query is required to make Qt reload
the image. The hook also renders the installed default template to
`hicolor/scalable/apps/omadrawr.svg`; `Icon=omadrawr` then follows the normal
named-icon path. One atomic rewrite of `icons.revision` at the end increments
the shell's icon revision after all files are complete.

Restoring the icon writes that original value, or removes the key when it was
absent, without changing name or visibility. A custom asset is deleted only
after no entry recovery state references it. The active Omarchy native icon
set, GTK icon theme, and `omarchy-icons-set` state are never modified.

### Brand identity

The supplied `icon/OmaDrawr.svg.tpl` is compiled into the executable and
rendered through Omarchy's native icon-template renderer into a private app
cache. `BrandIcon` re-renders it when the active theme changes, updates the
application window icon from that cache, and publishes a mirror only to
OmaDrawr's user `hicolor/scalable/apps/omadrawr.svg` path. That lets the desktop
entry's `Icon=omadrawr` resolve the rendered artwork without altering an active
icon theme or Omarchy's native icon set. A theme changed while OmaDrawr is
closed is rendered at the next launch.

`share/omadrawr.svg` is a byte-for-byte copy of `icon/OmaDrawr.svg`. Installation
initially places it at the launcher icon path; the installer replaces it with
the current theme's rendered template when possible. The compiled-in and
packaged static SVG remain fallbacks.

## Drawer visibility

Eligibility mirrors Omarchy 4.6.0-1's `AppLibrary` and `desktop-entries.sh`:

1. Quickshell's winner for each desktop ID;
2. valid application data with a displayed name;
3. no `NoDisplay=true` or `Hidden=true`;
4. ID absent from `${OMARCHY_PATH}/default/omarchy/launcher.hides`;
5. `OnlyShowIn` matches a current desktop name;
6. `NotShowIn` does not match a current desktop name;
7. an executable command and a resolvable `TryExec`, when specified.

The manager exposes `visible`, `hidden`, and `excluded` states with a specific
detail string. File discovery alone is never treated as drawer visibility.

## UI

The QML window is a two-pane interface:

- search and application list on the left;
- selected application status and actions on the right.

The application `ListView` owns a native vertical `ScrollBar` and scrolls
independently from the details `ScrollView`.

Status and error banners are absolutely positioned overlay rectangles, not
layout children. A single four-second timer restarts whenever backend messages
change and stops when the banner is closed or cleared.

QML contains no file-writing logic. Every mutation goes through the C++ backend
and its safety checks.
