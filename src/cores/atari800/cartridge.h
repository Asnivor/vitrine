// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: atari800 @ c85992c782 src/cartridge.c (the banking schemes and the CAR type numbers), GPL-2.0-or-later,
//   Copyright (C) 2001-2010 Piotr Fusik, Copyright (C) 2001-2023 Atari800 development team

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::atari800 {

// A cartridge in the left (or the 800's right) slot (docs/atari800.md, Cartridges): its ROM and how it banks. The
// type is the CAR format's number (atari800's and Altirra's), taken from a CAR file's header, or guessed from a raw
// image's size. The cartridge decides what the CPU sees in each page of $8000-$BFFF (a ROM offset, or nothing:
// RAM, or open bus, shows through) and reacts to accesses to its control page $D5xx (CCTL), as each scheme does.
class Cartridge {
public:
  enum Type : int {
    Std8 = 1, Std16 = 2, Oss034M = 3, Db32 = 5, Williams64 = 8, Express64 = 9, Diamond64 = 10, Sdx64 = 11,
    Xegs32 = 12, Xegs64 = 13, Xegs128 = 14, OssM091 = 15, AtraxDec128 = 17, BountyBob40 = 18, Right8 = 21,
    Williams32 = 22, Xegs256 = 23, Xegs512 = 24, Xegs1024 = 25, Mega16 = 26, Mega32 = 27, Mega64 = 28, Mega128 = 29,
    Mega256 = 30, Mega512 = 31, Mega1024 = 32, SwXegs32 = 33, SwXegs64 = 34, SwXegs128 = 35, SwXegs256 = 36,
    SwXegs512 = 37, SwXegs1024 = 38, Phoenix8 = 39, Blizzard16 = 40, Atarimax128 = 41, AtarimaxOld1024 = 42,
    Sdx128 = 43, Oss8 = 44, Oss043M = 45, Blizzard4 = 46, Ast32 = 47, AtraxSdx64 = 48, AtraxSdx128 = 49,
    Turbosoft64 = 50, Turbosoft128 = 51, Ultracart32 = 52, LowBank8 = 53, Sic128 = 54, Sic256 = 55, Sic512 = 56,
    Std2 = 57, Std4 = 58, Right4 = 59, Blizzard32 = 60, Megamax2048 = 61, Mega2048 = 64, Xegs8F64 = 67,
    Atrax128 = 68, Adawliah32 = 69, Adawliah64 = 70, AtarimaxNew1024 = 75, Williams16 = 76,
  };

  // A CAR file (with its header) or a raw ROM image; throws std::runtime_error if it is neither.
  [[nodiscard]] static Cartridge from_image(std::span<const std::uint8_t> image, std::string name);
  // Whether a CAR type number is one this emulates.
  [[nodiscard]] static bool supported(int type);
  [[nodiscard]] static const char* type_name(int type);

  [[nodiscard]] int type() const { return type_; }
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] std::size_t rom_bytes() const { return rom_->size(); }
  [[nodiscard]] int state() const { return state_; }
  [[nodiscard]] bool right_slot() const { return type_ == Right8 || type_ == Right4; }

  // Power on or RESET: the scheme's starting bank.
  void reset();
  // What the CPU sees at a page of $8000-$BFFF (0x80-0xBF): a pointer into the ROM, or nullptr when the cartridge
  // doesn't drive it. `open` is set for a page it drives with nothing ($FF).
  [[nodiscard]] const std::uint8_t* page(int page, bool& open) const;
  // RD4 ($8000-$9FFF) and RD5 ($A000-$BFFF): whether it maps each half now.
  [[nodiscard]] bool rd4() const;
  [[nodiscard]] bool rd5() const;
  // An access to $D5xx (CCTL): returns true if the mapping changed. `value` is the byte read back, if any.
  bool cctl(std::uint8_t low, bool write, std::uint8_t data, std::uint8_t& value);
  // Bounty Bob's bank lines: accesses to $8FF6-$8FF9 and $9FF6-$9FF9. True if the mapping changed.
  bool window_access(std::uint16_t address);
  [[nodiscard]] bool watches_window() const { return type_ == BountyBob40; }

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] const std::uint8_t* at(std::size_t offset) const { return rom_->data() + (offset % rom_->size()); }
  int type_ = Std8;
  std::string name_;
  std::shared_ptr<const std::vector<std::uint8_t>> rom_;
  int state_ = 0;
};

}  // namespace vitrine::cores::atari800
