// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/dafb.cpp (the registers), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/bus/nubus/nubus.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Apple's DAFB ("Direct Access Frame Buffer") of the Quadra 700 and 900: the video memory, its controller, the "Swatch"
// timing, a palette, and the "Turbo SCSI" gate that holds the processor for a SCSI chip's DMA. The picture's timing is
// the monitor's, not worked out from the registers. See README.md.
class Dafb {
public:
  enum class Monitor : std::uint8_t {
    kRgb13,    // 640 x 480
    kPortrait, // 640 x 870, monochrome
    kRgb16,    // 832 x 624
    kRgb21,    // 1152 x 870
  };
  static constexpr std::size_t kMemory = 0x200000;
  static constexpr std::uint32_t kRegisterSpace = 0x400;

  explicit Dafb(Monitor monitor);
  void reset();

  [[nodiscard]] const NubusRaster& raster() const;

  [[nodiscard]] std::uint32_t memory_read(std::uint32_t address, int bytes) const;
  void memory_write(std::uint32_t address, std::uint32_t value, int bytes);
  [[nodiscard]] std::uint8_t memory_peek(std::uint32_t address) const { return memory_[address % kMemory]; }

  // The registers, a longword each, at addresses that are multiples of four.
  std::uint32_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint32_t value);
  [[nodiscard]] std::uint32_t peek(std::uint32_t address) const;

  // A line of the picture is about to start: the lowest line after the last is the blanking's.
  void start_line(int line);
  [[nodiscard]] bool interrupt() const { return interrupts_ != 0; }
  void draw(int row, std::span<std::uint32_t> pixels) const;

  // The SCSI chip's DREQ, for the status register, and whether an access to its DMA port waits for it.
  void set_scsi_request(bool on) { scsi_request_ = on; }
  [[nodiscard]] bool scsi_read_waits() const { return (scsi_control_ & 0x080) != 0; }
  [[nodiscard]] bool scsi_write_waits() const { return (scsi_control_ & 0x100) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kTimings = 0x100 / 4;
  [[nodiscard]] std::uint32_t sense() const;
  [[nodiscard]] bool monochrome() const { return monitor_ == Monitor::kPortrait; }
  void write_palette(std::uint8_t value);

  Monitor monitor_;
  std::vector<std::uint8_t> memory_;
  std::uint32_t base_ = 0;
  std::uint32_t stride_ = 1024; // bytes
  std::uint16_t timing_ = 0;
  std::uint16_t config_ = 0;
  std::uint16_t block_ = 0;
  std::uint16_t test_ = 0;
  std::uint8_t sense_drive_ = 0;
  std::uint16_t scsi_control_ = 0;
  std::uint16_t second_scsi_control_ = 0;
  bool scsi_request_ = false;

  std::uint16_t mode_ = 1; // bit 0: no picture
  std::uint8_t enabled_ = 0;
  std::uint8_t interrupts_ = 0;
  std::uint16_t cursor_line_ = 0;
  std::array<std::uint16_t, kTimings> timings_{};

  std::array<std::uint32_t, 256> palette_{};
  std::uint8_t palette_address_ = 0;
  std::uint8_t palette_part_ = 0;
  std::uint8_t pixel_bus_ = 0;
};

} // namespace vitrine::devices
