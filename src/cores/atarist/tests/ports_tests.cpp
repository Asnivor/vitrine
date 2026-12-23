// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/atarist.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

// An ST that runs a few instructions of ours at $2000 straight from power-on, before EmuTOS has done anything.
struct Bare {
  explicit Bare(const std::string& parallel, std::initializer_list<std::uint16_t> program) {
    const auto& factory = atarist_factory();
    static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware", {});
    host::SessionOptions options;
    options.firmware = manager.provider(factory.firmware());
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("parallel", parallel);
    sync.set("rom", std::string("emutos"));
    session.emplace(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    bus = session->core().service<emu::MemoryDomains>()->domains()[0];
    std::uint64_t at = 0x2000;
    for (const auto word : program) {
      bus->poke(at++, static_cast<std::uint8_t>(word >> 8));
      bus->poke(at++, static_cast<std::uint8_t>(word));
    }
    session->core().service<emu::Debuggable>()->set_register("PC", 0x2000);
  }

  std::optional<host::Session> session;
  emu::MemoryDomain* bus = nullptr;
};

} // namespace

TEST_CASE("Atari ST: the MIDI port sends each byte in its own time", "[atarist][midi]") {
  // the ACIA reset and set to eight bits at a sixteenth, then three bytes, each when TDRE says so
  Bare st("none", {0x11FC, 0x0003, 0xFC04, 0x11FC, 0x0015, 0xFC04, 0x7002, 0x41FA, 0x0014, 0x11D8,
                   0xFC06, 0x0838, 0x0001, 0xFC04, 0x67F8, 0x51C8, 0xFFF2, 0x60FE, 0x903C, 0x7F00});
  std::vector<emu::MidiOut::Byte> sent;
  st.session->set_midi_sink(
      [&](std::span<const emu::MidiOut::Byte> bytes) { sent.insert(sent.end(), bytes.begin(), bytes.end()); });
  st.session->run_frame(st.session->make_input(), {});
  REQUIRE(sent.size() == 3);
  CHECK(sent[0].value == 0x90);
  CHECK(sent[1].value == 0x3C);
  CHECK(sent[2].value == 0x7F);
  for (std::size_t i = 1; i < 3; ++i) {
    const auto apart = sent[i].time_us - sent[i - 1].time_us;
    CHECK(apart >= 315);
    CHECK(apart <= 330);
  }
}

TEST_CASE("Atari ST: a printer takes a byte at each strobe", "[atarist]") {
  // both ports of the PSG out, 'V' in port B, STROBE down and up twice with one more letter; BUSY to $1000
  const auto program = {0x11FC, 0x0007, 0x8800, 0x11FC, 0x00C0, 0x8802, 0x11FC, 0x000F, 0x8800, 0x11FC,
                        0x0056, 0x8802, 0x11FC, 0x000E, 0x8800, 0x11FC, 0x0007, 0x8802, 0x11FC, 0x0027,
                        0x8802, 0x11FC, 0x000F, 0x8800, 0x11FC, 0x0069, 0x8802, 0x11FC, 0x000E, 0x8800,
                        0x11FC, 0x0007, 0x8802, 0x11FC, 0x0027, 0x8802, 0x11F8, 0xFA01, 0x1000, 0x60FE};
  std::vector<std::uint16_t> words(program.begin(), program.end());
  for (const std::string device : {"printer", "none"}) {
    CAPTURE(device);
    Bare st(device, {});
    std::uint64_t at = 0x2000;
    for (const auto word : words) {
      st.bus->poke(at++, static_cast<std::uint8_t>(word >> 8));
      st.bus->poke(at++, static_cast<std::uint8_t>(word));
    }
    st.session->run_frame(st.session->make_input(), {});
    const auto* printer = st.session->core().service<emu::Printer>();
    REQUIRE((printer != nullptr) == (device == "printer"));
    CHECK((st.bus->peek(0x1000) & 1) == (device == "printer" ? 0 : 1));
    if (printer != nullptr) {
      CHECK(std::string(printer->printed().begin(), printer->printed().end()) == "Vi");
    }
  }
}

TEST_CASE("Atari ST: the four-player adapter's joysticks are on the parallel port", "[atarist]") {
  // the PSG's ports in: port B to $1002, port A to $1003, the MFP's pins to $1000, for ever
  Bare st("joysticks", {0x11FC, 0x0007, 0x8800, 0x11FC, 0x0000, 0x8802, 0x11FC, 0x000F, 0x8800, 0x11F8, 0x8800,
                        0x1002, 0x11FC, 0x000E, 0x8800, 0x11F8, 0x8800, 0x1003, 0x11F8, 0xFA01, 0x1000, 0x60E0});
  auto input = st.session->make_input();
  const auto& controls = st.session->core().controller();
  st.session->run_frame(input, {});
  CHECK(st.bus->peek(0x1002) == 0xFF);
  CHECK((st.bus->peek(0x1003) & 0x20) != 0);
  CHECK((st.bus->peek(0x1000) & 1) == 1);
  for (const auto* button : {"P3 Up", "P3 Right", "P3 Fire", "P4 Down", "P4 Left"}) {
    input.set_pressed(controls.find_button(button).value(), true);
  }
  st.session->run_frame(input, {});
  CHECK(st.bus->peek(0x1002) == 0x69);
  CHECK((st.bus->peek(0x1003) & 0x20) != 0);
  CHECK((st.bus->peek(0x1000) & 1) == 0);
  input.clear();
  input.set_pressed(controls.find_button("P4 Fire").value(), true);
  st.session->run_frame(input, {});
  CHECK(st.bus->peek(0x1002) == 0xFF);
  CHECK((st.bus->peek(0x1003) & 0x20) == 0);
  CHECK((st.bus->peek(0x1000) & 1) == 1);
}

TEST_CASE("Atari STE: the Jaguar pad's keypad, read by a cartridge that starts by itself", "[atarist]") {
  // a diagnostic cartridge: the machine jumps to its fifth byte at power-on. It selects a row of each pad for ever.
  const auto program = {0xFA52, 0x235F, 0x31FC, 0xFFFD, 0x9202, 0x31F8, 0x9202, 0x1000,
                        0x31FC, 0xFF7F, 0x9202, 0x31F8, 0x9202, 0x1002, 0x60E6};
  std::vector<std::uint8_t> cartridge;
  for (const int word : program) {
    cartridge.push_back(static_cast<std::uint8_t>(word >> 8));
    cartridge.push_back(static_cast<std::uint8_t>(word));
  }
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string("1040ste"));
  sync.set("ste_rom", std::string("emutos"));
  host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  session.insert_media(4, cartridge, "test.rom");
  CHECK_THROWS(session.insert_media(4, std::vector<std::uint8_t>(200'000), "large.rom"));
  const auto* bus = session.core().service<emu::MemoryDomains>()->domains()[0];
  CHECK(bus->peek(0xFA0000) == 0xFA);
  CHECK(bus->peek(0xFBFFFF) == 0xFF);
  auto input = session.make_input();
  const auto run = [&] {
    for (int i = 0; i < 5; ++i) {
      session.run_frame(input, {});
    }
  };
  run();
  CHECK(bus->peek(0x1000) == 0xFF);
  CHECK(bus->peek(0x1002) == 0xFF);
  for (const auto* button : {"Pad A 4", "Pad A 1", "Pad A 0", "Pad B Hash", "Pad B Up"}) {
    input.set_pressed(session.controller().find_button(button).value(), true);
  }
  run();
  CHECK(bus->peek(0x1000) == 0xF3); // 4 and 1 on the row of *, 7, 4 and 1; the 0 is on another
  CHECK(bus->peek(0x1002) == 0xEF); // # is the first of its row; no direction shows there
}

TEST_CASE(
    "Atari ST: a user program can't reach the vectors or the chips, and nobody can write to the first eight bytes",
    "[atarist]") {
  const auto program = {0xFA52, 0x235F, 0x2E7C, 0x0000, 0x4000, // FA0004 a stack
                        0x31FC, 0x0000, 0x1000,                 // FA000A the count of bus errors
                        0x21FC, 0x00FA, 0x0042, 0x0008,         // FA0010 where they go
                        0x31C0, 0x0000, 0x4E71, 0x4E71,         // FA0018 a write to 0: one
                        0x3038, 0x0008,                         // FA0020 the supervisor may read the vectors
                        0x46FC, 0x0700,                         // FA0024 now a user program
                        0x31F8, 0x0008, 0x1002, 0x4E71, 0x4E71, // FA0028 a vector: two
                        0x3038, 0x8240, 0x4E71, 0x4E71,         // FA0032 the palette: three
                        0x31FC, 0x5555, 0x1004, 0x60FE,         // FA003A all done
                        0x5278, 0x1000, 0x508F, 0x4E73};        // FA0042 count it and go on
  std::vector<std::uint8_t> cartridge;
  for (const int word : program) {
    cartridge.push_back(static_cast<std::uint8_t>(word >> 8));
    cartridge.push_back(static_cast<std::uint8_t>(word));
  }
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string("1040ste"));
  sync.set("ste_rom", std::string("emutos"));
  host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  session.insert_media(4, cartridge, "test.rom");
  auto input = session.make_input();
  for (int i = 0; i < 5; ++i) {
    session.run_frame(input, {});
  }
  const auto* bus = session.core().service<emu::MemoryDomains>()->domains()[0];
  CHECK(bus->peek(0x1001) == 3);
  CHECK(bus->peek(0x1005) == 0x55);
}

} // namespace vitrine::cores
