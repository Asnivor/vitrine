// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From AMD's Am29F040B datasheet (publication 21445): the command definitions, the write operation status (DQ7
// data polling, DQ6 and DQ2 toggling, DQ5 exceeded timing, DQ3 the sector erase timer), erase suspend and resume,
// and the typical times.

#include "devices/nvram/am29f040/am29f040.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// typical times: a byte's program 7 us, the window for more sector erase commands 50 us, a sector's erase 1 s, the
// whole chip's 8 s; an erase suspends within 20 us (the datasheet's maximum, the only figure it gives)
constexpr std::uint32_t micro(std::uint32_t hz, std::uint32_t us) {
  return std::max<std::uint32_t>(1, static_cast<std::uint32_t>(static_cast<std::uint64_t>(hz) * us / 1'000'000));
}

constexpr std::uint8_t kDq7 = 0x80, kDq6 = 0x40, kDq5 = 0x20, kDq3 = 0x08, kDq2 = 0x04;

} // namespace

Am29f040::Am29f040(std::uint32_t cycles_per_second) : array_(kSize, 0xFF), loaded_(kSize, 0xFF), hz_(cycles_per_second) {}

void Am29f040::load(std::span<const std::uint8_t> image, std::uint32_t at) {
  for (std::size_t i = 0; i < image.size() && at + i < kSize; ++i) {
    array_[at + i] = loaded_[at + i] = image[i];
  }
}

void Am29f040::power_on() {
  mode_ = Mode::Read;
  countdown_ = 0;
  erasing_ = false;
  sectors_ = 0;
  suspending_ = false;
  suspended_ = false;
  erase_left_ = 0;
}

bool Am29f040::written() const {
  return std::any_of(written_.begin(), written_.end(), [](bool w) { return w; });
}

std::uint8_t Am29f040::peek(std::uint32_t address) const {
  address &= kSize - 1;
  switch (mode_) {
    case Mode::Autoselect:
      switch (address & 3) {
        case 0: return kManufacturer;
        case 1: return kDevice;
        default: return 0x00;  // (2: the sector isn't protected)
      }
    case Mode::SectorWindow:
      // erase commands still accepted: DQ7 0, DQ3 0
      return static_cast<std::uint8_t>(toggle_ ? kDq6 : 0);
    case Mode::Busy:
      if (erasing_) {
        const bool here = ((sectors_ >> (address / kSectorSize)) & 1) != 0;
        return static_cast<std::uint8_t>(kDq3 | (toggle_ ? kDq6 : 0) | (toggle_ && here ? kDq2 : 0));
      }
      return static_cast<std::uint8_t>((~program_value_ & kDq7) | (toggle_ ? kDq6 : 0));
    case Mode::Failed:
      return static_cast<std::uint8_t>((~program_value_ & kDq7) | (toggle_ ? kDq6 : 0) | kDq5);
    default:
      if (suspended_ && ((sectors_ >> (address / kSectorSize)) & 1) != 0) {
        // a sector whose erase is suspended: DQ7 1, DQ6 still, DQ2 toggling
        return static_cast<std::uint8_t>(kDq7 | (toggle_ ? kDq6 : 0) | (dq2_ ? kDq2 : 0));
      }
      return array_[address];
  }
}

std::uint8_t Am29f040::read(std::uint32_t address) {
  const std::uint8_t v = peek(address);
  if (mode_ == Mode::Busy || mode_ == Mode::SectorWindow || mode_ == Mode::Failed) {
    toggle_ = !toggle_;  // DQ6 toggles on each status read
  } else if (suspended_ && (mode_ == Mode::Read || mode_ == Mode::Unlock1 || mode_ == Mode::Unlock2) &&
             ((sectors_ >> ((address & (kSize - 1)) / kSectorSize)) & 1) != 0) {
    dq2_ = !dq2_;
  }
  return v;
}

void Am29f040::write(std::uint32_t address, std::uint8_t value) {
  address &= kSize - 1;
  const std::uint32_t command = address & 0x7FF;  // (A0-A10 decoded in the unlock cycles)
  if (mode_ == Mode::Busy) {
    // erase suspend (any address): a sector erase only, not the whole chip's, and not a program
    if (value == 0xB0 && erasing_ && sectors_ != 0xFF && !suspending_) {
      suspending_ = true;
      erase_left_ = countdown_ > micro(hz_, 20) ? countdown_ - micro(hz_, 20) : 1;
      countdown_ = std::min(countdown_, micro(hz_, 20));
    }
    return;
  }
  if (suspended_ && value == 0x30 && mode_ == Mode::Read) {
    // erase resume (any address)
    suspended_ = false;
    erasing_ = true;
    mode_ = Mode::Busy;
    countdown_ = erase_left_;
    return;
  }
  if (value == 0xF0 && mode_ != Mode::Program) {
    // reset: back to reading the array (an erase not yet begun is dropped; a suspended one stays suspended)
    mode_ = Mode::Read;
    countdown_ = 0;
    if (!suspended_) {
      sectors_ = 0;
    }
    return;
  }
  switch (mode_) {
    case Mode::Read:
    case Mode::Autoselect:
      if (command == 0x555 && value == 0xAA) {
        after_unlock_ = mode_;
        mode_ = Mode::Unlock1;
      }
      break;
    case Mode::Unlock1: mode_ = command == 0x2AA && value == 0x55 ? Mode::Unlock2 : after_unlock_; break;
    case Mode::Unlock2:
      if (command != 0x555) {
        mode_ = after_unlock_;
      } else if (value == 0xA0) {
        mode_ = Mode::Program;
      } else if (value == 0x90) {
        mode_ = Mode::Autoselect;
      } else if (value == 0x80 && !suspended_) {  // (no erase while one is suspended)
        mode_ = Mode::EraseSetup;
      } else {
        mode_ = after_unlock_;
      }
      break;
    case Mode::Program: {
      if (suspended_ && ((sectors_ >> (address / kSectorSize)) & 1) != 0) {
        mode_ = Mode::Read;  // (a suspended sector can't be programmed)
        break;
      }
      // only 0s can be programmed: a 1 asked for where the cell holds 0 fails, with DQ5, until a reset
      const std::uint8_t before = array_[address];
      const auto after = static_cast<std::uint8_t>(before & value);
      if (after != before) {
        array_[address] = after;
        set_page_written(address);
      }
      program_value_ = value;
      program_address_ = address;
      failed_ = after != value;
      erasing_ = false;
      mode_ = Mode::Busy;
      countdown_ = micro(hz_, 7);
      break;
    }
    case Mode::EraseSetup: mode_ = command == 0x555 && value == 0xAA ? Mode::EraseUnlock1 : Mode::Read; break;
    case Mode::EraseUnlock1: mode_ = command == 0x2AA && value == 0x55 ? Mode::EraseUnlock2 : Mode::Read; break;
    case Mode::EraseUnlock2:
      if (value == 0x10 && command == 0x555) {
        sectors_ = 0xFF;
        erasing_ = true;
        mode_ = Mode::Busy;
        countdown_ = 8 * hz_;
      } else if (value == 0x30) {
        sectors_ = static_cast<std::uint8_t>(1 << (address / kSectorSize));
        mode_ = Mode::SectorWindow;
        countdown_ = micro(hz_, 50);
      } else {
        mode_ = Mode::Read;
      }
      break;
    case Mode::SectorWindow:
      if (value == 0x30) {
        sectors_ |= static_cast<std::uint8_t>(1 << (address / kSectorSize));
        countdown_ = micro(hz_, 50);  // (the window starts again)
      } else if (value == 0xB0) {
        // suspended at once: the window ends and the erase waits, all of it still to do
        int n = 0;
        for (int s = 0; s < 8; ++s) {
          n += (sectors_ >> s) & 1;
        }
        erase_left_ = static_cast<std::uint32_t>(n) * hz_;
        countdown_ = 0;
        suspended_ = true;
        erasing_ = false;
        mode_ = Mode::Read;
      } else {
        mode_ = Mode::Read;  // any other command drops the erase
        countdown_ = 0;
        sectors_ = 0;
      }
      break;
    case Mode::Busy:
    case Mode::Failed: break;
  }
}

void Am29f040::finish() {
  if (suspending_) {
    // the erase stops where it is (the sectors keep their contents until it's resumed and finishes)
    suspending_ = false;
    suspended_ = true;
    erasing_ = false;
    mode_ = Mode::Read;
    return;
  }
  if (mode_ == Mode::SectorWindow) {
    // the window closed: the sectors are erased, a second each
    erasing_ = true;
    mode_ = Mode::Busy;
    int n = 0;
    for (int s = 0; s < 8; ++s) {
      n += (sectors_ >> s) & 1;
    }
    countdown_ = static_cast<std::uint32_t>(n) * hz_;
    return;
  }
  if (erasing_) {
    for (std::uint32_t s = 0; s < 8; ++s) {
      if (((sectors_ >> s) & 1) == 0) {
        continue;
      }
      const auto from = array_.begin() + static_cast<std::ptrdiff_t>(s * kSectorSize);
      if (std::any_of(from, from + kSectorSize, [](std::uint8_t b) { return b != 0xFF; })) {
        std::fill(from, from + kSectorSize, std::uint8_t{0xFF});
        for (std::uint32_t p = 0; p < kSectorSize; p += 0x2000) {
          set_page_written(s * kSectorSize + p);
        }
      }
    }
    erasing_ = false;
    sectors_ = 0;
    mode_ = Mode::Read;
    return;
  }
  mode_ = failed_ ? Mode::Failed : Mode::Read;
}

void Am29f040::sync_state(emu::StateArchive& ar, const std::string& name) {
  ar.section(name, 2, [&] {
    ar.sync("mode", mode_);
    ar.sync("after_unlock", after_unlock_);
    ar.sync("countdown", countdown_);
    ar.sync("erasing", erasing_);
    ar.sync("program_value", program_value_);
    ar.sync("program_address", program_address_);
    ar.sync("failed", failed_);
    ar.sync("sectors", sectors_);
    ar.sync("toggle", toggle_);
    ar.sync_array("written", std::span(written_));
    if (!ar.is_reading() || ar.section_version() >= 2) {
      ar.sync("suspending", suspending_);
      ar.sync("suspended", suspended_);
      ar.sync("erase_left", erase_left_);
      ar.sync("dq2", dq2_);
    } else {
      suspending_ = suspended_ = dq2_ = false;
      erase_left_ = 0;
    }
    // the pages written since the image went in; the rest are the image's
    for (std::size_t page = 0; page < written_.size(); ++page) {
      const auto at = static_cast<std::ptrdiff_t>(page * 0x2000);
      if (written_[page]) {
        ar.sync_array("page", std::span(array_.data() + at, 0x2000));
      } else if (ar.is_reading()) {
        std::copy(loaded_.begin() + at, loaded_.begin() + at + 0x2000, array_.begin() + at);
      }
    }
  });
}

} // namespace vitrine::devices
