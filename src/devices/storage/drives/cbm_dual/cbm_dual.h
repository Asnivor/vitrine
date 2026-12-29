// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/ieee488/c8050.cpp, c8050fdc.cpp, c2040.cpp, c2040fdc.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6530/mos6530.h"
#include "devices/io/via6522/via6522.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

// The IEEE-488 bus's lines as levels: false while anything pulls them low.
struct Ieee488Lines {
  bool atn = true, dav = true, nrfd = true, ndac = true, eoi = true;
  std::uint8_t data = 0xFF;
};

class CbmDualDrive;

namespace cbm_dual_detail {
struct DosLink {
  CbmDualDrive* d = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
struct ControllerLink {
  CbmDualDrive* d = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
} // namespace cbm_dual_detail

// Commodore's dual disk drives for the IEEE-488 bus: the 4040, 8050 and 8250 (README.md). Two processors at 1 MHz share
// 4K of RAM: a 6502 runs the DOS and talks on the bus through two 6532s, and a 6504 works the two mechanisms through a
// 6530 and a 6522. A cycle at a time in step with the computer.
class CbmDualDrive {
public:
  enum class Model : std::uint8_t { Cbm4040, Cbm8050, Cbm8250 };

  struct Roms {
    std::vector<std::uint8_t> dos;        // 12K (4040) or 16K
    std::vector<std::uint8_t> controller; // the 6530's 1K
  };

  CbmDualDrive(Model model, Roms roms, int device);

  void power_on();
  void reset();

  // One 1 MHz cycle, with the bus as the rest of it stands.
  void tick(const Ieee488Lines& others);
  // What the drive drives.
  [[nodiscard]] const Ieee488Lines& lines() const { return out_; }

  void insert(int unit, std::shared_ptr<GcrDisk> disk);
  // The same disk as before, without its going in or out (a state's, or a queue's that moved).
  void rebind(int unit, std::shared_ptr<GcrDisk> disk) { units_[index(unit)].disk = std::move(disk); }
  [[nodiscard]] bool light(int unit) const { return (riot_[1].port_b() & (unit == 0 ? 0x10 : 0x08)) != 0; }
  [[nodiscard]] bool error_light() const { return (riot_[1].port_b() & 0x20) != 0; }
  [[nodiscard]] bool motor(int unit) const { return units_[index(unit)].motor; }
  [[nodiscard]] std::uint64_t steps(int unit) const { return units_[index(unit)].steps; }
  [[nodiscard]] std::uint64_t bumps(int unit) const { return units_[index(unit)].bumps; }
  [[nodiscard]] int position(int unit) const { return units_[index(unit)].position; } // in steps

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;            // as the DOS's processor sees it
  [[nodiscard]] std::uint8_t peek_controller(std::uint16_t address) const; // and the controller's
  [[nodiscard]] std::uint16_t dos_pc() const { return dos_.address(); }
  [[nodiscard]] std::uint16_t controller_pc() const { return controller_.address(); }

  void sync_state(emu::StateArchive& ar);

private:
  friend struct cbm_dual_detail::DosLink;
  friend struct cbm_dual_detail::ControllerLink;

  struct Unit {
    std::shared_ptr<GcrDisk> disk;
    int position = 0;
    int phase = 0;
    int dark = 0; // cycles that the write-protect sensor stays dark, a disk passing it
    bool motor = false;
    std::uint32_t bit = 0;
    std::uint64_t steps = 0, bumps = 0; // for the drive's sounds: not state
  };

  static std::size_t index(int unit) { return unit == 0 ? 0 : 1; }
  [[nodiscard]] std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t read_controller(std::uint16_t a);
  void write_controller(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::size_t rom_at(std::uint16_t a) const;

  void bus_pins(const Ieee488Lines& others);
  void controller_pins();
  void mechanism();
  void step(Unit& unit, int phase);
  void rotate();
  void cell();
  [[nodiscard]] GcrDisk::Track* track(Unit& unit) const;
  [[nodiscard]] std::uint32_t length(const GcrDisk::Track* track) const;
  [[nodiscard]] bool dark(const Unit& unit) const { return unit.dark > 0 || !unit.disk || unit.disk->write_protected; }

  Model model_;
  Roms roms_;
  int device_;
  cbm_dual_detail::DosLink dos_link_{this};
  cbm_dual_detail::ControllerLink controller_link_{this};
  M6502<cbm_dual_detail::DosLink> dos_;
  M6502<cbm_dual_detail::ControllerLink> controller_;
  std::array<Mos6530, 2> riot_{Mos6530(Mos6530::Part::Riot6532), Mos6530(Mos6530::Part::Riot6532)};
  Mos6530 rriot_{Mos6530::Part::Rriot6530};
  Via6522 via_;
  std::array<std::uint8_t, 0x100> riot_ram_{};
  std::array<std::uint8_t, 0x40> rriot_ram_{};
  std::array<std::uint8_t, 0x1000> shared_{};
  Ieee488Lines out_;

  std::array<Unit, 2> units_;
  int clock_ = 0;           // the head's clock toward the next bit cell
  std::uint16_t shift_ = 0; // what comes off the disk, ten bits
  std::uint16_t out_shift_ = 0;
  int count_ = 0; // bits since the last byte
  bool sync_ = false, ready_ = false, error_ = false;
  std::uint8_t byte_ = 0; // the last byte decoded
  bool writing_ = false;
};

} // namespace vitrine::devices
