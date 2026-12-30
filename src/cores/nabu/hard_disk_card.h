// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/devices/bus/nabupc/hdd.cpp, commit 774a180df2b6ef9c53e48337792256817c50f768
// (BSD-3-Clause, copyright-holders: Brian Johnson): the card's ports and the number it goes by.

#pragma once

#include "cores/shared/image_file_slot.h"
#include "devices/storage/hard_disk/wd1002/wd1002.h"

#include <cstdint>
#include <memory>

namespace vitrine::cores::nabu {

// NABU's hard disk card for an option slot: Western Digital's controller with its eight registers, and at the slot's last
// port the number that the ROM looks for. It is in the machine while there is a disk for it.
class HardDiskCard {
public:
  explicit HardDiskCard(int clock_hz) : clock_hz_(clock_hz) {}

  [[nodiscard]] ImageFileSlot& slot() { return slot_; }
  [[nodiscard]] bool fitted() const { return slot_.image() != nullptr; }
  [[nodiscard]] bool busy() const { return controller_.busy(); }
  void reset() { controller_.reset(); }

  // `port`: 0 to 15 in the slot.
  [[nodiscard]] std::uint8_t read(int port, std::int64_t clock) {
    if (fitted() && port < devices::Wd1002::kPorts) {
      return controller_.read(port, microseconds(clock));
    }
    return fitted() && port == kNumberPort ? kNumber : std::uint8_t{0xFF};
  }
  void write(int port, std::uint8_t value, std::int64_t clock) {
    if (fitted() && port < devices::Wd1002::kPorts) {
      controller_.write(port, value, microseconds(clock));
    }
  }
  void run_to(std::int64_t clock) { controller_.run_to(microseconds(clock)); }

  void sync_state(emu::StateArchive& archive) {
    slot_.sync_state(archive);
    if (archive.is_reading()) {
      controller_.reattach(slot_.image());
    }
    controller_.sync_state(archive);
  }

private:
  static constexpr int kNumberPort = 0x0F;
  static constexpr std::uint8_t kNumber = 0xE8;

  [[nodiscard]] std::int64_t microseconds(std::int64_t clock) const { return clock * 1'000'000 / clock_hz_; }

  int clock_hz_;
  devices::Wd1002 controller_{0};
  ImageFileSlot slot_{{"hard_disk", "Hard disk", {"chd", "hdd"}},
                      [this](std::shared_ptr<devices::DiskImage> image, bool restored) {
                        if (!restored) {
                          controller_.attach(image.get());
                        }
                      }};
};

} // namespace vitrine::cores::nabu
