// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <span>
#include <string>
#include <vector>

namespace vitrine::cli {

// `vitrine-cli media ...`: what a file is, and the files on it (docs/media-library.md). `args` are the words after
// "media". Returns the exit code; throws std::invalid_argument for a wrong use, std::runtime_error for a failure.
int media_command(std::span<const std::string> args);

// The words after "media", in UTF-8 on every system.
std::vector<std::string> media_args(int argc, char** argv);

} // namespace vitrine::cli
