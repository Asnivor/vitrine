// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The BBC Micro's models boot to their banners and BASIC, take typing, and replay deterministically. The
// Acorn ROMs are local only (tests/data/local/firmware/bbc); without them these skip.

#include "cores/registry.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "bbc";
}

bool have_roms() { return std::filesystem::exists(firmware_dir() / "OS12.ROM"); }

host::SessionOptions options() {
  const auto* f = cores::find_core("bbcmicro");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& machine) {
  const auto* f = cores::find_core("bbcmicro");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", machine);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& machine) {
  const auto* f = cores::find_core("bbcmicro");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(machine), emu::SettingsValues(f->settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// Mode 7's screen as text (&7C00 in RAM; the Model A's 16K puts it at &3C00)
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* ram = mem->main_memory();
  const std::uint64_t base = ram->size() == 0x4000 ? 0x3C00 : 0x7C00;
  std::string out;
  for (int r = 0; r < 25; ++r) {
    for (int x = 0; x < 40; ++x) {
      const int c = ram->peek(base + static_cast<std::uint64_t>(r * 40 + x)) & 0x7F;
      out.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : ' ');
    }
    out.push_back('\n');
  }
  return out;
}

void type(host::Session& s, std::initializer_list<std::initializer_list<const char*>> keys) {
  for (const auto& chord : keys) {
    auto in = s.make_input();
    for (const char* k : chord) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    run(s, 4, &in);
    run(s, 4);
  }
}

} // namespace

TEST_CASE("BBC Micro: every model boots to its banner and BASIC", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  for (const auto& [machine, banner] : {std::pair{"B", "BBC Computer 32K"}, std::pair{"A", "BBC Computer 16K"},
                                        std::pair{"BPlus", "Acorn OS 64K"}, std::pair{"Master128", "Acorn MOS"},
                                        std::pair{"MasterCompact", "Acorn MOS"}}) {
    INFO(machine);
    auto s = boot(machine);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find(banner) != std::string::npos);
    CHECK(text.find("BASIC") != std::string::npos);
    CHECK(text.find('>') != std::string::npos);
  }
}

TEST_CASE("BBC Micro: BASIC takes typing (PRINT 6*7)", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  auto s = boot("B");
  run(*s, 150);
  type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key 6"}, {"Key SHIFT", "Key Colon"}, {"Key 7"},
            {"Key RETURN"}});
  run(*s, 20);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("PRINT6*7") != std::string::npos);
  CHECK(text.find("        42") != std::string::npos);
}

TEST_CASE("BBC Micro: replays deterministically from a savestate", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  const auto* f = cores::find_core("bbcmicro");
  for (const char* machine : {"B", "Master128", "MasterCompact"}) {
    INFO(machine);
    const auto report = host::verify_determinism(*f, sync_for(machine), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("BBC Micro: the Master's CMOS is kept: it boots as it says, survives Power, and movies use the defaults",
          "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  auto s = boot("Master128");
  const auto defaults = s->save_ram();
  REQUIRE(defaults.has_value());
  REQUIRE(defaults->size() == 50);
  CHECK(s->save_ram_name() == "Master128-cmos");
  CHECK((*defaults)[10] == 0x17);  // MODE 7

  // *CONFIGURE MODE 3, as a saved battery would bring it: the Master starts in mode 3 (&355, the mode)
  auto saved = *defaults;
  saved[10] = 0x13;
  s->load_save_ram(saved);
  run(*s, 150);
  auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
  CHECK(ram->peek(0x355) == 3);

  // switched off and on: the battery keeps it
  const auto power = s->controller().find_button("Power");
  REQUIRE(power.has_value());
  auto in = s->make_input();
  in.set_pressed(*power, true);
  run(*s, 2, &in);
  run(*s, 150);
  CHECK(s->save_ram() == saved);
  CHECK(ram->peek(0x355) == 3);

  // a movie from power-on starts from the defaults, and the user's settings are not to be kept over
  auto fresh = boot("Master128");
  fresh->load_save_ram(saved);
  CHECK(fresh->save_ram_is_users());
  fresh->start_recording("test");
  CHECK(fresh->save_ram() == defaults);
  CHECK_FALSE(fresh->save_ram_is_users());

  // the Model B has no CMOS
  CHECK_FALSE(boot("B")->save_ram().has_value());
}

TEST_CASE("BBC Micro: the Master Compact reads its settings from its EEPROM, over I2C", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  auto s = boot("MasterCompact");
  const auto defaults = s->save_ram();
  REQUIRE(defaults.has_value());
  REQUIRE(defaults->size() == 128);
  CHECK(s->save_ram_name() == "MasterCompact-cmos");
  CHECK((*defaults)[127] == 0xB0);

  // MODE 3 in the EEPROM: MOS 5.10 reads it over the bus (its own defaults would be MODE 7)
  auto saved = *defaults;
  saved[10] = 0x13;
  s->load_save_ram(saved);
  run(*s, 200);
  auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
  CHECK(ram->peek(0x355) == 3);
  CHECK(s->save_ram() == saved);  // reading changed nothing
}

TEST_CASE("BBC Micro: the PC 128 S finds its own settings in its EEPROM, and starts a disk (local)", "[bbcmicro]") {
  const auto disk = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/onemodels/pc128s/tetris.adl";
  if (!have_roms() || !std::filesystem::exists(disk)) {
    SKIP("The PC 128 S's ROM or its Tetris isn't in tests/data/local");
  }
  auto s = boot("PC128S");
  CHECK(s->save_ram_name() == "PC128S-cmos");
  const auto defaults = s->save_ram();
  run(*s, 100); // (else it would say "Options reset" and wait)
  CHECK(s->save_ram() == defaults);
  auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
  CHECK((ram->peek(0x355) & 7) == 1); // it starts in mode 129
  const auto shift = s->controller().find_button("Key SHIFT");
  const auto reset = s->controller().find_button("Key BREAK");
  auto in = s->make_input();
  in.set_pressed(*shift, true);
  in.set_pressed(*reset, true);
  std::ifstream file(disk, std::ios::binary);
  s->insert_media(0, {std::istreambuf_iterator<char>(file), {}}, "tetris.adl", disk.string());
  run(*s, 5, &in);
  in.set_pressed(*reset, false);
  run(*s, 60, &in);
  run(*s, 800);
  constexpr std::uint32_t kBlue = 0xFF0000FEU; // behind all its pages
  const auto picture = s->core().video();
  const std::span<const std::uint32_t> pixels(picture.pixels, static_cast<std::size_t>(picture.pitch * picture.height));
  CHECK(std::ranges::count(pixels, kBlue) > 50'000);
}

TEST_CASE("BBC Micro: the 6502 Second Processor on the Tube boots, and replays deterministically", "[bbcmicro][tube]") {
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "TUBE110.rom")) {
    SKIP("The Acorn ROMs (with TUBE110.rom) are not in tests/data/local/firmware/bbc");
  }
  const auto* f = cores::find_core("bbcmicro");
  for (const char* machine : {"B", "Master128"}) {
    INFO(machine);
    auto sync = sync_for(machine);
    sync.set("second_processor", std::string("6502"));
    host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
    run(s, 200);
    const auto text = screen(s);
    INFO(text);
    CHECK(text.find("TUBE 6502 64K") != std::string::npos);
    CHECK(text.find('>') != std::string::npos);
  }
  auto sync = sync_for("B");
  sync.set("second_processor", std::string("6502"));
  const auto report = host::verify_determinism(*f, sync, 200, 1, options());
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

namespace {

// Types text a key at a time (letters, digits, space, '*' and '.'), then RETURN.
void type_text(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == ' ') {
      type(s, {{"Key SPACE"}});
    } else if (c == '*') {
      type(s, {{"Key SHIFT", "Key Colon"}});
    } else if (c == '.') {
      type(s, {{"Key Period"}});
    } else {
      const std::string key = std::string("Key ") + c;
      type(s, {{key.c_str()}});
    }
  }
  type(s, {{"Key RETURN"}});
}

void press_control(host::Session& s, const char* name) {
  auto in = s.make_input();
  const auto b = s.controller().find_button(name);
  REQUIRE(b.has_value());
  in.set_pressed(*b, true);
  run(s, 3, &in);
  run(s, 2);
}

std::size_t tape_slot(host::Session& s) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  std::size_t i = 0;
  while (i < slots.size() && slots[i].id != "tape") {
    ++i;
  }
  REQUIRE(i < slots.size());
  return i;
}

} // namespace

// A parallel printer (the sync setting): CTRL+B (VDU 2) turns the MOS's printer on, and what is typed then reaches
// the session's printer sink through the user VIA's handshake (CA2's strobe, the printer's ACK on CA1). Without one
// nothing is printed.
TEST_CASE("BBC Micro: the printer prints what VDU 2 sends", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  const auto printed = [](bool fitted) {
    const auto* f = cores::find_core("bbcmicro");
    auto sync = sync_for("B");
    sync.set("printer", fitted);
    host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
    CHECK(s.has_printer() == fitted);
    std::string out;
    s.set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
    run(s, 150);
    type(s, {{"Key CTRL", "Key B"}});
    type_text(s, "HELLO");
    run(s, 50);
    return out;
  };
  const auto with = printed(true);
  INFO(with);
  CHECK(with.find("HELLO") != std::string::npos);
  CHECK(printed(false).empty());
}

TEST_CASE("BBC Micro: what *SAVE sends is recorded, and *LOADs back from the written CSW (decision 20)",
          "[bbcmicro][tape]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  auto s = boot("B");
  run(*s, 150);
  // a tape to record onto (a moment of carrier), with a file
  devices::TapeBlock carrier;
  for (int i = 0; i < 100; ++i) {
    carrier.add_period(729, (i & 1) != 0);
  }
  s->insert_media(tape_slot(*s), devices::write_csw({carrier}), "blank.csw", "C:/somewhere/blank.csw");
  auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
  for (int i = 0; i < 256; ++i) {
    ram->poke(0x1900 + static_cast<std::uint64_t>(i), static_cast<std::uint8_t>(i * 5 + 1));
  }
  type_text(*s, "*TAPE");
  run(*s, 20);
  type_text(*s, "*SAVE X 1900 1A00");
  run(*s, 30);
  INFO(screen(*s));
  REQUIRE(screen(*s).find("RECORD then RETURN") != std::string::npos);
  press_control(*s, "Record Tape");
  type(*s, {{"Key RETURN"}});
  run(*s, 900);
  press_control(*s, "Stop Tape");
  const auto written = s->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].extension == "csw");

  auto t = boot("B");
  run(*t, 150);
  t->insert_media(tape_slot(*t), written[0].image, "x.csw");
  type_text(*t, "*TAPE");
  run(*t, 20);
  type_text(*t, "*LOAD X 2000");
  run(*t, 30);
  press_control(*t, "Play Tape");
  run(*t, 1500);
  INFO(screen(*t));
  auto* ram2 = t->core().service<emu::MemoryDomains>()->main_memory();
  int same = 0;
  for (int i = 0; i < 256; ++i) {
    same += ram2->peek(0x2000 + static_cast<std::uint64_t>(i)) == static_cast<std::uint8_t>(i * 5 + 1) ? 1 : 0;
  }
  CHECK(same == 256);
}

// The AMX mouse on the user port: moving it toggles CB1 (the user VIA's flag, bit 4 of &FE6D, set on its falling
// edges) with the direction on PB0, and its left button reads low on PB5. A savestate and the determinism check
// carry it.
TEST_CASE("BBC Micro: the AMX mouse on the user port", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  const auto* f = cores::find_core("bbcmicro");
  auto sync = sync_for("B");
  sync.set("amx_mouse", true);
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
  run(s, 100);
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  CHECK((bus->peek(0xFE6D) & 0x10) == 0);  // still: no CB1 edge
  CHECK((bus->peek(0xFE60) & 0xE0) == 0xE0);  // no button
  auto in = s.make_input();
  in.set_axis(*s.controller().find_axis("Mouse X"), 8);
  in.set_pressed(*s.controller().find_button("Mouse Left"), true);
  run(s, 2, &in);
  CHECK((bus->peek(0xFE6D) & 0x10) != 0);  // CB1 has fallen
  CHECK((bus->peek(0xFE60) & 0x20) == 0);  // the left button
  CHECK((bus->peek(0xFE60) & 0xC0) == 0xC0);
  const auto report = host::verify_determinism(*f, sync, 150, 1, options());
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// Acorn's speech system (the sync setting): the TMS5220 on the slow data bus, driven through the MOS's own
// OSBYTEs 159 (write) and 158 (read). A routine poked into RAM and CALLed loads an address in PHROM A a nibble at a
// time, then either reads a byte back (Read Byte: the chip takes the ROM's bits least significant first, so the
// byte comes back reversed) or speaks a word through the index at the PHROM's start (Read and Branch, Speak).
TEST_CASE("BBC Micro: the speech system reads PHROM A and speaks a word", "[bbcmicro][speech]") {
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "speech" / "PHROMA")) {
    SKIP("The Acorn ROMs and PHROM A are not in tests/data/local/firmware/bbc");
  }
  const auto* f = cores::find_core("bbcmicro");
  auto sync = sync_for("B");
  sync.set("speech", true);
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
  run(s, 150);
  auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  // OSBYTE 159 with each byte of `bytes`, then (if `read`) OSBYTE 158 into &70; at &3000 (CALL 12288)
  const auto poke_routine = [&](const std::vector<std::uint8_t>& bytes, bool read) {
    std::uint64_t a = 0x3000;
    const auto put = [&](std::initializer_list<std::uint8_t> code) {
      for (const auto b : code) {
        ram->poke(a++, b);
      }
    };
    for (const auto b : bytes) {
      put({0xA9, 0x9F, 0xA2, 0x00, 0xA0, b, 0x20, 0xF4, 0xFF});  // LDA #159: LDX #0: LDY #b: JSR OSBYTE
    }
    if (read) {
      put({0xA9, 0x9E, 0x20, 0xF4, 0xFF, 0x84, 0x70});  // LDA #158: JSR OSBYTE: STY &70
    }
    put({0x60});  // RTS
  };
  // Load Address &3C002: nibbles 2, 0, 0, C, 3; &3C000 (word 0's index entry, 0.7 s of speech)
  const std::vector<std::uint8_t> load = {0x42, 0x40, 0x40, 0x4C, 0x43};
  const std::vector<std::uint8_t> load_word0 = {0x40, 0x40, 0x40, 0x4C, 0x43};

  SECTION("Read Byte: PHROM A's &14 at &3C002 reads back as &28") {
    auto bytes = load;
    bytes.push_back(0x10);
    poke_routine(bytes, true);
    ram->poke(0x70, 0xEE);
    type_text(s, "CALL 12288");
    run(s, 20);
    CHECK(ram->peek(0x70) == 0x28);
  }
  SECTION("Speak: word 0 (Read and Branch through its index entry) sounds, and talk status falls after it") {
    auto bytes = load_word0;
    bytes.push_back(0x30);
    bytes.push_back(0x50);
    poke_routine(bytes, false);
    int quiet = 0;
    for (int i = 0; i < 10; ++i) {
      s.run_frame(s.make_input());
      for (const auto v : s.core().audio().samples) {
        quiet = std::max(quiet, std::abs(static_cast<int>(v)));
      }
    }
    for (const char* k : {"Key C", "Key A", "Key L", "Key L", "Key SPACE", "Key 1", "Key 2", "Key 2", "Key 8", "Key 8"}) {
      type(s, {{k}});
    }
    // RETURN, the audio taken from its press on
    const auto ret = s.controller().find_button("Key RETURN");
    REQUIRE(ret.has_value());
    auto enter = s.make_input();
    enter.set_pressed(*ret, true);
    int peak = 0;
    for (int i = 0; i < 100; ++i) {
      s.run_frame(i < 4 ? enter : s.make_input());
      for (const auto v : s.core().audio().samples) {
        peak = std::max(peak, std::abs(static_cast<int>(v)));
      }
    }
    INFO("quiet " << quiet << ", speaking " << peak);
    CHECK(peak > quiet + 1000);
    // then a status read (OSBYTE 158): talk status (bit 7) clear again
    poke_routine({}, true);
    run(s, 100);
    type_text(s, "CALL 12288");
    run(s, 20);
    CHECK((ram->peek(0x70) & 0x80) == 0);
  }
}

// The Music 5000 (the sync setting) on the 1 MHz bus: a routine writes waveform 0 (a square wave) through JIM with
// FRED's page register at &30, then channel 0's registers (page &3E: the wave RAM's top page) for about 440 Hz at
// full amplitude, panned left. The synth's left channel then sounds and its right stays silent.
TEST_CASE("BBC Micro: the Music 5000 plays a channel written over the 1 MHz bus", "[bbcmicro][music5000]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  const auto* f = cores::find_core("bbcmicro");
  auto sync = sync_for("B");
  sync.set("music5000", true);
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
  run(s, 150);
  auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  const std::vector<std::uint8_t> code = {
      0xA9, 0x30, 0x8D, 0xFF, 0xFC,  // LDA #&30: STA &FCFF (wave RAM page 0)
      0xA2, 0x00,                    // LDX #0
      0x8A, 0xC9, 0x40,              // .loop TXA: CMP #64
      0xA9, 0xFF, 0x90, 0x02,        // LDA #&FF: BCC store
      0xA9, 0x7F,                    // LDA #&7F
      0x9D, 0x00, 0xFD,              // .store STA &FD00,X
      0xE8, 0xE0, 0x80, 0xD0, 0xEF,  // INX: CPX #128: BNE loop
      0xA9, 0x3E, 0x8D, 0xFF, 0xFC,  // LDA #&3E: STA &FCFF (page 7: the registers)
      0xA9, 0x40, 0x8D, 0x00, 0xFD,  // frequency &026540: about 440 Hz at 46,875 samples a second
      0xA9, 0x65, 0x8D, 0x10, 0xFD,  //
      0xA9, 0x02, 0x8D, 0x20, 0xFD,  //
      0xA9, 0x00, 0x8D, 0x50, 0xFD,  // waveform 0
      0xA9, 0x7F, 0x8D, 0x60, 0xFD,  // amplitude &7F
      0xA9, 0x08, 0x8D, 0x70, 0xFD,  // pan 8: left
      0x60};
  for (std::size_t i = 0; i < code.size(); ++i) {
    ram->poke(0x3000 + i, code[i]);
  }
  type_text(s, "CALL 12288");
  int left = 0, right = 0;
  for (int i = 0; i < 20; ++i) {
    s.run_frame(s.make_input());
    const auto samples = s.core().audio().samples;
    for (std::size_t j = 0; j + 1 < samples.size(); j += 2) {
      left = std::max(left, std::abs(static_cast<int>(samples[j])));
      right = std::max(right, std::abs(static_cast<int>(samples[j + 1])));
    }
  }
  INFO("left " << left << ", right " << right);
  CHECK(left > 1000);
  CHECK(right < 100);
}

TEST_CASE("BBC Micro: CAPS LOCK and SHIFT LOCK lamps follow the addressable latch", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  auto s = boot("B");
  auto* keyboard = s->core().service<emu::OnScreenKeyboard>();
  auto* debug = s->core().service<emu::Debuggable>();
  REQUIRE(keyboard != nullptr);
  REQUIRE(debug != nullptr);

  // outputs 6 (CAPS LOCK) and 7 (SHIFT LOCK) light their LEDs while low
  REQUIRE(debug->set_register("Latch", 0x80));
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key CAPS LOCK"});

  REQUIRE(debug->set_register("Latch", 0x40));
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key SHIFT LOCK"});

  REQUIRE(debug->set_register("Latch", 0x00));
  CHECK(keyboard->lit_keys() == (std::vector<std::string>{"Key CAPS LOCK", "Key SHIFT LOCK"}));

  REQUIRE(debug->set_register("Latch", 0xC0));
  CHECK(keyboard->lit_keys().empty());
}
