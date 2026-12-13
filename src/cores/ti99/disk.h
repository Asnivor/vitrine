// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "emu/core.h"
#include "emu/media_queue.h"

namespace vitrine::cores::ti99 {

// TI disk controller card (Console and PEB Technical Data, disk controller
// chapter). The shared WD1793 engine runs in FM only. The card selects
// one of three mechanisms and holds READY until DRQ, IRQ or motor timeout.
class DiskCard {
public:
  static constexpr int kBase = 0x4000, kRegisterRead = 0x5ff0, kRegisterWrite = 0x5ff8;
  static constexpr int kCruBase = 0x1100 / 2;
  static constexpr int kDrives = 3;
  explicit DiskCard(const emu::CoreCreateParams& params);
  bool selected() const { return (control_ & kSelect) != 0; }
  void reset(std::int64_t cycle);
  void run_to(std::int64_t cycle);
  bool waiting(std::int64_t cycle) const { return cycle < clock_; }
  bool cru_read(int bit) const;
  void cru_write(int bit, bool value);
  std::uint8_t peek(std::uint16_t address) const;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t data);
  void sync_state(emu::StateArchive& archive);
  std::size_t add(std::size_t drive, std::span<const std::uint8_t> bytes, std::string name);
  void select(std::size_t drive, std::optional<std::size_t> index);
  std::optional<emu::MediaBay::Written> written(std::size_t drive, std::size_t index) const;
  std::array<emu::MediaQueue<std::shared_ptr<devices::FluxDisk>>, kDrives> disks_;
  std::array<devices::FloppyDrive, kDrives> drives_;

private:
  enum Control { kSelect = 1, kMotor = 2, kWait = 4, kHead = 8, kDrive1 = 16, kDrive2 = 32, kDrive3 = 64, kSide = 128 };
  std::array<std::uint8_t, 8192> dsr_{};
  devices::Wd1772 controller_;
  std::uint8_t control_ = 0;
  std::int64_t clock_ = 0, motor_end_ = 0;
  void connect();
  void hold();
};

} // namespace vitrine::cores::ti99
