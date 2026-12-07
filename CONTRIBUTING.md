# Contributing

## Before changing code

1.  Read [AGENTS.md](AGENTS.md).
2.  Reproduce the issue with a synthetic desktop entry.
3.  Add the fixture and test before or with the fix.
4.  Run `bin/test`.
5.  Run `qmllint` and check for compiler warnings.

## Safety invariants

-   Never modify `/usr/share/applications/` or another package-owned
    path.
-   Never adopt or edit a third-party-managed file without its generic
    original restoration workflow.
-   Never edit an unmarked external user override.
-   Preserve source desktop files byte-for-byte in tests.
-   Keep backups, recovery metadata, atomic writes, and path checks
    intact.
-   Do not weaken conflict detection to make a test pass.
-   Do not add unrelated desktop-management features.

## Test data

Use synthetic `.desktop` entries and SVG icons. Do not commit downloaded
application artwork, personal desktop entries, local backups, or machine
configuration.

## Style

-   C++ owns discovery, parsing, writing, recovery, and icon lookup.
-   QML owns layout, focus, and interaction.
-   Comments should explain why a safety rule or compatibility
    workaround exists.
-   Keep user-visible strings in `qsTr()` or `tr()` and update
    `src/i18n/en.json`.

## Licensing

OmaDrawr is distributed under the MIT License. By submitting a
contribution, you agree that it is provided under the same MIT License,
unless you and the maintainer agree otherwise in writing.

Please ensure that contributions are your own work or that you have
permission to submit them under the MIT License. Preserve applicable
copyright notices and document third-party assets or code in
`THIRD_PARTY_NOTICES.md`.

Third-party template attribution is recorded in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
