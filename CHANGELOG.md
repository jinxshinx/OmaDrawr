# Changelog

## 2.0.0 - 2026-12-07

### Added

- Native Omarchy `.svg.tpl` support in the per-application icon chooser.
- Template preview, private source preservation, rendered SVG application,
  theme-change regeneration, and safe failure handling.
- A supported Omarchy `theme-set` hook that regenerates custom template icons
  while OmaDrawr is closed, without a daemon or polling process.
- Automatic OmaDrawr default-icon rendering and Omarchy icon-cache revision
  refresh after theme switches.

### Changed

- Renamed the application, executable, desktop ID, window app ID, repository,
  and package identity to OmaDrawr / `omadrawr`.
- Added reversible migration from the legacy executable and launcher.
- Simplified installation so fresh installs, updates, and legacy
  reconciliation all use `./install.sh` without a migration flag.
- Kept legacy recovery metadata, backups, custom assets, and executable
  accessible while new writes use OmaDrawr paths.
- Updated the in-app introduction to include icon customization.
- Renamed the desktop-portal request token with the OmaDrawr identity.

### Added

- Made the native palette-aware `OmaDrawr.svg.tpl` the primary in-app, window,
  application identity, and launcher icon.
- Retained `OmaDrawr.svg` as the static fallback when native rendering is
  unavailable.
- Branding, template-rendering, launcher, and migration regression tests.

## 1.3.0 - 2026-12-07

### Added

- Optional per-application PNG and SVG icon customization.
- Native XDG desktop-portal file selection with preview before applying.
- User-owned custom icon storage beneath
  `$XDG_DATA_HOME/omadrawr/icons/`.
- Exact original `Icon=` restoration without changing name or visibility.
- Safe cleanup of unreferenced custom assets.
- Regression coverage for SVG, PNG, restart persistence, missing original
  icons, invalid files, staged cancellation, theme-aware restoration, and
  source-file preservation.

## 1.2.1 - 2026-12-07

### Fixed

- Status and error banners now dismiss automatically after approximately four
  seconds.
- Added a compact close button for immediate dismissal.
- New notifications replace the previous message and restart the dismissal
  timer.
- Status banners now render as a non-layout overlay and cannot resize or shift
  the application window.

## 1.2.0 - 2026-12-07

### Changed

- Generalized override restoration to any winning user-level desktop entry
  with a lower-priority same-ID original.
- Restoration labels and confirmation dialogs now use creator-independent
  language.
- User-only entries clearly report that no original system entry exists and
  remain protected.

### Added

- Native vertical scrollbar for the application list, independent of the
  details pane.
- Large-list UI regression coverage for scrolling and scrollbar behavior.
- Regression coverage for manual, marked, hidden, excluded, matching-original,
  and user-only override cases.

## 1.1.0 - 2026-12-07

### Fixed

- Drawer status now mirrors Omarchy's complete filtering: direct
  `NoDisplay`/`Hidden`, `launcher.hides`, `OnlyShowIn`, and `NotShowIn`.
- CMake is correctly reported as excluded because Omarchy's
  `launcher.hides` contains `cmake-gui`.
- Missing names, malformed entries, missing commands, and unavailable
  `TryExec` values are reported as excluded.

### Added

- Previewed, confirmed bulk restoration of marked user-level overrides.
- Grouped backups and a recovery manifest for every affected override before
  any file is removed.
- Matching user overrides become manageable after restoration.
- User-only launchers are retained and shown in the preview.

## 1.0.0 - 2026-12-07

### Added

- Qt 6/Qt Quick application for discovering Omarchy drawer applications.
- Search by displayed name, original name, desktop ID, and filename.
- Rename and original-name restoration.
- Hide/show through `NoDisplay=`.
- Restore-packaged-entry support.
- XDG precedence and duplicate-ID handling.
- Active GTK/XDG icon theme resolution with inherited and generic fallbacks.
- Read-only detection for third-party and external user overrides.
- Timestamped backups, recovery metadata, and atomic writes.
- Synthetic regression suite for discovery, mutations, icons, malformed files,
  failed writes, localized metadata, and UI behavior.
- Local installation and uninstallation scripts.

### Known limitations

- Tested only on Omarchy 4.6.0-1.
- Base `Name=` only; localized names are preserved and not rewritten.
- Existing external overrides are not adopted automatically.
- No project license has been selected.
