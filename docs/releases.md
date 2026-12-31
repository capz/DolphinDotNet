# Package releases

`eng/Package.props` holds the default development version. Core, GameCube, SDK
and Templates share the version; GameCube declares its Core dependency through
its project reference. The template package embeds matching SDK/GameCube pins.
The first release on the stable numbering scheme is `0.2.0`. Each first-parent
commit on `main` counts once. Start a fix-only PR title with `fix:` or
`fix(scope):` and preserve that title when merging. A fix advances only the
patch number (`0.2.0` → `0.2.1` → `0.2.2`). Other changes advance the minor
and reset the patch (`0.2.2` → `0.3.0`). Use `feat:` for releases that combine
features and fixes.

PR checks use the PR title. Publication reads the squash or direct commit
subject, or the PR title in a standard GitHub merge commit. Matching ignores
case and also recognizes titles starting with Fix, Fixes, Fixed, Bugfix or
Hotfix as separate words. Run
`python3 eng/release_version.py` in a full checkout of the release commit to
print the exact version. Pull requests and retries never consume a number.
Rerunning a commit reuses the same immutable version. A failed release may leave
a gap. Keep the workflow filename and environment name for the NuGet OIDC policy.

The **NuGet release** workflow builds packages and tests an isolated external
consumer on macOS for pull requests affecting distribution or its inputs, and
for every push to `main` (including merges that only change documentation).
Each successful `main` push publishes its verified packages to nuget.org with
its calculated minor version. Runs are not cancelled by newer merges.
CI uses Windows and macOS runners only. Native GameCube/container builds,
Linux-specific checks and real-Dolphin smoke tests are no longer scheduled.
IDE extensions are built and released from
[DolphinDotNet.Debuggers](https://github.com/capz/DolphinDotNet.Debuggers).
The SDK includes its pinned adapter dependency; this repository no longer
publishes IDE extension releases or prebuilt GameCube sample ZIPs.
Run the Dolphin smoke harness against an external build on an emulator-capable
host before promoting a release. Verify native DOL generation, Visual Studio on
Windows, Rider on its supported hosts, the Native devkitPPC path, and hardware
separately. A green Windows/macOS build does not establish console execution.

Publishing is automatic after merges to `main`. To retry publication
from `main`, manually dispatch the workflow with `publish` enabled; the default
manual dispatch only verifies packages. Authentication uses [NuGet trusted publishing](https://learn.microsoft.com/nuget/nuget-org/trusted-publishing)
and GitHub OIDC; no long-lived API key secret is required.

Before the first publication:

1. In GitHub repository **Settings → Environments**, create/configure
   `nuget-preview`. Restrict deployment branches to `main`, and remove required
   reviewers, wait timers, and custom protection rules that require manual
   intervention so each merge can publish unattended. Add the environment **variable** `NUGET_USER` with your nuget.org
   profile username (not your email address). This is not a secret.
2. Sign in to nuget.org, open your username menu → **Trusted Publishing**, and
   add a GitHub policy with these exact identifiers:

   | Policy field | Value |
   | --- | --- |
   | Repository owner | `capz` |
   | Repository | `DolphinDotNet` |
   | Workflow file | `nuget-preview.yml` (filename only) |
   | Environment | `nuget-preview` |

   Select the individual/organization owner that will own the packages. Scope
   the policy to `DolphinDotNet.*`, allowing new packages for the initial release
   and new versions for later releases. The `NUGET_USER` account must be
   authorized for that owner and package scope; a GitHub username alone does
   not establish NuGet ownership.
3. Merge the workflow changes. The resulting `main` push verifies and publishes
   the packages automatically. Check **Actions → NuGet release** for the result.
   For a publication retry, use **Run workflow** on `main` with `publish`
   enabled.

Only the publish job has `id-token: write`. It remains gated on successful
package build and external consumer verification, the `main` branch, and either
a push event or an explicitly enabled manual dispatch. The job uses the
`nuget-preview` environment. After downloading the exact verified
artifact, `NuGet/login@v1` exchanges the GitHub OIDC token for a short-lived NuGet
credential immediately before pushing. The normal `dotnet nuget push --api-key`
argument receives this temporary credential from the action output; it does not
read a stored API-key secret. Never print tokens or add them to artifacts.

Default manual dispatches and PR runs only build/test and do not request a publishing
token. If an old `NUGET_API_KEY` secret exists solely for this workflow, remove
it after adopting trusted publishing. Diagnose policy failures by checking the
NuGet username, policy owner/scope, workflow filename and environment name.
Actual token exchange must be verified in an authorized publication run; do not
publish packages merely to test authentication.

For a partial upload, check which packages NuGet accepted before rerunning
the same commit. The publishing step skips duplicate versions. To change
package contents, merge a new commit. Test local packages with
`python3 eng/pack.py --include-tools --version X.Y.Z` before publication.
