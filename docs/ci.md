# CI and dev builds

**Status:** 2026-10-13. The repository is private for now and will be made public later.

**On hold until public (the user, 2026-10-14):** no runs on GitHub's own runners while the
repository is private. Windows minutes cost too much. Build and test locally, and refresh `dist/`
with `scripts/package.ps1`.

**The laptop as the runner (2026-10-14):** the dev build can run on the user's laptop instead, a
self-hosted runner, at no Actions-minutes cost. When dispatching, choose **runner: laptop** (the
default); **github** keeps GitHub's `windows-latest`.

The runner:
- lives in `D:\actions-runner`, named `RMG-PF506NQ1`;
- has the default labels (`self-hosted`, `Windows`, `X64`) and work folder (`_work`);
- **isn't a service**: the user starts `run.cmd` by hand, from a PowerShell with their environment.
  So it runs as them, with their `VCPKG_ROOT` (`D:\Repos\vcpkg`) and its binary cache, and nothing
  is rebuilt from source. A job dispatched while it isn't running waits in the queue, for up to a
  day.

On the laptop the workflow skips the vcpkg clone and the GitHub cache steps. It checks that
`VCPKG_ROOT` points at a vcpkg that has the manifest's baseline. It checks out into
`D:\actions-runner\_work`, not the user's own tree.

**Before the repository goes public**, remove the runner or restrict it: a self-hosted runner runs
whatever a workflow says, and on a public repository a pull request from a fork must never reach
it. Once public, GitHub's own runners are free anyway.

## While private: one manual workflow

GitHub Actions minutes on a private repository come out of a monthly allowance, and Windows
minutes count double. So until the repository is public there is **no automatic CI** (nothing
runs on push or pull request) and exactly one workflow:

**`.github/workflows/dev-build.yml` - Windows dev build.** Run it by hand from the Actions tab
("Run workflow"), optionally with a one-line note and with the tests ticked. It:

1. clones vcpkg at the manifest's `builtin-baseline` and restores the cached vcpkg packages. Only
   the first run, or one after `vcpkg.json` changes, builds SDL, RmlUi, curl and the shader
   compiler: the best part of an hour on a GitHub Windows runner, against about ten minutes once
   cached. The cache is saved straight after configuring, where vcpkg builds them, not at the job's
   end, because `actions/cache` saves only when the whole job succeeds: a first run cancelled at
   20 minutes (2026-10-14) had kept nothing. **Let the first run finish.**
2. configures `win-msvc-release` with `VITRINE_BUILD_ID=dev-<date>-<commit>` - the launcher footer
   and `vitrine-cli --version` show it, so a bug report can name the build;
3. builds, runs `ctest` if asked, and installs the portable folder (as `scripts/package.ps1` does:
   the programs with `ui/`, `sounds/`, `firmware/`, the MSVC runtime and the licences);
4. zips it and publishes a dated GitHub Release `dev-<date>-<commit>`, its notes listing the
   commits since the previous dev build; the newest 30 are kept.

Run the test suite locally (`scripts/build.ps1`, and the Linux build) before dispatching, as the
workflow skips tests by default to save minutes.

## Once public

Standard GitHub-hosted runners (Windows, Linux and macOS alike) are free for public repositories,
so once the repository is public:

- **Dev builds for all three systems** (the user's request, 2026-10-13): the dev-build workflow
  gains a Linux job (`ubuntu-latest`, `linux-gcc-release`, packaged by `scripts/package.sh` as a
  `.tar.gz` with `bin/` and `share/vitrine/`) and a macOS job (`macos-latest`, `macos-release`,
  packaged as a `.zip`, later an app bundle). All three attach to the same dated release.
- **Push and pull-request CI:** Windows (MSVC), Linux (GCC and Clang) and macOS, each building and
  running the suite, with the golden-digest test catching any platform drift.
- The dev build can then also run on a schedule or on tags.

The macOS job is the first macOS build since the preset was written; expect a round of fixes there
(the shaders already compile to MSL).
