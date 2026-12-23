// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/tape_formats.h"
#include "media/convert/convert.h"
#include "media/filesystems/tape/tape_signal.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

void word(Bytes& to, int v) {
  to.push_back(static_cast<std::uint8_t>(v));
  to.push_back(static_cast<std::uint8_t>(v >> 8));
}

// A block as the Spectrum's ROM saves it: its flag, its bytes and their check.
Bytes block(std::uint8_t flag, const Bytes& bytes) {
  Bytes b{flag};
  b.insert(b.end(), bytes.begin(), bytes.end());
  std::uint8_t check = 0;
  for (const auto v : b) {
    check ^= v;
  }
  b.push_back(check);
  return b;
}

Bytes numbers(int count) {
  Bytes b;
  for (int i = 0; i < count; ++i) {
    b.push_back(static_cast<std::uint8_t>(i * 37 + i / 256));
  }
  return b;
}

// SAVE "vitrine" CODE 32768,600
Bytes spectrum_tape() {
  Bytes header{3};
  for (const char c : std::string("vitrine   ")) {
    header.push_back(static_cast<std::uint8_t>(c));
  }
  word(header, 600);
  word(header, 32768);
  word(header, 32768);
  Bytes tape;
  for (const auto& b : {block(0, header), block(0xFF, numbers(600))}) {
    word(tape, static_cast<int>(b.size()));
    tape.insert(tape.end(), b.begin(), b.end());
  }
  return tape;
}

media::Conversion convert(const Bytes& image, const std::string& name, const char* to) {
  return media::convert(media::open_medium(image, name), *media::find_target(to));
}

void check_files(const Bytes& image, const std::string& name) {
  CAPTURE(name);
  const auto m = media::open_medium(image, name);
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "vitrine");
  CHECK(list[0].kind == "CODE 32768,600");
  const auto read = m.volumes[0].files->read(list[0]);
  CHECK(read.whole());
  CHECK(read.bytes == numbers(600));
}

} // namespace

TEST_CASE("Tapes: a Spectrum's goes to every format and back", "[media][tape-convert]") {
  const auto tap = spectrum_tape();
  for (const auto* to : {"tzx", "wav", "csw"}) {
    CAPTURE(to);
    const auto there = convert(tap, "a.tap", to);
    CHECK(there.losses.empty());
    check_files(there.image, std::string("a.") + to);
    const auto back = convert(there.image, std::string("a.") + to, "tap");
    CHECK(back.losses.empty());
    CHECK(back.image == tap);
  }
  // a recording as a TZX is the ROM's own blocks again, not a hundred thousand pulses
  const auto tzx = convert(convert(tap, "a.tap", "wav").image, "a.wav", "tzx");
  CHECK(tzx.losses.empty());
  CHECK(tzx.image.size() < tap.size() + 40);
  check_files(tzx.image, "a.tzx");
}

TEST_CASE("Tapes: a game's own loader keeps its speed in a TZX and has no place in a TAP", "[media][tape-convert]") {
  // a turbo block of a TZX: tone, sync, bits half as long as the ROM's, four seconds of silence
  auto tzx = convert(spectrum_tape(), "a.tap", "tzx").image;
  const auto fast = block(0x55, numbers(300));
  tzx.push_back(0x11);
  for (const int v : {1800, 500, 550, 440, 880, 2000}) {
    word(tzx, v);
  }
  tzx.push_back(8);
  word(tzx, 4000);
  word(tzx, static_cast<int>(fast.size()));
  tzx.push_back(0);
  tzx.insert(tzx.end(), fast.begin(), fast.end());

  const auto tap = convert(tzx, "a.tzx", "tap");
  CHECK(tap.image == spectrum_tape());
  REQUIRE(tap.losses.size() == 1);
  CHECK(tap.losses[0].find("302 bytes") != std::string::npos);

  const auto wav = convert(tzx, "a.tzx", "wav");
  CHECK(wav.losses.empty());
  const auto back = convert(wav.image, "a.wav", "tzx");
  CHECK(back.losses.empty());
  const auto blocks = devices::read_tzx(back.image);
  REQUIRE(blocks.size() >= 3);
  CHECK(blocks[2].type == devices::TapeBlockType::TurboSpeedData);
  CHECK(blocks[2].data == fast);
  CHECK(blocks[2].pause_ms >= 3900);
  CHECK(blocks[2].periods.front() > 1780);
  CHECK(blocks[2].periods.front() < 1820);
}

TEST_CASE("Tapes: pulses that are no data go into a TZX as they are", "[media][tape-convert]") {
  // a PZX of odd pulses: a tone too short to lock on to, then all different
  Bytes pulses;
  word(pulses, 0x8000 | 100);
  word(pulses, 1234);
  for (int i = 0; i < 700; ++i) {
    word(pulses, 300 + i * 3);
  }
  Bytes pzx{'P', 'Z', 'X', 'T', 2, 0, 0, 0, 1, 0, 'P', 'U', 'L', 'S'};
  word(pzx, static_cast<int>(pulses.size()));
  word(pzx, 0);
  pzx.insert(pzx.end(), pulses.begin(), pulses.end());
  const auto tzx = convert(pzx, "a.pzx", "tzx");
  CHECK(tzx.losses.empty());
  const auto want = devices::tape_signal(devices::read_pzx(pzx));
  const auto got = devices::tape_signal(devices::read_tzx(tzx.image));
  REQUIRE(got.size() >= want.size()); // the TZX reader ends a tape with a silence of its own
  for (std::size_t i = 0; i < want.size(); ++i) {
    REQUIRE(got[i].tstates == want[i].tstates);
    REQUIRE(got[i].level == want[i].level);
  }
}

TEST_CASE("Tapes: the Atari's and the TRS-80's CAS list their files", "[media]") {
  // two files of the Atari's: one of 128 + 5 bytes and an end mark, the other cut short, with a wrong sum
  Bytes atari{'F', 'U', 'J', 'I', 0, 0, 0, 0, 'b', 'a', 'u', 'd', 0, 0, 0x58, 2};
  const auto record = [&](int gap, std::uint8_t kind, const Bytes& bytes, bool good) {
    for (const char c : {'d', 'a', 't', 'a'}) {
      atari.push_back(static_cast<std::uint8_t>(c));
    }
    word(atari, 132);
    word(atari, gap);
    Bytes body{0x55, 0x55, kind};
    body.insert(body.end(), bytes.begin(), bytes.end());
    body.resize(131);
    if (kind == 0xFA) {
      body[130] = static_cast<std::uint8_t>(bytes.size());
    }
    int sum = 0;
    for (const auto b : body) {
      sum += b;
      sum = (sum & 0xFF) + (sum >> 8);
    }
    body.push_back(static_cast<std::uint8_t>(good ? sum : sum ^ 1));
    atari.insert(atari.end(), body.begin(), body.end());
  };
  record(20000, 0xFC, numbers(128), true);
  record(260, 0xFA, {1, 2, 3, 4, 5}, true);
  record(260, 0xFE, {}, true);
  record(20000, 0xFC, numbers(128), false);
  {
    const auto m = media::open_medium(atari, "two.cas");
    REQUIRE(m.format());
    CHECK(m.format()->id == "a8cas");
    REQUIRE(m.volumes.at(0).files);
    const auto list = m.volumes[0].files->list();
    REQUIRE(list.size() == 2);
    const auto first = m.volumes[0].files->read(list[0]), second = m.volumes[0].files->read(list[1]);
    CHECK(first.whole());
    CHECK(first.bytes.size() == 133);
    CHECK(second.bad.size() == 1);
    CHECK_FALSE(second.problem.empty());
  }
  Bytes trs(256);
  for (const auto b :
       Bytes{0xA5, 0x55, 'G', 'A', 'M', 'E', ' ', ' ', 0x3C, 3, 0x00, 0x50, 1, 2, 3, 0x56, 0x78, 0, 0x50}) {
    trs.push_back(b);
  }
  trs.resize(trs.size() + 256);
  for (const auto b : Bytes{0xA5, 0xD3, 0xD3, 0xD3, 'B', 0xF0, 0x42, 10, 0, 0x80, 0, 0, 0}) {
    trs.push_back(b);
  }
  const auto m = media::open_medium(trs, "two.cas");
  REQUIRE(m.format());
  CHECK(m.format()->id == "trs80cas");
  REQUIRE(m.volumes.at(0).files);
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAME");
  CHECK(list[0].kind == "SYSTEM 5000-5002, entry 5000");
  CHECK(m.volumes[0].files->read(list[0]).whole());
  CHECK(m.volumes[0].files->read(list[0]).bytes == Bytes{1, 2, 3});
  CHECK(list[1].name == "B");
  CHECK(m.volumes[0].files->read(list[1]).whole());
  CHECK(m.volumes[0].files->read(list[1]).bytes.size() == 8);
}

} // namespace vitrine
