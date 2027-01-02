// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Mega Drive's cartridge boards, controllers and signal processor by themselves, and the consoles with their
// cartridges (local). Their own test cartridge is in tests/roms/megadrive.

#include "cores/megadrive/cartridge.h"
#include "cores/megadrive/controllers.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/cpu/ssp1601/ssp1601.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using namespace cores::megadrive;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/megadriv/unpacked";

void put(std::vector<std::uint8_t>& image, std::size_t place, std::string_view text) {
  for (const char letter : text) {
    image[place++] = static_cast<std::uint8_t>(letter);
  }
}

// Each 64K begins with its number.
std::vector<std::uint8_t> numbered(std::size_t pages) {
  std::vector<std::uint8_t> image(pages << 16);
  for (std::size_t page = 0; page < pages; ++page) {
    image[page << 16] = static_cast<std::uint8_t>(page >> 8);
    image[(page << 16) + 1] = static_cast<std::uint8_t>(page);
  }
  put(image, 0x100, "SEGA MEGA DRIVE ");
  put(image, 0x190, "J6M");
  put(image, 0x1F0, "JUE");
  return image;
}

// With 8K of RAM on the odd bytes, as the header says.
void add_ram(std::vector<std::uint8_t>& image) {
  put(image, 0x1B0, "RA");
  constexpr std::array<std::uint8_t, 10> kPlace = {0xF8, 0x20, 0x00, 0x20, 0x00, 0x01, 0x00, 0x20, 0x3F, 0xFF};
  std::ranges::copy(kPlace, image.begin() + 0x1B2);
}

constexpr std::uint16_t kOpen = 0x1234;

// A program for the SSP1601 and what it writes to its ports.
struct Bench {
  std::vector<std::uint16_t> program;
  std::array<std::uint16_t, 8> ports{};
  devices::Ssp1601<Bench> cpu{*this};

  explicit Bench(std::initializer_list<std::uint16_t> words, int instructions) : program(words) {
    cpu.reset(0);
    for (int count = 0; count < instructions; ++count) {
      cpu.execute();
    }
  }
  std::uint16_t dsp_read(std::uint16_t address) { return address < program.size() ? program[address] : 0; }
  std::uint16_t dsp_port_read(int port) { return ports[static_cast<std::size_t>(port)]; }
  void dsp_port_write(int port, std::uint16_t value) { ports[static_cast<std::size_t>(port)] = value; }
};

} // namespace

TEST_CASE("Mega Drive: what a file and its header say", "[megadrive]") {
  const auto image = numbered(8);
  const Header header = read_header(image);
  CHECK(header.devices.find('6') != std::string::npos);
  CHECK(header.devices.find('M') != std::string::npos);
  CHECK(header.regions == (Header::kJapan | Header::kAmerica | Header::kEurope));
  CHECK(as_in_cartridge(image) == image);

  auto swapped = image;
  for (std::size_t at = 0; at < swapped.size(); at += 2) {
    std::swap(swapped[at], swapped[at + 1]);
  }
  CHECK(as_in_cartridge(swapped) == image);

  // a Super Magic Drive's: 512 bytes, and then in each 16K the odd bytes first
  std::vector<std::uint8_t> copied(512);
  copied[0] = static_cast<std::uint8_t>(image.size() / 0x4000);
  copied[1] = 3;
  copied[8] = 0xAA;
  copied[9] = 0xBB;
  copied[10] = 6;
  for (std::size_t block = 0; block < image.size(); block += 0x4000) {
    for (const std::size_t odd : {std::size_t{1}, std::size_t{0}}) {
      for (std::size_t at = odd; at < 0x4000; at += 2) {
        copied.push_back(image[block + at]);
      }
    }
  }
  CHECK(as_in_cartridge(copied) == image);
}

TEST_CASE("Mega Drive: a plain cartridge and its RAM", "[megadrive]") {
  auto image = numbered(8);
  add_ram(image);
  Cartridge cartridge;
  cartridge.insert(image, find_game(image));
  cartridge.power_on();
  CHECK(cartridge.read(0x050000, kOpen) == 5);
  cartridge.write(0x200000, 0x5A5A, 1);
  CHECK((cartridge.read(0x200000, kOpen) & 0xFF) == 0x5A);
  cartridge.store_kept();
  CHECK_FALSE(cartridge.kept().empty());
}

TEST_CASE("Mega Drive: Sega's banks", "[megadrive]") {
  const auto image = numbered(80); // 5 MB
  Cartridge cartridge;
  cartridge.insert(image, find_game(image));
  REQUIRE(cartridge.board() == Board::Banked);
  cartridge.power_on();
  CHECK(cartridge.read(0x080000, kOpen) == 8);
  cartridge.write_register(0xA130F2, 9, 1); // the second 512K
  CHECK(cartridge.read(0x080000, kOpen) == 72);
  CHECK(cartridge.read(0x0F0000, kOpen) == 79);
  CHECK(cartridge.read(0x000000, kOpen) == 0);
}

TEST_CASE("Mega Drive: the pads' lines", "[megadrive]") {
  Pad pad;
  constexpr unsigned kHeld = Player::kUp | Player::kB | Player::kA | Player::kX;
  pad.set_th(true, 0);
  CHECK((pad.lines(kHeld, 0) & 0x3F) == 0x2E); // C B right left down up
  pad.set_th(false, 100);
  CHECK((pad.lines(kHeld, 100) & 0x3F) == 0x22); // start A nought nought down up
  pad.set_th(true, 200);
  pad.set_six(true);
  std::int64_t clock = 10'000'000;
  for (int fall = 0; fall < 3; ++fall) {
    pad.set_th(false, clock += 200);
    if (fall == 2) {
      CHECK((pad.lines(kHeld, clock) & 0x0F) == 0); // which says that there are six
    }
    pad.set_th(true, clock += 200);
  }
  CHECK((pad.lines(kHeld, clock) & 0x0F) == 0x0B); // mode X Y Z
  clock += 10'000'000;                             // it forgets how far it was
  CHECK((pad.lines(kHeld, clock) & 0x0F) == 0x0E);
}

TEST_CASE("Mega Drive: the Menacer counts lines with light, and its buttons", "[megadrive][lightgun]") {
  using namespace vitrine::cores::megadrive;
  Menacer gun;
  CHECK((gun.lines() & 0x4F) == 0x40); // a program knows it by four low lines
  gun.set_lines(false, true, GunHand::kTrigger | GunHand::kStart);
  CHECK((gun.lines() & 0x4F) == 0x4A); // TL keeps TH up
  gun.set_lines(true, false, 0);
  gun.set_lines(false, false, 0);
  for (int line = 0; line < 7; ++line) {
    gun.light();
  }
  CHECK((gun.lines() & kTh) != 0);
  gun.light();
  gun.light();
  CHECK((gun.lines() & kTh) == 0);
  gun.set_lines(true, false, 0);
  CHECK((gun.lines() & 0x4F) == 0x40);
}

TEST_CASE("Mega Drive: a Justifier is known by its lines, and answers when it is chosen", "[megadrive][lightgun]") {
  using namespace vitrine::cores::megadrive;
  Justifiers guns;
  CHECK((guns.lines(0, 0, 0) & 0x0F) == 0);
  guns.set_lines(false, true, true);
  CHECK((guns.lines(0, 0, 0) & 0x0F) == 3);
  guns.set_lines(true, false, false); // the first
  CHECK((guns.lines(GunHand::kTrigger, GunHand::kStart, 0) & 0x0F) == 2);
  guns.light(1, 100);
  CHECK((guns.lines(0, 0, 101) & kTh) != 0);
  guns.light(0, 100);
  CHECK((guns.lines(0, 0, 101) & kTh) == 0);
  CHECK((guns.lines(0, 0, 200) & kTh) != 0);
  guns.set_lines(true, true, false); // the second
  CHECK((guns.lines(GunHand::kTrigger, GunHand::kStart, 200) & 0x0F) == 1);
}

TEST_CASE("Mega Drive: Lethal Enforcers marks where the Justifier points (local)", "[megadrive][lightgun]") {
  TestMachine machine("megadrive", "genesis");
  machine.insert_file("cartridge", kCartridges / "lethalenu.md");
  auto& session = machine.session();
  const auto& controls = session.controller();
  const auto play = [&](const char* button, int x, int y, int frames) {
    auto input = session.make_input();
    if (button != nullptr) {
      input.set_pressed(controls.find_button(button).value(), true);
    }
    input.set_axis(controls.find_axis("Gun 1 X").value(), x * 1024 / 256);
    input.set_axis(controls.find_axis("Gun 1 Y").value(), y * 1024 / 224);
    for (int frame = 0; frame < frames; ++frame) {
      session.run_frame(input);
    }
  };
  const auto shoot = [&](int x, int y) {
    play(nullptr, x, y, 40);
    play("Gun 1 Trigger", x, y, 5);
    play(nullptr, x, y, 20);
  };
  play(nullptr, 128, 112, 900);
  for (const auto& [button, wait] : {std::pair{"P1 Start", 200}, {"P1 Start", 100}, {"P1 Up", 20}, {"P1 Start", 200}}) {
    play(button, 128, 112, 10);
    play(nullptr, 128, 112, wait);
  }
  shoot(128, 112); // the game adjusts itself by two
  shoot(128, 112);
  for (const auto& [x, y] : {std::pair{48, 60}, {192, 160}}) {
    shoot(x, y);
    const auto video = session.core().video();
    int near = 0;
    for (int row = y - 10; row <= y + 10; ++row) {
      for (int column = x - 12; column <= x + 12; ++column) {
        const std::uint32_t dot = video.pixels[row * video.pitch + column];
        near += (dot >> 16 & 0xFF) > 150 && (dot >> 8 & 0xFF) < 100 ? 1 : 0;
      }
    }
    CHECK(near > 15); // the whole of its ring, within the 6 dots that the game itself wavers by
  }
}

TEST_CASE("SSP1601: moves, sums, products and jumps", "[ssp1601]") {
  // ldi x,3; ldi y,-5; ld a,p; ld ext0,a
  const Bench product({0x0810, 3, 0x0820, 0xFFFB, 0x0037, 0x0083}, 4);
  CHECK(product.cpu.accumulator() == static_cast<std::uint32_t>(-15 * 2));
  // ldi a,1234h; ld 45h,a; ldi a,0; ld a,45h; ld ext1,a
  Bench memory({0x0830, 0x1234, 0x0E45, 0x0830, 0, 0x0645, 0x0093}, 5);
  CHECK(memory.cpu.ram()[0x45] == 0x1234);
  CHECK(memory.ports[1] == 0x1234);
}

TEST_CASE("Mega Drive: a cartridge of each board starts", "[megadrive]") {
  struct Game {
    const char* name;
    const char* model;
  };
  // plain ones; Sega's banks; the SVP; serial memories; J-Cart; the odd ones; unlicensed boards
  for (const Game& game : {Game{"sonic", "genesis"},      Game{"gunstaru", "genesis"},   Game{"goldnaxe", "genesis"},
                           Game{"tf4", "megadrive"},      Game{"ssf2u", "genesis"},      Game{"vru", "genesis"},
                           Game{"wboymw", "megadrive"},   Game{"nbajamte", "genesis"},   Game{"nbajam1", "genesis"},
                           Game{"brianl96", "megadrive"}, Game{"micromc2", "megadrive"}, Game{"microm96", "megadrive"},
                           Game{"sampras", "megadrive"},  Game{"tplay96", "genesis"},    Game{"quacksht", "genesis"},
                           Game{"sk", "genesis"},         Game{"sonic3u", "genesis"},    Game{"landstlku", "genesis"},
                           Game{"squirrel", "genesis"},   Game{"lionkin3", "genesis"},   Game{"earthdef", "genesis"},
                           Game{"beggarp", "genesis"}}) {
    DYNAMIC_SECTION(game.name) {
      TestMachine machine("megadrive", game.model);
      machine.insert_file("cartridge", kCartridges / (std::string(game.name) + ".md"));
      machine.run(500);
      const auto before = machine.picture();
      const int lit = machine.lit_pixels();
      machine.press({"P1 Start"}, 8, 200);
      machine.press({"P1 Start"}, 8, 200);
      machine.press({"P1 A"}, 8, 200);
      CHECK(std::max(lit, machine.lit_pixels()) > 1000);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Mega Drive: every console plays", "[megadrive]") {
  for (const char* model : {"genesis", "megadrive", "genesis2", "megadrive2", "nomad", "genesis3"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("megadrive", model);
      machine.insert_file("cartridge", kCartridges / "sonic2.md");
      machine.run(750); // the title is there
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 8, 400);
      CHECK(machine.rows_changed(before) > 100);
    }
  }
}

TEST_CASE("Mega Drive: a cartridge in Sonic & Knuckles' own slot", "[megadrive]") {
  TestMachine machine("megadrive", "genesis");
  machine.insert_file("cartridge", kCartridges / "sk.md");
  machine.insert_file("locked", kCartridges / "sonic3u.md");
  machine.run(700);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("Mega Drive: the same after going back to a state", "[megadrive][determinism]") {
  const auto play = [](int frame) {
    return frame % 90 < 6 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Right", "P1 B"};
  };
  for (const char* name : {"sonic2", "vru"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("megadrive", "genesis");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".md"));
      cores::testing::check_replay(machine, 1000, play);
    }
  }
}

TEST_CASE("Mega Drive: the picture of a television", "[megadrive]") {
  TestMachine machine("megadrive", "genesis");
  machine.insert_file("cartridge", kCartridges / "sonic.md");
  machine.run(900);
  const auto clean = machine.picture();
  const auto before = machine.session().core().video();
  auto settings = machine.session().settings();
  CHECK(settings.get_string("signal") == "Clean");
  settings.set("signal", "Composite");
  machine.session().put_settings(settings); // changes what is on the screen at once
  const auto after = machine.session().core().video();
  CHECK(after.width == before.width);
  CHECK(after.height == before.height);
  CHECK(machine.rows_changed(clean) > 100);
  machine.run(2);
  CHECK(machine.lit_pixels() > 1000);
}
