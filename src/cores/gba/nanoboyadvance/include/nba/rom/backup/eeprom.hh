// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/rom/backup/eeprom.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/rom/backup/backup.hh>
#include <nba/scheduler.hh>

namespace nba {

struct EEPROM : Backup {
  enum Size {
    SIZE_4K  = 0,
    SIZE_64K = 1,
    DETECT = 2
  };

  EEPROM(Size size_hint, core::Scheduler& scheduler);

  void Reset() final;
  auto Read (u32 address) -> u8 final;
  void Write(u32 address, u8 value) final;

  void Sync(Archive& archive) final;

  void SetSizeHint(Size size);

private:
  enum State {
    STATE_ACCEPT_COMMAND = 1 << 0,
    STATE_READ_MODE      = 1 << 1,
    STATE_WRITE_MODE     = 1 << 2,
    STATE_GET_ADDRESS    = 1 << 3,
    STATE_READING        = 1 << 4,
    STATE_DUMMY_NIBBLE   = 1 << 5,
    STATE_WRITING        = 1 << 6,
    STATE_EAT_DUMMY      = 1 << 7,
    STATE_BUSY           = 1 << 8
  };

  void ResetSerialBuffer();

  void OnReadyAfterWrite();

  // (Vitrine) The memory is always that of the larger chip.
  auto Cell(int index) -> u8&;

  int size;

  core::Scheduler& scheduler;

  int state;
  int address;
  u64 serial_buffer;
  int transmitted_bits;

  bool detect_size;
};

} // namespace nba
