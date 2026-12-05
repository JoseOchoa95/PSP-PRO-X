# PRO-X — Agent Instructions

PRO-X is a PSP custom firmware project based on PRO-C. Implement only the requested feature or phase, preserve existing work, and distinguish implemented functionality from functionality validated on physical hardware.

## Project context and repository layout

Before starting or resuming work:

1. Read the root `README.md` for the general project description and current public status.
2. Read `context/README.md` for the index of previous implementations and their status.
3. Read the relevant implementation records and validation results in `context/`.
4. Read the requested feature or phase specification in `workflow/`.
5. Review the current source, Git state, and applicable nested instructions before making changes.

Do not assume another chat's history is available. Reconstruct the current state from the repository and its recorded evidence.

| Location | Purpose |
| --- | --- |
| `README.md` | General, public-facing project description, capabilities, and status. |
| `workflow/` | Specifications of work to implement: objectives, scope, requirements, and acceptance criteria. |
| `context/README.md` | Index of completed or ongoing implementation records and their current status. |
| `context/` | What was actually done: implementation details, decisions, test results, evidence, limitations, and pending work. |
| `CHANGELOG.md` | User-facing changes prepared for the next release. |
| `builds/` | Final compiled firmware and test packages delivered to the user before commit/PR authorization; ignored by Git. |
| `artifacts/` | Local build logs, intermediate trees, verification output and raw diagnostic evidence; ignored by Git. |

This project does not use `docs/`. Keep implementation and validation documentation in `context/`, and plans in `workflow/`.

Legacy files currently under `docs/` include licenses, pinned upstream inventories and build-toolchain inputs referenced by existing scripts. Preserve these dependencies during artifact cleanup; migrating their references is a separate change. Do not delete them as generated output.

Do not replace a workflow specification with its implementation report. Do not record completed work in `workflow/` as a substitute for maintaining `context/`.

## Code design and readability

Prioritize code that another maintainer can understand from its names, data flow, and control flow. Preserve the existing module boundaries and keep PSP-specific integration at those boundaries. Apply SOLID to the existing C firmware and Python tooling.

- **Single responsibility.** Keep policy, protocol validation, platform I/O, and presentation focused on their own responsibilities. Keep each function focused on one coherent task.
- **Open/closed.** Add supported variants through stable module interfaces when the project has a real extension point. Keep variant-specific decisions close to the code that owns them.
- **Liskov substitution.** Require alternate implementations and test doubles to honor the caller's contract, including error handling, ownership, cleanup, and retry behavior.
- **Interface segregation.** Expose the operations and data each caller actually needs. Keep implementation details private to their module.
- **Dependency inversion.** Keep testable policy independent of PSP-specific APIs where practical. Use small platform boundaries to run the same rules in host tests.

Prefer direct functions and explicit data flow. Introduce an abstraction when it makes a responsibility clearer, isolates a platform dependency, or serves a concrete shared contract. Keep refactoring focused on an identified readability, maintenance, or testability problem and verify the affected behavior, including failure and recovery paths where relevant.

## Required outputs after each feature or phase

Complete the documentation and release notes as part of the implementation, before requesting authorization for Git publication.

### Implementation record

Create or update `context/<workflow-specification-filename>.md`, using the same basename as the corresponding specification.

For example:

- `workflow/phase-1-installable-pro-x.md` → `context/phase-1-installable-pro-x.md`
- `workflow/phase-2-native-wpa2.md` → `context/phase-2-native-wpa2.md`

If there is no corresponding workflow file, use a descriptive implementation-record filename and add it to the context index.

Include:

- Feature or phase, date, and actual implementation/validation status.
- Relevant source revision, product version, and build identity when known.
- Work performed and important implementation decisions.
- Changes or deviations from the requested specification.
- Checks and tests actually executed, with results and available evidence.
- Generated artifacts and their identity or hashes when applicable.
- Failures, limitations, blockers, pending tests, and next steps.

Preserve useful history and unresolved issues. Update the record at meaningful checkpoints even if the work is unfinished or blocked.

### Context README

Create `context/README.md` if missing; otherwise update its index with a relative link to the implementation record and a concise, accurate status.

Preserve existing entries. The index must let a new chat find the relevant prior work without reading the full conversation history.

### Root README

After every feature, review the root `README.md` and determine whether its general description, feature list, requirements, or public status needs updating.

Update it when the change affects what the project offers or what users should understand about it, such as the addition of an available feature or a meaningful status change.

Keep it general. Detailed implementation steps, logs, test matrices, and phase history belong in `context/`.

Maintain a concise feature list and an installation guide for the current supported release. Explain supported PSP models and system software, which package and Memory Stick folders to use, how to install and activate PRO-X, and how to update an existing installation. Distinguish implemented features from physical validation results.

After opening or updating every pull request, verify the README at the PR head against the actual behavior and package layout. After the PR merges, verify it on the target branch, even if the PR did not change the README. Record the outcome in the handoff or the implementation record. Make any needed documentation correction through the existing authorization process.

If the feature does not affect the general project description or status, leave the root README unchanged and state that it was reviewed and did not need changes.

### Credits and source attribution

Thank the authors or maintainers of external repositories consulted during research, implementation, or validation in the relevant project credits. Link to each repository and describe its contribution, including technical references and test tools. Record detailed source links in the relevant `context/` entry. For reused code or assets, record their provenance and preserve their copyright and license notices.

### Release changelog

For every completed feature:

- Create or update the root `CHANGELOG.md`.
- Use an `Unreleased` section unless the user has specified the release version.
- Write clear, user-facing notes describing additions, changes, fixes, and relevant compatibility limitations.
- Keep implementation status and hardware validation status accurate.
- Determine build versions using the build version policy below. Do not invent a release date, successful test, or published release.
- Present the feature's release-ready changelog directly in the handoff to the user; do not provide only a file path.
- Include that same changelog in the proposed PR description and, after authorization, in the actual PR body.

Preparing a changelog does not authorize creating a tag or publishing a release.

### Release title and description

Use the release title only in GitHub's title field. Begin the release description with substantive changes, validation, installation information or limitations; do not repeat the release title as a heading or opening line in the body. Include version/build details where useful without duplicating the title. Apply this rule when preparing a new release or an explicitly authorized revision; it does not authorize editing existing releases or publishing anything.

## Language for GitHub publication

Use **English for all human-authored documentation and publication text intended for GitHub**, not only pull requests. This includes repository documentation and READMEs, changelogs, commit messages, PR titles and descriptions, release titles and notes, issue/review text when posting it is authorized, and documentation shipped with downloadable artifacts.

Apply the same rule to proposed text, drafts, new publications and updates. Every authored or revised narrative section must be in English, including summaries, validation results, limitations, pending work and embedded changelog/release-note excerpts. Before committing or publishing, review the material being sent to GitHub and translate any new or updated non-English narrative accurately without changing reported results, evidence or scope.

Local notes or implementation records may use the conversation's language while they remain private/ignored. If their content is later included in a public document, commit, PR, release or downloadable package, translate the published narrative into English first. Do not force-add ignored records to satisfy this rule.

Preserve literal code identifiers, file paths, version strings, commands, exact diagnostic/error messages, original legal notices and intentionally localized application resources. Do not rewrite third-party notices or remove supported translations as part of this editorial policy. Existing historical publications are not automatically rewritten by a policy change; apply the rule when preparing new or revised material for publication.

This rule does not change the language of the conversation or grant permission to commit, push, post comments, create PRs, or publish releases. The existing authorization requirements still apply.

### Conventional Commits for pull requests

For every pull request, use [Conventional Commits 1.0.0](https://www.conventionalcommits.org/en/v1.0.0/) for the commits you author and use the same header format for the PR title and any squash-merge commit you create. Write the description in English.

Use `type(scope): description`, with an optional scope. Use `feat` for features, `fix` for bug fixes and a relevant type such as `docs`, `build` or `test` for other changes. For a breaking change, add `!` before the colon or use a `BREAKING CHANGE:` footer in the commit message. Use the repository's build version policy to assign product versions.

### Branches and updates to open pull requests

Use a dedicated branch based on the intended target branch for every pull request. Use the `codex/` prefix for agent-created branches unless the owner requests another name. Carry follow-up changes for an open pull request on its existing branch.

At the end of every authorized cycle that changes code, run the relevant checks, commit the reviewed changes and push the updated branch. Refresh the open pull request description and changelog when the change or validation status warrants it. Follow the test and authorization requirements for commits, pushes, pull request updates and releases below.

### Markdown paragraph formatting

Write each prose paragraph as one continuous physical line in GitHub descriptions, PR/release bodies, changelogs, repository documentation and other publication text. Do not wrap a paragraph at an arbitrary column width or insert a newline, trailing backslash or Markdown hard break merely to continue the same sentence or paragraph. Use blank lines only for intentional paragraph separation, and retain meaningful line breaks in headings, lists, tables, quotations and code blocks. Preserve intended Markdown syntax such as `**bold**`; do not add literal escape characters that turn formatting into visible punctuation. When posting through a CLI or API, preserve the reviewed text and actual paragraph boundaries without introducing literal `\\n` sequences or shell-escaping artifacts. Apply this rule to new or revised text; do not reflow unrelated historical content solely for formatting.

## Tests and evidence

Run the checks and tests appropriate to the change and required by the relevant workflow specification.

- Use `PASS`, `FAIL`, `NOT RUN`, or `BLOCKED` when recording validation.
- Treat a test as successful only when it actually passed.
- Identify hardware results reported by the user as user-reported.
- Preserve pending tests until evidence resolves them.
- Do not invent console models, firmware versions, Infinity versions, commands, hashes, or evidence.
- A successful build does not establish physical installation, WPA2 connectivity, or Infinity startup.
- Keep hardware-dependent acceptance tests pending when no device or valid evidence is available.
- Do not claim universal support based on a single tested console or router.

If a required test fails, fix the issue within scope and rerun the relevant checks. If a required test is blocked or cannot be run, report that limitation and do not treat it as a successful test.

## Generated artifacts and Git hygiene

- Keep source code, build/test scripts, release notes, licenses and required provenance inputs in the source repository. Generated deliverables and full execution logs belong outside source commits.
- Use `builds/` for final packages, corresponding source ZIPs, matching PSP executables, release manifests and SHA-256 files. Use `artifacts/` for intermediate trees, full logs, machine-generated verification results and raw hardware diagnostic reports. Neither directory is a source input that should be committed.
- Do not retain duplicate final ZIPs, release manifests or hash lists in `artifacts/` after migrating them to `builds/`. Verify identical hashes, remove the redundant copies, update active references and ensure the packager writes final deliverables only to `builds/`. Intermediate build outputs and the metadata required to verify them remain in `artifacts/`.
- Store concise implementation/validation summaries, build identities and pending tests in `context/`, following its existing ignore policy. Keep the root README general. Do not force-add ignored records without explicit authorization.
- Distribute the binary ZIP, corresponding source ZIP, build information and integrity files according to the release asset policy below. Full CI logs and temporary outputs belong in CI artifacts with appropriate retention. A local cleanup does not authorize publishing anything.
- Preserve inherited `.a`, `.prx`, `.bin`, headers and resources that are required build inputs and documented by the upstream inventory. Do not remove or globally ignore all binary files, ZIPs, JSON, text files or manifests merely by extension; classify their purpose first.
- Before removing generated files from version control, inspect `git ls-files` and `git check-ignore`. If an output is already tracked, an ignore rule alone does not untrack it. Within an authorized cleanup, remove only the confirmed generated paths from the index and retain local packages/evidence needed by ongoing work.
- Delete only disposable caches or confirmed redundant output. Preserve the latest delivered packages, their hashes, failed-build evidence useful for investigation, and required build metadata. Verify matching hashes before removing a duplicate package.
- When a build supersedes an earlier build, review the old build during handoff and remove it once it is no longer needed for testing or rollback. Keep the current test and release packages, rollback builds still in use, and evidence for unresolved failures.
- After opening or updating a PR, and again after it merges, review `builds/`, `artifacts/` and generated outputs in the worktrees used for that PR. Remove disposable build and replay trees after saving their required logs, checksums and evidence. Measure the space recovered and record the cleanup in the implementation handoff.
- Keep cleanup targets inside the resolved project root and avoid symlink/reparse-point traversal. Preserve previous ignore rules and use narrowly scoped rules for new output locations. Use `builds/` as the canonical final output directory; `/build/` is ignored only as a legacy guard.
- Do not rewrite Git history or delete release assets as part of routine cleanup. Already committed artifacts remain in historical commits unless a separate history-rewrite task is explicitly authorized.
- Verify that intended output paths are ignored, required build inputs remain available to Git, package checks still pass and `git diff --check` is clean. Documentation/ignore/cache-only cleanup does not require a firmware rebuild or a new product version.

### Required assets for stable Internet-update releases

Follow the PR acceptance and release-publication gate below before making any
release public, including a beta, prerelease or console-test release.

For new stable resident releases, upload exactly six files to the same GitHub release.

- `pro-x-<version>-661.zip` with PROUPDATE, Fast Recovery, notices and the detailed `manifest.json` inside.
- `pro-x-<version>-661-source.zip` with the matching build inputs.
- `pro-x-<version>-661-build.json` with the compact build identity and the hash of the embedded manifest.
- `pro-x-dedicated-update.json` and its matching data-only `EBOOT.PBP` for Internet updates.
- `pro-x-<version>-661.sha256` covering the other five uploads. GitHub's generated source archives remain available through GitHub and outside this checksum list.

Run `python scripts/verify-package.py --release-assets <manual-zip>` to obtain the canonical JSON upload list with names, sizes and SHA-256 digests. Stage only those files. Keep detailed diagnostics and test evidence in local or CI artifacts. Continue verifying archived packages with their original inventories.

| Release family | OTA manifest | OTA payload |
| --- | --- | --- |
| Resident dedicated updates, starting at v0.4.0 | `pro-x-dedicated-update.json` (schema 2) | `EBOOT.PBP` (data only) |
| Legacy ZIP-based releases | `pro-x-update.json` (schema 1) | `pro-x-<version>-661-update.zip` |

Use manual PROUPDATE and its matching Fast Recovery to move from versions earlier than v0.4.0 to a compatible resident build. Preserve the published legacy releases and their assets.

Generate both OTA assets from the matching compiled build with the repository packager. Before publication, verify the version, tag, build identity, target firmware, supported models, minimum updater version, inventory, sizes and SHA-256 hashes. For the resident contract, verify that the manual Installer provisions the same resident worker and firmware components carried by the dedicated EBOOT and that the compiled worker embeds the pinned CA bundle. For the legacy contract, verify that Installer, Fast Recovery, updater and CA bytes match the manual package. Run the native OTA-consumer checks and verify the complete set before publication. Verify uploaded sizes and digests against the local files.

Internet-update eligibility also requires **`draft == false`**,
**`prerelease == false`**, a stable **`vMAJOR.MINOR.PATCH`** product tag, a version
numerically newer than the running product, and a compatible validated contract.
A tag without the word beta does not override GitHub's draft/prerelease flags.
The manifest and OTA payload must come from the same eligible release.

Manual-test betas/prereleases may be published without stable OTA assets when
explicitly authorized, but must remain marked as prereleases and excluded from
the stable updater. Do not relabel a prerelease or relax client validation to
make a test pass. These requirements do not authorize editing existing releases,
publishing new ones, changing the version policy, or bypassing the existing
test/commit/push/PR/publication authorization gates.

## Required compiled build before commit and PR

For every firmware feature or fix, produce the compiled files needed for the user to test the change on their PSP before requesting authorization to commit or open a PR.

### Build location and contents

Give each delivered build its own directory inside the repository-root `builds/` directory. Place the folders intended for the Memory Stick under `builds/<build>/release/`, with uppercase names at that level. For PRO-X, include `PSP` and, when the build ships menu translations or fonts, `SEPLUGINS`.

- `builds/<build>/release/PSP/GAME/PROUPDATE/EBOOT.PBP`
- `builds/<build>/release/PSP/GAME/FastRecovery/EBOOT.PBP`
- `builds/<build>/release/SEPLUGINS/` for optional menu translations and fonts.

Use the same `release/PSP/` and `release/SEPLUGINS/` layout inside new resident manual ZIPs. Before handing off a build, reopen the ZIP and verify that the folders inside `release/` match the loose files by path and hash, including uppercase names, and that the copyable directories are absent from the ZIP root. Tell the user to copy the applicable folders inside `release/` to the root of the Memory Stick. Keep the installable ZIP, source archive, documentation, licenses, credits, checksums, manifests and standalone Internet-update assets outside the ready-to-copy `release/` folder. Use the actual product version and target firmware in the installable ZIP filename and provide a build manifest identifying the source, build and toolchain.

Existing scripts may use other locations for intermediate output, but the final files handed to the user must exist in `builds/`. Do not mix old and new EBOOT files, rename an older binary as a new version, or provide an empty directory as the deliverable.

Keep generated binaries and packages out of source commits. Preserve existing ignore rules and add a narrowly scoped `builds/` rule if needed to prevent accidental inclusion. This does not authorize force-adding ignored workflow or context records.

Keep PSP test-only plugin source and binaries under the ignored `local-test-plugins/` directory. Use `release/SEPLUGINS/` in a local test kit when it needs a plugin. Keep these plugins out of Git commits, pull requests, and public release assets.

### Build version policy

Use [Semantic Versioning 2.0.0](https://semver.org/) for PRO-X product versions. During the `0.y.z` development series, follow these project rules for changes that will be delivered from a branch.

Keep the current owner-confirmed product version throughout local development and PSP testing for a ticket. Assign the version for a new pull request during the PR submission cycle, after the change is ready for review. A local delivery, a correction following a PSP test, and creating a branch do not trigger a version bump.

- **MINOR** for a new feature ticket with compatible functionality. Increment the middle number and reset PATCH to zero, such as `v0.1.0` to `v0.2.0`.
- **PATCH** for a new PR following up on the same ticket or delivering a small compatible fix, documentation, packaging or maintenance change. Increment the last number, such as `v0.1.0` to `v0.1.1`.
- **MAJOR** for an incompatible change to a supported public contract, such as an intentional break in updater or installation compatibility. Propose the bump and document the affected contract before proceeding.

Use the MINOR, PATCH or MAJOR rules above for the scope of the new PR. A new PR continuing the same ticket increments PATCH within its assigned series. For an integration PR, choose one version for the combined scope. Before changing product metadata for PR submission, propose the exact number and the reason and wait for the owner to confirm it or choose another. An existing confirmed version may serve as the first PR version for its scope. Confirm the release version before publication using any explicit confirmation already given for that exact version and scope.

Check delivered build metadata, implementation records, accepted or merged PRs, tags and releases before proposing a version. Versions assigned to earlier PRs remain used even when unreleased. Preserve the recorded product version, build identifier and hashes of every prior binary and release. Record any owner-authorized reuse of an earlier PR version or standalone temporary test version in the implementation record.

Use distinct build identifiers and hashes for each local candidate compiled under the same product version, including candidates with source changes. Rebuilding and rerunning packaging keep the confirmed version. Updates to an open PR keep its version unless the owner explicitly changes it. Commits, pushes, tags and release actions alone do not trigger a bump. Add a prerelease suffix with the owner’s explicit approval. If the PR submission cycle changes only the product version after PSP validation, apply the version-only validation exception below and record the relationship between the validated and retagged build identities.

Keep the product version consistent across build/package metadata, package filenames, manifests, applicable installer/Fast Recovery product labels, and the version reported to the user. Use conventional package filenames such as `pro-x-0.2.0-661.zip`; retain the `v` prefix in the human-facing version identifier.

This includes **Settings -> System Settings -> System Information -> System
Software** on the PSP. Its PRO-X suffix must show the actual product build
version, for example `6.61 PRO-X <version>`, using the same generated version
source as the installer, Fast Recovery, updater and package metadata. Do not
leave the previous PRO-X version in that display or change Sony's numeric
firmware/HEN compatibility values. Check the compiled label and destination
capacity locally. When the only change requiring validation is the product version or its displayed label, verify the compiled label, destination capacity and matching package metadata locally. Record these results and omit the physical label check. A version bump accompanying a behavioral change does not waive that change's PSP test requirements.

This product numbering must not alter Sony firmware version 6.61, PRO HEN compatibility values, configuration magic, ABI, or the contracts required by Infinity. Do not lengthen a patched display string without verifying its destination capacity. Record the new product version in supported build metadata rather than changing compatibility fields.

Record each delivered build's version and identity in the implementation record. Reference the actual build version in the feature handoff and changelog while keeping unpublished work clearly identified as unreleased. Removing a prerelease suffix does not establish hardware validation or a published stable release.

Version assignment and building do not authorize commits, pushes, tags, PRs, or releases. Keep the existing hardware-test and explicit-authorization gates unchanged.

### Preliminary handoff for the user's PSP test

After compilation and the required local checks pass:

1. Verify the compiled files and package actually exist and match the current implementation and the ticket's current owner-confirmed product version.
2. Leave them in `builds/` and give the user their exact paths or accessible download links.
3. Explain briefly what changed, which files to copy, how to install/update using the actual installer behavior, and how to test the feature.
4. State which checks passed locally and which hardware tests are still pending.
5. Record this build identity and pending validation in `context/`.
6. Wait for the user to test it and report the outcome.

Do not postpone delivering the build until after commit, push, or PR creation. This preliminary delivery is explicitly allowed while hardware validation is pending; it does not mean all acceptance tests passed.

If a required local check fails, fix it and rerun the affected checks before presenting a package as ready for the user's normal feature test. Clearly distinguish any separately requested diagnostic build from a validated test candidate.

If the user reports a failure, investigate, fix it within scope, rebuild, refresh the files in `builds/`, and repeat the relevant local and hardware checks. Retain enough build identity in the context record to distinguish test attempts.

A statement that the feature works is a test result, not permission to commit or publish. Once the required tests, including the user's PSP validation for the delivered firmware change, have passed, prepare the final changelog and PR proposal and ask for explicit authorization as described below.

If firmware-affecting changes occur after the tested build, regenerate the deliverables and repeat the affected validation before requesting approval for those changes.

## Mandatory authorization before commit and PR

Implementation and local validation are separate from committing and publishing changes.

Do not create a commit, push the feature branch, or open a PR until BOTH conditions are met:

1. All required tests and checks for the requested change have passed, including the user's PSP test of the compiled firmware delivered in `builds/` when the change affects firmware. Apply the product-version-only exception above when the compiled label is the only remaining check.
2. The user has given explicit authorization for the reviewed change set after being shown the result.

Before requesting authorization:

- Finish the authorized implementation and required documentation updates.
- Deliver the compiled firmware in `builds/` first and record the user's test results for firmware changes.
- Review the diff and the test results.
- Present a concise change summary, test results, limitations, the release changelog, and the proposed commit/PR title and PR description.
- Make the proposed PR description concrete and include its changelog.
- Identify the intended branch and PR target when available.

Then explicitly ask whether the user authorizes creating the commit, pushing the branch, and opening the PR. Wait for an affirmative answer.

An instruction to implement a feature, silence, elapsed time, or approval of an earlier feature is not authorization to commit or publish this feature.

If required tests fail or remain blocked, report the status and continue the permitted work; do not open a PR, including a draft PR, and do not treat approval as a substitute for passing the required tests.

After explicit approval, create the commit, push the branch, and open the PR with the reviewed changelog included. Do not request the same approval again for the unchanged reviewed change set.

If material changes are needed after approval, rerun the affected checks and obtain renewed authorization for the revised change set before committing or publishing it.

Do not merge the PR, create a release tag, or publish a release unless separately instructed.

### PR acceptance before release publication

Submit the changes through the explicitly authorized PR first. Do not publish
a GitHub release, promote it to Latest, or expose its assets to the stable
updater until the owner has accepted the corresponding PR and GitHub confirms
that it is merged into the intended base branch. An open or approved-but-unmerged
PR does not satisfy this gate. Apply it to normal releases, prereleases and
releases intended for console testing.

PR authorization or acceptance alone does not authorize a release: retain the
separate explicit release authorization and required validation gates. Check
the actual PR merge state and the release's source/build identity immediately
before publication. Keep compiled test packages local in `builds/` while the PR
is pending; an authorized staged draft must remain unpublished and excluded
from the updater. Do not merge a PR on the owner's behalf unless instructed.

## Final handoff and continuity

Before the authorization question, provide:

- What changed and why.
- Tests performed and their results.
- The implementation record and confirmation that `context/README.md` was updated.
- Whether the root README was updated or reviewed without changes.
- The release-ready changelog.
- Remaining limitations and exact paths to the compiled deliverables in `builds/`, including their build identity and hashes.
- The proposed commit and PR information.

After authorized publication, provide the commit identifier, PR link, and any remaining limitations. Keep implementation records accurate about what was actually committed, pushed, or published.

Respect existing Git ignore rules. Maintaining local `workflow/` or `context/` files does not require force-adding them or changing ignore rules.

Do not conclude feature work with only a chat response: leave the required context records current so another chat can resume the project.
