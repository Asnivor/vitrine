// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, O. Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/macii.cpp (the SE/30's picture), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/display.h"

namespace vitrine::cores::mac2 {
namespace {

// The SE/30's picture is the Macintosh's of 1984: 512 pixels of 704 a line, 342 lines of 370.
constexpr devices::NubusRaster kSe30Raster{15667200, 512, 342, 704, 370};
constexpr std::uint32_t kRowBytes = 64;
constexpr std::uint32_t kMainPicture = 0x8040;
constexpr std::uint32_t kOtherPicture = 0x0040;
// Its memory answers at the slot's start and through $FEExxxxx.
constexpr std::uint32_t kHighMemory = 0xe00000;
constexpr std::uint32_t kHighMemoryEnd = 0xf00000;

} // namespace

Display::Display(Kind kind, std::span<const std::uint8_t> rom, devices::Mdc824Card::Monitor monitor)
    : kind_(kind), small_monitor_(monitor == devices::Mdc824Card::Monitor::kRgb12) {
  if (kind == Kind::kToby) {
    toby_.emplace(rom);
  } else if (kind == Kind::kMdc824) {
    mdc_.emplace(rom, monitor, devices::Mdc824Card::kFullMemory);
  } else {
    rom_.assign(rom.begin(), rom.end());
    memory_.assign(kSe30Memory, 0);
  }
}

const devices::NubusRaster& Display::raster() const {
  static constexpr devices::NubusRaster kIiciRgb13{30240000, 640, 480, 864, 525};
  static constexpr devices::NubusRaster kIiciRgb12{15667200, 512, 384, 640, 407};
  if (kind_ == Kind::kIici) {
    return small_monitor_ ? kIiciRgb12 : kIiciRgb13;
  }
  return toby_ ? devices::TobyCard::kRaster : mdc_ ? mdc_->raster() : kSe30Raster;
}

void Display::reset() {
  if (toby_) {
    toby_->reset();
  } else if (mdc_) {
    mdc_->reset();
  } else {
    main_picture_ = true;
    interrupts_on_ = false;
    interrupt_ = false;
  }
}

std::uint8_t Display::peek(std::uint32_t address) const {
  if (toby_) {
    return toby_->peek(address);
  }
  if (mdc_) {
    return mdc_->peek(address);
  }
  const auto rom_start = static_cast<std::uint32_t>(devices::kNubusSlotSize - rom_.size());
  if (address >= rom_start && address < devices::kNubusSlotSize) {
    return rom_[address - rom_start];
  }
  if (address < kSe30Memory || (address >= kHighMemory && address < kHighMemoryEnd)) {
    return memory_[address & (kSe30Memory - 1)];
  }
  return 0xff;
}

std::uint32_t Display::read(std::uint32_t address, int bytes, const devices::NubusBeam& beam) {
  if (toby_) {
    return toby_->read(address, bytes, beam);
  }
  if (mdc_) {
    return mdc_->read(address, bytes, beam);
  }
  std::uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    value = (value << 8) | peek(address + static_cast<std::uint32_t>(i));
  }
  return value;
}

void Display::write(std::uint32_t address, std::uint32_t value, int bytes) {
  if (toby_) {
    toby_->write(address, value, bytes);
  } else if (mdc_) {
    mdc_->write(address, value, bytes);
  } else if (address < kSe30Memory || (address >= kHighMemory && address < kHighMemoryEnd)) {
    devices::nubus_store(memory_, address & (kSe30Memory - 1), value, bytes);
  }
}

void Display::start_blanking() {
  if (toby_) {
    toby_->start_blanking();
  } else if (mdc_) {
    mdc_->start_blanking();
  } else {
    interrupt_ = interrupt_ || interrupts_on_;
  }
}

bool Display::interrupt() const { return toby_ ? toby_->interrupt() : mdc_ ? mdc_->interrupt() : interrupt_; }

void Display::set_interrupts(bool on) {
  interrupts_on_ = on;
  interrupt_ = interrupt_ && on; // turning them off is how the program answers one
}

void Display::draw(int row, std::span<std::uint32_t> pixels) const {
  if (toby_) {
    toby_->draw(row, pixels);
    return;
  }
  if (mdc_) {
    mdc_->draw(row, pixels);
    return;
  }
  constexpr std::uint32_t kBlack = 0xff000000;
  constexpr std::uint32_t kWhite = 0xffffffff;
  const std::uint32_t picture = main_picture_ ? kMainPicture : kOtherPicture;
  const std::uint32_t start = picture + static_cast<std::uint32_t>(row) * kRowBytes;
  for (std::uint32_t x = 0; x < pixels.size(); ++x) {
    const std::uint8_t byte = memory_[(start + x / 8) & (kSe30Memory - 1)];
    pixels[x] = ((byte >> (7 - x % 8)) & 1) != 0 ? kBlack : kWhite;
  }
}

void Display::sync_state(emu::StateArchive& archive) {
  archive.section("MacDisplay", 1, [&] {
    if (toby_) {
      toby_->sync_state(archive);
    } else if (mdc_) {
      mdc_->sync_state(archive);
    } else {
      archive.sync_array("Memory", std::span(memory_));
      archive.sync("MainPicture", main_picture_);
      archive.sync("InterruptsOn", interrupts_on_);
      archive.sync("Interrupt", interrupt_);
    }
  });
}

} // namespace vitrine::cores::mac2
