// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Nintendo's Game Boy Printer on the link cable (README.md): packets of tiles go in, and it burns them into a strip of
// paper 160 dots wide. What lies between two feeds of the paper is one picture.
class GameBoyPrinter {
public:
  static constexpr int kWidth = 160;
  static constexpr int kMostRows = 2000; // of a picture: ten fillings of its memory

  explicit GameBoyPrinter(std::int64_t clocks_per_second);

  void power_on();
  // One clock of the cable: a bit comes in and one goes out.
  bool exchange(bool in);
  // The time goes on.
  void run(std::int64_t clocks);

  // The picture that has been finished since begin_frame, its dots from 0 (paper) to 3 (black); none: no rows.
  [[nodiscard]] std::span<const std::uint8_t> picture() const { return picture_; }
  void begin_frame() { picture_.clear(); }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Part : std::uint8_t { Magic, Command, Packing, LengthLow, LengthHigh, Data, SumLow, SumHigh, Here, Status };
  enum Status : std::uint8_t { kBadSum = 0x01, kPrinting = 0x02, kFull = 0x04, kReady = 0x08 };

  void take(std::uint8_t value);
  void take_data(std::uint8_t value);
  void store(std::uint8_t value);
  void obey();
  void print();
  void put_rows();
  void tear_off();

  static constexpr std::size_t kMemory = 0x2000;
  static constexpr std::size_t kRowBytes = kWidth / 4;

  std::int64_t packet_gap_; // after this without a clock it waits for a new packet
  std::int64_t strip_time_; // for sixteen rows
  std::int64_t tear_time_;  // after this an unfinished picture is taken off

  Part part_ = Part::Magic;
  std::uint16_t shift_ = 0;
  std::uint8_t bits_ = 0;
  std::uint8_t out_ = 0;
  std::uint8_t command_ = 0;
  bool packed_ = false;
  std::uint16_t length_ = 0;
  std::uint16_t sum_ = 0;
  std::uint16_t sent_sum_ = 0;
  std::uint8_t run_ = 0; // of packed data: how many bytes this is for
  bool repeats_ = false;
  std::array<std::uint8_t, 4> how_{}; // to print: sheets, feeds, colours, heat
  std::uint8_t how_count_ = 0;
  std::uint8_t status_ = 0;
  bool complete_ = false; // an empty packet came after the picture's
  std::uint16_t used_ = 0;
  std::array<std::uint8_t, kMemory> memory_{};
  std::int64_t quiet_ = 0;
  std::int64_t busy_ = 0;
  std::int32_t rows_ = 0; // on the paper that hangs out, two bits a dot
  std::vector<std::uint8_t> paper_;

  std::vector<std::uint8_t> picture_; // output only
};

} // namespace vitrine::devices
