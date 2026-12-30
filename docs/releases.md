<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Branches, versions and releases

**Status:** written 2026-12-27 (backlog 57), in use since 2026-12-29. No release has been made yet.

## Branches

- **`develop`**: where work goes. The local builds and the tests on the VMs are of this.
- **`main`**: what was last released. It changes only by a pull request from `develop`, and each one is a release.

## Versions

Three numbers, in `CMakeLists.txt` (the programs, the packages and `vcpkg.json` have the same): those of the current release, on
`develop` too, until the next release is made. Movies and saved states say which
version made them. While the first number is 0:

- the **second** goes up with new machines or features, or when saved states or movies from before may no longer work;
- the **third** goes up for a release of fixes alone.

**Between releases** a build shows the current release's number and what it was made from: `0.1.0-dev.2611+563e707dc` has 2611
commits behind it, the last of them `563e707dc`. The count only goes up, so of two dev builds the higher number is the newer. The
launcher, `vitrine-cli --version`, movies and saved states have the whole of it. It is worked out at each build
(`cmake/VitrineBuildVersion.cmake`); a release build has `VITRINE_RELEASE=1` in its environment and shows the bare number.

When to call it 1.0.0 is the owner's to decide. A sensible point is when movies are promised to go on playing in later versions.

`CHANGELOG.md` has a section for each version, written for users as the work is done.

## Making a release

1. On `develop`: `python tools/release/release.py --set 0.2.0` gives it the new number (not for 0.1.0, which it has).
   The tests are green on all platforms (`tests.yml`), and `CHANGELOG.md`'s section says what is new. Put the date in its
   heading: `## 0.1.0 (2027-01-15)`.
2. Open a pull request from `develop` to `main`, and merge it with a merge commit.
3. Run the **Release** workflow (`release.yml`) from `main`. It stops if the version was released before or its section has no date.
   On GitHub's own machines it builds the Windows, Linux and macOS (ARM) packages, starts each on a fresh machine (it must show the bare
   version), and makes a draft release with them, their checksums, the changelog's section and the commits since the last release.
4. Try the packages, then publish the draft. GitHub makes the tag `v0.1.0` then.
5. Run the **Site** workflow with **publish** ticked. It also closes the release's milestone, and the machines' pages show its
   issues as fixed ([issues.md](issues.md)).
6. Back on `develop`: `python tools/release/release.py --start 0.3.0` starts the changelog's next section; make a GitHub
   milestone `0.3.0` for its issues. The number in
   `CMakeLists.txt` stays that of the release.

**A trial** (`release.yml` with **trial** ticked) does all this from any branch and doesn't mind a changelog without a date. It ends as a
draft named `trial-0.1.0-<run>`, never `v0.1.0`; delete the draft afterwards. While the repository is private a run costs minutes
from the monthly allowance: a Windows minute counts twice, a macOS minute ten times.

**The first run is the slow one** ([ci.md](ci.md)). Each run keeps vcpkg's built packages and every compiled file (ccache) in the repository's Actions
cache, and the next compiles only what has changed since (`.github/actions/build-machine`). GitHub lets a run see the caches of
its own branch and of `main` only, drops those not used for a week, and keeps 10 GB in all.

The dev builds (`dev-build.yml`) are made from any commit of `develop` and are published under their number, `v0.1.0-dev.2611`.

## Before the repository is public

To be decided by the owner, and none of it done:

- **The test machines.** A self-hosted runner must not serve a public repository: a stranger's pull request can run its own
  commands there. `tests.yml` changes to GitHub's runners, as the release and the dev builds have, and the VMs' runners are
  removed from this repository. What needs local firmware is then tested here, by hand.
- **The history.** Everything ever committed becomes readable, messages and working papers included. Either the history is
  looked through first, or the public repository starts from one commit and this one stays private.
- **The working papers.** `docs/` and `CLAUDE.md` are notes to ourselves. Decide which of them the public should have.
- **Triggers.** Only then may workflows run on a push or a pull request: tests on each pull request, and release and site on a
  merge to `main`, which makes step 3 and step 5 automatic.
- **A nightly build** (decided 2026-12-30): each night `dev-build.yml` builds `develop` for Windows, Linux and macOS, if anything
  has changed, and publishes it with the commits since the last night's. Not before: the minutes are free only then.
- **Status badges** (the user, 2026-12-30) in the README, under its title, and on the site's download page: the tests on
  `develop`, the newest release, the nightly build and the licence. They come after the triggers: a badge shows a workflow's
  last run, so the tests must run by themselves on GitHub's machines first. GitHub draws the workflows' badges itself.
- **Protect `main`**: pull requests only, with the tests green.
