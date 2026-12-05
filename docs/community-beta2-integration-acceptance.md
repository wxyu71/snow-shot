# Community Beta 2 integration and acceptance record

## Reviewed source

- Community version: 1.6.3-beta.2; exact upstream 1.6.9 commit `16e874fd8a070d70e50efc0e80eaaf8d1d52d50c`.
- Full historical conflict ledger, original blob identities and code-level decisions: [immutable review ledger at 053719f](https://github.com/wxyu71/snow-shot/blob/053719fdf5c54648994cc99cc6b99e14e761bf27/.github/upstream-review-pending.md). The ledger records all 79 original and 45 follow-up reconciliation decisions. It is retained in Git history, not discarded.
- [#279](https://github.com/wxyu71/snow-shot/actions/runs/46408320423) passed full native, production and real Inno/Beta 1 acceptance at `4556ed7`. [#284 attempt 2](https://github.com/wxyu71/snow-shot/actions/runs/46585750620) and [#285](https://github.com/wxyu71/snow-shot/actions/runs/46621132720) passed the stacked CI-cache changes, including both independent Windows jobs.
- Maintainer explicitly requested proceeding with Beta 2 publication on 2026-12-02 after #285 and previously confirmed the production Actions secret is configured. Resolve the temporary code-conflict review stage and run the normal PR gates; do not claim that unobserved tests passed.

## Automated release acceptance

Automated evidence includes the repository policy, translations, native Qt/MSVC tests, Community OCR and settings contracts, static Qt, pinned Inno/Rust transaction tests, clean production build, exact candidate verification, actual online/offline fresh installs and Beta 1 migrations. The published Beta 1 remains immutable.

Production signing and re-download verification run on main. No private credential has been read. On 2026-12-05 the maintainer explicitly removed all manual/interactive/real-external-service acceptance prerequisites for beta releases: the published beta is what users install and test. No manual checklist, approval, sign-off or risk waiver is required before beta merge or publication.

## Post-release testing (non-blocking)

Live PaddleOCR models, WebDAV synchronization against personal servers, interactive history OCR/clipboard/UI behavior, and signed in-app update/restart against the published channel can be tested by beta users after release. These are optional feedback activities, not merge or release gates. Available CI does not establish their real-world outcomes; do not report them as passed. Keep actual automated native/installer/security tests unchanged.

## Integration and publication

Use merge commits only, #17 → #16 → #15 → main. Retire the temporary draft exception; keep the pending-marker deletion policy and main release ancestry gate unchanged. Run ordinary PR CI against the updated tree; #15 must pass fresh automated acceptance before main. No manual or live-service acceptance is required. Main must build fresh, verify both installer variants, sign the nine release assets using the pinned production key, verify the GitHub-hosted assets, then publish a prerelease. Only then may existing cleanup verify ancestry and safely retire the five integrated branches and #11. No extra platform, portable distribution, or workflow is added.
