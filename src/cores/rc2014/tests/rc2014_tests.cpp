// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The RC2014 core: its memory modules and paging, and its own test ROM (tests/roms/rc2014) for the machines that need
// no one else's firmware; the real ROMs and cards are tried in the [local] tests below.

#include "cores/rc2014/memory.h"
#include "cores/rc2014/modules.h"
#include "cores/shared/tests/test_machine.h"
#include "cores/registry.h"
#include "host/session.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;
using vitrine::cores::Calendar;
using vitrine::cores::rc2014::Ds1302;
using vitrine::cores::rc2014::Machine;
using vitrine::cores::rc2014::Memory;

namespace {

std::vector<std::uint8_t> pattern_rom(std::size_t size) {
  std::vector<std::uint8_t> rom(size);
  for (std::size_t i = 0; i < size; ++i) {
    rom[i] = static_cast<std::uint8_t>((i * 13 + i / 251 + 1) & 0xFF);
  }
  return rom;
}

// The test ROM, repeated to the size of whatever firmware the machine asks for.
std::vector<std::uint8_t> test_rom(std::size_t size) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/rc2014/rc2014.bin";
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> one{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  REQUIRE(one.size() == 0x2000);
  std::vector<std::uint8_t> out;
  while (out.size() < size) {
    out.insert(out.end(), one.begin(), one.end());
  }
  out.resize(size);
  return out;
}

struct TestSession {
  std::unique_ptr<host::Session> session;

  TestSession(std::map<std::string, emu::SettingValue> sync) {
    const auto* factory = cores::find_core("rc2014");
    REQUIRE(factory != nullptr);
    host::SessionOptions options;
    options.firmware = [](std::string_view) -> std::optional<std::vector<std::uint8_t>> { return test_rom(0x80000); };
    emu::SettingsValues values(factory->sync_schema());
    for (const auto& [key, value] : sync) {
      values.set(key, value);
    }
    session = std::make_unique<host::Session>(*factory, values, emu::SettingsValues(factory->settings_schema()),
                                              options);
  }

  void run(int frames, const std::string& key = {}) {
    for (int frame = 0; frame < frames; ++frame) {
      auto input = session->make_input();
      if (!key.empty() && frame >= 40 && frame < 44) {
        if (const auto button = session->controller().find_button(key)) {
          input.set_pressed(*button, true);
        }
      }
      session->run_frame(input);
    }
  }

  std::uint8_t ram_peek(std::uint64_t at) {
    auto* domains = session->core().service<emu::MemoryDomains>();
    return domains->find("RAM")->peek(at);
  }
  std::string ram_text() {
    auto* domains = session->core().service<emu::MemoryDomains>();
    const auto* ram = domains->find("RAM");
    REQUIRE(ram != nullptr);
    std::string text;
    for (std::uint64_t at = 0; at < ram->size(); ++at) {
      const char c = static_cast<char>(ram->peek(at) & 0x7F);
      text += (c >= ' ' && c < 127) ? c : ' ';
    }
    return text;
  }
};


const std::filesystem::path kFirmwareDir = kLocalData / "firmware/rc2014";
const std::filesystem::path kCards = kLocalData / "rc2014/cards";
const std::filesystem::path kPrograms = kLocalData / "rc2014/programs";

std::string screen(TestMachine& machine) {
  std::string text;
  for (std::uint16_t at = 0; at < 80 * 24; ++at) {
    const char c = static_cast<char>(machine.peek(at, "Terminal") & 0x7F);
    text += c >= ' ' ? c : ' ';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "rc2014");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  type(machine, script, static_cast<int>(script.size()) * 12 + 20);
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

std::vector<std::string> keys(int frame) {
  return frame % 12 < 4 ? std::vector<std::string>{"Key X"} : std::vector<std::string>{};
}

} // namespace

TEST_CASE("RC2014: the memory modules and their paging", "[rc2014]") {
  const auto rom = pattern_rom(65536);
  // the Classic: 32K of RAM at 8000, an 8K bank of the ROM at 0000
  {
    Memory memory(Machine::kClassic, 2, rom);
    memory.power_on();
    CHECK(memory.read(0x0000) == rom[2 * 0x2000]);
    CHECK(memory.read(0x1FFF) == rom[3 * 0x2000 - 1]);
    CHECK(memory.read(0x2000) == 0xFF);
    memory.write(0x7FFF, 0x12);
    CHECK(memory.read(0x7FFF) == 0xFF);
    memory.write(0x8000, 0x34);
    CHECK(memory.read(0x8000) == 0x34);
    CHECK_FALSE(memory.port_write(0x38, 0));
  }
  // the Pro: the 16K page at 0000, the RAM under it taking writes, and the ROM paged out by port 38
  {
    Memory memory(Machine::kPro, 1, rom);
    memory.power_on();
    CHECK(memory.read(0x0000) == rom[0x4000]);
    CHECK(memory.read(0x3FFF) == rom[0x7FFF]);
    memory.write(0x1234, 0x55);
    CHECK(memory.read(0x1234) == rom[0x5234]);
    CHECK(memory.port_write(0x38, 0));
    CHECK(memory.read(0x1234) == 0x55);
    CHECK(memory.port_write(0x30, 0));
    CHECK(memory.port_write(0x30, 0));
    CHECK(memory.read(0x0000) == rom[0x4000]);
    memory.write(0x8000, 0xAA);
    CHECK(memory.read(0x8000) == 0xAA);
    // a program from the program slot pages the ROM out of the way
    memory.prepare_program();
    memory.poke_ram(0x0000, 0xC3);
    CHECK(memory.read(0x0000) == 0xC3);
    memory.poke_ram(0x0000, 0x00);
  }
  // the Zed: 512K of flash and 512K of RAM behind four 16K windows
  {
    const auto flash = pattern_rom(0x80000);
    Memory memory(Machine::kZed, 0, flash);
    memory.power_on();
    CHECK(memory.read(0x0000) == flash[0x0000]);
    CHECK(memory.read(0x8000) == flash[0x8000]); // window 2: flash bank 2
    memory.write(0x8000, 0x11);                  // no RAM mapped yet: the write goes nowhere
    CHECK(memory.read(0x8000) == flash[0x8000]);
    CHECK(memory.port_write(0x7C, 0)); // handled: no change
    CHECK(memory.port_write(0x7C, 1));       // paging on
    CHECK(memory.port_write(0x78, 0x20));    // window 0 -> RAM bank 0
    CHECK(memory.port_write(0x7A, 0x22));    // window 2 -> RAM bank 2
    CHECK(memory.read(0x0000) == 0xFF);      // the RAM's fixed pattern
    memory.write(0x0100, 0x77);
    CHECK(memory.read(0x0100) == 0x77);
    memory.write(0x8000, 0x88);
    CHECK(memory.read(0x8000) == 0x88);
    CHECK(memory.port_write(0x7A, 0x02)); // window 2 -> flash bank 2 again
    CHECK(memory.read(0x8000) == flash[0x8000]);
    CHECK(memory.port_write(0x78, 0x00));
    CHECK(memory.read(0x0000) == flash[0x0000]);
  }
}

TEST_CASE("RC2014: the DS1302 clock counts from its start", "[rc2014]") {
  Ds1302 clock;
  Calendar start;
  start.year = 2014;
  start.month = 1;
  start.day = 1;
  clock.power_on(start, 0);
  clock.run_to(Ds1302::kClockHz * 3);
  // read the seconds register: command 0x81, LSB first, clocked in with SCLK edges
  clock.write_control(0x10); // CE high
  const std::uint8_t command = 0x81;
  for (int bit = 0; bit < 8; ++bit) {
    const bool one = ((command >> bit) & 1) != 0;
    clock.write_control(static_cast<std::uint8_t>(0x10 | (one ? 0x80 : 0)));
    clock.write_control(static_cast<std::uint8_t>(0x10 | 0x40 | (one ? 0x80 : 0)));
    clock.write_control(static_cast<std::uint8_t>(0x10 | (one ? 0x80 : 0)));
  }
  std::uint8_t seconds = 0;
  for (int bit = 0; bit < 8; ++bit) {
    if ((clock.read_control() & 1) != 0) {
      seconds = static_cast<std::uint8_t>(seconds | (1 << bit));
    }
    clock.write_control(0x70); // SCLK high, data line released
    clock.write_control(0x30); // SCLK low: the next bit
  }
  clock.write_control(0x00);
  CHECK(seconds == 0x03); // 3 seconds, in BCD
}

TEST_CASE("RC2014: its own test ROM runs on the models without firmware", "[rc2014]") {
  for (const std::string& model : {"classic", "pro", "zed"}) {
    DYNAMIC_SECTION(model) {
      TestSession machine({{"model", emu::SettingValue(model)}});
      machine.run(90, "Key A");
      const std::string text = machine.ram_text();
      INFO(text);
      CHECK(text.find("TEST ROM - RC2014") != std::string::npos);
      CHECK(text.find("RAM GOOD") != std::string::npos);
      CHECK(text.find("DONE") != std::string::npos);
      CHECK(text.find("KEY 61") != std::string::npos);
      CHECK(text.find("FAULT") == std::string::npos);
    }
  }
}



TEST_CASE("RC2014: a state saved part way through replays the same", "[rc2014]") {
  TestSession machine({{"model", emu::SettingValue("pro")}});
  auto& session = *machine.session;
  const auto play = [&](int first, int last) {
    for (int frame = first; frame < last; ++frame) {
      auto input = session.make_input();
      if (frame >= 20 && frame < 24) {
        if (const auto button = session.controller().find_button("Key A")) {
          input.set_pressed(*button, true);
        }
      }
      session.run_frame(input);
    }
  };
  play(0, 45);
  const auto middle = session.save_state();
  play(45, 90);
  const auto digest = session.digest();
  const auto end = session.save_state();
  session.load_state(middle);
  CHECK(session.save_state() == middle);
  play(45, 90);
  CHECK(session.digest() == digest);
  CHECK(session.save_state() == end);
}

TEST_CASE("RC2014: with both screens shown the picture is wider", "[rc2014]") {
  TestSession machine({{"model", emu::SettingValue("zed")}, {"tms9918", emu::SettingValue("msx")}});
  const int terminal_width = machine.session->core().video().width;
  auto settings = emu::SettingsValues(machine.session->factory().settings_schema());
  settings.set("display", std::string("both"));
  machine.session->core().put_settings(settings);
  machine.run(2);
  CHECK(machine.session->core().video().width > terminal_width);
  settings.set("display", std::string("tms"));
  machine.session->core().put_settings(settings);
  machine.run(2);
  CHECK(machine.session->core().video().width < terminal_width);
}

TEST_CASE("RC2014: the Classic and the Mini II boot to BASIC and answer", "[rc2014][local]") {
  {
    INFO("classic");
    TestMachine machine("rc2014", "classic");
    REQUIRE(machine.run_until([&] { return shows(machine, "Memory top?"); }, 300));
    CHECK(shows(machine, "Z80 SBC By Grant Searle"));
    REQUIRE(answers(machine, "\n", "Bytes free", 400));
    REQUIRE(answers(machine, "PRINT 100+23\n", "123", 500));
    check_controls(machine);
    check_replay(machine, 60, keys);
  }
  {
    INFO("mini");
    TestMachine machine("rc2014", "mini");
    REQUIRE(machine.run_until([&] { return shows(machine, "Memory top?"); }, 300));
    CHECK(shows(machine, "RC2014 - MS Basic Loader"));
    REQUIRE(answers(machine, "\n", "Bytes free", 400));
    REQUIRE(answers(machine, "PRINT 6*7\n", "42", 500));
  }
}

TEST_CASE("RC2014: the Pro and the Zed boot with their real ROMs", "[rc2014][local]") {
  {
    INFO("pro");
    TestMachine machine("rc2014", "pro");
    REQUIRE(machine.run_until([&] { return shows(machine, "Small Computer Monitor"); }, 300));
    REQUIRE(answers(machine, "basic\n~80\n~100", "Bytes free", 600));
    REQUIRE(answers(machine, "PRINT 12*12\n", "144", 600));
  }
  {
    INFO("zed");
    TestMachine machine("rc2014", "zed");
    machine.insert_file("cf", kCards / "hd1k_combo.img");
    REQUIRE(machine.run_until([&] { return shows(machine, "Boot [H=Help]:"); }, 600));
    CHECK(shows(machine, "CompactFlash"));
    CHECK(shows(machine, "Boot Loader"));
    REQUIRE(answers(machine, "C\n~600", "CP/M-80", 1600));
    CHECK(shows(machine, "B>"));
  }
}

TEST_CASE("RC2014: CP/M 2.2 boots from the CompactFlash cards", "[rc2014][local]") {
  {
    INFO("pro with the SIO card");
    TestMachine machine("rc2014", "pro");
    machine.insert_file("cf", kCards / "cpm-sio.img");
    REQUIRE(machine.run_until([&] { return shows(machine, "Small Computer Monitor"); }, 300));
    REQUIRE(answers(machine, "cpm\n~450", "A>", 1200));
    CHECK(shows(machine, "CP/M 2.2"));
    type(machine, "DIR\n~150", 250);
    CHECK(shows(machine, "DOWNLOAD"));
    // a state saved while CP/M is using the card replays the same
    type(machine, "DIR\n", 12);
    auto& session = machine.session();
    const auto middle = session.save_state();
    for (int i = 0; i < 60; ++i) {
      auto input = session.make_input();
      keys(i).empty() ? void() : input.set_pressed(*session.controller().find_button("Key X"), true);
      session.run_frame(input);
    }
    const auto digest = session.digest();
    const auto end = session.save_state();
    session.load_state(middle);
    CHECK(session.save_state() == middle);
    for (int i = 0; i < 60; ++i) {
      auto input = session.make_input();
      keys(i).empty() ? void() : input.set_pressed(*session.controller().find_button("Key X"), true);
      session.run_frame(input);
    }
    CHECK(session.digest() == digest);
    CHECK(session.save_state() == end);
  }
  {
    INFO("mini II with the CP/M upgrade and the ACIA card");
    TestMachine machine("rc2014", "mini", {{"cpm_upgrade", true}});
    machine.insert_file("cf", kCards / "cpm-128mb.img");
    REQUIRE(machine.run_until([&] { return shows(machine, "Small Computer Monitor"); }, 300));
    REQUIRE(answers(machine, "cpm\n~450", "A>", 1200));
    CHECK(shows(machine, "RC2014 port by Mitch"));
  }
}

TEST_CASE("RC2014: programs in the program slot start themselves", "[rc2014][local]") {
  {
    INFO("a HEX program on the Classic");
    TestMachine machine("rc2014", "classic");
    machine.insert_file("program", kPrograms / "helloworld.hex");
    REQUIRE(machine.run_until([&] { return shows(machine, "Hello World"); }, 300));
  }
  {
    INFO("a .com program on the Pro, on a made card beside CP/M");
    TestMachine machine("rc2014", "pro");
    machine.insert_file("cf", kCards / "cpm-sio.img");
    machine.insert_file("program", kPrograms / "UPLOAD.COM");
    auto& session = machine.session();
    const std::string name = "UPLOAD.COM";
    const auto data = read_file(kPrograms / name);
    const std::string script = host::loading_script(session.factory(), session.sync_settings(), name, data);
    REQUIRE_FALSE(script.empty());
    type(machine, script, 1300);
    const std::string text = screen(machine);
    INFO(text);
    CHECK((text.find("Can't find input file") != std::string::npos || text.find("A>upload") != std::string::npos));
  }
  {
    INFO("a .bas program on the Pro, typed into BASIC");
    TestMachine machine("rc2014", "pro");
    const std::vector<std::uint8_t> program{'1', '0', ' ', 'P', 'R', 'I', 'N', 'T', ' ', '4', '2', '\n'};
    machine.insert("program", program, "t.bas");
    auto& session = machine.session();
    const std::string script = host::loading_script(session.factory(), session.sync_settings(), "t.bas", program);
    REQUIRE_FALSE(script.empty());
    type(machine, script, 900);
    const std::string text = screen(machine);
    INFO(text);
    CHECK(text.find("PRINT 42") != std::string::npos);
    CHECK(text.find("Error") == std::string::npos);
  }
}
