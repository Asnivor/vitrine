<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Requirements

Vitrine runs on 64-bit Windows 10 and 11, and on 64-bit Linux distributions from 2024 or later (we build it on Ubuntu 24.04). Your graphics card needs to support Direct3D 12 or Vulkan.

It also runs on Macs with Apple silicon (we build it on macOS 15), where it draws with Metal. There is no Mac package yet, so you have to build it from source, and the program has had much less use there than on Windows.

Unpack the archive into its own folder and run `vitrine`. [Getting started](guide/getting-started.html) takes it from there.

## Building from source

You will need CMake 3.28, Ninja, vcpkg and a C++20 compiler (Visual Studio 2022, GCC 13, Clang 18, Apple Clang 17, or anything newer). On Windows, run `scripts/build.ps1`. The [README](https://github.com/Asnivor/vitrine#getting-started) has instructions for Windows, Linux and macOS.
