// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/thomson/thmfc1.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "emu/services.h"

#include <optional>
#include <string_view>

namespace vitrine::cores::thomson {

// The CD 90-640 is polled through four WD1770 registers and a separate
// density/drive latch. The machine clocks it in 1 MHz E cycles.
class DiskController {
public:
  static constexpr int kRegisters = 0x10, kControl = 0x18;
  DiskController();
  void reset();
  void tick();
  void mount(std::size_t drive, std::shared_ptr<devices::FluxDisk> disk, std::shared_ptr<SectorWrites> writes);
  bool custom_ = false;
  int rom_bank_ = 0;
  std::uint8_t read(int offset, bool effects);
  void write(int offset, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);
  std::array<devices::FloppyDrive, 2> drives_;
  bool enabled_ = false;

private:
  Thmfc1 custom_controller_;
  devices::Wd1772 controller_;
  std::uint8_t control_ = 0;
};

// FD stores complete sides in sequence. SAP adds per-sector flags, IDs,
// obfuscation and checksums. Keep the original records for write-back. A flux image is the tracks themselves.
struct DiskImage {
  explicit DiskImage(std::vector<std::uint8_t> bytes, bool large = false);
  std::vector<std::uint8_t> save() const;
  // The file that a changed disk is written back to, or nullopt for one that hasn't changed.
  std::optional<emu::MediaBay::Written> written(std::string_view name) const;
  std::shared_ptr<devices::FluxDisk> disk_ = std::make_shared<devices::FluxDisk>();
  std::shared_ptr<SectorWrites> writes_;
  bool sap_ = false;

private:
  devices::FluxDisk with_sector_writes() const;

  std::vector<std::uint8_t> image_;
  int tracks_ = 40, sides_ = 1, bytes_ = 256;
};
} // namespace vitrine::cores::thomson
