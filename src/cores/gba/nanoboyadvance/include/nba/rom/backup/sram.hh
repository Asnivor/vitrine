// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/rom/backup/sram.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/rom/backup/backup.hh>

namespace nba {

struct SRAM : Backup {
  SRAM();

  void Reset() final;
  auto Read (u32 address) -> u8 final;
  void Write(u32 address, u8 value) final;

  void Sync(Archive& archive) final;
};

} // namespace nba
