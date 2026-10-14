# CI and dev builds

**Status:** 2026-10-13. The repository is private for now and will be made public later.

**On hold until public (the user, 2026-10-14):** no Actions runs, the dev build included, while the
repository is private. Windows minutes cost too much. Build and test locally, and refresh `dist/`
with `scripts/package.ps1`.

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
