// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/tvc/hbf.cpp and hbf.h (the HBF floppy interface's memory map,
//               ROM banking and WD1793 control) and src/lib/formats/tvc_dsk.cpp (the 5.25 inch
//               MFM disk layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::tvc {

// The HBF floppy interface: one 16K page of the expansion bus (first 4K a bank of its 16K ROM,
// the rest a 4K RAM), and a WD1793 at ports &10-&1B with two 5.25 inch drives. The ROM has four
// 4K banks; port &18 bits 4-5 pick one.
class Hbf {
public:
  Hbf(std::int64_t cpu_hz);

  void set_rom(std::vector<std::uint8_t> rom); // 16K, one of the four BIOS images
  void reset(std::int64_t cycle);
  void catch_up(std::int64_t cycle);

  [[nodiscard]] std::uint8_t read(std::uint16_t offset) const; // offset within the 16K page
  void write(std::uint16_t offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t io_read(std::uint16_t port);
  void io_write(std::uint16_t port, std::uint8_t value, std::int64_t cycle);

  // Media: a .dsk/.img of 360K (80 x 1 x 9 x 512) or 720K (80 x 2 x 9 x 512).
  [[nodiscard]] static std::shared_ptr<devices::FluxDisk> load_disk(std::span<const std::uint8_t> image,
                                                                    const std::string& name);
  [[nodiscard]] static std::optional<std::vector<std::uint8_t>> write_disk(const devices::FluxDisk& disk);

  std::array<devices::FloppyDrive, 2> drives;
  devices::Wd1793 fdc;

  void sync_state(emu::StateArchive& ar);

private:
  struct Host final : devices::FdcHost {
    Hbf* hbf = nullptr;
    void on_fdc_interrupt(bool on) override;
  };
  Host host_;
  std::int64_t last_ = 0;
  std::uint8_t rom_bank_ = 0;
  std::vector<std::uint8_t> rom_ = std::vector<std::uint8_t>(0x4000, 0xFF);
  std::array<std::uint8_t, 0x1000> ram_{};
  int selected_drive_ = -1;
  bool dden_ = true;
  int side_ = 0;
  bool intrq_ = false;
};

} // namespace vitrine::cores::tvc
