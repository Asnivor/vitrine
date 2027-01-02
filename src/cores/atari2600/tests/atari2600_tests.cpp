// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari2600/cartridge.h"
#include "cores/atari2600/palettes.h"
#include "cores/atari2600/recognise.h"
#include "cores/atari2600/supercharger_tape.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::atari2600::Cartridge;
using cores::atari2600::Controller;
using cores::atari2600::is_recording;
using cores::atari2600::Kind;
using cores::atari2600::kSuperchargerLoad;
using cores::atari2600::read_supercharger_tape;
using cores::atari2600::recognise;
using cores::testing::TestMachine;

const std::filesystem::path kGames = cores::testing::kLocalData / "a2600/unpacked";

// An image whose every byte tells its bank of 1K.
std::vector<std::uint8_t> numbered(std::size_t kilobytes) {
  std::vector<std::uint8_t> image(kilobytes * 1024);
  for (std::size_t at = 0; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at / 1024);
  }
  return image;
}

} // namespace

TEST_CASE("Atari 2600: the kinds of cartridge switch their banks", "[atari2600]") {
  Cartridge cartridge;
  const auto put = [&](std::size_t kilobytes, Kind kind) {
    cartridge.insert(numbered(kilobytes), kind);
    cartridge.power_on();
  };
  const auto at = [&](std::uint16_t address) { return static_cast<int>(cartridge.peek(address)); };
  const auto touch = [&](std::uint16_t address) { static_cast<void>(cartridge.read(address, 0)); };

  SECTION("2K, twice") {
    put(2, Kind::Plain);
    CHECK(at(0x1000) == 0);
    CHECK(at(0x1FFF) == 1);
    CHECK(at(0x1800) == 0);
  }
  SECTION("Atari's") {
    put(8, Kind::F8);
    CHECK(at(0x1000) == 4);
    touch(0x1FF8);
    CHECK(at(0x1000) == 0);
    cartridge.write(0x1FF9, 0);
    CHECK(at(0x1000) == 4);
    put(32, Kind::F4);
    CHECK(at(0x1000) == 0);
    touch(0x1FFB);
    CHECK(at(0x1000) == 28);
  }
  SECTION("the Superchip's memory") {
    put(16, Kind::F6Sc);
    cartridge.write(0x1012, 0x5A);
    CHECK(at(0x1092) == 0x5A);
    CHECK(cartridge.read(0x1092, 0) == 0x5A);
    static_cast<void>(cartridge.read(0x1012, 0xA5)); // a read of the write port writes what the bus holds
    CHECK(at(0x1092) == 0xA5);
  }
  SECTION("Parker Brothers'") {
    put(8, Kind::E0);
    CHECK(at(0x1C00) == 7);
    touch(0x1FE3);
    touch(0x1FE9);
    touch(0x1FF2);
    CHECK(at(0x1000) == 3);
    CHECK(at(0x1400) == 1);
    CHECK(at(0x1800) == 2);
    CHECK(at(0x1C00) == 7);
  }
  SECTION("M Network's") {
    put(16, Kind::E7);
    CHECK(at(0x1000) == 0);
    CHECK(at(0x1C00) == 15);
    touch(0x1FE5);
    CHECK(at(0x1000) == 10);
    touch(0x1FE7);
    cartridge.write(0x1003, 0x77); // 1K of memory in place of the last bank
    CHECK(at(0x1403) == 0x77);
    touch(0x1FE9);
    cartridge.write(0x1810, 0x66);
    CHECK(at(0x1910) == 0x66);
    touch(0x1FE8);
    CHECK(at(0x1910) != 0x66);
  }
  SECTION("Tigervision's") {
    put(8, Kind::Tigervision);
    CHECK(at(0x1800) == 6);
    cartridge.watch(0x3F, 2, true);
    CHECK(at(0x1000) == 4);
    put(8, Kind::TigervisionRam);
    cartridge.watch(0x3E, 1, true);
    cartridge.write(0x1405, 0x44);
    CHECK(at(0x1005) == 0x44);
  }
  SECTION("Activision's, by the stack") {
    put(8, Kind::Fe);
    cartridge.watch(0x01FE, 0x00, true);
    cartridge.watch(0x01FD, 0xD0, true);
    CHECK(at(0x1000) == 4);
    cartridge.watch(0x01FE, 0x00, true);
    cartridge.watch(0x01FD, 0xF0, true);
    CHECK(at(0x1000) == 0);
  }
  SECTION("many games, one each time it is turned on") {
    cartridge.insert(numbered(16), Kind::Plain, 4);
    for (const int first : {0, 4, 8, 12, 0}) {
      cartridge.power_on();
      CHECK(at(0x1000) == first);
    }
  }
}

TEST_CASE("Atari 2600: the Supercharger's memory is written by reads", "[atari2600]") {
  Cartridge cartridge;
  cartridge.insert(std::vector<std::uint8_t>(6144, 0x11), Kind::Supercharger);
  cartridge.power_on();
  CHECK(cartridge.peek(0x1FFC) == 0x0A); // our own program is there at first
  CHECK(cartridge.peek(0x1FFD) == 0xF8);
  const auto touch = [&](std::uint16_t address) { static_cast<void>(cartridge.read(address, 0)); };
  touch(0x1006); // bank 2 below, the ROM above, writing on
  touch(0x1FF8);
  touch(0x105A);
  for (const std::uint16_t address : std::initializer_list<std::uint16_t>{0x1900, 0x1901, 0x1902, 0x1903}) {
    touch(address);
  }
  touch(0x1234);
  CHECK(cartridge.peek(0x1234) == 0x5A);
  CHECK(cartridge.peek(0x1235) == 0);
}

TEST_CASE("Atari 2600: what isn't a cartridge is turned away", "[atari2600]") {
  CHECK_THROWS(recognise({}));
  CHECK_THROWS(recognise(std::vector<std::uint8_t>(100'000)));
  auto image = numbered(32);
  const std::string arm = "DPC+ DPC+";
  std::copy(arm.begin(), arm.end(), image.begin() + 0x300);
  CHECK_THROWS(recognise(image));
}

TEST_CASE("Atari 2600: the switches", "[atari2600]") {
  TestMachine machine("atari2600", "vcs");
  constexpr std::uint16_t kSwitches = 0x282;
  machine.run(2);
  CHECK(machine.peek(kSwitches) == 0x3F);
  machine.press({"Toggle Left Difficulty"});
  CHECK(machine.peek(kSwitches) == 0x7F);
  machine.press({"Toggle Colour"});
  CHECK(machine.peek(kSwitches) == 0x77);
  machine.press({"Select", "Reset"}, 4, 0);
  CHECK(machine.peek(kSwitches) == 0x74);
  TestMachine secam("atari2600", "vcssecam");
  secam.run(1);
  CHECK(secam.peek(kSwitches) == 0x37); // always black and white
}

TEST_CASE("Atari 2600: the memory at power-on", "[atari2600]") {
  constexpr std::uint32_t kRam = 0x80;
  const auto memory = [&](TestMachine& machine) {
    std::vector<std::uint8_t> bytes;
    for (std::uint32_t at = 0; at < 128; ++at) {
      bytes.push_back(machine.peek(kRam + at));
    }
    return bytes;
  };
  TestMachine cleared("atari2600", "vcs");
  const auto nothing = memory(cleared);
  CHECK(std::ranges::count(nothing, 0) == 128);
  TestMachine seven("atari2600", "vcs", {{"chance", std::int64_t{7}}});
  TestMachine again("atari2600", "vcs", {{"chance", std::int64_t{7}}});
  TestMachine eight("atari2600", "vcs", {{"chance", std::int64_t{8}}});
  const auto first = memory(seven);
  CHECK(std::ranges::count(first, 0) < 10);
  CHECK((first == memory(again)));
  CHECK_FALSE((first == memory(eight)));
}

TEST_CASE("Atari 2600: the trimmer turns the later hues further", "[atari2600]") {
  using cores::atari2600::kNtscPalette;
  CHECK((cores::atari2600::trimmed(kNtscPalette, 0.0) == kNtscPalette));
  const auto turned = cores::atari2600::trimmed(kNtscPalette, 2.0);
  const auto distance = [&](std::size_t hue) {
    int sum = 0;
    for (const int shift : {0, 8, 16}) {
      sum += std::abs(static_cast<int>(turned[hue * 8 + 3] >> shift & 0xFF) -
                      static_cast<int>(kNtscPalette[hue * 8 + 3] >> shift & 0xFF));
    }
    return sum;
  };
  CHECK(distance(0) == 0); // grey
  CHECK(distance(1) == 0); // the burst's own
  CHECK(distance(3) > 0);
  CHECK(distance(14) > 2 * distance(3));
}

TEST_CASE("Atari 2600: games are recognised and show something (local)", "[atari2600]") {
  struct Game {
    const char* file;
    Kind kind;
    Controller left;
  };
  constexpr Game kList[] = {{"combat.bin", Kind::Plain, Controller::Joystick},
                            {"adventur.bin", Kind::Plain, Controller::Joystick},
                            {"asteroid.bin", Kind::F8, Controller::Joystick},
                            {"breakout.bin", Kind::Plain, Controller::Paddles},
                            {"pitfall2.bin", Kind::Dpc, Controller::Joystick}};
  for (const Game& game : kList) {
    DYNAMIC_SECTION(game.file) {
      if (!std::filesystem::exists(kGames / game.file)) {
        SKIP("Local software is missing: " << game.file);
      }
      const auto found = recognise(cores::testing::read_file(kGames / game.file));
      CHECK(found.kind == game.kind);
      CHECK(found.controllers[0] == game.left);
      TestMachine machine("atari2600", "vcs");
      machine.insert_file("cartridge", kGames / game.file);
      machine.run(120);
      CHECK(machine.lit_pixels() > 200); // Asteroids has only its few rocks
    }
  }
}

TEST_CASE("Atari 2600: a game replays after going back to a state (local)", "[atari2600][determinism]") {
  TestMachine machine("atari2600", "vcs");
  machine.insert_file("cartridge", kGames / "combat.bin");
  machine.run(30);
  machine.press({"Reset"});
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    return frame % 60 < 30 ? std::vector<std::string>{"P1 Up", "P2 Right"}
                           : std::vector<std::string>{"P1 Button", "P2 Up"};
  });
}

namespace {

// A tape's sound at 44100 samples a second, as a WAV file of one track with 8 bits.
class TapeSound {
public:
  TapeSound(double shorter, double longer, bool upside_down)
      : shorter_(shorter), longer_(longer), sign_(upside_down ? -1 : 1) {}

  void bytes(std::initializer_list<int> values) {
    for (const int value : values) {
      byte(value);
    }
  }
  void byte(int value) {
    for (int bit = 7; bit >= 0; --bit) {
      cycle((value >> bit & 1) != 0 ? longer_ : shorter_);
    }
  }
  void leader(int count) {
    for (int turn = 0; turn < count; ++turn) {
      byte(0x55);
    }
    byte(0x54);
  }
  void cycle(double length) {
    end_ += length;
    const double start = end_ - length;
    while (static_cast<double>(samples_.size()) < end_) {
      const double at = (static_cast<double>(samples_.size()) - start) / length;
      samples_.push_back(
          static_cast<std::uint8_t>(128 + sign_ * std::lround(90 * std::sin(at * 2 * std::numbers::pi))));
    }
  }
  [[nodiscard]] std::vector<std::uint8_t> file() const {
    std::vector<std::uint8_t> out;
    const auto text = [&out](std::string_view name) { out.insert(out.end(), name.begin(), name.end()); };
    const auto number = [&out](std::size_t value, int size) {
      for (int at = 0; at < size; ++at) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * at) & 0xFF));
      }
    };
    text("RIFF");
    number(36 + samples_.size(), 4);
    text("WAVEfmt ");
    number(16, 4);
    number(1, 2);
    number(1, 2);
    number(44100, 4);
    number(44100, 4);
    number(1, 2);
    number(8, 2);
    text("data");
    number(samples_.size(), 4);
    out.insert(out.end(), samples_.begin(), samples_.end());
    return out;
  }

private:
  double shorter_;
  double longer_;
  int sign_;
  double end_ = 0;
  std::vector<std::uint8_t> samples_;
};

// A load of one page, all of it `value`; `wrong` is added to the page's checksum.
void put_load(TapeSound& tape, int number, int value, int wrong = 0) {
  constexpr int kSum = 0x55;
  tape.leader(40);
  tape.bytes({0x00, 0xF0, 0x1D, 1, (kSum - 0xF0 - 0x1D - 1 - number - 0x24 - 0x02) & 0xFF, number, 0x24, 0x02});
  tape.byte(4); // the second page of the first bank
  tape.byte((kSum - 4 - 256 * value + wrong) & 0xFF);
  for (int at = 0; at < 256; ++at) {
    tape.byte(value);
  }
  tape.cycle(100);
}

} // namespace

TEST_CASE("Atari 2600: a Supercharger tape is read, slow or fast and either way up", "[atari2600]") {
  for (const bool upside_down : {false, true}) {
    for (const double speed : {1.0, 1.9}) {
      TapeSound tape(14.1 * speed, 19.7 * speed, upside_down);
      put_load(tape, 0, 0x5A);
      put_load(tape, 0, 0x5A); // the same again
      put_load(tape, 0, 0x33, 1);
      put_load(tape, 1, 0xC3);
      const auto file = tape.file();
      REQUIRE(is_recording(file));
      const auto image = read_supercharger_tape(file);
      REQUIRE(image.size() == 2 * kSuperchargerLoad);
      CHECK(image[0] == 0x5A);
      CHECK(image[0xFF] == 0x5A);
      CHECK(image[0x100] == 0);
      CHECK(image[0x2001] == 0xF0);
      CHECK(image[0x2010] == 4);
      CHECK(image[kSuperchargerLoad] == 0xC3);
      CHECK(image[kSuperchargerLoad + 0x2005] == 1);
    }
  }
  TapeSound nothing(14, 20, false);
  nothing.leader(100);
  CHECK_THROWS(read_supercharger_tape(nothing.file()));
}

TEST_CASE("Atari 2600: the Supercharger's tapes start (local)", "[atari2600]") {
  // both speeds, and one that is upside down
  for (const char* name : {"killsat.flac", "killsat_2.flac", "suicidem_2.flac"}) {
    DYNAMIC_SECTION(name) {
      if (!std::filesystem::exists(kGames / name)) {
        SKIP("Local software is missing: " << name);
      }
      TestMachine machine("atari2600", "vcs");
      machine.insert_file("cartridge", kGames / name);
      machine.run(180);
      CHECK(machine.lit_pixels() > 200);
    }
  }
}
