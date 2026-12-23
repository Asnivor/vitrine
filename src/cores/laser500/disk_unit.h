// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/formats/laser_nic/laser_nic.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::laser500 {

// One drive's slot: its disks, and each written one back as a `.nic`.
class DriveSlot final : public QueuedSlot<std::shared_ptr<devices::NibbleDisk>> {
public:
  explicit DriveSlot(emu::MediaSlot slot) : QueuedSlot(std::move(slot)) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] devices::NibbleDisk* disk() const { return disk_.get(); }
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  std::shared_ptr<devices::NibbleDisk> disk_;
};

// The disk interface at ports &10 to &13 and its two drives: a shift register between the head and the CPU, and the
// phases of the drive's motor, which the program turns itself. Everything about the disk's format is the program's.
class DiskUnit final : public emu::DriveActivity {
public:
  static constexpr std::size_t kDrives = 2;

  explicit DiskUnit(int clock_hz);

  void attach(SlotBay& bay);
  void reset(std::int64_t now);
  [[nodiscard]] std::uint8_t read(std::uint8_t port, std::int64_t now);
  void write(std::uint8_t port, std::uint8_t value, std::int64_t now);
  [[nodiscard]] bool any_disk() const { return slots_[0].disk() != nullptr || slots_[1].disk() != nullptr; }
  [[nodiscard]] bool busy() const { return enabled(); }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity ----
  [[nodiscard]] std::vector<Drive> drives() const override;

private:
  [[nodiscard]] bool enabled() const;
  [[nodiscard]] std::size_t selected() const;
  [[nodiscard]] bool reading() const;
  void turn(std::int64_t now);
  void pass_cell(devices::NibbleDisk* disk, std::size_t track);
  void step();
  [[nodiscard]] bool noise();

  std::int64_t clock_hz_;
  std::array<DriveSlot, kDrives> slots_;
  std::array<int, kDrives> half_tracks_{};
  std::array<std::uint64_t, kDrives> steps_{};
  std::uint8_t latch_ = 0;
  bool sync_bytes_ = false; // the bytes written get two more cells
  bool ready_ = false;
  std::uint8_t written_ = 0; // the CPU's byte for the disk
  std::uint8_t read_ = 0;    // the disk's for the CPU
  std::uint8_t shifter_ = 0;
  int cells_left_ = 0; // of the byte going out
  std::uint32_t position_ = 0;
  std::int64_t turned_to_ = 0;
  std::int64_t phase_ = 0;
  std::uint16_t noise_ = 1;
};

} // namespace vitrine::cores::laser500
