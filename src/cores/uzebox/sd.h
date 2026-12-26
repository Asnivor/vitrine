// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once
#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <memory>

namespace vitrine::cores::uzebox {
// Standard-capacity SD as seen by the Uzebox kernel. One exchange per completed SPI byte,
// with the file and dirty sectors owned by ImageFileSlot.
class Card {
public:
  void insert(std::shared_ptr<devices::DiskImage> image);
  void select(bool on);
  std::uint8_t exchange(std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  void command();
  void read_sector();
  std::shared_ptr<devices::DiskImage> image_;
  std::array<std::uint8_t, 6> request_{};
  std::array<std::uint8_t, 512> sector_{};
  std::array<std::uint8_t, 520> reply_{};
  int received_ = 0, at_ = 0, end_ = 0, writing_ = -1;
  std::uint32_t block_ = 0;
  bool selected_ = false, idle_ = true, stream_ = false, multiple_ = false;
};
} // namespace vitrine::cores::uzebox
