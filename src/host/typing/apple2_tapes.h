// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What is typed to load an Apple II cassette. Its programs come in three kinds: Integer BASIC's and Applesoft's, which
// LOAD reads, and parts of the memory, which the monitor reads when it is told where they belong. That was printed on
// the label. Here it is worked out from the bytes.

#pragma once

#include "devices/storage/tape/formats/apple2_tape/apple2_tape.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::host {

// The records of a .wav or a .csw, the first few. None if it can't be read.
[[nodiscard]] std::vector<devices::Apple2TapeRecord> apple2_records(std::span<const std::uint8_t> image, bool csw);

// The typist's script for the first copy of the program that is whole. `integer` says that the machine has Integer
// BASIC in its ROM (the first Apple II), and not Applesoft. Nothing for a tape that this machine can't load, or whose
// place in the memory isn't known.
[[nodiscard]] std::string apple2_tape_script(std::span<const devices::Apple2TapeRecord> tape, bool integer);

// Whether the tape wants the first Apple II: Integer BASIC, or a part of the memory, as most of its time.
[[nodiscard]] bool wants_first_apple2(std::span<const devices::Apple2TapeRecord> records);

// The Apple 1's interface writes the same signal, without a sum. What its monitor is told: the parts of the memory to
// load ("0300.0FFFR") and where the program starts ("E2B3R" for a BASIC program, before RUN).
struct Apple1Tape {
  std::string ranges;
  std::string start;
};
// From what is on the tape. Apple's BASIC tapes begin with BASIC's own page from 004A: the end of its memory is there, and
// the program lies right before it. The others are known by some of their bytes. Empty: nobody knows where it belongs.
[[nodiscard]] Apple1Tape apple1_tape(std::span<const devices::Apple2TapeRecord> records);

} // namespace vitrine::host
