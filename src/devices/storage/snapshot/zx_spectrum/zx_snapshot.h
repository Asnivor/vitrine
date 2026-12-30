// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::devices::zx {

// A machine snapshot (.sna, .z80 or .szx) decoded: registers, memory by bank, and the paging and sound
// state the file records. Formats: https://worldofspectrum.org/faq/reference/formats.htm, and
// Spectaculator's zx-state (.szx), as Fuse and most emulators write it.
struct Snapshot {
  enum class Machine { K48, K128, Plus2, Plus2a, Plus3 };
  Machine machine = Machine::K48;
  // A Timex machine (with K48, whose memory it has): its ports &F4 and &FF too.
  enum class Timex { None, TC2048, TC2068, TS2068 };
  Timex timex = Timex::None;
  std::uint8_t timex_horizontal_select = 0;
  std::uint8_t timex_display_control = 0;

  std::uint16_t af = 0, bc = 0, de = 0, hl = 0, af_ = 0, bc_ = 0, de_ = 0, hl_ = 0;
  std::uint16_t ix = 0, iy = 0, sp = 0, pc = 0;
  std::uint8_t i = 0, r = 0;
  bool iff1 = false, iff2 = false;
  int im = 1;
  std::uint8_t border = 7;

  // 48K: banks 5, 2 and 0 hold &4000, &8000 and &C000 (the 128's numbering). 128K: all eight.
  std::array<std::optional<std::vector<std::uint8_t>>, 8> banks;
  std::uint8_t port_7ffd = 0;
  std::optional<std::uint8_t> port_1ffd;
  std::optional<std::array<std::uint8_t, 16>> ay_registers;
  std::uint8_t ay_selected = 0;
  // ULAplus (SZX's PLTT block): the 64 palette entries, the selected register, the palette on or not
  struct Ulaplus {
    std::array<std::uint8_t, 64> palette{};
    std::uint8_t reg = 0;
    bool on = false;
  };
  std::optional<Ulaplus> ulaplus;
  // The Interface 1: whether its ROM was paged in, when the snapshot's machine had one (a .z80's "48K + If.1" or
  // "128K + If.1" hardware, byte 36; SZX's IF1 block). Nothing when it had none.
  std::optional<bool> if1_paged;
  // Romantic Robot's Multiface (SZX's MFCE block, as Fuse writes it): its 8K of RAM and its flip-flops. SZX names
  // only the One and the 128; a 128 on a +2A or +3 is the Multiface 3.
  struct Multiface {
    bool one = true;           // the Multiface One (else the 128 or 3)
    bool paged = false;        // its ROM and RAM paged in
    bool lockout = false;      // hidden from software (the 128's and 3's J2)
    bool red_disabled = false; // the button spent until an OUT arms it
    std::array<std::uint8_t, 0x2000> ram{};
  };
  std::optional<Multiface> multiface;
  // MGT's +D (SZX's PLSD block): its 8K of RAM, where its DOS lives, its paging, its control latch and its disk
  // controller's registers.
  struct PlusD {
    bool paged = false; // its ROM and RAM paged in
    std::uint8_t control = 0, track = 0, sector = 0, data = 0;
    std::array<std::uint8_t, 0x2000> ram{};
  };
  std::optional<PlusD> plus_d;

  [[nodiscard]] bool is_128() const { return machine != Machine::K48; }
};

class SnapshotError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// By what holds together: a .sna by its size and the few registers that have only some values, a .z80 by its blocks, which
// must end where the file does.
[[nodiscard]] bool is_sna(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_z80(std::span<const std::uint8_t> data);
[[nodiscard]] Snapshot read_sna(std::span<const std::uint8_t> data);
[[nodiscard]] Snapshot read_z80(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_szx(std::span<const std::uint8_t> data);
[[nodiscard]] Snapshot read_szx(std::span<const std::uint8_t> data);

// A .z80 (version 3, pages uncompressed): what every emulator reads. A 48K snapshot's missing banks
// are written as zeros. It can't hold a ULAplus palette: write_szx can.
[[nodiscard]] std::vector<std::uint8_t> write_szx(const Snapshot& snapshot);
[[nodiscard]] std::vector<std::uint8_t> write_z80(const Snapshot& snapshot);

} // namespace vitrine::devices::zx
