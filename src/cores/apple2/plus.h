// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/apple/apple2e.cpp (BSD-3-Clause, copyright-holders R. Belmont and others): the MIG and
// the accelerator's registers. What selects the external 3.5-inch drive is as in M.G.'s notes on the MIG (README.md),
// the other way round from MAME.

#pragma once

#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "devices/storage/floppy/drives/apple/apple_drives.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::cores::apple2 {

// The IIc Plus's disks: an IWM on its own, a 3.5-inch drive inside, and a port for a second one and for two 5.25-inch
// drives. The MIG (Multidrive Interface Glue) says which of them answers, and has 2K of memory that the firmware reads
// the 3.5-inch disk through. Times are of the 14 MHz clock.
class PlusDisks {
public:
  static constexpr unsigned kDrives525 = 2, kDrives = 4; // the two 5.25-inch ones, the built-in one, the external one

  PlusDisks() {
    iwm_.connect(0, &lines_[0], 0);
    iwm_.connect(1, &lines_[1], 0);
  }
  PlusDisks(const PlusDisks&) = delete; // the IWM's connections point into it
  PlusDisks& operator=(const PlusDisks&) = delete;

  void reset(std::uint64_t time) {
    enabled_ = 0;
    phases_ = 0;
    page_ = 0;
    built_in_ = external_35_ = false;
    iwm_.reset(time);
    select_head(false, time);
  }
  // The MIG is held in reset while the firmware's first bank is in place.
  void leave_bank(std::uint64_t time) {
    iwm_.sync(time);
    built_in_ = external_35_ = false;
    route(time);
    select_head(false, time);
  }

  std::uint8_t read(unsigned address, std::uint64_t time) { return iwm_.read(static_cast<int>(address), time); }
  void write(unsigned address, std::uint8_t value, std::uint64_t time) {
    iwm_.write(static_cast<int>(address), value, time);
  }
  [[nodiscard]] std::uint8_t peek(unsigned address) const { return iwm_.peek(static_cast<int>(address)); }
  void run_to(std::uint64_t time) { iwm_.sync(time); }

  // ---- the MIG, at CC00 to CCFF and CE00 to CEFF ----
  static bool is_mig(std::uint16_t address) { return (address & 0xFD00) == 0xCC00; }
  // -1 is nothing: the bus floats.
  [[nodiscard]] int peek_mig(std::uint16_t address) const {
    return address >= kWindow && address < kWindow + 0x40 ? ram_[page_ + (address & 0x1F)] : -1;
  }
  int read_mig(std::uint16_t address, std::uint64_t time) {
    const int value = peek_mig(address);
    switch (address & 0xFFE0) {
    case kWindow + 0x20:
      next_page();
      break;
    case kWindow + 0x40:
      select_head(false, time);
      break;
    case kWindow + 0x60:
      select_head(true, time);
      break;
    default:
      first_page(address);
      break;
    }
    return value;
  }
  void write_mig(std::uint16_t address, std::uint8_t value, std::uint64_t time) {
    if (peek_mig(address) >= 0) {
      ram_[page_ + (address & 0x1F)] = value;
    }
    switch (address & 0xFFE0) {
    case 0xCC40:
      if (address == 0xCC40) {
        iwm_.reset(time);
      }
      break;
    case 0xCC80:
    case 0xCCC0:
      choose(built_in_, address < 0xCCC0, time);
      break;
    case kWindow + 0x20:
      next_page();
      break;
    case kWindow + 0x40:
    case kWindow + 0x60:
      choose(external_35_, address < kWindow + 0x60, time);
      break;
    default:
      first_page(address);
      break;
    }
  }

  // ---- the drives, by number: 0 and 1 the 5.25-inch ones ----
  void set_image(unsigned drive, devices::apple_disk::Image* image, std::uint64_t time) {
    iwm_.sync(time);
    if (drive < kDrives525) {
      drives525_[drive].set_image(image, time);
    } else {
      drives35_[drive - kDrives525].set_image(image, time);
    }
  }
  [[nodiscard]] bool turning(unsigned drive) const {
    return drive < kDrives525 ? drives525_[drive].turning() : drives35_[drive - kDrives525].turning();
  }
  [[nodiscard]] unsigned cylinder(unsigned drive) const {
    return drive < kDrives525 ? drives525_[drive].quarter_track() / 4 : drives35_[drive - kDrives525].cylinder();
  }
  [[nodiscard]] std::uint64_t steps(unsigned drive) const {
    return drive < kDrives525 ? drives525_[drive].steps() : drives35_[drive - kDrives525].steps();
  }
  // The machine has let the disk out itself since the last call.
  [[nodiscard]] bool take_ejected(unsigned drive) {
    return drive >= kDrives525 && std::exchange(ejected_[drive - kDrives525], false);
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("PlusDisks", 1, [&] {
      iwm_.sync_state(ar);
      for (auto& drive : drives525_) {
        drive.sync_state(ar);
      }
      for (auto& drive : drives35_) {
        drive.sync_state(ar);
      }
      ar.sync_array("MigRam", std::span(ram_));
      ar.sync("MigPage", page_);
      ar.sync("BuiltIn", built_in_);
      ar.sync("External35", external_35_);
      ar.sync("Head", head_);
      ar.sync("Phases", phases_);
      ar.sync("Enabled", enabled_);
      ar.sync_array("Ejected", std::span(ejected_));
      if (ar.is_reading() && (enabled_ > 2 || page_ >= ram_.size() || page_ % kPageSize != 0)) {
        throw emu::StateError("Apple IIc Plus disk state out of range");
      }
    });
  }

private:
  static constexpr std::uint16_t kWindow = 0xCE00;
  static constexpr std::uint32_t kPageSize = 0x20;
  static constexpr unsigned kClocksPerFclk = 2;

  // What the IWM sees behind each of its two enable lines.
  class Line final : public devices::IwmDrive {
  public:
    Line(PlusDisks& disks, std::uint8_t number) : disks_(disks), number_(number) {}
    std::uint64_t next_flux(std::uint64_t time, std::uint64_t limit) override { return disks_.next_flux(time, limit); }
    void begin_write(std::uint64_t /*time*/) override {}
    void write_cell(std::uint64_t time, bool flux) override { disks_.write_cell(time, flux); }
    void end_write(std::uint64_t /*time*/) override { disks_.end_write(); }
    bool sense(std::uint64_t time) override { return disks_.sense(time); }
    void set_phases(std::uint64_t time, std::uint8_t phases) override { disks_.set_phases(phases, time); }
    void set_enabled(std::uint64_t time, bool enabled) override {
      disks_.enabled_ = enabled ? number_ : std::uint8_t{0};
      disks_.route(time);
    }

  private:
    PlusDisks& disks_;
    std::uint8_t number_;
  };
  // The computer's own 2 MHz, which times the slower writes.
  class Q3 final : public devices::IwmBusClock {
  public:
    std::uint64_t after(std::uint64_t time, unsigned count) override { return (time / kClocks + count) * kClocks; }

  private:
    static constexpr std::uint64_t kClocks = 7;
  };

  // The drive the lines reach. With `built_in_` the second enable line is the drive inside.
  [[nodiscard]] devices::AppleDrive35* current_35() {
    if (enabled_ == 2 && built_in_) {
      return &drives35_[0];
    }
    return enabled_ == 1 && external_35_ ? &drives35_[1] : nullptr;
  }
  [[nodiscard]] devices::AppleDrive525* current_525() {
    return enabled_ == 0 || external_35_ || (enabled_ == 2 && built_in_) ? nullptr : &drives525_[enabled_ - 1u];
  }
  void route(std::uint64_t time) {
    auto* chosen = current_525();
    for (auto& drive : drives525_) {
      drive.set_enabled(&drive == chosen, time);
    }
    if (chosen != nullptr) {
      chosen->set_phases(phases_);
    }
    if (auto* drive = current_35()) {
      drive->follow_phases(phases_);
    }
  }
  void choose(bool& which, bool on, std::uint64_t time) {
    iwm_.sync(time);
    which = on;
    route(time);
  }
  void select_head(bool second, std::uint64_t time) {
    iwm_.sync(time);
    head_ = second;
    for (auto& drive : drives35_) {
      drive.set_head_select(second);
    }
  }
  void next_page() { page_ = static_cast<std::uint32_t>((page_ + kPageSize) % ram_.size()); }
  void first_page(std::uint16_t address) {
    if (address == kWindow + 0xA0) {
      page_ = 0;
    }
  }

  std::uint64_t next_flux(std::uint64_t time, std::uint64_t limit) {
    std::uint64_t at = 0;
    const std::uint64_t from = time - 1; // the drives look from after it
    bool found = false;
    if (auto* drive = current_35()) {
      found = drive->next_flux(from, limit, at);
    } else if (auto* drive525 = current_525()) {
      found = drive525->next_flux(from, limit, at);
    }
    return found ? at : devices::IwmDrive::kNever;
  }
  void write_cell(std::uint64_t time, bool transition) {
    if (auto* drive = current_35()) {
      drive->write_bit(time, transition);
    } else if (auto* drive525 = current_525()) {
      drive525->write_bit(time, transition);
    }
  }
  void end_write() {
    for (auto& drive : drives525_) {
      drive.end_write();
    }
    for (auto& drive : drives35_) {
      drive.end_write();
    }
  }
  bool sense(std::uint64_t time) {
    if (auto* drive = current_35()) {
      return drive->sense(time);
    }
    const auto* drive = current_525();
    return drive == nullptr || drive->write_protected();
  }
  void set_phases(std::uint8_t phases, std::uint64_t time) {
    if (phases == phases_) { // both lines have them
      return;
    }
    phases_ = phases;
    if (auto* drive = current_35()) {
      if (drive->set_phases(phases, time)) {
        ejected_[static_cast<std::size_t>(drive - drives35_.data())] = true;
      }
      return;
    }
    route(time);
  }

  std::array<Line, 2> lines_{Line(*this, 1), Line(*this, 2)};
  Q3 q3_;
  devices::Iwm iwm_{kClocksPerFclk, &q3_};
  std::array<devices::AppleDrive525, kDrives525> drives525_;
  std::array<devices::AppleDrive35, kDrives - kDrives525> drives35_;
  std::array<std::uint8_t, 0x800> ram_{};
  std::uint32_t page_ = 0;
  bool built_in_ = false, external_35_ = false, head_ = false;
  std::uint8_t phases_ = 0;
  std::uint8_t enabled_ = 0; // the enable line that is low: 0 is neither
  std::array<bool, kDrives - kDrives525> ejected_{};
};

// The accelerator Apple licensed from Zip Technology: a 65C02 at 4 MHz with a cache. Its registers are at C05A to C05F,
// once 5A has been written to C05A four times running. The cache itself isn't modelled: everything but the I/O page
// runs at full speed.
class Accelerator {
public:
  static constexpr std::uint32_t kHz = 4'000'000;

  void reset() { *this = {}; }
  [[nodiscard]] bool fast(std::uint64_t time) const { return enabled_ && time >= slow_until_; }
  [[nodiscard]] bool open() const { return unlocked_; }
  // Whether the annunciators miss an access to C058 to C05F.
  [[nodiscard]] bool takes(unsigned port) const { return unlocked_ && enabled_ && (port & 0xF8) == 0x58; }

  // Every write, before it is made: one elsewhere starts the count again.
  void watch(std::uint16_t address, std::uint8_t value) {
    if (address != 0xC05A || value != kKey) {
      count_ = 0;
    } else if (count_ < kKeys && ++count_ == kKeys) {
      unlocked_ = true;
    }
  }
  void write(unsigned port, std::uint8_t value) {
    if (port == 0x5A && value == kLock) {
      unlocked_ = false;
      return;
    }
    if (!unlocked_) {
      return;
    }
    switch (port) {
    case 0x5A:
      enabled_ = enabled_ && value == kKey;
      break;
    case 0x5B:
      enabled_ = true;
      break;
    case 0x5C:
      slots_ = value;
      break;
    case 0x5E:
      never_slows_ = (value & 0x80) != 0;
      if (never_slows_) {
        slow_until_ = 0;
      }
      break;
    case 0x5F:
      game_ = value;
      break;
    default:
      break;
    }
  }
  // An access that the accelerator slows down for: a slot (1 to 7), the speaker or the paddles.
  void slot(unsigned number, std::uint64_t time) { slow(slots_ >> number, 52, time); }
  void speaker(std::uint64_t time) { slow(slots_, 5, time); }
  void paddles(std::uint64_t time) { slow(game_ >> 6, 5, time); }

  // What C058 to C05F read once it is open, or -1. `switches` is C05E's: the memory's soft switches.
  [[nodiscard]] int peek(unsigned port, std::uint64_t time, std::uint8_t switches) const {
    if (!unlocked_) {
      return -1;
    }
    switch (port) {
    case 0x58:
      return 0xC0;
    case 0x59:
      return 0x20;
    case 0x5A:
    case 0x5D:
    case 0x5F:
      return 0;
    case 0x5B: {
      constexpr std::uint8_t kLargestCache = 3;
      constexpr std::uint64_t kHalfPeriod = 512 * 14;
      return static_cast<std::uint8_t>(((time / kHalfPeriod & 1) << 7) | (game_ >> 2 & 0x20) | (enabled_ ? 0 : 0x10) |
                                       (time < slow_until_ ? 0x08 : 0) | kLargestCache);
    }
    case 0x5C:
      return slots_;
    case 0x5E:
      return switches;
    default:
      return -1;
    }
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Accelerator", 1, [&] {
      ar.sync("Enabled", enabled_);
      ar.sync("Unlocked", unlocked_);
      ar.sync("NeverSlows", never_slows_);
      ar.sync("Count", count_);
      ar.sync("Slots", slots_);
      ar.sync("Game", game_);
      ar.sync("SlowUntil", slow_until_);
    });
  }

private:
  static constexpr std::uint8_t kKey = 0x5A, kLock = 0xA5, kKeys = 4;
  static constexpr std::uint64_t kClocksPerMillisecond = 14'318;

  void slow(unsigned bit, unsigned milliseconds, std::uint64_t time) {
    if ((bit & 1) != 0 && !never_slows_) {
      slow_until_ = time + milliseconds * kClocksPerMillisecond;
    }
  }

  bool enabled_ = true, unlocked_ = false, never_slows_ = false;
  std::uint8_t count_ = 0;
  std::uint8_t slots_ = 0xE4; // 7, 6, 5 and 2
  std::uint8_t game_ = 0x40;
  std::uint64_t slow_until_ = 0;
};

} // namespace vitrine::cores::apple2
