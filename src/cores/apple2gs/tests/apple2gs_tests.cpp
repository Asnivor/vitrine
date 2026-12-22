// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/block_disk.h"
#include "cores/apple2gs/keyboard.h"
#include "cores/apple2gs/machine.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <string>

using namespace vitrine;
namespace gs = vitrine::cores::apple2gs;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

// ---- a machine with a program for its ROM ----

// `program` is at $F000 of bank $FF, in emulation mode, and the reset vector points to it.
std::unique_ptr<gs::Machine> with_program(std::vector<std::uint8_t> program, gs::Model model = gs::Model::Rom01) {
  gs::Roms roms;
  roms.system.assign(0x40000, 0xEA);
  std::ranges::copy(program, roms.system.begin() + 0x3F000);
  roms.system[0x3FFFC] = 0x00;
  roms.system[0x3FFFD] = 0xF0;
  // The microcontroller loops at once: its reset lets the 65816 go.
  roms.keyboard.assign(model == gs::Model::Rom03 ? 0x1000 : 0xC00, 0xEA);
  const std::size_t size = roms.keyboard.size();
  const std::uint32_t start = 0x2000 - static_cast<std::uint32_t>(size);
  roms.keyboard[0] = 0x80; // BRA *
  roms.keyboard[1] = 0xFE;
  roms.keyboard[size - 2] = static_cast<std::uint8_t>(start);
  roms.keyboard[size - 1] = static_cast<std::uint8_t>(start >> 8);
  roms.characters.assign(0x800, 0);
  return std::make_unique<gs::Machine>(model, 0, std::move(roms));
}

// ---- the whole core with its firmware ----

std::unique_ptr<host::Session> machine(std::string_view model, std::string_view drives35 = "auto") {
  const auto* factory = cores::find_core("apple2gs");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  sync.set_from_string("model", model);
  sync.set_from_string("drives35", drives35);
  try {
    return std::make_unique<host::Session>(*factory, sync, settings, options);
  } catch (const std::runtime_error& ex) {
    if (std::string_view(ex.what()).starts_with("The Apple IIGS needs ")) {
      SKIP(ex.what());
    }
    throw;
  }
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void hold(host::Session& s, std::initializer_list<std::string_view> names, int frames) {
  auto input = s.make_input();
  for (const auto name : names) {
    const auto button = s.core().controller().find_button(name);
    REQUIRE(button);
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(input);
  }
}

void type(host::Session& s, std::string_view text) {
  for (const char c : text) {
    std::string name = std::string("Key ") + c;
    if (c == '\n') {
      name = "Key Return";
    } else if (c == ' ') {
      name = "Key Space";
    }
    if (c == '*') {
      hold(s, {"Key Shift", "Key 8"}, 4);
    } else {
      hold(s, {name}, 4);
    }
    run(s, 4);
  }
}

std::string screen(host::Session& s) {
  emu::MemoryDomain* ram = nullptr;
  for (auto* domain : s.core().service<emu::MemoryDomains>()->domains()) {
    if (domain->name() == "Mega II RAM") {
      ram = domain;
    }
  }
  REQUIRE(ram != nullptr);
  std::string text;
  for (unsigned row = 0; row < 24; ++row) {
    for (unsigned column = 0; column < 40; ++column) {
      const auto raw = ram->peek(0x400 + 128 * (row % 8) + 40 * (row / 8) + column) & 127;
      text.push_back(static_cast<char>(raw < 0x20 ? raw + 0x40 : raw));
    }
    text.push_back('\n');
  }
  return text;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The first file of the TOSEC set whose name starts with `name`.
std::filesystem::path tosec(std::string_view name) {
  const auto root = kLocal / "apple2gs/tosec";
  if (std::filesystem::exists(root)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
      if (entry.is_regular_file() && entry.path().filename().string().starts_with(name)) {
        return entry.path();
      }
    }
  }
  SKIP("No local " << name);
}

void insert(host::Session& s, std::size_t slot, const std::filesystem::path& path) {
  s.insert_media(slot, read_file(path), path.filename().string());
}

} // namespace

TEST_CASE("The Apple IIGS keyboard has every key once and its rows line up", "[apple2gs]") {
  std::set<std::string> names;
  std::set<int> codes;
  for (const auto& key : gs::keys()) {
    CHECK(names.insert(key.name).second);
    CHECK(codes.insert(key.code).second);
  }
  CHECK(names.size() == 80);
  const auto rows = gs::keyboard_rows();
  REQUIRE(rows.size() == 6);
  for (std::size_t i = 1; i < rows.size(); ++i) {
    float width = 0;
    for (const auto& key : rows[i].keys) {
      width += key.width;
      CHECK((key.control.empty() || names.contains(key.control.substr(4))));
    }
    // The keypad's Enter is two rows high, so the bottom row is one key shorter.
    const float whole = i == 5 ? width + 1.0f : width;
    CHECK(whole > 18.3f);
    CHECK(whole < 19.0f);
  }
}

TEST_CASE("An Apple IIGS hard disk image keeps its header and what is written", "[apple2gs]") {
  std::vector<std::uint8_t> file(64 + 512 * 4);
  std::ranges::copy(std::string_view("2IMGTEST"), file.begin());
  file[8] = 64;
  file[10] = 1;
  file[12] = 1; // ProDOS order
  file[20] = 4;
  file[24] = 64;
  file[29] = 8;
  file[64 + 512] = 0x55;
  auto disk = gs::BlockDisk::load(file, "2mg");
  REQUIRE(disk.blocks() == 4);
  CHECK(disk.block(1)[0] == 0x55);
  CHECK_FALSE(disk.written());
  std::vector<std::uint8_t> block(512, 0xA5);
  disk.write(3, block);
  const auto written = disk.written();
  REQUIRE(written);
  CHECK(written->size() == file.size());
  CHECK((*written)[64 + 512 * 3] == 0xA5);
  CHECK((*written)[0] == '2');
  CHECK_THROWS(gs::BlockDisk::load(std::vector<std::uint8_t>(1000), "hdv"));
}

TEST_CASE("The Apple IIGS runs ROM code at 2.86 MHz and at 1.02 MHz in slow mode", "[apple2gs]") {
  // LDA #speed, STA $C036, then NOPs round a loop.
  const auto cycles_in_a_frame = [](std::uint8_t speed) {
    std::vector<std::uint8_t> program(0x200, 0xEA);
    std::ranges::copy(std::initializer_list<std::uint8_t>{0xA9, speed, 0x8D, 0x36, 0xC0}, program.begin());
    std::ranges::copy(std::initializer_list<std::uint8_t>{0x4C, 0x05, 0xF0}, program.end() - 3);
    auto m = with_program(program);
    for (int i = 0; i < 20; ++i) {
      m->run_frame(false);
    }
    const auto before = m->cpu().cycles;
    m->run_frame(false);
    return m->cpu().cycles - before;
  };
  // A frame is 262 lines of 912 clocks: 65 Mega II cycles, or 182.4 cycles of five clocks.
  const auto fast = cycles_in_a_frame(0x80);
  CHECK(fast > 47780);
  CHECK(fast < 47800);
  const auto slow = cycles_in_a_frame(0x00);
  CHECK(slow >= 17028);
  CHECK(slow <= 17032);
}

TEST_CASE("Writes to the Apple IIGS's banks 0 and 1 are shadowed in slow RAM", "[apple2gs]") {
  auto m = with_program({0x4C, 0x00, 0xF0});
  for (int i = 0; i < 20; ++i) {
    m->run_frame(false);
  }
  m->poke(0x000400, 0x11);
  CHECK(m->peek(0xE00400) == 0x11);
  m->poke(0x012345, 0x22); // Super Hi-Res
  CHECK(m->peek(0x012345) == 0x22);
  CHECK(std::ranges::count(m->slow_ram(), std::uint8_t{0x22}) == 1);
  m->write(0x00C035, 0x7F);
  m->poke(0x000401, 0x33);
  CHECK(m->peek(0x000401) == 0x33);
  CHECK(m->peek(0xE00401) == 0x00);
  // With the I/O space out of the way too, $C000-$FFFF is plain RAM.
  m->poke(0x00C123, 0x44);
  CHECK(m->peek(0x00C123) == 0x44);
}

TEST_CASE("Every Apple IIGS model reaches BASIC and answers the keyboard (local)", "[apple2gs]") {
  for (const auto* model : {"rom00", "rom01", "rom03"}) {
    DYNAMIC_SECTION(model) {
      auto s = machine(model);
      run(*s, 420);
      INFO(screen(*s));
      REQUIRE(screen(*s).find("Check startup device!") != std::string::npos);
      hold(*s, {"Reset"}, 10);
      run(*s, 170);
      type(*s, "PRINT 6*7\n");
      run(*s, 10);
      INFO(screen(*s));
      REQUIRE(screen(*s).find("]print 6*7") != std::string::npos);
      CHECK(screen(*s).find("\n42 ") != std::string::npos);
    }
  }
}

TEST_CASE("The Apple IIGS control panel opens and its settings are in the battery RAM (local)", "[apple2gs]") {
  auto s = machine("rom01");
  run(*s, 420);
  hold(*s, {"Reset"}, 10);
  run(*s, 170);
  hold(*s, {"Key Control", "Key Open Apple"}, 4);
  hold(*s, {"Key Control", "Key Open Apple", "Key Esc"}, 6);
  run(*s, 40);
  INFO(screen(*s));
  CHECK(screen(*s).find("Control Panel") != std::string::npos);
  auto* battery = s->core().service<emu::SaveRam>();
  REQUIRE(battery != nullptr);
  const auto saved = battery->save_ram();
  CHECK(saved.size() == 256);
  CHECK(std::ranges::count(saved, std::uint8_t{0}) < 200); // the ROM's defaults
}

TEST_CASE("The Apple IIGS boots GS/OS from a 3.5-inch disk and from a hard disk (local)", "[apple2gs]") {
  // The Finder's menu bar is white; the desktop below it alternates white and blue pixels in 640 mode.
  const auto at_desktop = [](host::Session& s) {
    const auto view = s.core().video();
    const auto share = [&](int y, std::uint32_t colour) {
      int count = 0;
      for (int x = 0; x < view.width; ++x) {
        count += (view.pixels[y * view.pitch + x] & 0xFFFFFF) == colour ? 1 : 0;
      }
      return 100 * count / view.width;
    };
    INFO("menu " << share(22, 0xFFFFFF) << "%, desktop " << share(160, 0xFFFFFF) << "% and " << share(160, 0x0000FF)
                 << "%");
    return share(22, 0xFFFFFF) > 60 && share(160, 0xFFFFFF) > 30 && share(160, 0x0000FF) > 30;
  };
  SECTION("System 5.0.4 on 3.5-inch disk") {
    auto s = machine("rom01");
    insert(*s, 0, tosec("System 5.0.4 (1989)(Apple)(FW)(Disk 1 of 2)"));
    run(*s, 3300);
    CHECK(at_desktop(*s));
  }
  SECTION("System 5.0.4 from a hard disk, which unplugs the 3.5-inch drives") {
    // An 800 KB image is a hard disk like any other.
    auto s = machine("rom01");
    insert(*s, 4, tosec("System 5.0.4 (1989)(Apple)(FW)(Disk 1 of 2)"));
    run(*s, 3300);
    CHECK(at_desktop(*s));
  }
}

TEST_CASE("Every Apple IIGS model boots DOS 3.3 from a 5.25-inch disk and catalogues it (local)", "[apple2gs]") {
  const auto path =
      std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/apple2/os/Apple DOS v3.3 (1980)(Apple).do";
  if (!std::filesystem::exists(path)) {
    SKIP("no " + path.string());
  }
  for (const auto* model : {"rom00", "rom01", "rom03"}) {
    DYNAMIC_SECTION(model) {
      auto s = machine(model);
      const auto image = read_file(path);
      insert(*s, 2, path);
      run(*s, 1100);
      hold(*s, {"Key Caps Lock"}, 4);
      run(*s, 4);
      type(*s, "CATALOG\n");
      run(*s, 240);
      INFO(screen(*s));
      CHECK(screen(*s).find("DISK VOLUME 254") != std::string::npos);
      CHECK(screen(*s).find("HELLO") != std::string::npos);
      // The firmware looks for SmartPort devices on the same port: none of that may reach the disk.
      auto* bay = s->core().service<emu::MediaBay>();
      CHECK_FALSE(bay->written(2, 0).has_value());

      // What is saved goes back into the image, and another machine finds it there.
      type(*s, "10 PRINT 6*7\nSAVE GSTEST\n");
      run(*s, 400);
      const auto written = bay->written(2, 0);
      REQUIRE(written.has_value());
      REQUIRE(written->image.size() == image.size());
      auto other = machine(model);
      other->insert_media(2, written->image, "saved.do");
      run(*other, 1100);
      hold(*other, {"Key Caps Lock"}, 4);
      run(*other, 4);
      type(*other, "RUN GSTEST\n");
      run(*other, 200);
      INFO(screen(*other));
      CHECK(screen(*other).find("\n42 ") != std::string::npos);
    }
  }
}

TEST_CASE("The Apple IIGS is deterministic and its states replay exactly (local)", "[apple2gs]") {
  for (const auto* model : {"rom00", "rom01", "rom03"}) {
    DYNAMIC_SECTION(model) {
      auto s = machine(model);
      insert(*s, 0, tosec("System 1.0 (1986)(Apple)(FW)"));
      run(*s, 300);
      const auto state = s->save_state();
      run(*s, 300);
      const auto digest = s->digest();
      s->load_state(state);
      run(*s, 300);
      CHECK(s->digest() == digest);
      auto again = machine(model);
      insert(*again, 0, tosec("System 1.0 (1986)(Apple)(FW)"));
      run(*again, 600);
      CHECK(again->digest() == digest);
    }
  }
}
