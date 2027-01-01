// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"
#include "devices/io/z80dma/z80dma.h"

#include <cstdint>

namespace vitrine::cores::super80 {

// The Super-80R's and V's disk board: a WD2793 at &38 to &3B, its signals at &3E, the drive latch at &3F, and a Z80 DMA at
// &30 that moves the bytes. It has two drives by default and can be fitted with drives C and D.
class DiskBoard {
public:
  DiskBoard(std::int64_t clock_hz, int drive_count);

  void attach(SlotBay& bay) { station_.attach(bay); }
  void reset(std::int64_t now);

  [[nodiscard]] static bool decodes(int port) {
    return port == kDmaPort || (port >= kChipPort && port < kChipPort + 4) || port == kSignalsPort || port == kSelectPort;
  }
  [[nodiscard]] std::uint8_t read(int port, std::int64_t now);
  void write(int port, std::uint8_t value, std::int64_t now);

  [[nodiscard]] devices::Z80Dma& dma() { return dma_; }
  // Whether the DMA controller moves a byte now: the chip asks for one.
  [[nodiscard]] bool dma_due(std::int64_t now);

  [[nodiscard]] FluxStation& station() { return station_; }
  [[nodiscard]] const FluxStation& station() const { return station_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kDmaPort = 0x30, kChipPort = 0x38, kSignalsPort = 0x3E, kSelectPort = 0x3F;

  FluxStation station_;
  devices::Z80Dma dma_;
  std::uint8_t select_ = 0;
  int drive_count_;
};

} // namespace vitrine::cores::super80
