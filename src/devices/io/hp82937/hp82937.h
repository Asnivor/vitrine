// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/devices/bus/hp80_io/82937.cpp and src/devices/machine/1mb5.cpp (the translator chip's
// registers and flags, and how the 8049's ports, the latch and the cable's drivers are wired)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine as one part
// with its processor in it, the cable's other end a disk unit of Vitrine's, savestates in Vitrine's archive.

#pragma once

#include "devices/cpu/mcs48/mcs48.h"
#include "devices/storage/drives/hp_amigo/amigo_drive.h"
#include "devices/storage/drives/hp_amigo/hpib_lines.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>

namespace vitrine::devices {

// HP's 82937A HP-IB interface for the Series 80, which the HP-86B and 87 have built in: an 8049 with HP's program
// (1820-2437) that does the HP-IB's handshake and addressing on its port pins, and a 1MB5 "translator" chip between
// it and the computer.
//
// The computer sees two addresses (FF58 and FF59 at select code 7): a status and control register, and a byte each
// way with a full flag for each (OB from the computer, IB to it). The 8049 sees the same from its side, through
// MOVX at 0 and 1; at 3 it reads the switches (the HP-IB address, system controller) and writes a latch that says
// who drives the cable. The translator raises the computer's interrupt when the 8049 sets bit 0 of its status, and
// can halt the computer while a byte it sent waits to be taken, so that a burst of bytes isn't lost.
//
// Port 1 is the cable's control lines, port 2 its data; T0 is ATN, T1 the computer's bit that asks for attention.
// The lines' levels are as the cable has them: low when asserted.
//
// Its time is the 8049's: 11 MHz, fifteen clocks to a machine cycle. run() gives it the computer's cycles.
class Hp82937 {
public:
  static constexpr int kMcuCyclesASecond = 11'000'000 / 15;
  static constexpr std::uint8_t kSwitches = 0xF5; // HP-IB address 21, system controller

  // `rom` is the 8049's 2K and must outlive this, as must the unit at the cable's other end.
  Hp82937(std::span<const std::uint8_t> rom, AmigoDrive& unit, int host_clock_hz);

  void reset(); // the computer's power-on

  // The computer's side: 0 the status and control, 1 the byte.
  [[nodiscard]] std::uint8_t read(unsigned reg);
  void write(unsigned reg, std::uint8_t value);
  // The computer wrote INTRSC: interrupts may come again, and the 8049 is let go.
  void interrupts_enabled() { set_mcu_reset(false); }
  // The computer answered this module's interrupt.
  void clear_service() { service_ = false; }
  [[nodiscard]] bool service() const { return service_; } // the interrupt line
  [[nodiscard]] bool halt() const { return halt_; }       // the computer waits

  void run(int host_cycles);

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Hp82937* card;
    [[nodiscard]] std::uint8_t port_in(int port) const { return port == 1 ? card->read_p1() : card->read_dio(); }
    void port_out(int /*port*/, std::uint8_t /*value*/) const { card->pins_changed(); }
    [[nodiscard]] std::uint8_t bus_in() const { return 0xFF; }
    void bus_out(std::uint8_t /*value*/) const {}
    [[nodiscard]] std::uint8_t external_in(std::uint8_t address) const { return card->mcu_read(address); }
    void external_out(std::uint8_t address, std::uint8_t value) const { card->mcu_write(address, value); }
    [[nodiscard]] bool t0() const { return card->internal_atn_; }
    [[nodiscard]] bool t1() const { return card->attention_; }
    [[nodiscard]] bool irq() const { return card->mcu_irq_; }
  };

  // Of the latch.
  static constexpr std::uint8_t kControllerActive = 0x20;
  static constexpr std::uint8_t kTalkerActive = 0x10;
  static constexpr std::uint8_t kIfcInterrupt = 0x08;
  static constexpr std::uint8_t kRenInterrupt = 0x04;
  static constexpr std::uint8_t kAtnInterrupt = 0x02;
  static constexpr std::uint8_t kEnableNdac = 0x01;
  // Of port 1.
  static constexpr std::uint8_t kIfc = 0x80;
  static constexpr std::uint8_t kRen = 0x40;
  static constexpr std::uint8_t kSrq = 0x20;
  static constexpr std::uint8_t kAtn = 0x10;
  static constexpr std::uint8_t kEoi = 0x08;
  static constexpr std::uint8_t kDav = 0x04;
  static constexpr std::uint8_t kNdac = 0x02;
  static constexpr std::uint8_t kNrfd = 0x01;

  [[nodiscard]] std::uint8_t read_p1() const;
  [[nodiscard]] std::uint8_t read_dio() const;
  [[nodiscard]] std::uint8_t mcu_read(std::uint8_t address);
  void mcu_write(std::uint8_t address, std::uint8_t value);
  void pins_changed();
  void drive_cable();
  void update_halt() { halt_ = halt_enabled_ && output_full_ && !input_full_; }
  void set_mcu_reset(bool on);

  AmigoDrive& unit_;
  Mcs48<Link> mcu_;
  const int host_clock_hz_;
  std::int64_t owed_ = 0; // the 8049's time, in host cycles times its rate

  // the translator
  std::uint8_t status_ = 0;  // SR, written by the 8049
  std::uint8_t control_ = 0; // CR, written by the computer
  std::uint8_t input_ = 0;   // IB: to the computer
  std::uint8_t output_ = 0;  // OB: from it
  bool input_full_ = false;
  bool output_full_ = false;
  bool halt_enabled_ = false;
  bool service_ = false;
  bool attention_ = true; // the computer's CR bit 0, inverted: the 8049's T1
  bool mcu_reset_ = true;
  bool halt_ = false;

  // the cable's drivers
  std::uint8_t latch_ = 0;
  HpibLines host_;           // what the card puts on the cable
  bool internal_atn_ = true; // ATN as the 8049 sees it
  bool talker_out_ = false;  // the card's drivers of DAV and EOI are on
  bool dio_out_ = false;     // and those of the data
  bool mcu_irq_ = false;
  bool settling_ = false;
};

} // namespace vitrine::devices
