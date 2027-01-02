// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/hti/hti_tape.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using devices::HtiTape;
using Bytes = std::vector<std::uint8_t>;

unsigned sum(std::span<const std::uint8_t> d) {
  unsigned s = 0;
  for (std::size_t i = 0; i < d.size(); ++i) {
    s += (i & 1) == 0 ? unsigned{d[i]} << 8 : d[i];
  }
  return s & 0xFFFF;
}
void put_pair(Bytes& out, unsigned value) {
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value));
}

// A tape as the HP-85's ROM writes one, a record after another with a gap before each.
class TapeWriter {
public:
  explicit TapeWriter(HtiTape& tape) : tape_(tape) {}

  void other_track() {
    track_ = 1;
    at_ = kStart;
  }
  // `zeros` come before the 1 that the bytes follow.
  void record(unsigned file, unsigned number, const Bytes& data, unsigned zeros = 15, bool right = true) {
    constexpr std::size_t kFull = 256;
    Bytes all;
    put_pair(all, (number == 0 ? 0xB800u : 0x3800u) | file);
    put_pair(all, 0x1000u | number);
    put_pair(all, 0xFF00u | (data.size() == kFull ? 0xFFu : static_cast<unsigned>(data.size() - 2)));
    put_pair(all, sum(all));
    all.insert(all.end(), data.begin(), data.end());
    put_pair(all, sum(data) + (right ? 0 : 1));
    std::vector<bool> bits(zeros, false);
    bits.push_back(true);
    for (const std::uint8_t byte : all) {
      for (int n = 7; n >= 0; --n) {
        bits.push_back((byte >> n & 1) != 0);
      }
    }
    for (std::size_t n = 0; n < bits.size(); n += 16) {
      unsigned word = 0;
      for (std::size_t b = n; b < n + 16; ++b) {
        word = word << 1 | (b >= bits.size() || bits[b] ? 1 : 0);
      }
      at_ = put(static_cast<HtiTape::Word>(word));
    }
    at_ += HtiTape::kInch;
  }

private:
  static constexpr HtiTape::Position kStart = 74 * HtiTape::kInch;

  HtiTape::Position put(HtiTape::Word word) {
    tape_.write_word(track_, at_, word, false);
    return at_ + HtiTape::word_length(word);
  }

  HtiTape& tape_;
  unsigned track_ = 0;
  HtiTape::Position at_ = kStart;
};

void entry(Bytes& directory, std::size_t n, std::string_view name, std::uint8_t type, unsigned records, unsigned size) {
  const auto at = directory.begin() + static_cast<std::ptrdiff_t>(n * 12);
  std::fill_n(at, 6, std::uint8_t{' '});
  std::ranges::copy(name, at);
  const Bytes rest = {static_cast<std::uint8_t>(n + 1),   type,
                      static_cast<std::uint8_t>(records), static_cast<std::uint8_t>(records >> 8),
                      static_cast<std::uint8_t>(size),    static_cast<std::uint8_t>(size >> 8)};
  std::ranges::copy(rest, at + 6);
}

} // namespace

TEST_CASE("Media: an HP-85's tape lists its files, over both tracks", "[media][tape][hti]") {
  Bytes directory(256, 0);
  entry(directory, 0, "Autost", 0x20, 2, 256);
  entry(directory, 1, "GONE", 0x40, 1, 256);
  entry(directory, 2, "NUMB", 0x10, 2, 64);
  entry(directory, 3, "", 0x80, 0, 0);
  const Bytes none(256, 0), first(256, 0x41), last(77, 0x42), old(256, 0x43), data(256, 0x44);

  HtiTape tape;
  TapeWriter writer(tape);
  const bool first_directory_is_right = GENERATE(true, false);
  writer.record(0, 0, directory, 17, first_directory_is_right);
  writer.record(0, 1, none);
  writer.record(0, 2, directory);
  writer.record(0, 3, none);
  writer.record(1, 0, first, 21);
  writer.record(1, 1, last);
  writer.record(2, 0, old);
  writer.record(3, 0, data);
  writer.other_track();
  writer.record(3, 1, data, 15, false);
  writer.record(1, 0, old); // what an earlier file left

  const auto medium = media::open_medium(tape.write(), "tape.hti");
  REQUIRE(medium.volumes.size() == 1);
  const auto& files = *medium.volumes[0].files;
  CHECK(files.name() == "HP-85 tape");
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "Autost");
  CHECK(list[0].kind == "HP-80 BASIC");
  const auto program = files.read(list[0]);
  CHECK(program.whole());
  REQUIRE(program.bytes.size() == 256 + 77);
  CHECK(program.bytes[255] == 0x41);
  CHECK(program.bytes[256] == 0x42);

  CHECK(list[1].kind == "HP-80 data, records of 64");
  const auto numbers = files.read(list[1]);
  CHECK(numbers.bytes.size() == 512);
  CHECK_FALSE(numbers.whole()); // its second record's sum is wrong
  REQUIRE(numbers.bad.size() == 1);
  CHECK(numbers.bad[0].offset == 256);
}

TEST_CASE("Media: an empty HP-85 tape has no files", "[media][tape][hti]") {
  CHECK(media::open_medium(HtiTape().write(), "tape.hti").volumes.empty());
}
