// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2005, 2007-2017 Gergely Szasz
// Copyright (C) 2017-2021 Fredrick Meunier
// Copyright (C) 2026 Vitrine contributors
// Derived from: Fuse @ be08653c4b
//               peripherals/multiface.c (the Multiface One, 128 and 3: paging, ports and the red button),
// GPL-2.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::zx {

// Romantic Robot's Multiface: an 8K ROM over &0000-&1FFF and 8K of RAM over &2000-&3FFF, paged in by the red button.
// - **The red button** pulls the NMI (once: it is armed again by an OUT to the Multiface's port). The NMI's fetch
//   from &0066 pages the Multiface in, and its ROM's menu runs (save, poke, print, return...).
// - **Its ports** (Fuse's decoding: A1 high, A4 high, A5 low for the One, A5 high for the 128 and 3, A6 low):
//   - the One: IN &9F (A7 high) pages it in, IN &1F (A7 low) out; the 128: IN &BF in (and reads the 128's screen
//     bit, &7FFD bit 3, on bit 7), IN &3F out; the 3 the other way round, IN &3F in and &BF out, reading back the
//     low nibbles last written to &1FFD, &3FFD, &5FFD and &7FFD;
//   - any OUT to it arms the button again; on the 128 and 3, while paged, its A7 decides whether software can find
//     it again (A7 low hides it: Fuse's J2).
// - The One can be paged by software when its switch is on (as Fuse's default); the 128 and 3 hide until first used.
class Multiface {
public:
  enum class Kind { One, M128, M3 };
  static constexpr std::size_t kSize = 0x2000;

  Multiface(Kind kind, std::vector<std::uint8_t> rom, bool switch_on = true);

  [[nodiscard]] Kind kind() const { return kind_; }
  [[nodiscard]] bool paged() const { return paged_; }
  // &0000-&3FFF while paged: the ROM, then the RAM
  [[nodiscard]] std::uint8_t read(std::uint16_t addr) const {
    return addr < kSize ? rom_[addr] : ram_[static_cast<std::size_t>(addr - kSize)];
  }
  void write(std::uint16_t addr, std::uint8_t value) {
    if (addr >= kSize && addr < 2 * kSize) {
      ram_[static_cast<std::size_t>(addr - kSize)] = value;
    }
  }
  // an opcode fetch (M1): the button's NMI pages it in as the CPU fetches from &0066
  void on_fetch(std::uint16_t addr) {
    if (addr == 0x0066 && activated_) [[unlikely]] {
      activated_ = false;
      page_in();
    }
  }
  // IN: false if the port isn't the Multiface's; else its value (ANDed with the rest of the bus by the caller)
  bool read_port(std::uint16_t port, std::uint8_t last_7ffd, std::uint8_t& value);
  void write_port(std::uint16_t port, std::uint8_t value);
  // The red button, as it stands this frame; nmi() is the line it pulls (held while the press that took is held).
  void set_button(bool pressed);
  [[nodiscard]] bool nmi() const { return nmi_; }

  // A snapshot's view (SZX's MFCE block): the RAM and the flip-flops software can see.
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }
  [[nodiscard]] bool hidden() const { return !visible_; }
  [[nodiscard]] bool armed() const { return armed_; }
  // From a snapshot: its RAM and flip-flops; the 3's copy of the paging ports from the snapshot's &7FFD and &1FFD.
  void restore(std::span<const std::uint8_t> ram, bool paged, bool hidden, bool armed, std::uint8_t port_7ffd,
               std::uint8_t port_1ffd);

  void reset();             // the reset line (the button armed, paged out, hidden on the 128 and 3)
  void clear_ram() { ram_.fill(0); }  // power-on
  void sync_state(emu::StateArchive& ar);

private:
  void page_in();

  Kind kind_;
  std::array<std::uint8_t, kSize> rom_{};
  std::array<std::uint8_t, kSize> ram_{};
  bool paged_ = false;
  bool activated_ = false;  // the button has pulled the NMI: page in at its &0066
  bool armed_ = true;       // Fuse's IC8b /Q: the button can be used
  bool visible_ = true;     // Fuse's J2: software can page it in
  bool switch_on_ = true;   // the Multiface One's on/off switch
  bool button_ = false;
  bool nmi_ = false;
  std::array<std::uint8_t, 4> xffd_{};  // the 3's copy of &1FFD, &3FFD, &5FFD, &7FFD (low nibbles)
};

} // namespace vitrine::cores::zx
