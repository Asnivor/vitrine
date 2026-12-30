// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/rom/backup/flash.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/rom/backup/backup.hh>

namespace nba {

struct FLASH : Backup {
  enum Size {
    SIZE_64K  = 0,
    SIZE_128K = 1
  };

  FLASH(Size size_hint);

  void Reset() final;
  auto Read (u32 address) -> u8 final;
  void Write(u32 address, u8 value) final;

  void Sync(Archive& archive) final;

private:

  enum Command {
    READ_CHIP_ID = 0x90,
    FINISH_CHIP_ID = 0xF0,
    ERASE = 0x80,
    ERASE_CHIP = 0x10,
    ERASE_SECTOR = 0x30,
    WRITE_BYTE = 0xA0,
    SELECT_BANK = 0xB0
  };

  void HandleCommand(u32 address, u8 value);
  void HandleExtended(u32 address, u8 value);

  auto Physical(int index) -> int { return current_bank * 65536 + index; }

  Size size;

  int current_bank;
  int phase;
  bool enable_chip_id;
  bool enable_erase;
  bool enable_write;
  bool enable_select;
};

} // namespace nba
