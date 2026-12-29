// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) the VICE team (Andreas Boose, Spiro Trikaliotis, Jouko Valta, Richard Hable, Ettore Perazzoli)
// Derived from: VICE @ 24875d3bab src/c64/cart/reu.c (GPL-2.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::c64 {

// The Commodore RAM Expansion Unit (1700, 1764, 1750, and the larger ones made since): its 8726 REC's registers
// at $DF00-$DF0A (repeated through IO2) and its DMA, a byte a cycle with the CPU held through RDY.
//
// - **Registers** as VICE's reu.c has them, from the 17xx's own behaviour: the status (interrupt, end of block,
//   verify error; cleared as read), the command (execute, autoload, the $FF00 trigger, the transfer), the C64 and
//   REU addresses, the length (0 is 64K), the interrupt mask and the address control (fixed addresses); unused bits
//   read 1, the registers beyond $0A read $FF.
// - **The transfer** starts in the cycle after the write that starts it (to the command, or to $FF00 while the
//   command says so), and takes a cycle a byte (two for a swap). /DMA pulls the CPU's AEC as well as RDY, so a write
//   the CPU makes meanwhile is lost (a read-modify-write of $FF00: its second write; VICE's rmw-trigger).
// - **Around the VIC-II's DMA** it watches BA itself (the cycle's, not the CPU's RDY a cycle behind) and waits while
//   BA is low, except that an access straight after one of its writes goes on in BA's first cycle (x64sc's rule).
//   /DMA is held a cycle after the transfer, or after a last write so made until BA rises and a cycle. The timing
//   is matched to VICE's reutiming2 references, measured on a real C64 (docs/c64-testprogs.md).
// - **A verify** stops at the first difference, with the 17xx's quirks (an extra cycle, and end of block when the
//   last bytes compare equal).
// - **The memory** starts in the pattern a 1764 has at power-on (VICE's measurement). The 1700 wraps at 128K, the
//   others at 512K; above 512K the bank register's upper bits are a latch on the DRAM's upper address lines.
class Reu {
public:
  explicit Reu(int size_kb);

  void power_on();
  void reset();

  [[nodiscard]] std::uint8_t peek(int reg) const;
  [[nodiscard]] std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  // A write to $FF00: the armed transfer starts.
  void ff00_written();

  // The CPU is held (a transfer is about to start, runs, or holds the bus a while after its end).
  [[nodiscard]] bool holding() const { return pending_ || active_ || ending_; }
  [[nodiscard]] bool irq() const { return (status_ & 0x80) != 0; }
  // What a read of IO2 gets beyond the registers, or while the REU has the bus.
  [[nodiscard]] bool dma_active() const { return active_; }

  // One cycle of the transfer, if one is running or about to start. `ba`: the VIC-II's BA was low as the cycle began
  // (the REU watches BA itself, a cycle before the CPU's RDY follows it); `ba_now`: it is low now, for the PLA,
  // whose I/O read term includes it. True if the REU has the bus this cycle (the CPU's access is not made).
  template <class Bus>
  // `sprite_ba_next`: a sprite's BA falls in the next cycle (its DMA already on).
  bool cycle(Bus& bus, bool ba, bool ba_now, bool sprite_ba_next = false);

  void sync_state(emu::StateArchive& ar);

  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }

private:
  [[nodiscard]] std::uint8_t read_ram(unsigned addr) const;
  void write_ram(unsigned addr, std::uint8_t value);
  [[nodiscard]] unsigned next_reu(unsigned addr) const;
  void start();
  void finish(std::uint8_t status_bits);

  [[maybe_unused]] int size_kb_;  // (as fitted; the RAM may be less: a 256K REU's half-empty sockets)
  std::vector<std::uint8_t> ram_;
  unsigned wrap_ = 0x80000, dram_wrap_ = 0x80000, store_mask_ = 0x7FFFF, backed_ = 0;
  std::uint8_t bank_unused_ = 0xF8, status_preset_ = 0x10;

  // the REC
  std::uint8_t status_ = 0, command_ = 0x10;
  std::uint16_t base_c64_ = 0, base_reu_ = 0, length_ = 0xFFFF;
  std::uint8_t bank_ = 0, int_mask_ = 0x1F, addr_control_ = 0x3F;
  std::uint16_t shadow_c64_ = 0, shadow_reu_ = 0, shadow_length_ = 0xFFFF;
  std::uint8_t shadow_bank_ = 0;

  // the transfer
  bool pending_ = false, active_ = false;
  std::uint16_t host_ = 0;
  unsigned reu_ = 0;
  int length_left_ = 0;
  int phase_ = 0;              // a swap's second cycle (1), or a verify's extra one (2)
  std::uint8_t swap_c64_ = 0;  // what a swap read from the C64
  bool ba_before_ = false;     // BA was low in the cycle before
  bool read_in_ba_ = false;    // a swap's last read was made in BA's first cycle (its write follows at once)
  bool swap_read_in_ba_ = false;  // a swap's read was made in BA's first cycle
  int swap_held_ = 0;             // the cycles its write has waited for BA
  static constexpr int kSwapHoldReread = 45;
  bool wrote_ = false;         // the REU wrote to the C64 in the cycle before
  bool ending_ = false;        // the cycle after the transfer, when /DMA is still held
  bool tail_ = false;          // ... after a last write in BA's first cycle, held until BA rises first
  bool verify_eob_ = false;  // a failed verify ends with end of block too (the last byte compared equal)
  std::uint8_t floating_ = 0xFF;  // the last byte the REU latched onto the bus
};

template <class Bus>
bool Reu::cycle(Bus& bus, bool ba, bool ba_now, bool sprite_ba_next) {
  // an access may be made with BA high, or in BA's first cycle straight after a write
  // (and a swap's last write straight after its read in BA's first cycle: the bus is still the CPU side's)
  const bool may = !ba || (wrote_ && !ba_before_) || read_in_ba_;
  ba_before_ = ba;
  wrote_ = false;
  read_in_ba_ = false;
  if (ending_) {
    // the transfer's end: /DMA is held a cycle more (a real C64's loop times, VICE's reutiming2 f and g), after a
    // last write made in BA's first cycle not until BA rises (x64sc's)
    if (!(tail_ && ba)) {
      ending_ = tail_ = false;
    }
    return true;
  }
  if (pending_) {
    pending_ = false;
    start();
  }
  if (!active_) {
    return false;
  }
  if (!may) {
    if (phase_ == 1) {
      ++swap_held_;
    }
    return true;
  }
  const int type = command_ & 3;
  const int host_step = (addr_control_ & 0x80) != 0 ? 0 : 1;
  const int reu_step = (addr_control_ & 0x40) != 0 ? 0 : 1;
  const auto advance = [&] {
    host_ = static_cast<std::uint16_t>(host_ + host_step);
    if (reu_step != 0) {
      reu_ = next_reu(reu_);
    }
    --length_left_;
  };
  // after a write: if it was made in BA's first cycle and was the last, the CPU waits for BA and a cycle more
  const auto wrote = [&] {
    wrote_ = true;
    if (length_left_ == 0 && ba) {
      tail_ = true;
    }
  };
  switch (type) {
  case 0:  // C64 -> REU
    {
      const std::uint8_t v = bus.dma_read(host_, ba_now);
      write_ram(reu_, v);
      floating_ = v;
    }
    advance();
    if (length_left_ == 0) {
      finish(0x40);
    }
    return true;
  case 1:  // REU -> C64
    {
      const std::uint8_t v = read_ram(reu_);
      floating_ = v;
      bus.dma_write(host_, v);
    }
    advance();
    wrote();
    if (length_left_ == 0) {
      floating_ = read_ram(reu_);
      finish(0x40);
    }
    return true;
  case 2:  // swap: a read cycle, then a write cycle
    if (phase_ == 0 && sprite_ba_next) {
      // no read in the cycle before BA falls for a sprite on its later lines or for a badline: the write it would
      // pair with can't follow (a real C64's reutiming2 swaps)
      return true;
    }
    // A read made in BA's first cycle is made again if its write then waits for BA a long time: a real C64 keeps
    // it through a badline's 43 cycles but reads again after 48 or more (a badline running into sprite DMA), in
    // VICE's reutiming2 e4 and e6. The threshold is fitted between those.
    if (phase_ == 0 || (swap_read_in_ba_ && swap_held_ > kSwapHoldReread)) {
      swap_c64_ = bus.dma_read(host_, ba_now);
      phase_ = 1;
      read_in_ba_ = ba && length_left_ == 1;
      swap_read_in_ba_ = ba;
      swap_held_ = 0;
      return true;
    }
    {
      const std::uint8_t from_reu = read_ram(reu_);
      write_ram(reu_, swap_c64_);
      bus.dma_write(host_, from_reu);
    }
    phase_ = 0;
    advance();
    wrote();
    if (length_left_ == 0) {
      finish(0x40);
    }
    return true;
  default:  // verify
    if (phase_ == 2) {
      // the extra cycle a failed compare takes (unless it was the last byte)
      phase_ = 0;
      finish(static_cast<std::uint8_t>(0x20 | (verify_eob_ ? 0x40 : 0)));
      return true;
    }
    {
      const std::uint8_t from_reu = read_ram(reu_);
      const std::uint8_t from_c64 = bus.dma_read(host_, ba_now);
      advance();
      if (from_reu != from_c64) {
        if (length_left_ >= 1) {
          // the next-to-last failed: end of block too, if the last compares equal
          verify_eob_ = length_left_ == 1 && read_ram(reu_) == bus.dma_peek(host_);
          phase_ = 2;
          return true;
        }
        // the last byte failed: end of block as well
        length_left_ = 1;
        finish(0x20 | 0x40);
        return true;
      }
      if (length_left_ == 0) {
        length_left_ = 1;
        finish(0x40);
      }
    }
    return true;
  }
}

} // namespace vitrine::cores::c64
