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

## Building from source

You will need CMake 3.28, Ninja, vcpkg and a C++20 compiler (Visual Studio 2022, GCC 13, Clang 18, Apple Clang 17, or anything newer). On Windows, run `scripts/build.ps1`. The [README](https://github.com/Asnivor/vitrine#getting-started) has instructions for Windows, Linux and macOS.
