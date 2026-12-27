// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Neo6502's parts by themselves: numbers, files, the picture and the sound.

#include "cores/neo6502/data_tables.h"
#include "cores/neo6502/display.h"
#include "cores/neo6502/files.h"
#include "cores/neo6502/maths.h"
#include "cores/neo6502/programs.h"
#include "cores/neo6502/sound.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/sd_card/fat32_card.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using namespace vitrine::neo6502;

constexpr int kNumbers = 0x2000;
constexpr int kStep = 2; // as the calls' two numbers lie, one byte of each in turn

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

// A calculator: the calls' numbers in and out of the memory.
struct Calculator {
  std::unique_ptr<Memory> memory = std::make_unique<Memory>();
  Maths maths{*memory};
  std::uint8_t error = 0;

  Calculator() { maths.reset(); }

  void put(int at, bool is_float, std::uint32_t bits) const {
    memory->write(at, is_float ? 0x40 : 0);
    for (int i = 0; i < 4; ++i) {
      memory->write(at + kStep * (i + 1), static_cast<std::uint8_t>(bits >> 8 * i));
    }
  }
  void put(int at, int value) const { put(at, false, static_cast<std::uint32_t>(value)); }
  void put(int at, float value) const { put(at, true, std::bit_cast<std::uint32_t>(value)); }
  [[nodiscard]] std::uint32_t bits() const {
    std::uint32_t value = 0;
    for (int i = 4; i > 0; --i) {
      value = value << 8 | memory->read(kNumbers + kStep * i);
    }
    return value;
  }

  template <typename A, typename B>
  std::uint32_t call(int function, A a, B b) {
    constexpr int kParameters = 0x2100;
    put(kNumbers, a);
    put(kNumbers + 1, b);
    memory->write_word(kParameters, kNumbers);
    memory->write(kParameters + 2, kStep);
    error = maths.call(function, kParameters);
    return bits();
  }
  template <typename A, typename B>
  float number(int function, A a, B b) {
    return std::bit_cast<float>(call(function, a, b));
  }
  template <typename A, typename B>
  int whole(int function, A a, B b) {
    return static_cast<int>(call(function, a, b));
  }
};

struct Stick {
  std::unique_ptr<Memory> memory = std::make_unique<Memory>();
  Files files{*memory};

  explicit Stick(const std::vector<devices::CardFile>& contents) {
    files.insert(devices::DiskImage::open(devices::make_fat32_card(contents)), false);
  }
};

} // namespace

TEST_CASE("Neo6502 maths: whole numbers and floats", "[neo6502]") {
  Calculator c;
  CHECK(c.whole(0, 2, 3) == 5);
  CHECK(c.number(0, 2, 0.5F) == 2.5F);
  CHECK(c.whole(1, 2, 3) == -1);
  CHECK(c.whole(2, 0x10001, 0x10001) == 0x20001); // it wraps
  CHECK(c.number(3, 1, 4) == 0.25F);
  CHECK(c.whole(4, -7, 2) == -3);
  CHECK(c.whole(4, std::numeric_limits<int>::min(), -1) == std::numeric_limits<int>::min());
  CHECK(c.whole(5, -7, 4) == 3); // of the plain sizes
  CHECK(c.error == 0);
  for (const int function : {3, 4, 5}) {
    c.call(function, 1, 0);
    CHECK(c.error == 1);
  }
  c.call(18, -1, 0); // the root of less than nothing
  CHECK(c.error == 1);
}

TEST_CASE("Neo6502 maths: angles are degrees until told otherwise", "[neo6502]") {
  Calculator c;
  CHECK(std::abs(c.number(19, 30, 0) - 0.5F) < 1e-6F);
  CHECK(std::abs(c.number(22, 1, 0) - 45.0F) < 1e-5F);
  constexpr int kParameters = 0x2200;
  c.memory->write(kParameters, 0);
  CHECK(c.maths.call(35, kParameters) == 0);
  CHECK(std::abs(c.number(20, 3.1415927F, 0) + 1.0F) < 1e-6F);
}

TEST_CASE("Neo6502 maths: our functions agree with the library's", "[neo6502]") {
  const auto near = [](double ours, double theirs) {
    return std::abs(ours - theirs) <= 1e-13 * std::max(1.0, std::abs(theirs));
  };
  for (int i = -400; i <= 400; ++i) {
    const double x = i * 0.0371;
    INFO(x);
    CHECK(near(sine(x), std::sin(x)));
    CHECK(near(cosine(x), std::cos(x)));
    CHECK(near(arctangent(x), std::atan(x)));
    CHECK(near(arctangent2(x, 1.5 - x), std::atan2(x, 1.5 - x)));
    CHECK(near(exponential(x), std::exp(x)));
    if (x > 0) {
      CHECK(near(logarithm(x), std::log(x)));
      CHECK(near(power(x, 1.7), std::pow(x, 1.7)));
    }
  }
  CHECK(power(2, 10) == 1024);
  CHECK(static_cast<float>(power(-2, 3)) == -8); // as the calls give it
  CHECK(to_int(1e20) == std::numeric_limits<std::int32_t>::max());
  CHECK(to_int(-2.9) == -2);
}

TEST_CASE("Neo6502 maths: floats are printed as its printf does", "[neo6502]") {
  CHECK(print_float(0.5F).view() == "0.500000");
  CHECK(print_float(-12.25F).view() == "-12.250000");
  CHECK(print_float(6e10F).view() == "6.000000e+10");
  CHECK(print_float(std::numeric_limits<float>::infinity()).view() == "inf");
}

TEST_CASE("Neo6502 files: read, written, listed and renamed on a stick", "[neo6502]") {
  Stick stick({{"readme.txt", bytes("Hello")}, {"games/one.dat", bytes("1")}});
  Memory& memory = *stick.memory;
  std::optional<std::uint16_t> start;
  REQUIRE(stick.files.load("README.TXT", 0x1000, start) == 0); // capitals don't count
  CHECK(memory.read(0x1000) == 'H');
  CHECK_FALSE(start);

  REQUIRE(stick.files.save("new.bin", 0x1000, 5) == 0);
  Files::Details details;
  REQUIRE(stick.files.stat("new.bin", details) == 0);
  CHECK(details.bytes == 5);
  CHECK(stick.files.rename("new.bin", "old.bin") == 0);
  CHECK(stick.files.stat("new.bin", details) != 0);
  CHECK(stick.files.remove("old.bin") == 0);
  CHECK(stick.files.stat("old.bin", details) != 0);

  REQUIRE(stick.files.change_folder("games") == 0);
  std::vector<std::string> names;
  stick.files.list([&](const std::string& name, const Files::Details&) { names.push_back(name); });
  CHECK(std::ranges::find(names, "one.dat") != names.end());
  CHECK(stick.files.change_folder("nowhere") != 0);
}

TEST_CASE("Neo6502 files: a program in blocks goes where it says", "[neo6502]") {
  // 3, "NEO", the least version, the start, then a block: no other follows, its address, size and comment
  std::vector<std::uint8_t> program{3, 'N', 'E', 'O', 0, 0, 0x02, 0x60, 0, 0x00, 0x60, 3, 0, 'x', 0, 0xA9, 0x5A, 0x60};
  Stick stick({{"x.neo", program}});
  std::optional<std::uint16_t> start;
  REQUIRE(stick.files.load("x.neo", 0, start) == 0);
  REQUIRE(start);
  CHECK(*start == 0x6002);
  CHECK(stick.memory->read(0x6001) == 0x5A);
}

TEST_CASE("Neo6502: a stick is made for programs only, which start by themselves", "[neo6502]") {
  const auto text = bytes("read me");
  const auto listing = bytes("10 print 1\n");
  const std::vector<emu::NamedFile> without{{"readme.txt", text}};
  CHECK_FALSE(stick_with(without));
  const std::vector<emu::NamedFile> with{{"game/data/level.dat", text}, {"game/play.bas", listing}};
  const auto image = stick_with(with);
  REQUIRE(image);
  CHECK(is_stick_image(*image));
  const auto memory = std::make_unique<Memory>();
  Files files(*memory);
  files.insert(devices::DiskImage::open(*image), false);
  Files::Details details;
  // the program's folder is the stick's root
  CHECK(files.stat("autostart.bas", details) == 0);
  CHECK(files.stat("play.bas", details) == 0);
  CHECK(files.stat("data/level.dat", details) == 0);
}

TEST_CASE("Neo6502 drawing: shapes keep to the screen", "[neo6502]") {
  const auto memory = std::make_unique<Memory>();
  Display display(*memory);
  display.reset();
  display.clear_screen();
  const auto pixel = [&](int x, int y) { return memory->picture[static_cast<std::size_t>(y * kWidth + x)] & 0x0F; };
  const int behind = pixel(100, 100);
  display.paint().keep = 0;
  display.paint().flip = 3;
  display.paint().solid = 1;
  display.rectangle(-50, -50, 10, 10, true);
  CHECK(pixel(0, 0) == 3);
  CHECK(pixel(10, 10) == 3);
  CHECK(pixel(11, 10) == behind);
  display.line(20, 20, 40, 30);
  CHECK(pixel(20, 20) == 3);
  display.ellipse(150, 90, 190, 130);
  CHECK(pixel(170, 110) == 3);
  CHECK(pixel(151, 91) == behind);
}

TEST_CASE("Neo6502 sound: a note sounds for its time", "[neo6502]") {
  const auto sound = std::make_unique<Sound>();
  sound->reset();
  CHECK(sound->play(9, 440, 10, 0, 0, 100) != 0); // no such channel
  REQUIRE(sound->play(0, 440, 10, 0, 0, 100) == 0);
  CHECK(sound->notes(0) == 1);
  int loudest = 0;
  for (int tick = 0; tick < 4; ++tick) {
    sound->tick();
    for (int i = 0; i < 600; ++i) {
      loudest = std::max(loudest, std::abs(sound->next_sample()));
    }
  }
  CHECK(loudest > 0);
  for (int tick = 0; tick < 10; ++tick) {
    sound->tick();
  }
  CHECK(sound->notes(0) == 0);
}
