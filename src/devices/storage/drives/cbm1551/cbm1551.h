// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2016 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) @ 939e65233b
//               src/vc1551.hpp and src/vc1551.cpp (the 1551's memory map,
//   its 6510T port, the TPI 6523s and the parallel interface's wiring, the interrupt timer), GPL-2.0-or-later.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The mechanism is Vitrine's shared 1541
// head (bit-level GCR) rather than plus4emu's byte-level D64 track buffer.

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/storage/drives/cbm1541/gcr_head.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::devices {

// The MOS 6523 TPI: three 8-bit ports with their direction registers (as the 1551 uses it: no interrupts).
struct Tpi6523 {
  std::array<std::uint8_t, 3> in{0xFF, 0xFF, 0xFF};  // what drives each port's pins from outside
  std::array<std::uint8_t, 3> out{};                 // the output latches
  std::array<std::uint8_t, 3> ddr{};                 // 1: an output
  void reset() {
    out = {};
    ddr = {};
  }
  // each port's pins as its outputs drive them (an input pin floats high)
  [[nodiscard]] std::uint8_t output(int p) const {
    const auto i = static_cast<std::size_t>(p);
    return static_cast<std::uint8_t>(out[i] | ~ddr[i]);
  }
  [[nodiscard]] std::uint8_t read(int reg) const {
    const auto r = static_cast<std::size_t>(reg & 7);
    if (r < 3) {
      return static_cast<std::uint8_t>(in[r] & output(static_cast<int>(r)));
    }
    return r < 6 ? ddr[r - 3] : 0xFF;
  }
  void write(int reg, std::uint8_t v) {
    const auto r = static_cast<std::size_t>(reg & 7);
    if (r < 3) {
      out[r] = v;
    } else if (r < 6) {
      ddr[r - 3] = v;
    }
  }
  void set_bits(int p, std::uint8_t mask, std::uint8_t v) {
    auto& i = in[static_cast<std::size_t>(p)];
    i = static_cast<std::uint8_t>((i & ~mask) | (v & mask));
  }
  void sync_state(emu::StateArchive& ar) {
    ar.sync_array("in", std::span(in));
    ar.sync_array("out", std::span(out));
    ar.sync_array("ddr", std::span(ddr));
  }
};

class Cbm1551;

namespace cbm1551_detail {
struct Link {
  Cbm1551* d = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
} // namespace cbm1551_detail

// The Commodore 1551, the C16 and Plus/4's parallel drive: a 6510T at 2 MHz with 2K of RAM and its 16K DOS ROM, the
// 1541's mechanism, and two 6523 TPIs: one in the drive (port A the parallel data, port B the head's byte, port C
// the handshake, the read/write mode, SYNC and the device number), one in the cable's cartridge, which the computer
// reads at $FEF0 (device 8) or $FEC0 (device 9). The 6510T's port drives the stepper (bits 0-1), the motor (2), the
// LED (3) and the bit rate (5-6), and reads write protect (4) and BYTE READY (7, cleared by any TPI access).
class Cbm1551 {
public:
  struct Config {
    std::vector<std::uint8_t> rom;  // 16K: $C000-$FFFF
    int device = 8;                 // 8 or 9
  };

  explicit Cbm1551(Config config);

  void power_on();
  void reset();

  // One microsecond: two CPU cycles, the head's 16 MHz clocks, the interrupt timer.
  void tick();

  // ---- the computer's side (the cable's TPI) ----
  // true if `address` ($FEC0-$FEFF) is this drive's: the value read
  [[nodiscard]] bool host_read(std::uint16_t address, std::uint8_t& value) const;
  bool host_write(std::uint16_t address, std::uint8_t value);

  // ---- the disk ----
  void insert(std::shared_ptr<GcrDisk> disk);
  void eject();
  [[nodiscard]] const std::shared_ptr<GcrDisk>& disk() const { return head_.disk(); }
  [[nodiscard]] bool led() const { return (port() & 0x08) != 0; }
  [[nodiscard]] bool motor() const { return (port() & 0x04) != 0; }
  [[nodiscard]] int half_track() const { return head_.half_track(); }
  [[nodiscard]] int take_steps() { return head_.take_steps(); }
  [[nodiscard]] bool take_bump() { return head_.take_bump(); }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& ar);

private:
  friend struct cbm1551_detail::Link;
  [[nodiscard]] std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  // the port as it reads: the outputs the DOS wrote, write protect (bit 4) and BYTE READY (bit 7) from the drive
  [[nodiscard]] std::uint8_t port() const { return ram_[1]; }
  void wire();  // the two TPIs' ports joined by the cable

  Config config_;
  cbm1551_detail::Link link_{this};
  M6502<cbm1551_detail::Link> cpu_;
  std::array<std::uint8_t, 0x800> ram_{};
  Tpi6523 tpi_;    // the drive's
  Tpi6523 cable_;  // the cable's, at the computer's $FEF0/$FEC0
  CbmGcrHead head_;
  std::uint8_t data_bus_ = 0;
  int irq_timer_ = 8324;  // microseconds to the next interrupt
  bool byte_ready_seen_ = false;
  bool write_protect_ = false;
  int disk_change_ = 0;   // microseconds the write-protect sense stays inverted after a disk change
};

} // namespace vitrine::devices
