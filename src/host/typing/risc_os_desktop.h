// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Starting what is on a RISC OS disk: the desktop has no program that it starts by itself, but F12 gives a command
// line.

#pragma once

#include "media/filesystems/filing_system.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::host {

enum class RiscOs : std::uint8_t {
  Early,  // 2.00 to 3.00
  Later,  // 3.10 and 3.11
  RiscPc, // a Risc PC's, which takes longer to start
};

// The typist's script, from the files in the disk's first folder and the image's name: the application that is named as
// the image is, the disk's !Boot, or its first application, but none of the ones that games bring with them (!System,
// !Help...). Without one the disk's folder is opened.
//
// From RISC OS 3.10 on, the folder is opened first and the application started as by a double click. Opening it is what
// tells the desktop of the disk's applications, their pictures and its !System; and one that lives on the icon bar
// can't be started from the command line by itself. The earlier ones run it from the command line.
[[nodiscard]] std::string risc_os_script(std::span<const media::FileEntry> files, std::string_view name, RiscOs system);

} // namespace vitrine::host
