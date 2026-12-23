// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/iga.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::int64_t kColorLine = 912 * kDotTicks;
constexpr std::int64_t kMonochromeLine = 882 * kMonochromeDotTicks;
constexpr std::uint32_t kMonochromeMemory = 0xB0000;
constexpr std::uint32_t kColorMemory = 0xB8000;
constexpr std::uint8_t kOpenBus = 0xFF;
constexpr int kReadsToOpen = 2;
constexpr int kEmulate = 0x40; // of 3DBh
constexpr int kEgaSwitch = 0x80;

devices::EgaVga::Config ega_config(Iga::Monitor monitor) {
  devices::EgaVga::Config config;
  config.kind = devices::EgaVga::Kind::kEga;
  config.monitor = monitor == Iga::Monitor::kEnhanced ? devices::EgaVga::EgaMonitor::kEnhanced
                   : monitor == Iga::Monitor::kColor  ? devices::EgaVga::EgaMonitor::kColor
                                                      : devices::EgaVga::EgaMonitor::kMonochrome;
  config.dot_ticks.fill(kDotTicks);
  config.dot_ticks[1] = kMonochromeDotTicks;
  return config;
}

// The ROM's characters, set out as in the character generator of IBM's adapters: the monochrome one's first eight
// lines, its other six, and the CGA's.
std::vector<std::uint8_t> character_generator(std::span<const std::uint8_t> rom) {
  constexpr std::size_t kSmall = 0x2600; // of eight lines
  constexpr std::size_t kTall = 0x2E00;  // of fourteen
  constexpr std::size_t kTallRows = 14;
  constexpr std::size_t kSmallRows = 8;
  constexpr std::size_t kLowerHalf = 0x800;
  constexpr std::size_t kColorHalf = 0x1800;
  constexpr std::size_t kCharacters = 256;
  std::vector<std::uint8_t> result(0x2000);
  if (rom.size() < kTall + kCharacters * kTallRows) {
    return result;
  }
  for (std::size_t character = 0; character < kCharacters; ++character) {
    for (std::size_t row = 0; row < kTallRows; ++row) {
      const std::size_t half = row < kSmallRows ? 0 : kLowerHalf;
      result[half + character * kSmallRows + row % kSmallRows] = rom[kTall + character * kTallRows + row];
    }
    for (std::size_t row = 0; row < kSmallRows; ++row) {
      result[kColorHalf + character * kSmallRows + row] = rom[kSmall + character * kSmallRows + row];
    }
  }
  return result;
}

} // namespace

Iga::Iga(Monitor monitor, bool emulating, std::span<const std::uint8_t> rom)
    : monitor_(monitor), emulating_(emulating), ega_(ega_config(monitor)) {
  const std::vector<std::uint8_t> characters = character_generator(rom);
  if (monitor == Monitor::kMonochrome) {
    monochrome_.emplace(true, characters);
  } else {
    color_.emplace(Cga::Output::kRgb, characters);
    color_->set_no_snow();
  }
}

void Iga::reset(std::int64_t time) {
  now_ = time;
  ega_.reset(time);
  if (color_) {
    color_->reset();
  } else {
    monochrome_->reset();
  }
  opening_ = 0;
  old_ = false;
  next_event_ = time;
}

void Iga::clear_memory() {
  ega_.clear_memory();
  std::ranges::fill(color_ ? color_->memory() : monochrome_->memory(), std::uint8_t{0});
}

void Iga::set_phosphor(Mda::Phosphor phosphor) {
  if (monochrome_) {
    monochrome_->set_phosphor(phosphor);
  }
}

void Iga::run_to(std::int64_t time) {
  now_ = time;
  if (!old_) {
    ega_.run_to(time);
    next_event_ = std::max(ega_.next_event(), time + 1);
  } else if (color_) {
    color_->run_to(time);
    next_event_ = time + kColorLine;
  } else {
    monochrome_->run_to(time);
    next_event_ = time + kMonochromeLine;
  }
}

// The two are in the same time: the one that has been idle catches up, its picture unseen.
void Iga::set_old(bool old) {
  if (old != old_) {
    old_ = old;
    run_to(now_);
  }
}

std::uint8_t Iga::read_port(int port) {
  if (port == 0x3D8 || port == 0x3B8) {
    opening_ = std::min(opening_ + 1, kReadsToOpen);
    return kOpenBus;
  }
  opening_ = 0;
  if (port == 0x3DF) {
    return static_cast<std::uint8_t>(emulating_ ? kOpenBus & ~kEgaSwitch : kOpenBus);
  }
  if (!old_) {
    return ega_.read_port(port);
  }
  if (color_) {
    return port >= 0x3D0 ? color_->read_port(port & 15) : kOpenBus;
  }
  return port < 0x3C0 ? monochrome_->read_port(port & 15) : kOpenBus;
}

void Iga::write_port(int port, std::uint8_t value) {
  const bool open = opening_ == kReadsToOpen;
  opening_ = 0;
  if (open && (port == 0x3DB || port == 0x3BB)) {
    set_old((value & kEmulate) != 0);
    return;
  }
  if (!old_) {
    ega_.write_port(port, value);
    next_event_ = std::max(ega_.next_event(), now_ + 1);
  } else if (color_ && port >= 0x3D0) {
    color_->write_port(port & 15, value);
  } else if (monochrome_ && port < 0x3C0) {
    monochrome_->write_port(port & 15, value);
  }
}

std::uint8_t Iga::read_memory(std::uint32_t address, std::int64_t time) {
  if (old_) {
    return peek_memory(address);
  }
  if (!ega_.answers(address)) {
    return kOpenBus;
  }
  ega_.run_to(time);
  return ega_.read_memory(address);
}

void Iga::write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  if (!old_) {
    if (ega_.answers(address)) {
      ega_.run_to(time);
      ega_.write_memory(address, value);
    }
  } else if (color_) {
    if (address >= kColorMemory) {
      color_->write_memory(address, value, time);
    }
  } else if (address >= kMonochromeMemory && monochrome_->answers(address)) {
    monochrome_->write_memory(address, value, time);
  }
}

std::uint8_t Iga::peek_memory(std::uint32_t address) const {
  if (!old_) {
    return ega_.answers(address) ? ega_.peek_memory(address) : kOpenBus;
  }
  if (color_) {
    return address >= kColorMemory ? color_->peek_memory(address) : kOpenBus;
  }
  return address >= kMonochromeMemory && monochrome_->answers(address) ? monochrome_->read_memory(address) : kOpenBus;
}

std::uint32_t Iga::fields() const { return ega_.fields() + (color_ ? color_->fields() : monochrome_->fields()); }

emu::VideoView Iga::video() const {
  if (!old_) {
    return ega_.video();
  }
  return color_ ? color_->video() : monochrome_->video();
}

// Of the mode that the machine starts in.
Rational Iga::refresh_rate() const {
  if (monitor_ == Monitor::kMonochrome) {
    return {16'257'000, 882 * 370};
  }
  if (monitor_ == Monitor::kEnhanced && !emulating_) {
    return {16'257'000, 744 * 366};
  }
  return {157'500'000, 11 * 912 * 262};
}

void Iga::sync_state(emu::StateArchive& archive) {
  archive.section("iga", 1, [&] {
    archive.sync("now", now_);
    archive.sync("next_event", next_event_);
    archive.sync("opening", opening_);
    archive.sync("old", old_);
    ega_.sync_state(archive);
    if (color_) {
      color_->sync_state(archive);
    } else {
      monochrome_->sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::ibmpc
