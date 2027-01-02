// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Aquarius+: the coprocessor's commands on a card of our own, the picture's layers, and with the machine's own
// firmware both models: BASIC, the keys, programs that start by themselves, files saved on a card, tapes, the
// processor's speeds, and states that replay.

#include "cores/aquariusplus/built_in_files.h"
#include "cores/aquariusplus/coprocessor.h"
#include "cores/aquariusplus/keyboard.h"
#include "cores/aquariusplus/programs.h"
#include "cores/aquariusplus/video.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/sd_card/fat32_card.h"
#include "devices/storage/sd_card/fat32_files.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using namespace cores::aquariusplus;
using cores::Calendar;
using cores::testing::TestMachine;
using Bytes = std::vector<std::uint8_t>;

const std::filesystem::path kCard = cores::testing::kLocalData / "aquariusplus/sdcard";
constexpr int kPrompt = 200; // frames to "Press RETURN key to start"

Bytes bytes(std::string_view text) { return {text.begin(), text.end()}; }

// ---- the coprocessor by itself ----

constexpr int kByte = 40;
constexpr int kThinking = 1000;

class Esp {
public:
  Esp() : esp_({{"hello.txt", 0x5921, 0x6000, bytes("Hello")}}, kByte, kThinking) {
    const std::array<devices::CardFile, 3> files = {{{"readme.txt", bytes("one\r\ntwo\nthree")},
                                                     {"Games/A Long Name.aqx", bytes("game")},
                                                     {"zoo.bin", Bytes(1000, 7)}}};
    card_ = devices::DiskImage::open(devices::make_fat32_card(files));
    esp_.power_on(*Calendar::from_text("2024-07-28 12:34:56"));
    esp_.insert(card_, false);
  }

  Bytes ask(std::initializer_list<int> start, std::string_view text = {}, bool ends = false) {
    esp_.start_command();
    for (const int value : start) {
      send(static_cast<std::uint8_t>(value));
    }
    for (const char letter : text) {
      send(static_cast<std::uint8_t>(letter));
    }
    if (ends) {
      send(0);
    }
    now_ += kThinking * 1000;
    Bytes answer;
    while (esp_.has_answer(now_)) {
      answer.push_back(esp_.read(now_));
    }
    return answer;
  }
  // A command that ends in a name.
  Bytes name(std::initializer_list<int> start, std::string_view text) { return ask(start, text, true); }

  [[nodiscard]] Coprocessor& operator*() { return esp_; }
  [[nodiscard]] devices::DiskImage& card() { return *card_; }
  [[nodiscard]] std::int64_t now() const { return now_; }
  void send(std::uint8_t value) { esp_.write(value, now_ += kByte); }

private:
  Coprocessor esp_;
  std::shared_ptr<devices::DiskImage> card_;
  std::int64_t now_ = 0;
};

Bytes error(int code) { return {static_cast<std::uint8_t>(code)}; }

// ---- the machine ----

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!@#$%^&*()_+{}|:\"~<>?";
  constexpr std::string_view kKeys = "1234567890-=[]\\;'`,./";
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kKeys[shifted]);
    } else if (character == '\n') {
      machine.press({"Key Return"});
      machine.run(20);
    } else {
      machine.type(
          std::string(1, character >= 'a' && character <= 'z' ? static_cast<char>(character - 32) : character));
    }
  }
}

bool shows(TestMachine& machine, std::string_view text) {
  constexpr std::size_t kCells = std::size_t{40} * 25;
  std::string screen;
  for (std::size_t at = 0; at < kCells; ++at) {
    screen += static_cast<char>(machine.peek(static_cast<std::uint16_t>(at), "Text"));
  }
  return screen.find(text) != std::string::npos;
}

void start_basic(TestMachine& machine) {
  machine.run(kPrompt);
  machine.press({"Key Return"});
  machine.run(60);
  REQUIRE(shows(machine, "plusBASIC v0.71p"));
}

} // namespace

TEST_CASE("Aquarius+ coprocessor reads, writes and lists files", "[aquariusplus]") {
  Esp esp;
  CHECK(esp.ask({0x02}) == Bytes{'V', '1', '.', '8', 0});
  CHECK(esp.ask({0x03, 0}) == [] {
    Bytes b = bytes("0"
                    "20240728123456");
    b[0] = 0;
    b.push_back(0);
    return b;
  }());
  CHECK(esp.name({0x10, 0}, "readme.txt") == Bytes{0});
  CHECK(esp.ask({0x12, 0, 3, 0}) == Bytes{0, 3, 0, 'o', 'n', 'e'});
  CHECK(esp.ask({0x15, 0}) == Bytes{0, 3, 0, 0, 0});
  CHECK(esp.ask({0x14, 0, 5, 0, 0, 0}) == Bytes{0});
  CHECK(esp.ask({0x21, 0, 80, 0}) == Bytes{0, 't', 'w', 'o', 0});
  CHECK(esp.ask({0x21, 0, 80, 0}) == Bytes{0, 't', 'h', 'r', 'e', 'e', 0});
  CHECK(esp.ask({0x21, 0, 80, 0}) == error(-4));
  CHECK(esp.ask({0x23, 0, 0xFB, 0xFF, 0xFF, 0xFF, 2}) == Bytes{0, 9, 0, 0, 0});
  CHECK(esp.ask({0x11, 0}) == Bytes{0});
  CHECK(esp.ask({0x11, 0}) == error(-3));
  CHECK(esp.name({0x10, 0}, "nothing") == error(-1));

  CHECK(esp.name({0x1C}, "GAMES") == Bytes{0});
  CHECK(esp.ask({0x1E}) == [] {
    Bytes b = {0};
    for (const char c : std::string_view("/GAMES"))
      b.push_back(static_cast<std::uint8_t>(c));
    b.push_back(0);
    return b;
  }());
  CHECK(esp.name({0x10, 0x09}, "saved.dat") == Bytes{0});
  CHECK(esp.ask({0x13, 0, 4, 0, 1, 2, 3, 4}) == Bytes{0, 4, 0});
  CHECK(esp.ask({0x1F}) == Bytes{0});
  CHECK(devices::read_fat32_file(esp.card(), "Games/saved.dat", 100) == Bytes{1, 2, 3, 4});
  CHECK(esp.name({0x10, 0x29}, "saved.dat") == error(-5));
  CHECK(esp.name({0x1B}, "Inside") == Bytes{0});
  CHECK(esp.name({0x19}, "saved.dat") == Bytes{0});

  const auto listed = [&](int flags, std::string_view path) {
    std::vector<std::string> names;
    CHECK(esp.name({0x22, flags, 0, 0}, path) == Bytes{0});
    for (Bytes entry = esp.ask({0x18, 0}); entry.size() > 10; entry = esp.ask({0x18, 0})) {
      names.emplace_back(entry.begin() + 10, entry.end() - 1);
    }
    CHECK(esp.ask({0x18, 0}) == error(-4));
    CHECK(esp.ask({0x17, 0}) == Bytes{0});
    return names;
  };
  CHECK(listed(4, "") == std::vector<std::string>{"..", "Inside", "A Long Name.aqx"});
  CHECK(listed(0, "/") == std::vector<std::string>{"Games", "readme.txt", "zoo.bin"});
  CHECK(listed(1, "/*.TXT") == std::vector<std::string>{"Games", "readme.txt"});
  CHECK(listed(0, "esp:") == std::vector<std::string>{"hello.txt"});
}

TEST_CASE("Aquarius+ coprocessor keeps its own files apart and answers in time", "[aquariusplus]") {
  Esp esp;
  CHECK(esp.name({0x10, 0}, "esp:HELLO.txt") == Bytes{0});
  CHECK(esp.ask({0x12, 0, 0xFF, 0xFF}) == Bytes{0, 5, 0, 'H', 'e', 'l', 'l', 'o'});
  CHECK(esp.ask({0x13, 0, 1, 0, 1}) == error(-9));
  CHECK(esp.name({0x10, 0}, "esp:hello.txt") == error(-2)); // one at a time
  CHECK(esp.name({0x19}, "esp:hello.txt") == error(-9));
  CHECK(esp.name({0x10, 0}, "http://example.com/") == error(-1));
  CHECK(esp.ask({0x0C}) == error(-1));
  (*esp).move_mouse(40, 21, 3, 2);
  CHECK(esp.ask({0x0C}) == Bytes{0, 10, 0, 5, 2, 3});
  Coprocessor::Pad pad;
  pad.sticks = {-127, -64, 63, 127};
  pad.triggers = {12, 250};
  pad.buttons = 0x1234;
  (*esp).set_pad(0, pad);
  CHECK(esp.ask({0x0E, 0}) == Bytes{0, 0x81, 0xC0, 0x3F, 0x7F, 12, 250, 0x34, 0x12});
  CHECK(esp.ask({0x0E, 9}) == error(-1));
  CHECK(esp.ask({0x77}).empty());

  // An answer comes after a while, a byte at a time.
  (*esp).start_command();
  esp.send(0x02);
  const std::int64_t first = esp.now() + kByte + kThinking;
  CHECK_FALSE((*esp).has_answer(first - 1));
  CHECK((*esp).has_answer(first));
  CHECK((*esp).read(first) == 'V');
  CHECK_FALSE((*esp).has_answer(first + kByte - 1));
  CHECK((*esp).has_answer(first + kByte));

  // Files of a card that has gone can't be read, and there is no disk.
  Esp other;
  CHECK(other.name({0x10, 2}, "zoo.bin") == Bytes{0});
  (*other).insert(nullptr, false);
  CHECK(other.ask({0x12, 0, 1, 0}) == error(-6));
  CHECK(other.name({0x10, 0}, "zoo.bin") == error(-7));
}

TEST_CASE("Aquarius+ programs are put on a card that starts them", "[aquariusplus]") {
  const Bytes program = bytes("10 PRINT\n");
  const std::array<emu::NamedFile, 3> files = {
      {{"Demo/data.scr", program}, {"Demo/run-me.bas", program}, {"Demo/other.aqx", program}}};
  const auto made = card_with(files);
  REQUIRE(made);
  CHECK(is_card_image(*made));
  const auto image = devices::DiskImage::open(*made);
  CHECK(devices::read_fat32_file(*image, "autoexec", 100) == bytes("10 CD \"/Demo\":RUN \"run-me.bas\"\r\n"));
  CHECK(devices::read_fat32_file(*image, "Demo/data.scr", 100) == program);
  CHECK_FALSE(card_with(std::span(files).first(1)));
  CHECK_FALSE(is_card_image(program));
  CHECK_THROWS(read_built_in_files(program));
}

TEST_CASE("Aquarius+ picture puts text, tiles and sprites in their order", "[aquariusplus]") {
  Video video;
  video.power_on();
  const auto set = [&](int index, int value) { video.write(index, static_cast<std::uint8_t>(value)); };
  const auto colour = [&](int palette, int entry, int green_blue, int red) {
    set(0x0A, (palette * 16 + entry) * 2);
    set(0x0B, green_blue);
    set(0x0A, (palette * 16 + entry) * 2 + 1);
    set(0x0B, red);
  };
  const auto frame = [&] {
    for (int line = 0; line < Video::kLines; ++line) {
      video.start_line(line);
      video.draw_to(Video::kDotsPerLine);
    }
  };
  // The colour of a dot of the 320 by 200.
  const auto at = [&](int x, int y) {
    return video.pixels()[static_cast<std::size_t>(y + 16) * Video::kVisibleWidth + 32 +
                          static_cast<std::size_t>(x) * 2] &
           0xFFFFFFu;
  };
  colour(0, 1, 0x00, 0x0F);
  colour(1, 2, 0xF0, 0x00);
  colour(2, 3, 0x0F, 0x00);
  constexpr std::uint32_t kRed = 0xFF0000;
  constexpr std::uint32_t kGreen = 0x00FF00;
  constexpr std::uint32_t kBlue = 0x0000FF;

  // Text in solid red over the first cell only, tile 256 in green with priority on the second row's first cell.
  video.write_text(0, 1);
  video.write_text(0x400, 0x10);
  for (std::size_t row = 0; row < 8; ++row) {
    video.characters()[8 + row] = 0xFF;
  }
  for (std::size_t place = 0; place < 32; ++place) {
    video.vram()[0x2000 + place] = 0x22;
    video.vram()[0x2020 + place] = 0x33;
  }
  video.vram()[0x80] = 0x00; // the tile map's second row
  video.vram()[0x81] = 0x51; // tile 256, palette 1, priority
  const auto sprite = [&](int number, int x, int y) {
    set(4, number);
    set(5, x);
    set(6, x >> 8);
    set(7, y);
    set(8, 0x01);
    set(9, 0xA1); // on, palette 2, tile 257
  };
  sprite(0, 4, 0);
  sprite(1, 4, 8);
  set(0, 0x01 | 0x02 | 0x08); // text, tiles and sprites
  frame();
  CHECK(at(0, 0) == kRed);
  CHECK(at(5, 0) == kBlue); // a sprite is before the text
  CHECK(at(0, 9) == kGreen);
  CHECK(at(5, 9) == kGreen); // the tile's priority hides the sprite
  CHECK(at(10, 9) == kBlue);
  set(0, 0x01 | 0x02 | 0x08 | 0x10); // the text in front
  frame();
  CHECK(at(5, 0) == kRed);
  CHECK(at(10, 1) == kBlue);

  // The interrupts: the line chosen, and the vertical blank.
  set(0x0F, 3);
  set(0x0E, 3);
  set(0x0D, 100);
  int first = -1;
  for (int line = 0; line < Video::kLines; ++line) {
    video.start_line(line);
    if (video.interrupt() && first < 0) {
      first = line;
      CHECK(video.read(0x0F) == 2);
      set(0x0F, 2);
      CHECK_FALSE(video.interrupt());
    }
  }
  CHECK(first / 2 == 100);
  CHECK(video.read(0x0F) == 1);
}

TEST_CASE("Aquarius+ starts BASIC on both models and has every control (local)", "[aquariusplus][local]") {
  for (const char* model : {"standard", "mini"}) {
    TestMachine machine("aquariusplus", model);
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.94).epsilon(0.0001));
    start_basic(machine);
    type(machine, "print 6*7\n");
    CHECK(shows(machine, " 42"));
    type(machine, "print date$;time$\n");
    CHECK(shows(machine, "240728120"));
    cores::testing::check_controls(machine);
  }
}

TEST_CASE("Aquarius+ composes two characters into one", "[aquariusplus]") {
  CHECK(compose('"', 'a') == 0xE4);
  CHECK(compose('a', '"') == 0xE4);
  CHECK(compose('1', '2') == 0xBD);
  CHECK(compose('q', 'z') == 'z'); // they make nothing
}

TEST_CASE("Aquarius+ right Alt composes the next two characters (local)", "[aquariusplus][local]") {
  TestMachine machine("aquariusplus", "standard");
  start_basic(machine);
  type(machine, "print asc(\"");
  machine.press({"Key Right Alt", "Key `"});
  machine.press({"Key E"}); // e with a grave accent
  type(machine, "\")\n");
  CHECK(shows(machine, " 232"));
}

TEST_CASE("Aquarius+ keys give their characters (local)", "[aquariusplus][local]") {
  TestMachine machine("aquariusplus", "standard");
  start_basic(machine);
  for (const std::string_view line :
       {"abcdefghijklmnopqrstuvwxyz", "0123456789-=[]\\;',./`", "!@#$%^&*()_+{}|:\"~<>?"}) {
    INFO(line);
    type(machine, line);
    machine.run(5);
    CHECK(shows(machine, line));
    type(machine, "\n");
  }
  for (const char* pad : {"7", "8", "9", "/", "*", "-", "+", "."}) {
    machine.press({std::string("Key Keypad ") + pad});
  }
  CHECK(shows(machine, "789/*-+."));
  type(machine, "\n");
  machine.press({"Key Caps Lock"});
  type(machine, "xyzzy");
  CHECK(shows(machine, "XYZZY"));
  machine.press({"Key Ctrl", "Key Esc"});
  machine.run(kPrompt);
  CHECK(shows(machine, "Press RETURN"));
}

TEST_CASE("Aquarius+ starts programs and cartridges by themselves (local)", "[aquariusplus][local]") {
  for (const char* file : {"games/Tetris/tetris.aqx", "games/Templeman/BCII/BC2-SE.ROM"}) {
    const auto path = kCard / file;
    if (!std::filesystem::exists(path)) {
      SKIP("no local Aquarius+ programs");
    }
    TestMachine machine("aquariusplus", "standard");
    machine.insert("sd", cores::testing::read_file(path), path.filename().string());
    machine.run(600);
    if (std::string_view(file).ends_with("ROM")) {
      CHECK(shows(machine, "Roy Templeman"));
    } else {
      const emu::VideoView view = machine.session().core().video();
      const std::set<std::uint32_t> colours(view.pixels, view.pixels + view.width * view.height);
      CHECK(colours.size() > 10); // its tiles; BASIC's screen has two
    }
  }
  TestMachine machine("aquariusplus", "standard");
  machine.insert("cartridge", cores::testing::read_file(kCard / "games/Templeman/Convoy/CONVOY.ROM"), "CONVOY.ROM");
  machine.run(500);
  CHECK(shows(machine, "Roy Templeman"));
}

TEST_CASE("Aquarius+ saves a program on a card and loads it back (local)", "[aquariusplus][local]") {
  TestMachine machine("aquariusplus", "standard");
  const std::array<devices::CardFile, 1> files = {{{"note.txt", bytes("hello")}}};
  machine.insert("sd", devices::make_fat32_card(files), "card.img");
  start_basic(machine);
  type(machine, "10 print \"it came back\"\nsave \"mine.baq\"\nnew\nload \"mine.baq\"\nrun\n");
  CHECK(shows(machine, "it came back"));
  type(machine, "dir\n");
  CHECK(shows(machine, "note.txt"));
  const auto written = machine.session().core().service<emu::MediaBay>()->written(0, 0);
  REQUIRE(written);
  CHECK(written->extension == "img");
  CHECK_FALSE(devices::read_fat32_file(*devices::DiskImage::open(written->image), "mine.baq", 1000).empty());
}

TEST_CASE("Aquarius+ loads tapes in real time and accelerated, and saves them (local)", "[aquariusplus][local]") {
  const auto path = kCard / "games/Templeman/10Liners/2019/invader.CAQ";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Aquarius+ programs");
  }
  Bytes first;
  int real_time = 0;
  for (const bool accelerate : {false, true}) {
    TestMachine machine("aquariusplus", "standard", {{"accelerate", accelerate}});
    start_basic(machine);
    machine.insert("tape", cores::testing::read_file(path), "invader.caq");
    type(machine, "cload\n\n");
    machine.press({"Play Tape"});
    int frames = 0;
    for (; frames < 1500 && machine.session().core().service<emu::TapeDeckStatus>()->playing(); ++frames) {
      machine.run(1);
    }
    CHECK(shows(machine, "Found: 10Line"));
    const Bytes program = machine.memory(0x3900, 0x200);
    if (accelerate) {
      CHECK(program == first);
      CHECK(frames * 4 < real_time);
    } else {
      first = program;
      real_time = frames;
    }
  }

  TestMachine machine("aquariusplus", "standard");
  start_basic(machine);
  type(machine, "10 print \"it came back\"\n");
  machine.insert("tape", machine.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
  type(machine, "csave \"one\"\n");
  machine.press({"Record Tape"});
  type(machine, "\n");
  machine.run(900);
  machine.press({"Stop Tape"});
  machine.press({"Rewind Tape"});
  type(machine, "new\ncload\n\n");
  machine.press({"Play Tape"});
  machine.run(900);
  type(machine, "run\n");
  CHECK(shows(machine, "it came back"));
}

TEST_CASE("Aquarius+ processor has its speeds (local)", "[aquariusplus][local]") {
  // The passes of a loop of 24 cycles in a hundred frames.
  const auto passes = [](const char* model, std::uint8_t speed) {
    TestMachine machine("aquariusplus", model);
    machine.run(kPrompt);
    constexpr std::uint16_t kProgram = 0xB000;
    const Bytes code = {0xF3, 0x3E, speed, 0xD3, 0xFB, 0x21, 0,    0,    0xDD, 0x21, 0,
                        0, // DI, the speed, HL and IX to 0
                        0x23, 0x7C, 0xB5,  0xC2, 0x0C, 0xB0, 0xDD, 0x23, 0xC3, 0x0C, 0xB0}; // HL up, IX at each 65536th
    auto* domains = machine.session().core().service<emu::MemoryDomains>();
    for (std::size_t at = 0; at < code.size(); ++at) {
      domains->find("System Bus")->poke(kProgram + at, code[at]);
    }
    auto* debug = machine.session().core().service<emu::Debuggable>();
    debug->set_register("PC", kProgram);
    machine.run(100);
    double count = 0;
    for (const auto& reg : debug->registers()) {
      count += static_cast<double>(reg.value) * (reg.name == "IX" ? 65536.0 : reg.name == "HL" ? 1.0 : 0.0);
    }
    return count;
  };
  const double normal = passes("standard", 0);
  CHECK(normal == Catch::Approx(100 * 238'875 / 4.0 / 24).epsilon(0.001)); // INC HL 6, LD A,H 4, OR L 4, JP 10
  CHECK(passes("standard", 4) == Catch::Approx(2 * normal).epsilon(0.001));
  CHECK(passes("standard", 8) == Catch::Approx(normal).epsilon(0.001)); // a Z80 of its own can't
  CHECK(passes("mini", 8) == Catch::Approx(8 * normal).epsilon(0.001));
}

TEST_CASE("Aquarius+ replays from a state (local)", "[aquariusplus][local]") {
  const auto path = kCard / "games/Tetris/tetris.aqx";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Aquarius+ programs");
  }
  for (const char* model : {"standard", "mini"}) {
    TestMachine machine("aquariusplus", model);
    machine.insert("sd", cores::testing::read_file(path), "tetris.aqx");
    cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
      return frame % 40 < 3 ? std::vector<std::string>{"P1 Left"} : std::vector<std::string>{};
    });
  }
}
