// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Starting what is on a RISC OS disk: the desktop has no program that it starts by itself, but F12 gives a command
// line.

#pragma once

#include "media/filesystems/filing_system.h"

#include <span>
#include <string>
#include <string_view>

namespace vitrine::host {

// The typist's script, from the files in the disk's first folder and the image's name: the application that is named as
// the image is, the disk's !Boot, or its first application, but none of the ones that games bring with them (!System,
// !Help...). Without one the disk's folder is opened. `risc_pc` says that it is a Risc PC, which takes longer to start.
[[nodiscard]] std::string risc_os_script(std::span<const media::FileEntry> files, std::string_view name, bool risc_pc);

} // namespace vitrine::host
