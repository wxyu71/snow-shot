# Community Beta 2 integration and acceptance record

## Reviewed source

- Community version: 1.6.3-beta.2; exact upstream 1.6.9 commit `16e874fd8a070d70e50efc0e80eaaf8d1d52d50c`.
- Full historical conflict ledger, original blob identities and code-level decisions: [immutable review ledger at 053719f](https://github.com/wxyu71/snow-shot/blob/053719fdf5c54648994cc99cc6b99e14e761bf27/.github/upstream-review-pending.md). The ledger records all 79 original and 45 follow-up reconciliation decisions. It is retained in Git history, not discarded.
- [#279](https://github.com/wxyu71/snow-shot/actions/runs/46408320423) passed full native, production and real Inno/Beta 1 acceptance at `4556ed7`. [#284 attempt 2](https://github.com/wxyu71/snow-shot/actions/runs/46585750620) and [#285](https://github.com/wxyu71/snow-shot/actions/runs/46621132720) passed the stacked CI-cache changes, including both independent Windows jobs.
- Maintainer explicitly requested proceeding with Beta 2 publication on 2026-12-02 after #285 and previously confirmed the production Actions secret is configured. Resolve the temporary code-conflict review stage and run the normal PR gates; do not claim that unobserved tests passed.

## Acceptance scope and residual manual checks

Automated evidence includes the repository policy, translations, native Qt/MSVC tests, Community OCR and settings contracts, static Qt, pinned Inno/Rust transaction tests, clean production build, exact candidate verification, actual online/offline fresh installs and Beta 1 migrations. The published Beta 1 remains immutable.

The available CI evidence does **not** establish live external PaddleOCR three-model service results, live WebDAV server synchronization, interactive history OCR/clipboard/UI behavior or a complete signed in-app update and restart against the production release. These remain unverified manual acceptance items, not passing tests. No real credential is needed in this record and no secret has been read. Production RSA-PSS signing and re-download verification have not yet run; the existing main-only workflow is authoritative. Before final main integration, record the status of the remaining manual checks and any explicit maintainer release-risk decision in #15; do not mark them passed without evidence.

## Integration and publication

Use merge commits only, #17 → #16 → #15 → main. Retire the temporary draft exception; keep the pending-marker deletion policy and main release ancestry gate unchanged. Run ordinary PR CI against the updated tree; #15 must pass fresh acceptance before main. Main must build fresh, verify both installer variants, sign the nine release assets using the pinned production key, verify the GitHub-hosted assets, then publish a prerelease. Only then may existing cleanup verify ancestry and safely retire the five integrated branches and #11. No extra platform, portable distribution, or workflow is added.
