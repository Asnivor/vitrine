// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/nvram/am29f040/am29f040.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::zx {

// Paul Farrow's banked Interface 2 cartridges (fruitcake.plus.com, "ZX Interface 2 - ZXC2/ZXC3/ZXC4 ROM Cartridge"),
// written from his descriptions of their paging control. The cartridge decodes the address of every memory access to
// the ROM area (A14 and A15 low): a read, an opcode fetch or a write alike, for the Interface 2's connector carries no
// M1. Accesses to its control area set its latch, as the address's low bits give it:
// - **ZXC2** (an EPROM of up to 256K): the top 64 bytes, &3FC0-&3FFF. A0-A3 the bank of 16, A4 pages the cartridge
//   out (the machine's ROM shows, or an Interface 1's), A5 locks the latch until reset.
// - **ZXC3** (a 128K 29F010 flash): the same area, A0-A2 the bank of 8, A3 the flash's /WE (a write to the cartridge
//   then programs the flash, through its commands), A4 page out, A5 lock.
// - **ZXC4** (a 4M 29F032B flash: 32 bank sets of 8 banks): at power on as the ZXC3, in the bank set chosen. An access
//   with A3 and A4 set and A5 clear (as &3FD8) moves the control area to &0000-&1FFF, where A0-A5 are as before, A6-A10
//   the bank set, A11 enables the cassette traps and A12 the Interface 1 traps; there an access with A3 and A5 set and
//   A4 clear (as &0028) moves it back. Each move changes nothing else.
//   - Its Interface 1 traps: an access to &0008 or &1708 pages in bank 2 of the bank set; once in, one to &0700 returns.
//   - Its cassette traps: an access to &04C2 or &0556 pages in bank 3; once in, one to &04C2, &0556 or &0555 returns.
//   - A trap acts whatever the lock, and lays its bank over the latch's without changing it: returning, the latch's own
//     bank, paging and lock are back. While it is in, the cartridge stays paged in and the lock gives way (so the shadow
//     ROM can reach the other banks: with its traps switched off, the latch's bank shows). One trap's bank isn't
//     overridden by the other's addresses while it is in. (So Paul Farrow's ZXC4 unit test has it.)
// Each change takes effect after the access that made it, as the hardware's latch does at the end of the cycle (the
// trap's own fetch reads what was there). A reset clears the latch: bank 0 paged in, unlocked, the ZXC4's control area
// at the top and its bank set 0.
//
// Not modelled: the Z80's refresh cycles, which reach the control area too (with I = &3F and R's bit 7 set; the
// documentation's advice is to keep I in &80-&BF), and the ZXC2's and ZXC3's other configurations (standard and
// switched paging), which are ordinary or manually switched ROMs.
class ZxcCartridge {
public:
  enum class Board : std::uint8_t { Zxc2, Zxc3, Zxc4 };

  // the largest image each takes
  static std::size_t capacity(Board board);

  // `image`: the cartridge's ROM from bank 0 (the ZXC2's EPROM repeats to fill its banks; the others' flash is erased
  // past it). `cpu_hz`: the flash's busy times are counted in the CPU's cycles.
  ZxcCartridge(Board board, std::span<const std::uint8_t> image, std::uint32_t cpu_hz);

  [[nodiscard]] Board board() const { return board_; }
  // whether the cartridge's bank is over the machine's ROM
  [[nodiscard]] bool paged() const { return !page_out_ || trap_ != Trap::None; }

  // An access to &0000-&3FFF at `now`: a read gives the cartridge's byte if it is paged in (else the caller reads the
  // machine's), then the access is decoded.
  [[nodiscard]] std::uint8_t read(std::uint16_t addr, std::int64_t now);
  void access(std::uint16_t addr, std::int64_t now);  // a read the machine answered (the cartridge paged out)
  void write(std::uint16_t addr, std::uint8_t value, std::int64_t now);
  [[nodiscard]] std::uint8_t peek(std::uint16_t addr) const;  // the byte, without being an access

  void reset();

  // the flash, changed since the image went in (none on a ZXC2)
  [[nodiscard]] bool written() const { return flash_ != nullptr && flash_->written(); }
  [[nodiscard]] std::vector<std::uint8_t> contents() const;

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] std::uint8_t bank() const;  // the bank showing (a trap's over the latch's)
  [[nodiscard]] std::uint32_t flash_address(std::uint16_t addr) const;
  [[nodiscard]] bool control_area(std::uint16_t addr) const;
  void decode(std::uint16_t addr);
  void catch_up(std::int64_t now);

  Board board_;
  std::vector<std::uint8_t> eprom_;            // the ZXC2's
  std::unique_ptr<devices::Am29f040> flash_;  // the ZXC3's and ZXC4's
  std::int64_t flash_time_ = 0;              // the CPU cycle the flash has been run to
  // the latch
  std::uint8_t bank_ = 0;
  std::uint8_t bank_set_ = 0;
  bool write_ = false, page_out_ = false, lock_ = false;
  bool lower_ = false;  // the ZXC4's control area at &0000-&1FFF
  bool if1_traps_ = false, cassette_traps_ = false;
  enum class Trap : std::uint8_t { None, If1, Cassette };
  Trap trap_ = Trap::None;  // the trap whose bank is paged in
};

} // namespace vitrine::cores::zx
