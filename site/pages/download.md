<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Requirements

Vitrine runs on 64-bit Windows 10 and 11, and on 64-bit Linux distributions from 2024 or later (we build it on Ubuntu 24.04). Your graphics card needs to support Direct3D 12 or Vulkan.

It also runs on Macs with Apple silicon (we build it on macOS 15), where it draws with Metal. It has had much less use there than on Windows.

Unpack the archive into its own folder and run `vitrine`. [Getting started](guide/getting-started.html) takes it from there.

## The first start

The programs aren't signed, so your system may warn you the first time.

- On Windows, choose **More info** and then **Run anyway**.
- On a Mac, open Terminal, type `xattr -dr com.apple.quarantine ` with a space after it, drag Vitrine's folder onto the window and press Return.

Every night there is also a [development build](https://github.com/Asnivor/vitrine/releases) with the newest changes, if there were any. It is less tested than a release.

How the last automatic runs went:

[![The tests](https://github.com/Asnivor/vitrine/actions/workflows/tests.yml/badge.svg?branch=develop)](https://github.com/Asnivor/vitrine/actions/workflows/tests.yml) [![The nightly build](https://github.com/Asnivor/vitrine/actions/workflows/dev-build.yml/badge.svg?branch=main)](https://github.com/Asnivor/vitrine/actions/workflows/dev-build.yml)

## Updating

Close Vitrine and copy everything inside the new version's folder over your old one. Your settings, keys, saved states, movies and firmware are in the `userdata` folder beside the program. No download contains that folder, so nothing in it is overwritten. Vitrine only keeps the settings you have changed, so anything new or improved in a version works from the start.

If you would rather start with a clean folder, unpack the new version somewhere else and move `userdata` into it, beside the program.

## Versions, saved states and movies

When only the last number changes (0.1.0 to 0.1.1), the release has fixes alone, and your saved states and movies should keep working.

When the middle number changes (0.1.0 to 0.2.0), there are new machines or features, and some older saved states and movies may stop working:

- Vitrine tells you when a saved state comes from another version. If it no longer fits the machine, it doesn't load, and whatever is running carries on.
- An older movie can go wrong part of the way through, because a more accurate machine may react a little differently to the same key presses.

If a movie or a state matters to you, keep the version of Vitrine that made it. Each version runs from its own folder, so you can have several side by side, and the older ones stay on the [releases page](https://github.com/Asnivor/vitrine/releases). Both kinds of file have the version that made them written inside. To keep a session for good, make a video of it.

## Building from source

You will need CMake 3.28, Ninja, vcpkg and a C++20 compiler (Visual Studio 2022, GCC 13, Clang 18, Apple Clang 17, or anything newer). On Windows, run `scripts/build.ps1`. The [README](https://github.com/Asnivor/vitrine#getting-started) has instructions for Windows, Linux and macOS.
