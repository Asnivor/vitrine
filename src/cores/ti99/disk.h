// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/tms9901/tms9901.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "emu/core.h"
#include "emu/media_queue.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::ti99 {

// A disk in a drive: the written-tracks view and the geometry its image came from, for writing it back.
struct DiskMedium {
  std::shared_ptr<devices::FluxDisk> disk;
  int tracks = 40;
  int sectors = 9;
  int sides = 1;
  bool mfm = false;  // double density, MFM tracks rather than FM
};

// A TI peripheral-expansion-box disk card. The card selected by the disk_card sync setting:
// - TI: the original TI disk controller, three single-density drives and its 2 x 4K DSR ROMs;
// - BwG: the SNUG BwG, a WD1773 with an MM58274C real-time clock, a 32K banked DSR ROM and 2K of
//   buffer RAM, four double-density double-sided drives;
// - CorComp: CorComp's controller, revision A: a WD1773 with a TMS9901 and 16K of ROM, four drives;
// - Myarc: Myarc's DDCC-1, a WD1770 with 8K of ROM and 2K of RAM, four drives.
// The shared WD177x engine runs against the drives; the card decodes its memory and CRU lines.
class DiskCard {
public:
  enum class Kind { Ti, Bwg, CorComp, Myarc };
  static constexpr int kBase = 0x4000, kRegisterRead = 0x5ff0, kRegisterWrite = 0x5ff8;
  static constexpr int kCruBase = 0x1100 / 2;
  static constexpr int kDrives = 4;  // all but the TI card, which has three

  explicit DiskCard(const emu::CoreCreateParams& params);
  [[nodiscard]] Kind kind() const { return kind_; }
  [[nodiscard]] int drive_count() const { return kind_ == Kind::Ti ? 3 : 4; }
  [[nodiscard]] bool selected() const;
  void reset(std::int64_t cycle);
  void run_to(std::int64_t cycle);
  bool waiting(std::int64_t cycle) const { return cycle < clock_; }
  bool cru_read(int bit);
  void cru_write(int bit, bool value);
  std::uint8_t peek(std::uint16_t address) const;
  // Below it a read of the card's space only looks.
  [[nodiscard]] int first_register() const {
    return kind_ == Kind::Myarc ? 0x5f00 : kind_ == Kind::CorComp ? 0x5f80 : kRegisterRead;
  }
  std::uint8_t read(std::uint16_t address);
  std::uint8_t read_odd(std::uint16_t address); // the low byte of a console's word
  void write(std::uint16_t address, std::uint8_t data);
  void sync_state(emu::StateArchive& archive);
  std::size_t add(std::size_t drive, std::span<const std::uint8_t> bytes, std::string name);
  void select(std::size_t drive, std::optional<std::size_t> index);
  std::optional<emu::MediaBay::Written> written(std::size_t drive, std::size_t index) const;
  std::array<emu::MediaQueue<DiskMedium>, kDrives> disks_;
  std::array<devices::FloppyDrive, kDrives> drives_;

private:
  enum Control { kSelect = 1, kMotor = 2, kWait = 4, kHead = 8, kDrive1 = 16, kDrive2 = 32, kDrive3 = 64, kSide = 128 };
  DiskMedium decode(std::span<const std::uint8_t> image) const;
  void connect();
  void share_motor();
  void hold();
  void bwg_write_latch(int bit, bool value);
  void bwg_rtc_write(int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t bwg_rtc_read(int reg) const;

  Kind kind_ = Kind::Ti;
  std::array<std::uint8_t, 0x8000> dsr_{};
  devices::Wd1772 controller_;
  std::uint8_t control_ = 0;
  std::int64_t clock_ = 0, motor_end_ = 0;

  // BwG: the two HC259 addressable latches (CRU bits 0-7 and 8-15), 2K buffer RAM and the RTC.
  std::uint8_t bwg_latch0_ = 0, bwg_latch8_ = 0;
  std::array<std::uint8_t, 2048> bwg_ram_{};
  std::array<std::uint8_t, 16> bwg_rtc_{};
  std::int64_t bwg_rtc_next_ = 0;
  int bwg_drive_ = 0;
  int bwg_side_ = 0;
  bool bwg_double_ = true;

  devices::Tms9901 cc_lines_;              // CorComp: the drives, the ROM's bank and the switches
  std::array<std::uint8_t, 128> cc_ram_{}; // the upper four bits only

  enum MyarcControl {
    kMyarcSelect = 1,
    kMyarcRunning = 2, // the controller isn't held in reset
    kMyarcSide = 4,
    kMyarcSingleDensity = 8, // and the ROM's other half
    kMyarcFirstDrive = 16
  };
  std::uint8_t myarc_latch_ = 0;
  std::array<std::uint8_t, 2048> myarc_ram_{};
};

} // namespace vitrine::cores::ti99
