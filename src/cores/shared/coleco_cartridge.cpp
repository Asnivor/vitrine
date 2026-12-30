// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/coleco/cartridge/{megacart,xin1,activision,sgc}.cpp (which addresses
// choose what), copyright-holders Mark/Space Inc., Wilbert Pol, Dirk Best

#include "cores/shared/coleco_cartridge.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores {
namespace {

constexpr std::uint8_t kOpen = 0xFF;
constexpr std::size_t kHalf = 0x4000;
constexpr std::size_t kSwitches = 0x7FC0; // a read from here on chooses, on a MegaCart and a many-in-one

// Whether a cartridge starts at `at`: AA 55, or 55 AA without the title screen.
bool starts_at(std::span<const std::uint8_t> image, std::size_t at) {
  return at + 1 < image.size() &&
         ((image[at] == 0xAA && image[at + 1] == 0x55) || (image[at] == 0x55 && image[at + 1] == 0xAA));
}

// Whether the program has LD (address),A.
bool stores_at(std::span<const std::uint8_t> image, std::uint16_t address) {
  const std::array<std::uint8_t, 3> code = {0x32, static_cast<std::uint8_t>(address & 0xFF),
                                            static_cast<std::uint8_t>(address >> 8)};
  return std::search(image.begin(), image.end(), code.begin(), code.end()) != image.end();
}

} // namespace

void ColecoCartridge::check(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() > kLargest) {
    throw std::runtime_error("This isn't a ColecoVision cartridge: they hold 4 MB at most.");
  }
}

ColecoCartridge::Board ColecoCartridge::board_of(std::span<const std::uint8_t> image) {
  if (image.size() <= kWindow) {
    return Board::Plain;
  }
  if (starts_at(image, image.size() - kHalf)) {
    return Board::MegaCart;
  }
  if (image.size() > 0x80000 && starts_at(image, image.size() - kWindow)) {
    return Board::ManyInOne;
  }
  if (starts_at(image, 0)) {
    return image.size() <= 4 * kHalf && (stores_at(image, 0xFF90) || stores_at(image, 0xFFA0)) ? Board::Activision
                                                                                               : Board::SuperGame;
  }
  return Board::MegaCart;
}

void ColecoCartridge::insert(std::span<const std::uint8_t> image) {
  image_.assign(image.begin(), image.end());
  board_ = board_of(image_);
  if (board_ != Board::Plain) { // whole pages, however the file ends
    const std::size_t unit = board_ == Board::ManyInOne ? kWindow : kHalf;
    image_.resize((image_.size() + unit - 1) / unit * unit, kOpen);
  }
  eeprom_.reset();
  if (board_ == Board::Activision && stores_at(image_, 0xFFC0)) {
    // Nothing in a file tells the EEPROM's size. A program for the larger one sends two bytes of address; of the two
    // known, The Black Onyx has the 24C02 and never writes to FFA0h or FFB0h.
    eeprom_.emplace(stores_at(image_, 0xFFB0) ? 0x8000 : 0x100);
  }
  reset();
}

void ColecoCartridge::reset() {
  for (std::size_t page = 0; page < pages_.size(); ++page) {
    pages_[page] = static_cast<std::uint32_t>(page * kPage);
  }
  switch (board_) {
  case Board::MegaCart:
    show_half(0, image_.size() / kHalf - 1);
    show_half(1, 0);
    break;
  case Board::ManyInOne:
    show_half(0, image_.size() / kHalf - 2);
    show_half(1, image_.size() / kHalf - 1);
    break;
  case Board::Activision:
    show_half(1, 0);
    break;
  case Board::SuperGame:
    pages_.fill(0);
    break;
  default:
    break;
  }
  clock_ = data_ = true;
  if (eeprom_) {
    eeprom_->update(clock_, data_);
  }
}

void ColecoCartridge::show_half(std::size_t half, std::size_t bank) {
  const std::size_t at = bank * kHalf % std::max(image_.size(), kHalf);
  pages_[half * 2] = static_cast<std::uint32_t>(at);
  pages_[half * 2 + 1] = static_cast<std::uint32_t>(at + kPage);
}

std::uint8_t ColecoCartridge::peek(std::size_t at) const {
  if (board_ == Board::Activision && at >= kFirstSwitch) {
    const bool line = at == kFirstSwitch && eeprom_ && !(data_ && eeprom_->data());
    return line ? 0xFE : kOpen;
  }
  const std::size_t where = pages_[at / kPage] + at % kPage;
  return where < image_.size() ? image_[where] : kOpen;
}

std::uint8_t ColecoCartridge::read_switch(std::size_t at) {
  if (at < kSwitches) {
    return peek(at);
  }
  if (board_ == Board::MegaCart) { // the byte is the new bank's
    show_half(1, at & (image_.size() / kHalf - 1));
    return peek(at);
  }
  const std::uint8_t value = peek(at);
  if (board_ == Board::ManyInOne) {
    const std::size_t bank = (at - kSwitches) * 2;
    show_half(0, bank);
    show_half(1, bank + 1);
  }
  return value;
}

void ColecoCartridge::write(std::size_t at, std::uint8_t value) {
  if (board_ == Board::SuperGame) {
    // The flash memory's own commands, with which a game keeps its scores, aren't carried out
    if (at >= 0x7FFC && at <= 0x7FFE && value * kPage < image_.size()) {
      pages_[at - 0x7FFB] = static_cast<std::uint32_t>(value * kPage);
    }
    return;
  }
  if (board_ != Board::Activision) {
    return;
  }
  switch (at) {
  case 0x7F90:
  case 0x7FA0:
  case 0x7FB0:
    show_half(1, (at >> 4) & 3);
    return;
  case 0x7FC0:
  case 0x7FD0:
    clock_ = (at & 0x10) != 0;
    break;
  case 0x7FE0:
  case 0x7FF0:
    data_ = (at & 0x10) != 0;
    break;
  default:
    return;
  }
  if (eeprom_) {
    eeprom_->update(clock_, data_);
  }
}

void ColecoCartridge::sync_state(emu::StateArchive& archive) {
  archive.section("coleco_cartridge", 1, [&] {
    archive.sync_array("pages", std::span(pages_));
    archive.sync("clock", clock_);
    archive.sync("data", data_);
    if (eeprom_) {
      eeprom_->sync_state(archive);
    }
  });
}

} // namespace vitrine::cores
