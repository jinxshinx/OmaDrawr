# OmaDrawr

![OmaDrawr](docs/screenshots/screenshot-1.png)

A small, focused Qt 6 application for finding applications in the
Omarchy app drawer, changing their displayed names and icons, and hiding
or showing their entries.

It reads real application icons from each desktop entry and resolves
them through the active GTK/XDG icon theme. It does not hard-code any
individual application icon.

More detail on launcher precedence and compatibility is in
[docs/desktop-entry-safety.md](docs/desktop-entry-safety.md).

## Supported environment

-   Omarchy **4.6.0-1**
-   Wayland/Hyprland
-   Qt **6.12.1** (the tested version)
-   An XDG desktop portal providing `org.freedesktop.portal.FileChooser`
-   XDG desktop entries from `$XDG_DATA_HOME/applications` and
    `$XDG_DATA_DIRS/applications`

Older or newer unverified Omarchy releases are not explicitly supported.

## What it does

-   Discovers installed desktop applications using XDG precedence.
-   Shows real application icons, including absolute paths and themed
    names.
-   Searches by displayed name, original name, desktop ID, or filename.
-   Renames the drawer-facing `Name=` without changing `Exec=`,
    `Categories=`, MIME handlers, actions, localized metadata, or
    unrelated keys.
-   Hides and shows entries through `NoDisplay=`.
-   Optionally applies a custom PNG, SVG, or color-adaptive Omarchy
    `.svg.tpl` icon to one application while leaving Omarchy icon sets
    untouched.
-   Reports whether entries are actually visible, hidden, or excluded by
    Omarchy's complete drawer filtering.
-   Reviews and bulk-restores user-level overrides that have matching
    original system entries, with mandatory backups and user-only
    protection.
-   Keeps timestamped backups and provides a one-action restore to the
    packaged entry.

It does not install or remove packages, launch applications, manage icon
packs or themes, change startup items, or configure the desktop.

## Quick installation

Clone the repository and run the installer:

```bash
git clone https://github.com/jinxshinx/OmaDrawr.git
cd OmaDrawr
./install.sh
```

The installer builds and installs OmaDrawr for the current user. The default
installation prefix is `~/.local`.

On Arch Linux, the installer checks for required dependencies and offers to
install missing packages using `pacman`. Package installation requires
`sudo` permission. On systems without `pacman`, install the required
dependencies manually before running the installer.

After installation, OmaDrawr is available from the application launcher. You
can also start it from a terminal with:

```bash
~/.local/bin/omadrawr
```

To preview the installation without making changes:

```bash
./install.sh --dry-run
```

## Development

To build and run OmaDrawr manually:

```bash
bin/build
./build/omadrawr
```

Run the automated suite:

```bash
bin/test
tests/install-smoke.sh
/usr/lib/qt6/bin/qmllint --unqualified disable src/*.qml
```

The default installation prefix is `~/.local`. Use another prefix with:

```bash
./install.sh --prefix "$HOME/.local"
```

The installer backs up any previous copy of the app files, builds the
app, and installs:

``` text
~/.local/bin/omadrawr
~/.local/share/applications/omadrawr.desktop
~/.local/share/icons/hicolor/scalable/apps/omadrawr.svg
~/.local/share/omadrawr/OmaDrawr.svg.tpl
~/.local/share/omadrawr/theme-set-hook
```

It renders the active Omarchy theme's version of `OmaDrawr.svg.tpl` into
that launcher icon. If the native renderer or current theme palette is
unavailable, the packaged static SVG remains as the fallback.

The installer also registers one namespaced script through
`omarchy hook install theme-set`. It normally lives at:

``` text
~/.config/omarchy/hooks/theme-set.d/90-omadrawr-template-icons
```

If that name is already occupied by another hook, the installer selects
the next free `90`--`99` name and records the exact path. Existing hook
files are never overwritten.

It does not alter themes, icon-set choices or existing application
entries.

### Existing Omarchy App Drawer Manager installations

The legacy executable at `~/.local/bin/omarchy-app-drawer-manager` is
not deleted, and no migration flag is needed. Use the normal
installation command:

``` bash
./install.sh
```

If the legacy desktop launcher would create a duplicate drawer entry,
the installer:

1.  backs up the legacy executable, launcher, and icon;
2.  moves the conflicting legacy launcher aside;
3.  installs or updates `omadrawr`;
4.  leaves the legacy executable and all existing entry recovery data
    intact.

Uninstalling OmaDrawr moves the legacy launcher back. Installer backups
are preserved under:

``` text
${XDG_STATE_HOME:-~/.local/state}/omadrawr/installer-backups/
```

Existing per-entry state and recovery backups under
`omarchy-app-drawer-manager/` are read as a legacy fallback. New writes
use the OmaDrawr state directory while leaving the legacy files
untouched.

## Application identity icons

-   `icon/OmaDrawr.svg.tpl` is the primary window, application identity,
    in-app, and desktop-launcher artwork.
-   `icon/OmaDrawr.svg` is the unchanged static fallback for
    environments where Omarchy's renderer or theme palette is
    unavailable.

The template is rendered through Omarchy's native
`omarchy-theme-set-templates --icons` command into a private application
cache. The application publishes a mirror only to its own user `hicolor`
application icon path so `Icon=omadrawr` resolves the themed artwork. It
is re-rendered when the active theme changes while OmaDrawr is running,
or at its next launch after a theme change. The active icon set,
`omarchy-icons-set`, GTK theme, and theme configuration are not changed.

## Rename an application

1.  Find the application with the search field.
2.  Edit **Displayed name**.
3.  Select **Save**.

Only the unlocalized `Name=` key changes. Localized `Name[locale]=` keys
remain untouched, so a locale-specific name can still take precedence
for that locale.

Select **Restore original name** to put the packaged name back. Select
**Restore original entry** to remove a user-level override when a
matching lower-priority original exists.

## Hide or show an application

Select the application and use **Hide from drawer** or **Show in
drawer**. This changes `NoDisplay=` on a user-level copy:

``` ini
NoDisplay=true
```

The packaged entry and executable remain intact. A hidden application
can be found in this manager and shown again.

Visibility matches Omarchy 4.6.0-1:

-   **Visible**: eligible for Omarchy's application drawer.
-   **Hidden**: excluded by `NoDisplay=true` or `Hidden=true`.
-   **Excluded**: omitted by Omarchy's `launcher.hides`, desktop-session
    `OnlyShowIn`/`NotShowIn`, malformed data, or an unavailable
    launcher.

The visibility control is disabled when another Omarchy-level filter
would continue to exclude the entry. The detail pane explains the
reason.

For example, `/usr/share/applications/cmake-gui.desktop` has no direct
hide keys, but Omarchy's `launcher.hides` contains `cmake-gui`. The
manager therefore reports CMake as **Excluded**, not **Visible**.

## Backup and recovery

Before the first change, the packaged desktop entry is backed up. Before
every later change, the managed user override is backed up again.

Backups live under:

``` text
${XDG_STATE_HOME:-~/.local/state}/omadrawr/backups/
```

Recovery metadata lives under:

``` text
${XDG_STATE_HOME:-~/.local/state}/omadrawr/entries/
```

Writes use `QSaveFile` with direct-write fallback disabled. A failed or
interrupted write does not truncate the existing entry.

## Custom application icon

Select an application and use **Choose PNG, SVG, or template...** in the
**Application icon** section. The native desktop file chooser is
provided through `org.freedesktop.portal.FileChooser`. PNG, SVG, and
Omarchy `.svg.tpl` templates are supported.

SVG templates are rendered with `omarchy-theme-set-templates --icons`
using the active Omarchy palette. The dialog previews the rendered
result only after successful rendering. A failed render leaves the
application's current icon and desktop entry unchanged.

The original `Icon=` value is stored in the existing recovery metadata
and is never changed in a system-owned desktop file. The copied asset
lives under:

``` text
${XDG_DATA_HOME:-~/.local/share}/omadrawr/icons/
```

This directory is separate from Omarchy and GTK icon sets. Applying a
custom icon therefore does not modify `omarchy-icons-set`, or the active
icon configuration.

For a template, the original `.svg.tpl` source and the rendered `.svg`
are stored separately. The desktop entry uses the rendered SVG. When the
active Omarchy theme changes, the registered `theme-set` hook
regenerates every applied template from its preserved source, whether
OmaDrawr is running or closed. The hook writes through adjacent
temporary files and renames completed SVGs into place, so an application
never sees a partial icon. An unchanged theme and palette are skipped.

It also renders OmaDrawr's own default template directly to the named
`omadrawr` launcher icon. After all renders succeed, the hook refreshes
Omarchy's `icons.revision` signal so the shell reloads
revision-qualified icon URLs. Template-backed desktop entries use a
stable file URL with the rendered file's exact path plus a theme hash,
which busts Qt's image cache without changing the rendered file path.

Use **Restore original icon** to restore the exact prior `Icon=` value.
Name, visibility, commands, categories, MIME associations, and other
keys remain unchanged. If the original entry had no `Icon=` key, the key
is removed again. The custom asset is deleted after restoration when no
recovery state still references it.

Uninstallation removes only the recorded OmaDrawr hook whose ownership
marker matches. Other `theme-set` hooks and their ordering are left
untouched.

After restoration, the original name or absolute path resolves through
Omarchy's active native icon set and GTK icon theme as usual.

## Original entries and user-level overrides

The manager compares the winning user-level desktop file with the next
lower-priority file that has the same desktop-entry ID. This works
regardless of whether another application, an automation script, or the
user created the override.

Use **Restore original entries...** or `Ctrl+Shift+R` to preview every
user-level override that has a matching original. Restoration backs up
every affected override into one timestamped recovery directory and
writes a manifest before removing anything.

Only regular user-level overrides with verified matching originals are
removed. Omarchy's normal XDG precedence then exposes the original
desktop entry again. The application rescans and deduplicates by desktop
ID.

Entries managed by this application use:

``` ini
X-OmaDrawr-Managed=true
```

Existing user overrides remain read-only for ordinary rename and
visibility operations until their original entry has been restored.

An application entry that exists only in the user directory and has no
matching lower-priority entry is not an override. The detail pane
reports **No original system entry found**, and restoration is
unavailable. The entry is never deleted as part of original-entry
restoration.

## Icon troubleshooting

Icons resolve in this order:

1.  absolute image path or `file://` URL from `Icon=`;
2.  Omarchy's rendered native app icon set;
3.  active GTK/XDG icon theme;
4.  inherited icon themes and `hicolor`;
5.  XDG pixmaps;
6.  the generic executable fallback.

The app watches the icon theme setting and Omarchy's icon revision file.
A theme change should refresh icons without restarting.

## Keyboard

  Key              Action
  ---------------- ---------------------------------------
  `Ctrl+F`         Focus search
  `↑` / `↓`        Move through applications
  `F2`             Focus the displayed-name field
  `Ctrl+H`         Hide or show the selected application
  `Ctrl+Shift+R`   Review original-entry restoration
  `?`              Show shortcuts
  `Ctrl+Q`         Quit

## Uninstall

``` bash
./install.sh --uninstall --dry-run
./install.sh --uninstall
```

Uninstall removes only paths listed in the installer manifest. It backs
up the installed app files first. It does not remove application-drawer
customizations or recovery backups.

## Known limitations

-   Rename changes only the base `Name=`, not localized `Name[locale]=`
    values.
-   `OnlyShowIn`, `NotShowIn`, and Omarchy `launcher.hides` exclusions
    are reported but not rewritten. Their visibility controls remain
    disabled.
-   Malformed desktop files remain read-only and may be listed so the
    problem is visible.
-   Symbolic-link desktop overrides are read-only.
-   User-only applications are intentionally retained during bulk
    restoration.
-   A package update can change the packaged file without updating this
    app's stored original-name metadata; **Restore original entry**
    remains the safest reset.
-   Custom icon selection accepts PNG and SVG files up to 16 MB.
-   Only Omarchy 4.6.0-1 has been tested.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [AGENTS.md](AGENTS.md).
Automated tests must use synthetic desktop entries and temporary
directories.

## License

OmaDrawr is licensed under the MIT License. See [LICENSE](LICENSE) for
the full license text. Template attribution is recorded in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
