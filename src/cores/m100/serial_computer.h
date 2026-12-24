// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::m100 {

// A BASIC program as LIST would print it, if `file` is one in the machine's own tokens (as copied out of its memory);
// `rom` has the words. Otherwise nothing.
[[nodiscard]] std::optional<std::string> list_program(std::span<const std::uint8_t> file,
                                                      std::span<const std::uint8_t> rom);

// Another computer on the RS-232 port, as people put programs into these machines: when the machine opens the port it
// sends its text file, with a carriage return at each line's end and control-Z at the last, and heeds XON and XOFF.
// Time is the UART's clock, sixteen to a bit.
class SerialComputer {
public:
  // `nec`: the machine is a PC-8201, which has tokens of its own.
  void insert(std::span<const std::uint8_t> file, std::span<const std::uint8_t> rom, bool nec = false);
  void rewind();

  // The machine's DTR and RTS. Each time it opens the port the file starts again.
  void set_open(bool open);
  // The next byte, when it is time for one and the machine has read the last.
  [[nodiscard]] std::optional<std::uint8_t> next(std::int64_t clock, bool ready);
  // A byte from the machine. True if it was for the transfer.
  bool heard(std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> text_;
  std::uint32_t position_ = 0;
  std::int64_t due_ = 0;
  bool open_ = false;
  bool held_ = false; // XOFF
};

} // namespace vitrine::cores::m100
