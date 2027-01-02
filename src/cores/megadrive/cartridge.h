// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/megadrive/ (the boards: rom.cpp, eeprom.cpp, jcart.cpp, sk.cpp,
// tplay96.cpp), copyright-holders Fabio Priuli, MetalliC Derived from: ares @ 620acad1fa mia/medium/mega-drive.cpp
// (sizes of the serial memories, QuackShot's wiring), Copyright (c) 2004-2025 ares team, Near et al

#pragma once

#include "cores/megadrive/svp.h"
#include "devices/nvram/i2c_eeprom/i2c_eeprom.h"
#include "devices/nvram/x24c01/x24c01.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::megadrive {

// What a cartridge has besides its ROM. All but the first four are known by the image alone.
enum class Board : std::uint8_t {
  Plain,  // the ROM, and perhaps RAM, as the header says
  Banked, // Sega's switch: seven banks of 512K, by A130F3h to A130FFh
  LockOn, // Sonic & Knuckles, with a slot of its own
  Ram,    // RAM that the header doesn't tell of
  Eeprom, // a serial memory for the high scores
  Pads,   // Codemasters' J-Cart: two more controller ports
  Svp,    // Virtua Racing's processor
  Quack,  // QuackShot's second edition, whose ROM is wired in two halves
  TriplePlay,
  XinQi,
  // ---- of others ----
  Realtec,
  TwoInOne, // two cartridges, by turns at each reset
  Many,     // several games, by 64K
  Answers,  // fixed answers to the program's questions
  Lion2,
  Lion3,
  Stadium,
  Squirrel,
  Mario64,
  Truco,
  Tekken,
  Beggar,
  Wukong,
  Star,
};

// More of it: which serial memory, how much RAM, or which answers.
enum class Extra : std::uint8_t {
  None,
  Ram16,
  Ram64,
  // The serial memories, by the lines that they hang on
  Sega,
  Arts,
  Jam,
  Tournament,
  Quarterback,
  Slam,
  Cricket,
  Cricket96,
  Codemasters,
  // The answers
  Mahjong16,
  ElfWor,
  SmartMouse,
  YaSe,
  Kof98,
  MahjongLover,
  MahjongClub,
  SuperBubble,
  SoulBlade,
  RedCliff,
  BugsLife,
  Kof99,
  Pocket,
  Rockman,
  Mario2,
  Argentina,
};

struct Game {
  std::uint64_t sha1 = 0; // the first eight bytes
  Board board = Board::Plain;
  Extra extra = Extra::None;
};

// The file as it is in the cartridge: without a copier's header, in order.
[[nodiscard]] std::vector<std::uint8_t> as_in_cartridge(std::span<const std::uint8_t> file);
[[nodiscard]] Game find_game(std::span<const std::uint8_t> image);

// What an image says of itself.
struct Header {
  static constexpr unsigned kJapan = 1;
  static constexpr unsigned kAmerica = 4;
  static constexpr unsigned kEurope = 8;

  std::string title;    // the one for other countries
  std::string devices;  // one letter for each kind of controller
  unsigned regions = 0; // the three above; nought if it doesn't say
};
[[nodiscard]] Header read_header(std::span<const std::uint8_t> image);

// Of an image of Sonic & Knuckles with a second game, the second one; empty without.
[[nodiscard]] std::span<const std::uint8_t> locked_part(std::span<const std::uint8_t> image);

class Cartridge {
public:
  static constexpr std::size_t kLargest = 0x2000000;

  // Without an image, none is in.
  void insert(std::span<const std::uint8_t> image, const Game& game);
  [[nodiscard]] bool present() const { return !rom_.empty(); }
  [[nodiscard]] Board board() const { return game_.board; }
  // The cartridge in the slot on this one's top, which only Sonic & Knuckles has.
  void lock(Cartridge* other) { other_ = other; }
  void power_on();
  void reset(); // the console's button

  // 000000h to 9FFFFFh, by words; `lanes` has bit 1 for the upper byte, bit 0 for the lower. A byte that is written is
  // on both halves of the bus.
  [[nodiscard]] std::uint16_t read(std::uint32_t address, std::uint16_t open) {
    const std::size_t page = address >> 16;
    if (page < kPages && pages_[page] >= 0) {
      return rom_[static_cast<std::size_t>(pages_[page]) + ((address & 0xFFFF) >> 1)];
    }
    return read_other(address, open);
  }
  void write(std::uint32_t address, std::uint16_t value, int lanes);
  // For the video processor.
  [[nodiscard]] std::uint16_t read_copying(std::uint32_t address);
  // A13000h to A130FFh, and A15000h with the SVP.
  [[nodiscard]] std::uint16_t read_register(std::uint32_t address, std::uint16_t open);
  void write_register(std::uint32_t address, std::uint16_t value, int lanes);

  // The J-Cart's ports are at 38FFFEh; the machine has them.
  [[nodiscard]] bool has_pads() const { return game_.board == Board::Pads; }
  [[nodiscard]] Svp* svp() { return svp_.get(); }

  // What outlives the power; empty without. store_kept() first, and restore_kept() after it was changed.
  [[nodiscard]] std::span<std::uint8_t> kept();
  void store_kept();
  void restore_kept();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPages = 128; // of 64K, to 7FFFFFh
  static constexpr std::int32_t kOther = -1; // no ROM there, or not only

  // Which bytes of a word the RAM has.
  enum class Lanes : std::uint8_t { Both, Upper, Lower };
  struct RamPlace {
    std::uint32_t first = 0; // of the word
    std::uint32_t last = 0;  // the last byte
    Lanes lanes = Lanes::Lower;
    bool always = false; // it can't be switched off
  };

  void place_ram();
  void add_ram(std::uint32_t first, std::uint32_t last, Lanes lanes, std::size_t size, bool always = false);
  void map();
  [[nodiscard]] std::int32_t rom_page(std::size_t page) const;
  [[nodiscard]] std::uint16_t rom_word(std::size_t byte) const; // mirrored over the size
  [[nodiscard]] bool in_ram(std::uint32_t address) const {
    return ram_on_ && address >= ram_place_.first && address <= ram_place_.last && !ram_.empty();
  }
  [[nodiscard]] std::uint16_t read_ram(std::uint32_t address) const;
  void write_ram(std::uint32_t address, std::uint16_t value, int lanes);
  [[nodiscard]] std::uint16_t read_other(std::uint32_t address, std::uint16_t open);
  [[nodiscard]] std::uint16_t read_unlicensed(std::uint32_t address, std::uint16_t open);
  void write_unlicensed(std::uint32_t address, std::uint16_t value);
  [[nodiscard]] std::optional<std::uint16_t> answer(std::uint32_t address) const;
  [[nodiscard]] std::uint16_t read_mario64(std::uint32_t address);
  void write_mario64(std::uint32_t address, std::uint16_t value);
  void write_lion3(std::uint32_t address, std::uint16_t value);
  void write_star(std::uint32_t address, std::uint16_t value);
  void write_eeprom(std::uint16_t value, int lanes);

  Game game_{};
  std::vector<std::uint16_t> rom_;   // filled up to whole pages
  std::size_t size_ = 0;             // of the image, in bytes
  std::vector<std::uint16_t> patch_; // Sonic & Knuckles' third ROM, for Sonic 2
  Cartridge* other_ = nullptr;
  std::unique_ptr<Svp> svp_;

  RamPlace ram_place_{};
  std::vector<std::uint8_t> ram_;
  devices::X24c01 small_eeprom_;
  devices::I2cEeprom eeprom_{256};
  std::vector<std::uint8_t> kept_; // the serial memories' contents

  bool ram_on_ = false;
  bool upper_ = false;                        // Sonic & Knuckles' switch
  std::array<std::uint8_t, 8> banks_{};       // of 512K
  std::array<std::uint16_t, 12> registers_{}; // whatever the board in it uses them for
  std::uint8_t turn_ = 0;                     // which of the two in one
  bool serial_clock_ = true;
  bool serial_data_ = true;

  std::array<std::int32_t, kPages> pages_ = [] {
    std::array<std::int32_t, kPages> none{};
    none.fill(kOther);
    return none;
  }(); // from the above: the words of the ROM there
};

} // namespace vitrine::cores::megadrive
