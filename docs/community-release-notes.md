# Snow Shot Community prerelease

Release version: **@VERSION@**

@DOWNLOADS@

Windows x64 full edition. Select the online or offline installer; the accompanying SHA-256 files and manifests describe the verified release assets. The two transaction update ZIPs and RSA-PSS signed latest-version.json are for the application updater, not portable editions.

## Changes in Beta 5

- Integrates the official portable-state migration and crop coverage improvements through `3a342a4b`, including updater coordination within the selected installation. Retains Community update trust and protected-data containment.

- Includes all 29 additional official commits through upstream 1.9.9 (`3a342a4b`): toolbar shortcut badges and wheel routing, crop styles, microphone selection, open in another application, pin-copy actions, GPU crash recovery, bounded diagnostics and macOS capture fixes.
- Uses the original NSIS installer path rather than the retired custom installer. Community trust, private PaddleOCR/BYOK, WebDAV and opt-in OCR runtime behavior remain independent of official accounts.

- Coordinates pending screenshot and direct-capture clipboard publications before pinning, preserves group reservations and pin fallback, and reuses completed copy encodings for export tasks.
- Integrates all five official commits since Beta 4 through `107a31c3`, preserving all 24 official commits added after `d2d7e97`.
- Batches pinned-window closes and storage/selection updates, preserves edited state through deferred close and group changes, and reuses unchanged drawing session snapshots within the drawing engine's shared memory budget.
- Applies the one-line [drawing engine Rust atomic API compatibility patch](patches/snow-draw-engine-atomic-api.patch) to the exact upstream session source at configuration (Rust 1.95+ `try_update`); preserves the upstream gitlink and strict warnings. Remove the patch when upstream adopts the replacement.
- Unifies scrolling and ordinary screenshot image editing and handles failed snapshot preparation without starting misleading export, pin, upload or recognition tasks.
- Refines Simplified and Traditional Chinese pin-action labels.
- Moves capture style preparation behind initial layout dispatch and reduces unnecessary transparent clears; includes upstream macOS overlay ordering improvements and regression tests, while retaining Windows Community behavior.

## Changes in Beta 4

- Integrates all official upstream history through `f90b6963` (19 additional commits after `d2d7e97`), retaining both upstream and Community history.
- Reconciles upstream scrolling-capture history with Community OCR history and retention, and keeps independent online OCR and translation setup.
- Includes the OCR copy confirmation, safer return to the default storage directory, and lower capture/scrolling overhead from the latest upstream batch.
- Retains the Windows x64 Community defaults, updater trust, and the exclusion of official accounts and paid-service integrations.
- Adds undoable image transforms, faster scrolling registration and canvas updates, hardened overwrite confirmation, local app-data single-instance locking, native window resource reclamation, repeat-last-screenshot selection, and toolbar hover cleanup.
- Includes the earlier Beta 3 candidate changes that were merged but not published.
- Provides direct online and offline installer download links with SHA-256 sidecars.

## Changes in Beta 2

- Online PaddleOCR: automatic model selection or manual selection, with quota-aware fallback between compatible models and bounded retries for a full provider queue.
- Markdown, plain text, JSONL and locally converted HTML output choices, depending on the model.
- Online screenshot recognition continues after the capture window closes; completion uses in-app feedback and preserves newer clipboard publications.
- Simplified and Traditional Chinese OCR settings, shared Ant Design Qt editors, and a direct link to the official AI Studio token page.

## Upstream integration

- Preserves official source history through upstream 1.9.9 (`3a342a4b`); the independent Community prerelease version is 1.6.3-beta.5.
- Adds bound text and arrow styles, Ctrl endpoint snapping, the configurable wheel menu, inline shortcut and mouse conflict handling, and display-aware HDR capture selection.
- Keeps Community WebDAV, independent PaddleOCR, four locales, official NSIS installers and the signed transaction update path.

## Beta testing

This prerelease is intended for real-world testing. Live WebDAV and PaddleOCR, desktop workflows, and in-app updates may be exercised after installing the beta. Automated CI and installer validation do not establish every real-world configuration. Report reproducible issues without sharing tokens or other credentials.

## Upgrade

Close the running application before upgrading and back up important settings and history. Download only from this repository. Automatic unsigned executable updates are disabled. Back up your data and uninstall any old non-NSIS installation through Windows Settings before installing the new package. Never install an update that cannot be verified.

This personal fork preserves local capture, editing, history and independent PaddleOCR configuration. Upstream source and Community changes are recorded in Git history.
