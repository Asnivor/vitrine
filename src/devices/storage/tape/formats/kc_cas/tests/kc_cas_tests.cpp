// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/kc_cas/kc_cas_format.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> blob(std::size_t size, std::uint8_t first) {
  std::vector<std::uint8_t> out(size);
  for (std::size_t i = 0; i < size; ++i) {
    out[i] = static_cast<std::uint8_t>(first + i);
  }
  return out;
}

} // namespace

TEST_CASE("KC cassette: raw KCC records carry counted ids and a computed checksum", "[kc_cas]") {
  // Two full records and a partial last one.
  const auto data = blob(128 * 2 + 30, 1);
  REQUIRE(is_kc_cas(data, "game.kcc"));
  const auto blocks = read_kc_cas(data, "game.kcc");
  REQUIRE(blocks.size() == 3);
  CHECK(blocks[0].data == std::vector<std::uint8_t>(data.begin(), data.begin() + 128));
  CHECK(blocks[2].data.front() == data[256]);
  CHECK(blocks[2].data.back() == 0);
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    CHECK_FALSE(blocks[i].periods.empty());
    CHECK(blocks[i].periods.size() == blocks[i].levels.size());
  }
  // The record ids are 1, 2 and the last 0xFF (the id byte is sent right after the separator).
  // Count the bit periods of a record's id byte: each bit is two periods (high then low). The first
  // block starts with the second of silence (one period), the 8000 pilot cycles, the 200-cycle block
  // pilot and the separator.
  auto bit_periods = [&](const TapeBlock& block, int bit) {
    // Only the first block carries the second of silence and the 8000 pilot cycles before its
    // 200-cycle block pilot and separator.
    const int pilot_periods = (&block == &blocks[0] ? 1 + 8000 * 2 : 0) + 200 * 2 + 2;
    const auto at = static_cast<std::size_t>(pilot_periods + bit * 2); // id byte bit `bit`
    return block.periods[at] + block.periods[at + 1];
  };
  // A 1 bit is a 3412-tstate full cycle, a 0 bit 1826 T-states.
  CHECK(bit_periods(blocks[0], 0) > 2500); // id 1: bit 0 set
  CHECK(bit_periods(blocks[0], 1) < 2500); // bit 1 clear
  CHECK(bit_periods(blocks[2], 0) > 2500); // 0xFF: every bit set
  CHECK(bit_periods(blocks[2], 7) > 2500);
}

TEST_CASE("KC cassette: TAP, TP2, KCM and SSS layouts are recognised", "[kc_cas]") {
  const auto payload = blob(128, 0x20);
  // TAP: 16-byte header ("KC-TAPE by AF" from byte 1), then id + data.
  std::vector<std::uint8_t> tap(16, 0);
  tap[0] = 0xC3;
  const char* sig = "KC-TAPE by AF";
  for (int i = 0; sig[i] != 0; ++i) {
    tap[static_cast<std::size_t>(1 + i)] = static_cast<std::uint8_t>(sig[i]);
  }
  tap.push_back(0x00);
  tap.insert(tap.end(), payload.begin(), payload.end());
  REQUIRE(is_kc_cas(tap, "game.tap"));
  auto blocks = read_kc_cas(tap, "game.tap");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == payload);

  // TP2: "KC85" header, then id, data and a stored checksum byte.
  std::vector<std::uint8_t> tp2(16, 0);
  tp2[0] = 'K';
  tp2[1] = 'C';
  tp2[2] = '8';
  tp2[3] = '5';
  tp2.push_back(0x02);
  tp2.insert(tp2.end(), payload.begin(), payload.end());
  tp2.push_back(0x5A);
  blocks = read_kc_cas(tp2, "game.tp2");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == payload);
  // Its id byte is 2: bit 1 set, bit 0 clear.
  const int pilot = 1 + 8000 * 2 + 200 * 2 + 2;
  CHECK(blocks[0].periods[static_cast<std::size_t>(pilot + 2)] +
            blocks[0].periods[static_cast<std::size_t>(pilot + 3)] >
        2500);
  CHECK(blocks[0].periods[static_cast<std::size_t>(pilot)] + blocks[0].periods[static_cast<std::size_t>(pilot + 1)] <
        2500);

  // KCM: no header, starts with the id byte 0x01.
  std::vector<std::uint8_t> kcm{0x01};
  kcm.insert(kcm.end(), payload.begin(), payload.end());
  kcm.push_back(0x00);
  blocks = read_kc_cas(kcm, "game.kcm");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == payload);

  // SSS: the rebuilt 11-byte header shifts the data; the first KCC record starts with it.
  const auto sss = blob(200, 0x10);
  blocks = read_kc_cas(sss, "game.sss");
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].data[0] == 0xD3);
  CHECK(blocks[0].data[3] == 'A');
  CHECK(blocks[0].data[11] == sss[0]);

  const std::array<std::uint8_t, 2> unknown{0x00, 0x01};
  CHECK_FALSE(is_kc_cas(unknown, "game.tap"));
  CHECK_THROWS_AS(read_kc_cas({}, "game.kcc"), TapeFormatError);
}

TEST_CASE("KC cassette images in the Z 9001's flavour", "[kc_cas]") {
  const auto length = [](const TapeBlock& block) {
    std::int64_t sum = 0;
    for (const int period : block.periods) {
      sum += period;
    }
    return sum;
  };
  const auto id_of = [](const TapeBlock& block) {
    for (const auto& [kind, text] : block.info) {
      if (kind == TapeInfo::BlockId) {
        return text;
      }
    }
    return std::string{};
  };
  const auto program = blob(384, 0x01);
  const auto blocks = read_kc_cas(program, "game.kcc", KcCasFlavour::z9001());
  REQUIRE(blocks.size() == 3);
  CHECK(id_of(blocks[0]) == "0");
  CHECK(id_of(blocks[1]) == "1");
  CHECK(id_of(blocks[2]) == "255");
  // 160 leader cycles, a separator, and 130 bytes of eight bits with a separator each: between all 0s and all 1s
  constexpr std::int64_t kFixed = 160 * 2 * 1458 + 2 * 2917 + 130 * 2 * 2917;
  CHECK(length(blocks[1]) > kFixed + 130 * 16 * 729);
  CHECK(length(blocks[1]) < kFixed + 130 * 16 * 1458);

  auto basic = blob(384, 0x01);
  basic[0] = basic[1] = basic[2] = 0xD3;
  CHECK(id_of(read_kc_cas(basic, "game.kcc", KcCasFlavour::z9001())[0]) == "1");

  // the plug-in's header becomes the machine's own
  std::vector<std::uint8_t> com(128 + 200, 0x20);
  const std::array<std::uint8_t, 17> head{0xCD, 0x20, 'B', ':', 0x00, 0x03, ' ', 'E', ':', 0xC7, 0x03, ' ', 'S', ':', 0x10, 0x03, ' '};
  std::copy(head.begin(), head.end(), com.begin());
  const std::string command = "\x7F\x7FGAME    ";
  std::copy(command.begin(), command.end(), com.begin() + 128);
  REQUIRE(is_kc_cas(com, "game.com"));
  const auto made = read_kc_cas(com, "game.com", KcCasFlavour::z9001());
  REQUIRE(made.size() == 3);
  const auto& header = made[0].data;
  CHECK(std::string(header.begin(), header.begin() + 4) == "GAME");
  CHECK(std::string(header.begin() + 8, header.begin() + 11) == "COM");
  CHECK((header[17] == 0x00 && header[18] == 0x03 && header[19] == 0xC7 && header[21] == 0x10));
  CHECK(made[1].data[0] == 0x7F);
}

TEST_CASE("KC cassette TAP joins a second file after the 0xFF record", "[kc_cas]") {
  std::vector<std::uint8_t> tap(16, 0);
  const char* signature = "KC-TAPE by AF";
  for (std::size_t i = 0; signature[i] != 0; ++i) {
    tap[1 + i] = static_cast<std::uint8_t>(signature[i]);
  }
  tap.push_back(0xFF);
  tap.insert(tap.end(), 128, 0x20);
  tap.insert(tap.end(), 16, 0);
  tap[145] = 0xC3; // The next file's header begins with C3.
  tap.push_back(0x01);
  tap.insert(tap.end(), 128, 0x40);

  const auto blocks = read_kc_cas(tap, "two.tap");
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].data.front() == 0x20);
  CHECK(blocks[1].data.front() == 0x40);
  for (const auto& [kind, text] : blocks[0].info) {
    if (kind == TapeInfo::BlockId) {
      CHECK(text == "255");
    }
  }
  for (const auto& [kind, text] : blocks[1].info) {
    if (kind == TapeInfo::BlockId) {
      CHECK(text == "1");
    }
  }
}

TEST_CASE("KC cassette raw KCC partial records pad with zeros and end at 0xFF", "[kc_cas]") {
  const auto data = blob(30, 0x10);
  const auto blocks = read_kc_cas(data, "partial.kcc");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data.size() == 128);
  CHECK(blocks[0].data.front() == 0x10);
  CHECK(blocks[0].data.back() == 0);
  for (const auto& [kind, text] : blocks[0].info) {
    if (kind == TapeInfo::BlockId) {
      CHECK(text == "255");
    }
  }
  const auto contents = kc_cas_contents(data, "partial.kcc");
  REQUIRE(contents.size() == 128);
  CHECK(contents.front() == 0x10);
  CHECK(contents.back() == 0);
}

TEST_CASE("KC cassette TP2 uses its stored checksum without changing the 128-byte payload", "[kc_cas]") {
  std::vector<std::uint8_t> tp2(16, 0);
  tp2[0] = 'K';
  tp2[1] = 'C';
  tp2[2] = '8';
  tp2[3] = '5';
  tp2.push_back(0x03);
  tp2.insert(tp2.end(), 128, 0x33);
  // 128 copies of 0x33 sum to 0x80; the stored 0xA5 differs.
  tp2.push_back(0xA5);

  const auto blocks = read_kc_cas(tp2, "stored.tp2");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data.size() == 128);
  CHECK(blocks[0].data.front() == 0x33);
  CHECK(blocks[0].data.back() == 0x33);
  for (const auto& [kind, text] : blocks[0].info) {
    if (kind == TapeInfo::BlockId) {
      CHECK(text == "3");
    }
  }
}

TEST_CASE("KC cassette malformed TAP headers are rejected", "[kc_cas]") {
  std::vector<std::uint8_t> tap(16, 0);
  CHECK_FALSE(is_kc_cas(tap, "empty.tap"));
  CHECK_THROWS_AS(read_kc_cas(tap, "empty.tap"), TapeFormatError);
}

class KcTapeHost final : public TapeHost {
public:
  std::int64_t total_cycles() const override { return cycles; }

  std::int64_t cycles = 0;
};

TEST_CASE("KC cassette tape playback state restores a deck into a second object", "[kc_cas]") {
  const auto data = blob(256, 0x01);
  auto blocks = read_kc_cas(data, "game.kcc");
  REQUIRE(blocks.size() == 2);

  KcTapeHost first_host;
  KcTapeHost second_host;
  TapeDeck first(first_host, 1.0);
  TapeDeck second(second_host, 1.0);
  first.load(read_kc_cas(data, "game.kcc"));
  second.load(read_kc_cas(data, "game.kcc"));
  first.play();
  first_host.cycles += 5000;
  first.ear_bit(first_host.cycles);

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    first.sync_state(archive);
  }
  second_host.cycles = first_host.cycles;
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    second.sync_state(archive);
  }

  first_host.cycles += 5000;
  second_host.cycles += 5000;
  const bool first_level = first.ear_bit(first_host.cycles);
  const bool second_level = second.ear_bit(second_host.cycles);
  CHECK(first_level == second_level);
  CHECK(first.position() == second.position());
  CHECK(first.current_block() == second.current_block());
  CHECK(first.playing() == second.playing());
}

TEST_CASE("KC cassette raw KCC is safe for every cut prefix", "[kc_cas][damage]") {
  const auto data = blob(300, 0x10);
  for (std::size_t length = 0; length <= data.size(); ++length) {
    std::vector<std::uint8_t> prefix(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(length));
    if (length == 0) {
      CHECK_FALSE(is_kc_cas(prefix, "game.kcc"));
      CHECK_THROWS_AS(read_kc_cas(prefix, "game.kcc"), TapeFormatError);
    } else {
      CHECK(is_kc_cas(prefix, "game.kcc"));
      CHECK_NOTHROW(read_kc_cas(prefix, "game.kcc"));
    }
  }
}

TEST_CASE("KC cassette every FF byte and every zero byte remain usable", "[kc_cas][damage]") {
  CHECK_THROWS_AS(read_kc_cas({}, "game.kcc"), TapeFormatError);

  const std::vector<std::uint8_t> ff(300, 0xFF);
  REQUIRE(is_kc_cas(ff, "game.kcc"));
  const auto ff_blocks = read_kc_cas(ff, "game.kcc");
  REQUIRE(ff_blocks.size() == 3);
  CHECK(ff_blocks[0].data.front() == 0xFF);
  CHECK(ff_blocks[2].data.back() == 0);

  const std::vector<std::uint8_t> zeroes(300, 0);
  REQUIRE(is_kc_cas(zeroes, "game.kcc"));
  const auto zero_blocks = read_kc_cas(zeroes, "game.kcc");
  REQUIRE(zero_blocks.size() == 3);
  CHECK(zero_blocks[0].data.front() == 0);
  CHECK(zero_blocks[2].data.back() == 0);
}

TEST_CASE("KC cassette truncated TAP and TP2 headers throw only TapeFormatError", "[kc_cas][damage]") {
  for (std::size_t length = 0; length < 16; ++length) {
    std::vector<std::uint8_t> tap(length, 0);
    CHECK_THROWS_AS(read_kc_cas(tap, "game.tap"), TapeFormatError);
  }

  std::vector<std::uint8_t> tp2(16, 0);
  tp2[0] = 'K';
  tp2[1] = 'C';
  tp2[2] = '8';
  tp2[3] = '5';
  CHECK_THROWS_AS(read_kc_cas(tp2, "game.tp2"), TapeFormatError);
  CHECK_THROWS_AS(read_kc_cas(std::vector<std::uint8_t>(16, 0), "game.tap"), TapeFormatError);
}

TEST_CASE("KC cassette zero and negative flavour timings remain usable", "[kc_cas][damage]") {
  const std::vector<std::uint8_t> data(128, 0x55);
  KcCasFlavour zero{};
  zero.bit1_half = 0;
  zero.bit0_half = 0;
  zero.separator_half = 0;
  zero.first_leader = 0;
  zero.leader = 0;
  const auto zero_blocks = read_kc_cas(data, "game.kcc", zero);
  REQUIRE(zero_blocks.size() == 1);
  CHECK(zero_blocks[0].periods.size() == zero_blocks[0].levels.size());

  KcCasFlavour negative = zero;
  negative.bit1_half = -1;
  negative.bit0_half = -1;
  negative.separator_half = -1;
  negative.first_leader = -1;
  negative.leader = -1;
  CHECK_NOTHROW(read_kc_cas(data, "game.kcc", negative));
}
