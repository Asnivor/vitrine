// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/agon/vdp.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using vitrine::agon::Vdp;

namespace {

constexpr std::uint32_t kMillisecond = Vdp::kClock / 1000;

// The main processor's end of the line
class Line {
public:
  explicit Line(bool started = true) {
    if (started) {
      send({23, 0, 0x80, 1});
      wait(5);
      answers();
    }
  }

  void send(std::uint8_t value) {
    for (int n = 0; !vdp->ready() && n < 100000; ++n) {
      vdp->run(160);
    }
    vdp->receive(value);
    vdp->run(160); // a byte's time on the line
  }
  void send(std::initializer_list<int> bytes) {
    for (const int value : bytes) {
      send(static_cast<std::uint8_t>(value));
    }
  }
  void print(std::string_view text) {
    for (const char c : text) {
      send(static_cast<std::uint8_t>(c));
    }
  }
  void word(int value) { send({value & 0xFF, value >> 8 & 0xFF}); }
  void plot(int code, int x, int y) {
    send({25, code});
    word(x);
    word(y);
  }
  void wait(int milliseconds) { vdp->run(static_cast<std::uint32_t>(milliseconds) * kMillisecond); }
  std::vector<std::uint8_t> answers() {
    std::vector<std::uint8_t> bytes;
    while (vdp->has_output()) {
      bytes.push_back(vdp->take_output());
    }
    return bytes;
  }
  // The last answer of a kind, without its head
  std::vector<std::uint8_t> answer(int code) {
    wait(5);
    const auto bytes = answers();
    std::vector<std::uint8_t> last;
    for (std::size_t at = 0; at + 1 < bytes.size(); at += bytes[at + 1] + std::size_t{2}) {
      if (bytes[at] == 0x80 + code) {
        last.assign(bytes.begin() + static_cast<std::ptrdiff_t>(at + 2),
                    bytes.begin() + static_cast<std::ptrdiff_t>(at + 2 + bytes[at + 1]));
      }
    }
    return last;
  }
  void mode(int number) { // which comes with the next picture
    send({22, number});
    wait(40);
    answers();
  }
  int character(int column, int row) {
    send({23, 0, 0x83});
    word(column);
    word(row);
    const auto bytes = answer(3);
    return bytes.empty() ? -1 : bytes[0];
  }
  std::string text(int column, int row, int count) {
    std::string line;
    for (int i = 0; i < count; ++i) {
      line += static_cast<char>(character(column + i, row));
    }
    return line;
  }
  int colour(int x, int y) { // its number
    send({23, 0, 0x84});
    word(x);
    word(y);
    const auto bytes = answer(4);
    return bytes.size() < 4 ? -1 : bytes[3];
  }
  void picture(const std::string& name) const { // to look at, when a folder for them is given
    const char* const folder = std::getenv("VITRINE_PICTURES");
    if (folder == nullptr) {
      return;
    }
    std::ofstream file(std::string(folder) + "/" + name + ".ppm", std::ios::binary);
    file << "P6\n" << vdp->frame_width() << ' ' << vdp->frame_height() << "\n255\n";
    for (const std::uint8_t pixel : vdp->frame()) {
      for (const int shift : {4, 2, 0}) {
        file.put(static_cast<char>((pixel >> shift & 3) * 0x55));
      }
    }
  }

  std::unique_ptr<Vdp> vdp = std::make_unique<Vdp>();
};

std::vector<std::byte> state_of(Vdp& vdp) {
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  vdp.sync_state(writer);
  return bytes;
}

} // namespace

TEST_CASE("Agon VDP: it waits for the main processor's first poll, and then answers", "[agon][vdp]") {
  Line line(false);
  line.print("nobody reads this");
  line.wait(20);
  CHECK(line.answers().empty());
  line.send({23, 0, 0x80, 0x2A});
  line.wait(5);
  CHECK(line.answers() == std::vector<std::uint8_t>{0x80, 1, 0x2A, 0x86, 8, 0x80, 0x02, 0xE0, 0x01, 80, 60, 16, 0});
  CHECK(line.text(0, 0, 8) == "Agon Pla");
  line.wait(20);
  line.picture("boot");
}

TEST_CASE("Agon VDP: text goes where the cursor is, and scrolls", "[agon][vdp]") {
  Line line;
  line.mode(9);
  line.send({31, 5, 3});
  line.print("Hello");
  CHECK(line.text(5, 3, 5) == "Hello");
  line.send({23, 0, 0x82});
  CHECK(line.answer(2) == std::vector<std::uint8_t>{10, 3});
  line.send({31, 0, 29});
  line.print("last\r\n");
  line.wait(40);
  CHECK(line.text(5, 2, 5) == "Hello");
  CHECK(line.text(0, 28, 4) == "last");
}

TEST_CASE("Agon VDP: shapes in the program's coordinates", "[agon][vdp]") {
  Line line;
  line.mode(0);
  line.send({18, 0, 9});
  line.plot(4, 100, 100);
  line.plot(101, 500, 400); // a rectangle
  line.send({18, 0, 10});
  line.plot(4, 800, 500);
  line.plot(157, 1000, 500); // a disc
  line.send({18, 0, 12});
  line.plot(4, 200, 600);
  line.plot(4, 500, 600);
  line.plot(85, 350, 900); // a triangle
  line.wait(20);
  CHECK(line.colour(300, 200) == 9);
  CHECK(line.colour(800, 600) == 10);
  CHECK(line.colour(350, 700) == 12);
  CHECK(line.colour(50, 50) == 0);
  line.wait(20);
  line.picture("shapes");
}

TEST_CASE("Agon VDP: a path ends when something else comes", "[agon][vdp]") {
  Line line;
  line.mode(0);
  line.send({18, 0, 9});
  line.plot(4, 100, 100);
  line.plot(0xDD, 100, 500);
  line.plot(0xDD, 500, 500);
  line.plot(0xDD, 500, 100);
  line.wait(30);
  CHECK(line.colour(300, 300) == 9);
}

TEST_CASE("Agon VDP: programs in its buffers", "[agon][vdp]") {
  Line line;
  line.send({12});
  line.send({23, 0, 0xA0, 1, 0, 0, 2, 0, 'A', 'B'});
  line.send({23, 0, 0xA0, 1, 0, 1});
  CHECK(line.text(0, 0, 3) == "AB ");
  line.send({23, 0, 0xA0, 1, 0, 1, 'C'});
  CHECK(line.text(0, 0, 6) == "ABABC ");
  // One that never ends, a letter for each picture: time goes on
  line.send({23, 0, 0xA0, 2, 0, 0, 10, 0, 30, 'x', 23, 0, 0xC3, 23, 0, 0xA0, 2, 0});
  line.send({23, 0, 0xA0, 2, 0, 0, 1, 0, 1});
  line.send({23, 0, 0xA0, 2, 0, 1});
  const std::uint32_t frames = line.vdp->frames();
  line.wait(200);
  CHECK(line.vdp->frames() >= frames + 11);
}

TEST_CASE("Agon VDP: what a command needs may come late, but not too late", "[agon][vdp]") {
  Line line;
  line.send({12, 31, 7});
  line.wait(100);
  line.send({4, 'q'});
  CHECK(line.text(7, 4, 1) == "q");
  line.send({31, 7});
  line.wait(400);
  line.send({12, 'r'});
  CHECK(line.text(0, 0, 1) == "r");
}

TEST_CASE("Agon VDP: keys", "[agon][vdp]") {
  Line line;
  line.vdp->keyboard.set_key(0x1C, false, true);
  line.wait(2);
  line.vdp->keyboard.set_key(0x1C, false, false);
  line.wait(5);
  const auto bytes = line.answers();
  REQUIRE(bytes.size() == 12);
  CHECK(bytes[0] == 0x81);
  CHECK(bytes[1] == 4);
  CHECK(bytes[2] == 'a');
  CHECK(bytes[3] == 0);
  CHECK(bytes[5] == 1);
  CHECK(bytes[8] == 'a');
  CHECK(bytes[11] == 0);
}

TEST_CASE("Agon VDP: bitmaps, sprites and the mouse pointer", "[agon][vdp]") {
  Line line;
  line.mode(8);
  line.send({23, 27, 0, 0, 23, 27, 2});
  line.word(16);
  line.word(16);
  line.send({0xFF, 0, 0, 0xFF});
  line.send({23, 27, 3});
  line.word(50);
  line.word(40);
  line.send({23, 27, 4, 0, 23, 27, 5, 23, 27, 6, 0, 23, 27, 11, 23, 27, 13});
  line.word(100);
  line.word(60);
  line.send({23, 27, 7, 1, 23, 27, 15});
  line.send({23, 0, 0x89, 0});
  line.wait(40);
  const auto at = [&](int x, int y) { return line.vdp->frame()[static_cast<std::size_t>(y * 320 + x)]; };
  CHECK(at(55, 45) == 0x30);
  CHECK(at(105, 65) == 0x30);
  CHECK(line.vdp->canvas().pixel(55, 45) == 0x30);
  CHECK(line.vdp->canvas().pixel(105, 65) == 0); // it only lies over the picture
  line.picture("sprites");
  line.answers();
  line.vdp->move_mouse(10, -5, 0, 1);
  const auto mouse = line.answer(9);
  REQUIRE(mouse.size() == 10);
  CHECK(mouse[4] == 1);
  CHECK((mouse[0] | mouse[1] << 8) > 640);
}

TEST_CASE("Agon VDP: transforms", "[agon][vdp]") {
  Line line;
  line.mode(8);
  line.send({23, 0, 0xF8, 1, 0, 1, 0, 23, 27, 0, 0, 23, 27, 2});
  line.word(20);
  line.word(20);
  line.send({0, 0xFF, 0, 0xFF});
  // Buffer 9: turned by 45 degrees, in whole numbers of 16 bits
  line.send({23, 0, 0xA0, 9, 0, 0x20, 2, 0xC0, 45, 0});
  line.send({23, 0, 0xA0, 10, 0, 0x28, 5, 9, 0, 0, 0xFA});
  line.send({23, 27, 0x20, 10, 0, 23, 27, 3});
  line.word(100);
  line.word(100);
  line.wait(40);
  line.picture("turned");
  const auto at = [&](int x, int y) { return line.vdp->canvas().pixel(x, y); };
  CHECK(at(114, 114) == 0x0C);
  CHECK(at(101, 101) == 0);
  CHECK(at(126, 126) == 0);
  CHECK(at(114, 103) == 0x0C);
}

TEST_CASE("Agon VDP: teletext", "[agon][vdp]") {
  Line line;
  line.mode(7);
  line.send({129});
  line.print("Red");
  line.send({130, 141});
  line.print("Tall");
  line.wait(40);
  CHECK(line.text(1, 0, 3) == "Red");
  line.picture("teletext");
}

TEST_CASE("Agon VDP: any bytes leave it running, and a state goes on as it would have", "[agon][vdp]") {
  Line line;
  std::uint32_t seed = 12345;
  const auto feed = [&](Line& to, int count) {
    for (int i = 0; i < count; ++i) {
      seed = seed * 1664525 + 1013904223;
      auto value = static_cast<std::uint8_t>(seed >> 24);
      if (value > 0xE0) {
        to.send({23, 0, 0xA0});
      } else if (value > 0xD0) {
        to.send({23, 27});
        value &= 0x1F;
      } else if (value > 0xB0) {
        to.send({25});
      } else if (value == 21) {
        value = 6;
      }
      to.send(value);
      if (i % 100 == 0) {
        to.wait(20);
        to.answers();
      }
    }
  };
  feed(line, 20000);
  Line other(false);
  const auto state = state_of(*line.vdp);
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.vdp->sync_state(reader);
  reader.finish();
  REQUIRE(state_of(*other.vdp) == state);
  const std::uint32_t kept = seed;
  feed(line, 3000);
  seed = kept;
  feed(other, 3000);
  CHECK(state_of(*other.vdp) == state_of(*line.vdp));
}
