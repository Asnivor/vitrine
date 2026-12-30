// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::mtx {

// Memotech's SDX disk controller: a WD1793-family FDC (an MB8877 or WD2793, clocked at 1 MHz) at ports &10-&13
// and a drive latch and status port at &14, with one or two 5.25" (or 3.5") 80-track double-sided drives. (MAME's
// sdx.cpp and MEMU's sdxfdc.c, read for the wiring.)
//
// &14 written: bit 0 the drive, bit 1 the side, bit 2 the motor, bit 3 "motor ready", bit 4 double density.
// &14 read: bits 0-3 the drive's configuration links (0 head-load solenoid fitted, 1 single-sided, 2 40-track,
// 3 one drive only: MEMU's reading of them), bit 5 the drive ready, bit 6 the FDC's INTRQ, bit 7 its DRQ. INTRQ
// goes nowhere else: the SDX's ROM polls.
//
// The same class is also the FDX's FDCX1 board (Wiring::Fdcx1): the FD1791 at &40-&43 and, from the MTX-FDX
// Technical Manual (ch. 2), a status byte at &44 (bits 0-1 the step-rate switches, 2 96 TPI, 3 double-sided, 4
// INTRQ, 5 DRQ, 6 and 7 READY from the 8" and the 5.25" connector: the manual has those two the other way round,
// but its PROM reads 7 for a 5.25" drive) and a control byte written there (bits 0-1 the
// drive, 2 drive select enable, 3 double density, 4 5.25" mode, 5 DMA enable, 6 DMA writes to the disk, 7 the
// side); &45 DRIVE SELECT CHANGE, &46/&47 the DMA address's low and high bytes. The board moves the data by DMA
// into or out of the memory the CPU sees, a byte as the 1791 asks, with no buffer and no interrupt.
class Sdx {
public:
  enum class Wiring { Sdx, Fdcx1 };
  // The FDCX1's DMA reaches memory through these (the MTX's bus as paged).
  using DmaRead = std::uint8_t (*)(void* context, std::uint16_t address);
  using DmaWrite = void (*)(void* context, std::uint16_t address, std::uint8_t value);

  explicit Sdx(std::int64_t cpu_hz, Wiring wiring = Wiring::Sdx);
  void set_dma(void* context, DmaRead read, DmaWrite write) {
    dma_context_ = context;
    dma_read_ = read;
    dma_write_ = write;
  }
  [[nodiscard]] Wiring wiring() const { return wiring_; }

  void set_drive_count(int n) { drive_count_ = n < 2 ? 1 : 2; }
  [[nodiscard]] int drive_count() const { return drive_count_; }

  // Ports &10-&14, or the FDCX1's &40-&47 (false: not the controller's).
  bool read(int port, std::int64_t cycle, std::uint8_t& value);
  bool write(int port, std::uint8_t value, std::int64_t cycle);

  // The FDC and the drives run up to `cycle`.
  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);

  [[nodiscard]] devices::FloppyDrive& drive(int d) { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool busy() const { return fdc_.busy(); }
  [[nodiscard]] int selected() const { return wiring_ == Wiring::Fdcx1 ? (control_ & 3) & 1 : control_ & 1; }

  void sync_state(emu::StateArchive& ar);

private:
  bool read_fdcx1(int port, std::uint8_t& value);
  bool write_fdcx1(int port, std::uint8_t value);
  void service_dma();

  Wiring wiring_;
  void* dma_context_ = nullptr;
  DmaRead dma_read_ = nullptr;
  DmaWrite dma_write_ = nullptr;
  std::uint16_t dma_ = 0; // the FDCX1's DMA address
  devices::Wd1772 fdc_;   // as a WD1793
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::uint8_t control_ = 0;
  int drive_count_ = 2;
  std::int64_t last_ = 0;
};

// An MTX disk image: a .mfloppy (MEMU's and MAME's: the sectors in order, cylinder by cylinder and side by side,
// 16 of 256 bytes a track: type 07 is 80 cylinders, 640K; type 03 40, 320K; a single-sided one half that), or an
// extended DSK. Throws devices::DiskFormatError.
[[nodiscard]] devices::FluxDisk load_mtx_disk(std::span<const std::uint8_t> data, std::string_view name);
// A disk the machine wrote to, as a .mfloppy.
[[nodiscard]] std::vector<std::uint8_t> mfloppy_from_flux(const devices::FluxDisk& disk);

} // namespace vitrine::cores::mtx
