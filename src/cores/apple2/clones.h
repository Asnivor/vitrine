// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/apple/apple2e.cpp and src/devices/bus/a2bus/ace2x00.cpp (BSD-3-Clause, copyright-holders
// R. Belmont and others)

#pragma once

#include "cores/apple2/firmware_types.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::apple2 {

// What the IIe's compatibles add to its memory map: the later Franklins, the MPF-III and the China Education Computers.
class CloneBoard {
public:
  // The machine's switches that decide what is where.
  struct View {
    bool intcxrom, slotc3, intc8, ramrd, altzp, lc_read;
  };
  static constexpr int kNotMine = -1;
  static constexpr std::uint16_t kPrinterBusy = 0xC1C1;

  CloneBoard(Model model, std::span<const std::uint8_t> system, std::span<const std::uint8_t> chinese)
      : model_(model), cec_(is_cec(model)), system_(system), chinese_(chinese) {
    reset();
  }

  static bool wanted(Model model) { return is_cec(model) || is_late_ace(model) || model == Model::Mpf3; }

  void reset() {
    high_rom_ = other_ports_ = claimed_ = function_key_ = false;
    window_ = 0;
    bank_ = 0;
    colour_ = model_ != Model::CecM;
  }

  // The CECs have no auxiliary memory: the switches that would choose it choose ROM.
  [[nodiscard]] bool has_auxiliary() const { return !cec_; }
  // Whether high resolution comes in colour, which the CECs' bank register also decides.
  [[nodiscard]] bool colour() const { return colour_; }
  [[nodiscard]] bool parallel_printer() const { return !cec_; }
  // Whether a byte sent to C090 and on goes to the printer.
  [[nodiscard]] bool prints(unsigned port) const {
    return !cec_ && port >= 0x90 && port <= (model_ == Model::Mpf3 ? 0x93u : 0x97u);
  }

  // What the processor reads there, or kNotMine where the IIe's own map answers.
  [[nodiscard]] int peek(std::uint16_t a, const View& view) const {
    if (cec_) {
      return peek_cec(a, view);
    }
    if (a < 0xC000) {
      const bool shows = high_rom_ && !view.ramrd && a >= 0xA000;
      return shows ? system_[kHighRom + (a - 0xA000u)] : kNotMine;
    }
    if (a < 0xC100) {
      return kNotMine;
    }
    if (model_ == Model::Ace500) {
      return peek_ace500(a);
    }
    if (a >= 0xD000 || (view.intcxrom && a != kPrinterBusy)) {
      return kNotMine;
    }
    // the ports' own firmware, in what the slots would have
    const unsigned page = a >> 8;
    if (a == kPrinterBusy) {
      return 0;
    }
    if (page == 0xC1) {
      return system_[a & 0xFF];
    }
    if (model_ == Model::Mpf3) {
      return kNotMine;
    }
    if (page == 0xC6) {
      return system_[0x4600 + (a & 0xFF)];
    }
    if (a >= 0xC800 && claimed_ && !view.intc8) {
      return system_[0x4800 + (a & 0x7FF)];
    }
    return kNotMine;
  }
  void touch(std::uint16_t a, const View& view) {
    if (a == 0xCFFF) {
      claimed_ = false;
    } else if (model_ != Model::Mpf3 && (a >> 8) == 0xC6 && !view.intcxrom) {
      claimed_ = true;
    }
  }

  // The registers in C000-C0FF.
  [[nodiscard]] int peek_port(unsigned port, bool altzp) const {
    if (cec_) {
      return (port & 0xF0) == 0xB0 ? bank_ : kNotMine;
    }
    if (model_ == Model::Ace500) {
      switch (port) {
      case 0xB0:
        return 0; // the printer moves the paper by itself: no
      case 0xB4:
        return function_key_ ? 0 : 0x80;
      case 0xBC:
        return altzp ? 0x80 : 0;
      default:
        return (port & 0xF0) == 0xB0 ? 0xFF : kNotMine;
      }
    }
    if (port == 0x26) {
      return 0;
    }
    if (model_ == Model::Mpf3) {
      switch (port) {
      case 0x22:
        return high_rom_ ? 0x80 : 0;
      case 0x25:
        return 0x80; // the switch for 40 columns at power-on
      default:
        return kNotMine;
      }
    }
    if (port == 0x27) {
      return function_key_ ? 0 : 0x80;
    }
    return kNotMine;
  }
  // True when reading it also takes the key.
  bool read_port(unsigned port) {
    if ((model_ == Model::Ace500 && port == 0xB4) || (model_ == Model::Ace2200 && port == 0x27)) {
      function_key_ = false;
      return true;
    }
    return false;
  }
  void write_port(unsigned port, std::uint8_t value) {
    if (cec_) {
      if ((port & 0xF0) == 0xB0 && model_ != Model::CecM) {
        if (value != bank_) {
          colour_ = (value & 0x10) != 0;
        }
        bank_ = value;
      }
    } else if (model_ == Model::Ace500) {
      switch (port) {
      case 0xB8:
      case 0xB9:
        other_ports_ = port == 0xB8;
        break;
      case 0xBA:
        window_ = 0;
        break;
      case 0xBB:
        window_ = 0x7000;
        break;
      default:
        break;
      }
    } else if (port == 0x78 || port == 0x79) {
      high_rom_ = port == 0x79;
    }
  }
  // Writes to C100-CFFF. The CEC-M's bank register is at its disk's ROM; the Ace 500 chooses what C800 shows by which
  // port's program writes to CFFF.
  void write(std::uint16_t a, std::uint8_t value, std::uint16_t pc, const View& view) {
    if (model_ == Model::CecM && (a >> 8) == 0xC6 && !view.intcxrom) {
      bank_ = value;
    } else if (model_ == Model::Ace500 && a == 0xCFFF) {
      switch (pc >> 8 & 0xF) {
      case 1:
        window_ = 0x4800;
        break;
      case 3:
        window_ = 0x0800;
        break;
      case 5:
        window_ = 0x5800;
        break;
      default:
        break;
      }
    }
  }

  void press_function_key() { function_key_ = true; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("CloneBoard", 1, [&] {
      ar.sync("HighRom", high_rom_);
      ar.sync("OtherPorts", other_ports_);
      ar.sync("Claimed", claimed_);
      ar.sync("FunctionKey", function_key_);
      ar.sync("Window", window_);
      ar.sync("Bank", bank_);
      ar.sync("Colour", colour_);
      if (ar.is_reading() && window_ > 0x7800) {
        throw emu::StateError("Apple II clone's ROM window is out of range");
      }
    });
  }

private:
  static constexpr std::size_t kHighRom = 0x4000;

  // 64K of system ROM: BASIC and what is for Chinese. The characters are at 4000 and more of it at 8000 with RAMRD on.
  [[nodiscard]] int peek_cec(std::uint16_t a, const View& view) const {
    if (a < 0x4000 || (a < 0xC100 && a >= 0xC000)) {
      return kNotMine;
    }
    if (a < 0x8000) {
      return view.ramrd ? chinese_[(bank_ & 0x0Fu) << 14 | (a & 0x3FFFu)] : kNotMine;
    }
    if (a < 0xC000) {
      return view.ramrd ? system_[(bank_ & 0x20) != 0 ? a - 0x8000u : a] : kNotMine;
    }
    if (a < 0xD000) {
      const bool other = view.intcxrom || (!view.slotc3 && (a >> 8) == 0xC3);
      return system_[other ? a - 0x8000u : a];
    }
    return view.altzp ? system_[a] : view.lc_read ? kNotMine : system_[a - 0x8000u];
  }

  [[nodiscard]] int peek_ace500(std::uint16_t a) const {
    if (a >= 0xD000) {
      return kNotMine;
    }
    if (a >= 0xC800) {
      return system_[window_ + (a & 0x7FFu)];
    }
    if (a == kPrinterBusy) {
      return 0;
    }
    std::size_t at = a & 0x0FFFu;
    const unsigned slot = a >> 8 & 0xF;
    if (other_ports_ && slot != 4) { // (the interrupt's program is at C400)
      at += (slot & 1) != 0 ? 0x4000 : 0x6000;
    }
    return system_[at];
  }

  Model model_;
  bool cec_;
  std::span<const std::uint8_t> system_, chinese_;
  bool high_rom_ = false; // ROM at A000
  bool other_ports_ = false, claimed_ = false, function_key_ = false;
  std::uint16_t window_ = 0;
  std::uint8_t bank_ = 0;
  bool colour_ = true;
};

} // namespace vitrine::cores::apple2
