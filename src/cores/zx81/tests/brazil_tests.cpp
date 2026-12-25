// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Brazil's copies of the ZX81: Microdigital's TK85 and Ritas do Brasil's Ringo R-470.
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string_view>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

constexpr int kTk85Start = 380; // pictures until the prompt: its ROM looks at 48K of memory
constexpr int kRingoStart = 200;
constexpr std::uint8_t kInverseK = 0xB0;

std::uint16_t word(TestMachine& m, std::uint16_t address) {
  return static_cast<std::uint16_t>(m.peek(address) | m.peek(static_cast<std::uint16_t>(address + 1)) << 8);
}

// Whether the display file has these character codes one after the other.
bool shows(TestMachine& m, std::string_view codes) {
  std::string screen;
  for (std::uint16_t at = word(m, 0x400C); at != 0 && at < word(m, 0x4010); ++at) {
    screen.push_back(static_cast<char>(m.peek(at)));
  }
  return screen.find(codes) != std::string::npos;
}

// ZX81 character codes of digits and capitals.
std::string codes(std::string_view text) {
  std::string out;
  for (const char c : text) {
    out.push_back(static_cast<char>(c >= 'A' ? c - 'A' + 38 : c >= '0' ? c - '0' + 28 : c == '/' ? 24 : 0));
  }
  return out;
}

void enter(TestMachine& m) { m.press({"Key NewLine"}, 4, 120); }

// RAND USR and an address.
void call(TestMachine& m, std::string_view address) {
  m.press({"Key T"});
  m.press_shifted("Key Shift", "Key NewLine");
  m.press({"Key L"});
  m.type(address);
  enter(m);
}

} // namespace

TEST_CASE("TK85: its own ROM saves and loads at high speed (local)", "[zx81][tk85][local]") {
  TestMachine m("zx81", "tk85");
  m.run(kTk85Start);
  REQUIRE(shows(m, std::string(1, static_cast<char>(kInverseK))));
  // 10 PRINT "OK"
  m.type("10P");
  m.press_shifted("Key Shift", "Key P");
  m.type("OK");
  m.press_shifted("Key Shift", "Key P");
  enter(m);

  m.insert("tape", m.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
  m.press({"Record Tape"});
  call(m, "8405"); // HISAVE
  REQUIRE(m.run_until([&] { return shows(m, codes("0/0")); }, 1500));
  m.press({"Stop Tape"});
  m.press({"Rewind Tape"});

  m.press({"Key A"}); // NEW
  enter(m);
  m.run(kTk85Start);
  REQUIRE_FALSE(shows(m, codes("0/0")));
  call(m, "8630"); // HILOAD
  m.press({"Play Tape"});
  REQUIRE(m.run_until([&] { return shows(m, codes("0/0")); }, 1500));
  m.press({"Key R"});
  enter(m);
  CHECK(m.run_until([&] { return shows(m, codes("OK")); }, 200));
}

TEST_CASE("TK85: the sound generator plays the pitch that its handbook gives (local)", "[zx81][tk85][local]") {
  TestMachine m("zx81", "tk85", {{"sound", true}});
  m.run(kTk85Start);
  // Register 0 to 100, the tone of channel A alone, at full volume: 1625000 / (16 * 100) Hz.
  constexpr std::array<std::array<int, 2>, 4> kRegisters{{{0, 100}, {1, 0}, {7, 0x3E}, {8, 15}}};
  auto* bus = m.session().core().service<emu::MemoryDomains>()->find("System Bus");
  std::uint64_t at = 0x6000;
  const auto put = [&](std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      bus->poke(at++, static_cast<std::uint8_t>(byte));
    }
  };
  put({0xF3}); // DI
  for (const auto& [reg, value] : kRegisters) {
    put({0x3E, reg, 0xD3, 0xCF, 0x3E, value, 0xD3, 0x0F}); // LD A; OUT (CFh),A; LD A; OUT (0Fh),A
  }
  put({0x18, 0xFE}); // JR to itself
  // (with no NMIs in its way: they would only take time)
  REQUIRE(m.session().core().service<emu::Debuggable>()->set_register("PC", 0x6000));
  m.run(5);
  int rises = 0;
  std::size_t samples = 0;
  std::int16_t last = 0;
  constexpr int kPictures = 60;
  for (int i = 0; i < kPictures; ++i) {
    m.run(1);
    const auto audio = m.session().core().audio().samples;
    for (std::size_t s = 0; s < audio.size(); s += 2) {
      rises += last <= 0 && audio[s] > 0;
      last = audio[s];
    }
    samples += audio.size() / 2;
  }
  const double hertz = rises * 48000.0 / static_cast<double>(samples);
  CHECK(hertz == Catch::Approx(1015.6).margin(3));
}

TEST_CASE("Ringo R-470: its own keys, and the picture turned over (local)", "[zx81][ringo][local]") {
  TestMachine m("zx81", "ringo470");
  m.run(kRingoStart);
  m.press({"Key P"}); // PRINT
  m.type("127");
  m.press({"Key Left"});
  m.press({"Key Delete"});               // the 2
  m.press_shifted("Key Shift", "Key K"); // +
  enter(m);
  CHECK(m.run_until([&] { return shows(m, codes("8")); }, 100)); // 1+7
  const auto corner = [&] { return m.session().core().video().pixels[0]; };
  CHECK(corner() == 0xFFFFFFFFU);
  m.press({"Key Inverse Video"});
  CHECK(corner() == 0xFF000000U);
  m.press({"Key Inverse Video"});
  CHECK(corner() == 0xFFFFFFFFU);
}

TEST_CASE("TK85 and Ringo R-470: a rewound session goes on as before (local)", "[zx81][local]") {
  for (const std::string model : {"tk85", "ringo470"}) {
    CAPTURE(model);
    TestMachine m("zx81", model, {{"sound", true}});
    check_replay(m, 500, [&](int frame) -> std::vector<std::string> {
      if (frame > 400 && frame % 10 < 4) {
        return {model == "tk85" || frame % 20 < 10 ? "Key P" : "Key Inverse Video"};
      }
      return {};
    });
  }
}
