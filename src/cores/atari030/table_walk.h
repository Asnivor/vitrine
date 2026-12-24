// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <cstdint>

namespace vitrine::cores::atari030 {

// Which bus cycles are the 68030's own, reading and marking its translation tables. The chip puts supervisor data on
// its function code pins for them whatever the program is (MC68030 User's Manual, chapter 9), so the first 2K of the ST
// RAM, where TOS and EmuTOS keep the tables, answers them while a user program runs.
//
// Moira doesn't say so itself. But it asks dsack() how wide the port is before each longword it reads for the program,
// and not for the tables, which it reads by the longword and marks by the word just after reading them.
class TableWalk {
public:
  void program_cycle(std::uint32_t address) {
    program_ = address;
    table_ = kNone;
  }

  // A longword of the tables, on a bus of sixteen bits: there Moira reads the program's by the word, and only the
  // tables' by the longword.
  void table_cycle(std::uint32_t address) { table_ = address; }

  // A bus cycle about to be made: true for the tables'.
  template <int kBytes>
  bool reads(std::uint32_t address) {
    if (kBytes != 4 || address == program_) {
      return false;
    }
    table_ = address;
    return true;
  }
  template <int kBytes>
  [[nodiscard]] bool writes(std::uint32_t address) const {
    // the marks are in the second word of a descriptor, which may be one longword or two
    return kBytes == 2 && table_ != kNone && (address == table_ + 2 || address == table_ - 2);
  }

  template <class Archive>
  void sync_state(Archive& archive) {
    archive.sync("WalkProgram", program_);
    archive.sync("WalkTable", table_);
  }

private:
  static constexpr std::uint32_t kNone = 0xffffffff;
  std::uint32_t program_ = kNone;
  std::uint32_t table_ = kNone;
};

} // namespace vitrine::cores::atari030
