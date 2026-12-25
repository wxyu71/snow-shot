# Windows x64 Community build and release

The Community release is the full Windows x64 edition only. Use a recursive submodule checkout, PowerShell 7, Visual Studio/MSVC, Windows SDK and the pinned dependencies selected by the bootstrap scripts.

## Build locally

```powershell
./scripts/bootstrap.ps1 -Preset snow-shot-msvc-release -VcpkgVariants Static -SkipQtValidation
./scripts/build-static-qt.ps1 -Architecture x64 -Configuration Release -DevelopmentModules
./scripts/build.ps1 -Preset snow-shot-msvc-release -SkipBootstrap
./scripts/package-snow-shot.ps1 -Architecture x64 -SkipBuild -FullOnly
```

Follow the Qt builder's printed installation path and bootstrap instructions if using a nondefault prefix. Production artifacts are in `build/snow-shot-msvc-release`.

## Development and testing

Follow [repository conventions](../AGENTS.md). Use small, reviewable changes, CTest labels/presets and focused Cargo tests. Runtime invariants belong in executable tests rather than source-text assertions; fail when an expected test is missing. Preserve upstream fixtures unless a reviewed behavior change requires migration. The independent Qt smoke project does not replace production ABI validation.

## CI cache and evidence

The [Community Windows x64 workflow](../.github/workflows/community-windows-x64.yml) and its build scripts define the current cache keys, runner scope and acceptance graph. Use exact toolchain/source/ABI identities for binary dependencies; do not reuse linked outputs or release artifacts across incompatible inputs. Compiler-cache hit rates and timings are diagnostic, not acceptance evidence. Compare comparable cold/warm runs, inspect cache identity and eviction separately, and keep the actual build, tests, packaging and installer smoke mandatory. Record per-run timings, failures and experimental results in the corresponding PR and Actions run rather than this guide.

## OCR validation

The unified Community Windows x64 CI tests the real Qt/C++ PaddleOCR client against deterministic local HTTP responses for all three supported models, authentication, quotas and result parsing. The Python fixture self-test also runs without credentials. The optional live diagnostic remains local: install `requests` and `pillow`, supply your own `PADDLEOCR_ACCESS_TOKEN` in the environment, and run `python scripts/paddleocr_live_e2e.py --live`. It is not a release gate or a standalone workflow, and no repository credential is needed. Live provider behavior can change independently of the client.

## Verify and publish

The Community Windows x64 workflow validates policy, source contracts and native smoke tests. Ready code PRs and relevant main pushes run independent native and production Windows lanes concurrently after fast checks. The native lane uses the existing optimized fast-test presets and an ABI-keyed static Release Qt kit built without LTCG (same source, static CRT, codecs, features and patches). The production lane uses the unchanged Release preset and LTCG-enabled Qt; it never packages native-only objects. A manual `legacy_test_graph` run selects the original LTCG Qt kit for comparison. Both lanes must pass before the installer/upgrade smoke, and an explicit final gate rejects missing or skipped smoke for full checks. Rust and native compiler caches remain separated by real compiler, Qt ABI and profile; compiler outputs are not final release files. Closed PR cache refs are retired by scheduled maintenance. The first native kit build is intentionally cold; subsequent exact ABI hits avoid its build and repeated Qt code generation. Ordinary main pushes may reuse a recent successful same-repository PR candidate only when the actual tested merge tree, ancestry, all native/production/smoke/final-gate evidence, artifact identity and digests verify. Fast checks still run and publication never uses this shortcut. The production linker uses up to eight available code-generation threads without changing LTCG, Rust production profile or packaging integrity.

The version in the root CMake configuration is the release identity. A version change on main requests a prerelease; manual dispatch with `publish_prerelease=true` is also available on main. Publication requires a successful production build and automated acceptance, verifies online/offline installers, SHA-256 files and manifests, stages a draft and downloads the assets again before making it public. It never replaces a published version.

Beta is the real-world testing channel. Manual desktop/UI checks, live PaddleOCR or WebDAV accounts and credentials, interactive in-app update/restart, and manual migration/UAC exercises are optional post-release testing, never prerequisites for beta merge or publication. No manual acceptance sign-off or risk waiver is required. Automated native tests, real installer/upgrade and rollback smoke, asset verification and pinned production signing remain required.

Install from this fork's [Releases](https://github.com/wxyu71/snow-shot/releases). Automatic executable self-update remains disabled without an independent trusted signing key. Check the installer SHA-256 and close the running application before upgrading. Back up important history and settings; automated installer smoke does not prove migration from every previously installed version.

## Modern installer and transactional in-app updates

The visible distribution remains two Full Windows x64 EXEs (online/offline), built through the [upstream CPack/NSIS pipeline](https://github.com/mg-chao/snow-shot/blob/7413717f19ddbb6a69e355794f07251f147b683b/scripts/package-snow-shot.ps1). NSIS 3.12 and upstream 7z payload generation, installer languages, directory selection, running-application handling, upgrades and uninstall are reused. Community release identity, OCR variants and signed in-app ZIP updates remain unchanged. Back up important settings and history and close the app before upgrading. Existing NSIS installations upgrade normally. Legacy installation compatibility is not supported; if an older installation using a different installer remains, uninstall it using Windows Settings before installing. Installer smoke verifies each installed file against the accepted manifest, both variant transitions and uninstall. Never disable security protection or restore a quarantined file to complete installation.

For in-app updates, use the existing Rust transaction engine rather than launching a second full installer wizard or leaving a background installer running. Manual Check, Download, Verify, Install & Restart. No automatic install on startup or exit, no duplicate toast after a manual download, and no forced close while capturing/recording/exporting or while unsaved edits remain. Reuse the coordinator, backup journal, exact owned-file inventory, startup probe and rollback. A single lightweight native progress window can remain while the app is closed; elevation only when the existing installation requires it. Never force-dismiss UAC or Windows security warnings.

The signed schema 3 `latest-version.json` contains two EXE identities and two internal full update ZIP identities with exact inventories. Only the EXEs are user-facing installers; the ZIPs are update transport, not portable distributions. The signing helper independently checks both EXEs, both ZIP bytes and archive/installer ownership inventories. No new platform or edition. Public release publication must authenticate the signed feed and all assets before enabling production. The updater pins the independently provisioned `community-release-v1` public key. The maintainer has confirmed the Actions signing secret is configured; actual key matching and signing are verified by the main-only publish job. The published beta.1 cannot acquire a new About page remotely: a one-time manual install of the first updater-enabled release is required.

The signed prerelease is published only by the existing main workflow after its required automated jobs pass. See [maintainer signing setup](community-signing-setup.md) for key handling.
