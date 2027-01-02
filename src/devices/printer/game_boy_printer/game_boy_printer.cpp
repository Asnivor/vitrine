// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/printer/game_boy_printer/game_boy_printer.h"

#include <algorithm>

namespace vitrine::devices {

namespace {
constexpr std::uint16_t kMagic = 0x8833;
constexpr std::uint8_t kHere = 0x81;
constexpr int kStripRows = 16;
constexpr std::size_t kStripBytes = 0x280;
constexpr std::size_t kTileBytes = 16;
constexpr int kTilesAcross = GameBoyPrinter::kWidth / 8;
} // namespace

GameBoyPrinter::GameBoyPrinter(std::int64_t clocks_per_second)
    : packet_gap_(clocks_per_second / 10), strip_time_(clocks_per_second / 2), tear_time_(clocks_per_second * 10),
      paper_(kRowBytes * kMostRows) {
  picture_.reserve(std::size_t{kWidth} * kMostRows);
}

void GameBoyPrinter::power_on() {
  part_ = Part::Magic;
  shift_ = 0;
  bits_ = out_ = status_ = 0;
  complete_ = false;
  used_ = 0;
  quiet_ = busy_ = 0;
  tear_off();
}

void GameBoyPrinter::run(std::int64_t clocks) {
  quiet_ += clocks;
  if (quiet_ >= packet_gap_ && part_ != Part::Magic) {
    part_ = Part::Magic;
    shift_ = 0;
    out_ = 0;
  }
  if (busy_ > 0) {
    busy_ -= clocks;
    if (busy_ <= 0) {
      busy_ = 0;
      if ((how_[1] & 0x0F) != 0) {
        tear_off();
      }
      if (--how_[0] != 0) { // another copy
        put_rows();
      } else {
        status_ = static_cast<std::uint8_t>((status_ & ~unsigned{kPrinting}) | kFull);
        used_ = 0;
      }
    }
  } else if (rows_ != 0 && quiet_ >= tear_time_) {
    tear_off();
  }
}

bool GameBoyPrinter::exchange(bool in) {
  quiet_ = 0;
  const bool answer = (out_ & 0x80) != 0;
  out_ = static_cast<std::uint8_t>(out_ << 1);
  shift_ = static_cast<std::uint16_t>(shift_ << 1 | (in ? 1 : 0));
  if (part_ == Part::Magic) {
    if (shift_ == kMagic) { // wherever it begins
      part_ = Part::Command;
      bits_ = 0;
      sum_ = 0;
    }
  } else if (++bits_ == 8) {
    bits_ = 0;
    take(static_cast<std::uint8_t>(shift_ & 0xFF));
  }
  return answer;
}

void GameBoyPrinter::take(std::uint8_t value) {
  if (part_ < Part::SumLow) {
    sum_ = static_cast<std::uint16_t>(sum_ + value);
  }
  switch (part_) {
  case Part::Magic:
    break;
  case Part::Command:
    command_ = value;
    part_ = Part::Packing;
    break;
  case Part::Packing:
    packed_ = (value & 1) != 0;
    part_ = Part::LengthLow;
    break;
  case Part::LengthLow:
    length_ = value;
    part_ = Part::LengthHigh;
    break;
  case Part::LengthHigh:
    length_ = static_cast<std::uint16_t>(length_ | value << 8);
    run_ = 0;
    how_count_ = 0;
    complete_ = command_ == 4 ? length_ == 0 : complete_;
    part_ = length_ != 0 ? Part::Data : Part::SumLow;
    break;
  case Part::Data:
    take_data(value);
    if (--length_ == 0) {
      part_ = Part::SumLow;
    }
    break;
  case Part::SumLow:
    sent_sum_ = value;
    part_ = Part::SumHigh;
    break;
  case Part::SumHigh:
    sent_sum_ = static_cast<std::uint16_t>(sent_sum_ | value << 8);
    status_ = static_cast<std::uint8_t>((status_ & ~unsigned{kBadSum}) | (sent_sum_ != sum_ ? kBadSum : 0U));
    out_ = kHere;
    part_ = Part::Here;
    break;
  case Part::Here:
    out_ = status_;
    part_ = Part::Status;
    break;
  case Part::Status:
    part_ = Part::Magic;
    shift_ = 0;
    if ((status_ & kBadSum) == 0) {
      obey();
    }
    break;
  }
}

// Packed: a count, less one, and so many bytes; or 80h and a count, less two, and the byte that comes so often.
void GameBoyPrinter::take_data(std::uint8_t value) {
  if (!packed_) {
    store(value);
  } else if (run_ == 0) {
    repeats_ = (value & 0x80) != 0;
    run_ = static_cast<std::uint8_t>((value & 0x7F) + (repeats_ ? 2 : 1));
  } else if (repeats_) {
    for (; run_ > 0; --run_) {
      store(value);
    }
  } else {
    store(value);
    --run_;
  }
}

void GameBoyPrinter::store(std::uint8_t value) {
  if (command_ == 4) {
    if (used_ < kMemory) {
      memory_[used_++] = value;
    }
  } else if (how_count_ < how_.size()) {
    how_[how_count_++] = value;
  }
}

void GameBoyPrinter::obey() {
  switch (command_) {
  case 1:
    status_ = 0;
    used_ = 0;
    busy_ = 0;
    complete_ = false;
    break;
  case 2:
    print();
    break;
  case 4:
    if (used_ != 0) {
      status_ |= kReady;
    }
    break;
  case 8:
    busy_ = 0;
    status_ = static_cast<std::uint8_t>(status_ & ~unsigned{kPrinting});
    break;
  default:
    break;
  }
}

void GameBoyPrinter::print() {
  if (how_[0] == 0 || used_ == 0) { // only a feed
    if (how_[1] != 0) {
      tear_off();
    }
    return;
  }
  if (!complete_) {
    return;
  }
  if (how_[1] >> 4 != 0) {
    tear_off();
  }
  status_ = static_cast<std::uint8_t>((status_ & ~unsigned{kReady}) | kPrinting | kFull);
  complete_ = false;
  put_rows();
}

void GameBoyPrinter::put_rows() {
  const int strips = static_cast<int>(used_ / kStripBytes);
  const int rows = strips * kStripRows;
  busy_ = std::max(strips, 1) * strip_time_;
  for (int row = 0; row < rows; ++row) {
    if (rows_ == kMostRows) {
      tear_off();
    }
    const auto line = paper_.begin() + static_cast<std::ptrdiff_t>(rows_++ * kRowBytes);
    for (int tile = 0; tile < kTilesAcross; ++tile) {
      const std::size_t at = static_cast<std::size_t>(row / 8 * kTilesAcross + tile) * kTileBytes +
                             static_cast<std::size_t>(row % 8) * 2;
      unsigned dots = 0;
      for (int dot = 0; dot < 8; ++dot) {
        const unsigned value = (memory_[at] >> (7 - dot) & 1U) | (memory_[at + 1] >> (7 - dot) & 1U) << 1;
        dots = dots << 2 | (how_[2] >> 2 * value & 3U);
      }
      line[tile * 2] = static_cast<std::uint8_t>(dots >> 8);
      line[tile * 2 + 1] = static_cast<std::uint8_t>(dots & 0xFF);
    }
  }
}

void GameBoyPrinter::tear_off() {
  if (rows_ == 0) {
    return;
  }
  picture_.clear();
  for (std::size_t at = 0; at < static_cast<std::size_t>(rows_) * kRowBytes; ++at) {
    for (int shift = 6; shift >= 0; shift -= 2) {
      picture_.push_back(paper_[at] >> shift & 3);
    }
  }
  rows_ = 0;
}

void GameBoyPrinter::sync_state(emu::StateArchive& archive) {
  archive.section("game_boy_printer", 1, [&] {
    archive.sync("part", part_);
    archive.sync("shift", shift_);
    archive.sync("bits", bits_);
    archive.sync("out", out_);
    archive.sync("command", command_);
    archive.sync("packed", packed_);
    archive.sync("length", length_);
    archive.sync("sum", sum_);
    archive.sync("sent_sum", sent_sum_);
    archive.sync("run", run_);
    archive.sync("repeats", repeats_);
    archive.sync_array("how", std::span(how_));
    archive.sync("how_count", how_count_);
    archive.sync("status", status_);
    archive.sync("complete", complete_);
    archive.sync("used", used_);
    archive.sync_array("memory", std::span(memory_));
    archive.sync("quiet", quiet_);
    archive.sync("busy", busy_);
    archive.sync("rows", rows_);
    rows_ = std::clamp(rows_, 0, kMostRows);
    archive.sync_array("paper", std::span(paper_).first(static_cast<std::size_t>(rows_) * kRowBytes));
  });
}

} // namespace vitrine::devices
