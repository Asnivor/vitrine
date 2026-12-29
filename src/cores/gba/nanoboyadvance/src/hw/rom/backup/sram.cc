// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <nba/rom/backup/sram.hh>

namespace nba {

SRAM::SRAM() : Backup(32768) {
}

void SRAM::Reset() {
}

auto SRAM::Read(u32 address) -> u8 {
  return memory[address & 0x7FFF];
}

void SRAM::Write(u32 address, u8 value) {
  memory[address & 0x7FFF] = value;
}

} // namespace nba
