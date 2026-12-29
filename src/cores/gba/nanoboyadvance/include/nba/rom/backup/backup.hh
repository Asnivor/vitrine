// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <nba/archive.hh>
#include <nba/integer.hh>
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace nba {

struct Backup {
  virtual ~Backup() = default;

  virtual void Reset() = 0;
  virtual auto Read (u32 address) -> u8 = 0;
  virtual void Write(u32 address, u8 value) = 0;

  virtual void Sync(Archive& archive) = 0;

  // (Vitrine) What it keeps; the host saves it.
  auto Memory() -> std::span<u8> { return memory; }

protected:
  explicit Backup(std::size_t size) : memory(size, 0xFF) {}

  void Fill(unsigned index, std::size_t length, u8 value) {
    std::fill_n(memory.begin() + index, length, value);
  }

  std::vector<u8> memory;
};

} // namespace nba
