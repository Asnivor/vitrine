// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Starting a program that an Atari ST's disk only shows on the desktop: the mouse is moved to it and clicked twice, as
// its user did it. The places are worked out from the disk's own files and its DESKTOP.INF.

#pragma once

#include "media/filesystems/filing_system.h"

#include <string>
#include <string_view>

namespace vitrine::host {

enum class StDesktop {
  Tos1,  // 1.00 and 1.02
  Tos14, // 1.04 to 1.62
  Tos2,  // 2.05 and 2.06
  EmuTos,
};

struct StDesk {
  StDesktop desktop = StDesktop::Tos14;
  bool mono = false;        // the SM124's 640 by 400
  bool memory_test = false; // the Mega STE's, which a key cuts short
};

// The typist's script that starts a program in the disk's root, or in a folder there ("FOLDER\GAME.PRG"): `program`
// with its extension, or if that is empty the one that the disk's own desktop shows by itself. Nothing if there is
// none, or if the disk starts by itself.
[[nodiscard]] std::string st_desktop_script(const media::FilingSystem& disk, std::string_view program,
                                            const StDesk& desk);

} // namespace vitrine::host
