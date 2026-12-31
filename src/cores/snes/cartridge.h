// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa mia/Database/Super Famicom Boards.bml, ares/sfc/memory/ (where everything lies)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/snes/boards.h"
#include "cores/snes/header.h"
#include "cores/snes/super_game_boy.h"
#include "devices/storage/cartridge/bs_memory/bs_memory.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <variant>
#include <vector>

namespace vitrine::cores::snes {

// What is in the console's cartridge slot: the ROM, the RAM and the chips in their places. It answers wherever the
// console's own memory and registers don't.
class Cartridge {
public:
  static constexpr std::size_t kSmallest = 0x8000;
  static constexpr std::size_t kLargest = 0x1000000;

  explicit Cartridge(int crystal, bool pal = false) : crystal_(crystal), pal_(pal) {}

  // The small cartridges that go into some of the others: two into the Sufami Turbo, a memory pack into the
  // Satellaview's and a few more, a Game Boy's into the Super Game Boy.
  using Small = std::array<std::span<const std::uint8_t>, 2>;

  // An empty image takes it out. `chip_rom` is the program of the cartridge's chip, for those that aren't in the image.
  void insert(std::span<const std::uint8_t> image, std::span<const std::uint8_t> chip_rom = {},
              const Small& small = {});
  void power_on();
  // What the program writes to the console's DMA registers.
  void watch_dma(unsigned number, std::uint8_t value) {
    if (auto* const board = std::get_if<Sdd1Board>(&board_)) {
      board->watch_dma(number, value);
    }
  }
  // The time that has passed, in the console's clocks, and where the console's access goes meanwhile.
  void advance(int clocks, std::uint32_t address = 0) {
    behind_ += clocks;
    console_address_ = address;
  }
  // The chips do what they have to up to now. Called at least once for each line.
  void follow();

  [[nodiscard]] bool is_there() const { return !rom_.empty(); }
  [[nodiscard]] const Header& header() const { return header_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  // The part that a battery keeps: the RAM, and a clock's time after it.
  [[nodiscard]] std::span<std::uint8_t> kept();
  // How many small cartridges go into this one, their RAM, and the memory pack.
  [[nodiscard]] std::size_t small_slots() const {
    return header_.chip == Chip::SufamiTurbo                                      ? 2
           : header_.chip == Chip::BsX || header_.memory_slot || takes_game_boy() ? 1
                                                                                  : 0;
  }
  [[nodiscard]] bool takes_game_boy() const {
    return header_.chip == Chip::SuperGameBoy || header_.chip == Chip::SuperGameBoy2;
  }
  [[nodiscard]] std::span<std::uint8_t> small_ram(std::size_t slot) {
    if (auto* const board = std::get_if<SuperGameBoyBoard>(&board_)) {
      return slot == 0 ? board->kept() : std::span<std::uint8_t>();
    }
    return small_[slot].ram;
  }
  // What a Super Game Boy adds to the console's sound: how loud, and the steps up to now.
  void set_volume(int percent) {
    volume_ = percent;
    if (auto* const board = std::get_if<SuperGameBoyBoard>(&board_)) {
      board->set_volume(percent);
    }
  }
  [[nodiscard]] std::vector<SuperGameBoyBoard::Step>* sound_steps() {
    auto* const board = std::get_if<SuperGameBoyBoard>(&board_);
    return board != nullptr ? &board->steps() : nullptr;
  }
  [[nodiscard]] std::span<std::uint8_t> pack() { return pack_ ? pack_->memory() : std::span<std::uint8_t>(); }
  // Its chip isn't emulated, or the chip's program is missing.
  [[nodiscard]] bool lacks_chip() const { return lacks_chip_; }

  [[nodiscard]] std::uint8_t read(std::uint32_t address, std::uint8_t open) {
    const Page& page = pages_[address / kPageSize];
    if (page.chip) {
      return read_chip(address, open);
    }
    return page.bytes != nullptr ? page.bytes[address & page.mask] : open;
  }
  void write(std::uint32_t address, std::uint8_t value) {
    const Page& page = pages_[address / kPageSize];
    if (page.chip) {
      write_chip(address, value);
    } else if (page.writable) {
      page.bytes[address & page.mask] = value;
    }
  }
  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    const Page& page = pages_[address / kPageSize];
    if (page.chip) {
      return peek_chip(address);
    }
    return page.bytes != nullptr ? page.bytes[address & page.mask] : std::uint8_t{0xFF};
  }

  // The interrupt line, which some chips use.
  [[nodiscard]] bool interrupts() {
    if (!can_interrupt_) {
      return false;
    }
    follow();
    return chip_interrupts();
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPageSize = 0x2000;
  static constexpr std::size_t kPages = 0x1000000 / kPageSize;

  struct Page {
    std::uint8_t* bytes = nullptr;
    std::uint16_t mask = 0;
    bool writable = false;
    bool chip = false; // the chip answers
  };
  // Some banks, and in each of them the addresses from `low` up to `high`.
  struct Range {
    unsigned first;
    unsigned last;
    unsigned low;
    unsigned high;
  };

  // The address lines in `left_out` don't go to the memory; it begins at `base`.
  void map(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out, std::size_t base = 0);
  // The same in the banks from 80h on.
  void map_twice(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out);
  // The chip's places, and the same in the banks from 80h on.
  void map_chip_once(Range range);
  void map_chip(Range range);
  void lay_out();
  void lay_out_ram();
  void lay_out_with_slot();
  void lay_out_sufami();
  void add_chip(std::span<const std::uint8_t> chip_rom, const Small& small);
  void add_nec(std::span<const std::uint8_t> chip_rom);
  [[nodiscard]] bool is_changed() const; // the ROM isn't what its header's checksum was made for
  void add_game_boy(std::span<const std::uint8_t> chip_rom, std::span<const std::uint8_t> game);
  std::uint8_t read_chip(std::uint32_t address, std::uint8_t open);
  void write_chip(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_chip(std::uint32_t address) const;
  [[nodiscard]] bool chip_interrupts() const;
  // Calls `what` with the chip, if there is one.
  template <class What>
  void with_board(What&& what) {
    std::visit(
        [&](auto& board) {
          if constexpr (!std::is_same_v<std::decay_t<decltype(board)>, std::monostate>) {
            what(board);
          }
        },
        board_);
  }

  int crystal_;
  bool pal_;
  int volume_ = 0;
  int behind_ = 0; // clocks that the chips haven't had
  std::uint32_t console_address_ = 0;
  bool lacks_chip_ = false;
  bool can_interrupt_ = false;
  Header header_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  struct SmallCartridge {
    std::vector<std::uint8_t> rom;
    std::vector<std::uint8_t> ram;
  };
  std::array<SmallCartridge, 2> small_;
  std::optional<devices::BsMemory> pack_;
  std::array<Page, kPages> pages_{};
  std::variant<std::monostate, NecBoard, ArmBoard, Obc1Board, SuperFxBoard, Sa1Board, Cx4Board, Sdd1Board, Spc7110Board,
               PackBoard, BsxBoard, SuperGameBoyBoard>
      board_;
  std::optional<SharpClock> clock_;
};

} // namespace vitrine::cores::snes
