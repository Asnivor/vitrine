// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa mia/Database/Super Famicom Boards.bml, ares/sfc/memory/ (where everything lies)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/cartridge.h"

#include "common/mirrored.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::snes {

namespace {

// Takes the lines in `left_out` out of an address.
std::uint32_t reduced(std::uint32_t address, std::uint32_t left_out) {
  while (left_out != 0) {
    const std::uint32_t below = (left_out & (~left_out + 1U)) - 1;
    address = (address >> 1 & ~below) | (address & below);
    left_out = (left_out & (left_out - 1)) >> 1;
  }
  return address;
}

} // namespace

void Cartridge::insert(std::span<const std::uint8_t> image, std::span<const std::uint8_t> chip_rom,
                       const Small& small) {
  pages_.fill({});
  board_ = std::monostate{};
  clock_.reset();
  pack_.reset();
  small_ = {};
  behind_ = 0;
  lacks_chip_ = can_interrupt_ = false;
  ram_.clear();
  header_ = {};
  image = without_copier(image);
  rom_.assign(image.begin(), image.end());
  if (rom_.empty()) {
    return;
  }
  header_ = read_header(rom_);
  std::vector<std::uint8_t> own; // the chip's program at the image's end
  if (const std::size_t size = chip_rom_size(rom_, header_); size != 0) {
    own.assign(rom_.end() - static_cast<std::ptrdiff_t>(size), rom_.end());
    rom_.resize(rom_.size() - size);
    chip_rom = own;
  }
  rom_.resize((rom_.size() + kPageSize - 1) / kPageSize * kPageSize); // whole pages
  if (header_.chip == Chip::Obc1) {
    header_.ram = kPageSize;
  } else if (header_.chip == Chip::BsX) {
    header_.ram = BsxBoard::kSaveRam;
    header_.battery = true;
  }
  if (header_.chip == Chip::SufamiTurbo) {
    constexpr std::size_t kRamUnits = 0x37; // a place in the small cartridge's header
    constexpr std::size_t kUnit = 0x800;
    for (std::size_t slot = 0; slot < small.size(); ++slot) {
      if (small[slot].size() >= kPageSize) {
        small_[slot].rom.assign(small[slot].begin(), small[slot].end());
        small_[slot].rom.resize((small[slot].size() + kPageSize - 1) / kPageSize * kPageSize);
        small_[slot].ram.assign(small[slot][kRamUnits] * kUnit, 0);
      }
    }
  } else if (small_slots() != 0 && !takes_game_boy() && !small.front().empty()) {
    pack_.emplace(crystal_).insert(small.front());
  }
  const std::size_t clock = header_.clock == Clock::Sharp   ? SharpClock::kKept
                            : header_.clock == Clock::Epson ? devices::Rtc4513::kKept
                                                            : 0;
  ram_.assign(header_.ram + clock, 0);
  lay_out();
  add_chip(chip_rom, small);
}

void Cartridge::power_on() {
  if (!header_.battery) {
    std::ranges::fill(ram_, std::uint8_t{0});
  }
  behind_ = 0;
  with_board([](auto& board) { board.power_on(); });
  if (clock_) {
    clock_->power_on();
  }
}

std::span<std::uint8_t> Cartridge::kept() {
  if (auto* const nec = std::get_if<NecBoard>(&board_); nec != nullptr && !nec->kept().empty()) {
    return nec->kept();
  }
  return header_.battery ? std::span(ram_) : std::span<std::uint8_t>();
}

// ---- the chips ----

void Cartridge::follow() {
  if (behind_ == 0) {
    return;
  }
  with_board([this](auto& board) {
    if constexpr (requires { board.run(behind_, console_address_); }) {
      board.run(behind_, console_address_);
    } else {
      board.run(behind_);
    }
  });
  if (clock_) {
    clock_->run(behind_);
  }
  behind_ = 0;
}

std::uint8_t Cartridge::read_chip(std::uint32_t address, std::uint8_t open) {
  constexpr std::uint32_t kClockPlace = 0x2800;
  follow();
  if (clock_ && (address & 0xFFFE) == kClockPlace) {
    return clock_->read(address, open);
  }
  with_board([&](auto& board) { open = board.read(address, open); });
  return open;
}

void Cartridge::write_chip(std::uint32_t address, std::uint8_t value) {
  constexpr std::uint32_t kClockPlace = 0x2800;
  follow();
  if (clock_ && (address & 0xFFFE) == kClockPlace) {
    clock_->write(address, value);
    return;
  }
  with_board([&](auto& board) { board.write(address, value); });
}

std::uint8_t Cartridge::peek_chip(std::uint32_t address) const {
  constexpr std::uint8_t kUnseen = 0xFF; // a register: looking at it could change something
  return std::visit(
      [&](const auto& board) {
        if constexpr (requires { board.peek(address); }) {
          return board.peek(address);
        } else {
          return kUnseen;
        }
      },
      board_);
}

bool Cartridge::chip_interrupts() const {
  return std::visit(
      [](const auto& board) {
        if constexpr (requires { board.interrupts(); }) {
          return board.interrupts();
        } else {
          return false;
        }
      },
      board_);
}

void Cartridge::add_chip(std::span<const std::uint8_t> chip_rom, const Small& small) {
  constexpr Range kRegisters = {0x00, 0x3F, 0x2000, 0x4000};
  if (header_.clock == Clock::Sharp) {
    clock_.emplace(std::span(ram_).last(SharpClock::kKept), crystal_);
    map_chip(kRegisters);
  }
  switch (header_.chip) {
  case Chip::None:
    if (pack_) {
      board_.emplace<PackBoard>(*pack_);
      if (header_.map == Map::Hi) {
        map_chip({0x20, 0x3F, 0x8000, 0x10000});
        map_chip({0x60, 0x7F, 0x0000, 0x10000});
      } else {
        map_chip_once({0xC0, 0xEF, 0x0000, 0x10000});
      }
    }
    break;
  case Chip::SufamiTurbo: // memories only
    break;
  case Chip::BsX:
    board_.emplace<BsxBoard>(std::span(rom_), std::span(ram_), pack_ ? &*pack_ : nullptr, crystal_);
    map_chip({0x00, 0x3F, 0x2000, 0x10000});
    map_chip({0x40, 0x7F, 0x0000, 0x10000});
    break;
  case Chip::Dsp1:
  case Chip::Dsp2:
  case Chip::Dsp3:
  case Chip::Dsp4:
  case Chip::St010:
  case Chip::St011:
    add_nec(chip_rom);
    break;
  case Chip::St018:
    if (!board_.emplace<ArmBoard>(crystal_).load(chip_rom)) {
      board_ = std::monostate{};
      lacks_chip_ = true;
      break;
    }
    map_chip(kRegisters);
    break;
  case Chip::SuperGameBoy:
  case Chip::SuperGameBoy2:
    add_game_boy(chip_rom, small.front());
    break;
  case Chip::Obc1:
    board_.emplace<Obc1Board>(std::span(ram_));
    map_chip({0x00, 0x3F, 0x6000, 0x8000});
    map_chip({0x70, 0x71, 0x6000, 0x8000});
    map_chip({0x70, 0x71, 0xE000, 0x10000});
    break;
  case Chip::SuperFx:
    board_.emplace<SuperFxBoard>(std::span(rom_), std::span(ram_), crystal_);
    can_interrupt_ = true;
    map_chip(kRegisters);
    map_chip({0x00, 0x3F, 0x6000, 0x10000});
    map_chip({0x40, 0x5F, 0x0000, 0x10000});
    map_chip({0x70, 0x71, 0x0000, 0x10000});
    break;
  case Chip::Sa1:
    board_.emplace<Sa1Board>(std::span(rom_), std::span(ram_), pal_);
    can_interrupt_ = true;
    map_chip(kRegisters);
    map_chip({0x00, 0x3F, 0x6000, 0x10000});
    map_chip({0x40, 0x4F, 0x0000, 0x10000}); // and the ROM from C0h on
    map_chip({0x50, 0x7D, 0x0000, 0x10000});
    map_chip({0x7E, 0x7F, 0x0000, 0x10000});
    break;
  case Chip::Cx4:
    if (!board_.emplace<Cx4Board>(std::span(rom_), std::span(ram_), crystal_).load(chip_rom)) {
      board_ = std::monostate{};
      lacks_chip_ = true;
      break;
    }
    can_interrupt_ = true;
    map_chip({0x00, 0x3F, 0x6000, 0x10000});
    map_chip({0x70, 0x77, 0x0000, 0x8000});
    break;
  case Chip::Sdd1:
    board_.emplace<Sdd1Board>(std::span(rom_));
    map_chip({0x00, 0x3F, 0x4000, 0x6000});
    map_chip({0x00, 0x3F, 0x8000, 0x10000});
    map_chip({0x40, 0x7F, 0x0000, 0x10000}); // from C0h on
    map_twice(ram_, true, {0x00, 0x3F, 0x6000, 0x8000}, 0xE000);
    map(ram_, true, {0x70, 0x73, 0x0000, 0x10000}, 0x8000);
    break;
  case Chip::Spc7110: {
    const std::span<std::uint8_t> ram = ram_;
    board_.emplace<Spc7110Board>(std::span(rom_), ram.first(header_.ram), ram.subspan(header_.ram), crystal_);
    map_chip({0x00, 0x3F, 0x4000, 0x10000});
    map_chip({0x40, 0x7F, 0x0000, 0x10000});
    break;
  }
  default:
    lacks_chip_ = true;
    break;
  }
}

// Without the Game Boy's first program its messages come from the board.
void Cartridge::add_game_boy(std::span<const std::uint8_t> chip_rom, std::span<const std::uint8_t> game) {
  const bool second = header_.chip == Chip::SuperGameBoy2;
  board_.emplace<SuperGameBoyBoard>(second, chip_rom, game, crystal_).set_volume(volume_);
  map_chip({0x00, 0x3F, 0x6000, 0x8000});
}

// The boards differ in where the processor lies, and in the address line that chooses between data and status.
bool Cartridge::is_changed() const {
  const std::size_t place = header_.at + 0x2E;
  if (!header_.found || place + 1 >= rom_.size()) {
    return false;
  }
  std::uint16_t sum = 0;
  for (const std::uint8_t byte : rom_) {
    sum = static_cast<std::uint16_t>(sum + byte);
  }
  return sum != (rom_[place] | rom_[place + 1] << 8);
}

void Cartridge::add_nec(std::span<const std::uint8_t> chip_rom) {
  constexpr std::uint32_t kLowLine = 0x4000;
  constexpr std::uint32_t kHighLine = 0x1000;
  constexpr std::size_t kSmallRom = 0x100000;
  const bool seta = header_.chip == Chip::St010 || header_.chip == Chip::St011;
  const bool high = header_.map == Map::Hi;
  auto& nec = board_.emplace<NecBoard>(header_.chip, seta ? 1U : high ? kHighLine : kLowLine, crystal_);
  if (!nec.load(chip_rom)) {
    board_ = std::monostate{};
    lacks_chip_ = true;
    return;
  }
  if (seta) {
    map_chip({0x60, 0x67, 0x0000, 0x4000});
    map_chip({0x68, 0x6F, 0x0000, 0x8000});
  } else if (high) {
    map_chip({0x00, 0x1F, 0x6000, 0x8000});
  } else if (header_.ram == 0) {
    map_chip({0x30, 0x3F, 0x8000, 0x10000});
  } else if (rom_.size() <= kSmallRom) {
    map_chip({0x20, 0x3F, 0x8000, 0x10000});
  } else {
    map_chip({0x60, 0x6F, 0x0000, 0x8000});
  }
  // Some old files of these games were changed for the copiers' own DSP-1, which all games had at 6000h, as the large
  // cartridges have it. A true cartridge has nothing there.
  if (header_.chip == Chip::Dsp1 && !high && rom_.size() <= kSmallRom && is_changed()) {
    nec.set_copier();
    map_chip({0x00, 0x1F, 0x6000, 0x8000});
  }
}

// ---- the map ----

void Cartridge::map_chip_once(Range range) {
  for (unsigned bank = range.first; bank <= range.last; ++bank) {
    for (std::uint32_t low = range.low; low < range.high; low += kPageSize) {
      pages_[(bank << 16 | low) / kPageSize] = {nullptr, 0, false, true};
    }
  }
}

void Cartridge::map_chip(Range range) {
  map_chip_once(range);
  range.first |= 0x80;
  range.last |= 0x80;
  map_chip_once(range);
}

void Cartridge::map(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out,
                    std::size_t base) {
  if (memory.size() <= base) {
    return;
  }
  const std::size_t size = memory.size() - base;
  const auto mask = static_cast<std::uint16_t>(std::min(std::bit_floor(size), kPageSize) - 1);
  for (unsigned bank = range.first; bank <= range.last; ++bank) {
    for (std::uint32_t low = range.low; low < range.high; low += kPageSize) {
      const std::uint32_t address = bank << 16 | low;
      const std::size_t place = base + mirrored(reduced(address, left_out), size);
      pages_[address / kPageSize] = {memory.data() + place, mask, writable, false};
    }
  }
}

void Cartridge::map_twice(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out) {
  map(memory, writable, range, left_out);
  range.first |= 0x80;
  range.last |= 0x80;
  map(memory, writable, range, left_out);
}

void Cartridge::lay_out() {
  constexpr std::uint32_t kHalves = 0x8000; // only the banks' upper halves are used
  constexpr std::size_t kFar = 0x400000;
  if (header_.chip == Chip::SufamiTurbo) {
    lay_out_sufami();
    return;
  }
  if (header_.memory_slot && header_.chip == Chip::None && header_.map == Map::Lo) {
    lay_out_with_slot();
    return;
  }
  switch (header_.map) {
  case Map::Lo:
    map_twice(rom_, false, {0x00, 0x7D, 0x8000, 0x10000}, kHalves);
    map(rom_, false, {0xFE, 0xFF, 0x8000, 0x10000}, kHalves);
    break;
  case Map::Hi:
    map_twice(rom_, false, {0x00, 0x3F, 0x8000, 0x10000}, 0);
    map_twice(rom_, false, {0x40, 0x7D, 0x0000, 0x10000}, 0);
    map(rom_, false, {0xFE, 0xFF, 0x0000, 0x10000}, 0);
    break;
  case Map::ExLo:
    map(rom_, false, {0x00, 0x7D, 0x8000, 0x10000}, 0x800000 | kHalves, kFar);
    map(rom_, false, {0x80, 0xFF, 0x8000, 0x10000}, 0x800000 | kHalves);
    break;
  case Map::ExHi:
    map(rom_, false, {0x00, 0x3F, 0x8000, 0x10000}, 0, kFar);
    map(rom_, false, {0x40, 0x7D, 0x0000, 0x10000}, 0, kFar);
    map(rom_, false, {0x80, 0xBF, 0x8000, 0x10000}, 0xC00000);
    map(rom_, false, {0xC0, 0xFF, 0x0000, 0x10000}, 0xC00000);
    break;
  }
  lay_out_ram();
}

// With a slot for a memory pack, half of the space is the pack's.
void Cartridge::lay_out_with_slot() {
  constexpr std::uint32_t kLines = 0xE08000;
  constexpr std::size_t kPart = 0x100000;
  struct Part {
    unsigned first;
    std::size_t base;
  };
  for (const Part& part : {Part{0x00, 0}, Part{0x20, kPart}, Part{0x80, 2 * kPart}, Part{0xA0, kPart}}) {
    map(rom_, false, {part.first, part.first + 0x1F, 0x8000, 0x10000}, kLines, mirrored(part.base, rom_.size()));
  }
  const std::span<std::uint8_t> ram = std::span(ram_).first(header_.ram);
  map_twice(ram, true, {0x70, 0x7D, 0x0000, 0x8000}, 0x8000);
  map(ram, true, {0xFE, 0xFF, 0x0000, 0x8000}, 0x8000);
}

void Cartridge::lay_out_sufami() {
  constexpr std::uint32_t kHalves = 0x8000;
  map_twice(rom_, false, {0x00, 0x1F, 0x8000, 0x10000}, kHalves);
  map_twice(small_[0].rom, false, {0x20, 0x3F, 0x8000, 0x10000}, kHalves);
  map_twice(small_[1].rom, false, {0x40, 0x5F, 0x0000, 0x10000}, kHalves);
  map_twice(small_[0].ram, true, {0x60, 0x6F, 0x0000, 0x10000}, 0);
  map_twice(small_[1].ram, true, {0x70, 0x7D, 0x0000, 0x10000}, 0);
  map(small_[1].ram, true, {0xFE, 0xFF, 0x0000, 0x10000}, 0);
}

void Cartridge::lay_out_ram() {
  constexpr std::size_t kSmallRom = 0x200000;
  const std::span<std::uint8_t> ram = std::span(ram_).first(header_.ram);
  if (header_.map == Map::Hi || header_.map == Map::ExHi) {
    map_twice(ram, true, {0x20, 0x3F, 0x6000, 0x8000}, 0xE000);
    return;
  }
  // Up to 2M of ROM the RAM has these banks for itself.
  const unsigned high = header_.map == Map::Lo && rom_.size() <= kSmallRom ? 0x10000U : 0x8000U;
  map_twice(ram, true, {0x70, 0x7D, 0x0000, high}, 0x8000);
  map(ram, true, {0xFE, 0xFF, 0x0000, high}, 0x8000);
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    for (SmallCartridge& small : small_) {
      archive.sync_array("small_ram", std::span(small.ram));
    }
    archive.sync("behind", behind_);
    with_board([&](auto& board) { board.sync_state(archive); });
    if (clock_) {
      clock_->sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::snes
