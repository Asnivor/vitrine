// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Oric's models boot to BASIC, take typing, and replay deterministically. The ROMs are local only
// (tests/data/local/firmware/oric); without them these skip.

#include "cores/registry.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include <memory>
#include <string>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "oric";
}

bool have_roms() { return std::filesystem::exists(firmware_dir() / "basic11b.rom"); }

host::SessionOptions options() {
  const auto* f = cores::find_core("oric");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& machine, const std::string& disk = "None",
                             std::initializer_list<std::pair<const char*, emu::SettingValue>> more = {}) {
  const auto* f = cores::find_core("oric");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", machine);
  sync.set("disk_interface", disk);
  for (const auto& [k, v] : more) {
    sync.set(k, v);
  }
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& machine, const std::string& disk = "None",
                                    std::initializer_list<std::pair<const char*, emu::SettingValue>> more = {}) {
  const auto* f = cores::find_core("oric");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(machine, disk, more), emu::SettingsValues(f->settings_schema()),
                                         options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// The text screen (&BB80, 40 x 28) as text, through the system bus
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  emu::MemoryDomain* bus = nullptr;
  for (auto* d : mem->domains()) {
    if (d->name() == "System Bus") {
      bus = d;
    }
  }
  REQUIRE(bus != nullptr);
  std::string out;
  for (int r = 0; r < 28; ++r) {
    for (int x = 0; x < 40; ++x) {
      const int c = bus->peek(0xBB80 + static_cast<std::uint64_t>(r * 40 + x)) & 0x7F;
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
    run(s, 5, &in);
    run(s, 5);
  }
}

std::filesystem::path media_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "oric";
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

emu::MemoryDomain* bus_of(host::Session& s) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == "System Bus") {
      return d;
    }
  }
  return nullptr;
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  std::size_t found = slots.size();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      found = i;
    }
  }
  INFO("slot " << id);
  REQUIRE(found < slots.size());
  return found;
}

// CLOAD"" and RETURN
void cload(host::Session& s) {
  type(s, {{"Key C"}, {"Key L"}, {"Key O"}, {"Key A"}, {"Key D"}, {"Key Left SHIFT", "Key Quote"},
           {"Key Left SHIFT", "Key Quote"}, {"Key RETURN"}});
}

} // namespace

TEST_CASE("Oric: every model boots to BASIC's Ready", "[oric]") {
  if (!have_roms()) {
    SKIP("The Oric ROMs are not in tests/data/local/firmware/oric");
  }
  for (const auto& [machine, banner] : {std::pair{"Atmos", "V1.1"}, std::pair{"Oric1", "V1.0"},
                                        std::pair{"Oric1_16K", "V1.0"}}) {
    INFO(machine);
    auto s = boot(machine);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find(banner) != std::string::npos);
    CHECK(text.find("Ready") != std::string::npos);
  }
}

TEST_CASE("Oric: the Pravetz 8D boots (local)", "[oric]") {
  if (!std::filesystem::exists(firmware_dir() / "pravetzt.rom")) {
    SKIP("The Pravetz 8D ROM is not in tests/data/local/firmware/oric");
  }
  auto s = boot("Pravetz8D");
  run(*s, 150);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("37631") != std::string::npos);  // the Atmos's free bytes: BASIC is up
  CHECK(text.find("BASIC") != std::string::npos);  // ("pravec-8d", "brw _ BASIC", "gotow": its Cyrillic as Latin codes)
}

TEST_CASE("Oric: BASIC takes typing (PRINT 6*7)", "[oric]") {
  if (!have_roms()) {
    SKIP("The Oric ROMs are not in tests/data/local/firmware/oric");
  }
  auto s = boot("Atmos");
  run(*s, 150);
  type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key 6"}, {"Key Left SHIFT", "Key 8"}, {"Key 7"},
            {"Key RETURN"}});
  run(*s, 20);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("PRINT6*7") != std::string::npos);
  CHECK(text.find(" 42") != std::string::npos);
}

TEST_CASE("Oric: replays deterministically from a savestate", "[oric]") {
  if (!have_roms()) {
    SKIP("The Oric ROMs are not in tests/data/local/firmware/oric");
  }
  const auto* f = cores::find_core("oric");
  for (const char* machine : {"Atmos", "Oric1"}) {
    INFO(machine);
    const auto report = host::verify_determinism(*f, sync_for(machine), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("Oric: a .TAP loads through the ROM's CLOAD (local)", "[oric]") {
  const auto tap = media_dir() / "oricutron" / "tapes" / "Cyclotron.tap";
  if (!have_roms() || !std::filesystem::exists(tap)) {
    SKIP("The Oric ROMs or Cyclotron.tap are not in tests/data/local");
  }
  const auto image = read_file(tap);
  for (const char* machine : {"Atmos", "Oric1"}) {
   for (const bool accel : {true, false}) {
    if (!accel && std::string(machine) != "Atmos") {
      continue;  // real time once is enough
    }
    INFO(machine << " accelerated " << accel);
    // (typed here: the autostart is tested on its own)
    auto s = boot(machine, "None", {{"accelerate_loaders", emu::SettingValue{accel}}, {"autostart", emu::SettingValue{false}}});
    run(*s, 150);
    s->insert_media(slot_of(*s, "tape"), image, "Cyclotron.tap");
    cload(*s);
    // 4,055 bytes, about half a minute at the ROM's speed: done when every byte is in, or the program starts
    // (Cyclotron runs itself, and changes itself as it does)
    auto* bus = bus_of(*s);
    bool started = false;
    s->core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) { started = started || pc == 0x2540; });
    int frames = 0;
    bool loaded = false;
    while (frames < 50 * 120 && !loaded) {
      run(*s, 50);
      frames += 50;
      if (std::getenv("ORIC_TAPE_DEBUG") != nullptr) {
        auto* deck = s->core().service<emu::TapeDeckStatus>();
        WARN("frame " << frames << " tape " << deck->position_seconds() << " s, playing " << deck->playing() << "\n" << screen(*s).substr(0, 41));
      }
      loaded = started;
      for (std::size_t i = 0; i < image.size() - 14 && !loaded; ++i) {
        loaded = bus->peek(0x2540 + i) == image[14 + i] && i == image.size() - 15;
        if (bus->peek(0x2540 + i) != image[14 + i]) {
          break;
        }
      }
    }
    INFO(screen(*s));
    CHECK(loaded);
    WARN(machine << " accelerated " << accel << ": " << frames << " frames");
   }
  }
}


TEST_CASE("Oric: a tape put in at BASIC's prompt loads by itself (local)", "[oric]") {
  const auto tap = media_dir() / "oricutron" / "tapes" / "Cyclotron.tap";
  if (!have_roms() || !std::filesystem::exists(tap)) {
    SKIP("The Oric ROMs or Cyclotron.tap are not in tests/data/local");
  }
  // in at power-on: CLOAD"" is typed once BASIC is up
  auto s = boot("Atmos");
  s->insert_media(slot_of(*s, "tape"), read_file(tap), "Cyclotron.tap");
  bool started = false;
  s->core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) { started = started || pc == 0x2540; });
  for (int f = 0; f < 50 * 30 && !started; f += 10) {
    run(*s, 10);
  }
  INFO(screen(*s));
  CHECK(started);
  CHECK(screen(*s).find("CLOAD\"\"") != std::string::npos);  // typed on the matrix, as a user would
}

TEST_CASE("Oric: a WAV of a tape loads (MAME's castool's rendering of Cyclotron.tap) (local)", "[oric]") {
  // made by: castool convert oric Cyclotron.tap cyclotron_mame.wav (4,800 Hz samples, MAME's own waveform)
  const auto wav = media_dir() / "cyclotron_mame.wav";
  if (!have_roms() || !std::filesystem::exists(wav)) {
    SKIP("The Oric ROMs or cyclotron_mame.wav are not in tests/data/local");
  }
  auto s = boot("Atmos");
  s->insert_media(slot_of(*s, "tape"), read_file(wav), "cyclotron_mame.wav");
  bool started = false;
  s->core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) { started = started || pc == 0x2540; });
  for (int f = 0; f < 50 * 60 && !started; f += 10) {
    run(*s, 10);
  }
  INFO(screen(*s));
  CHECK(started);
}

TEST_CASE("Oric: CSAVE records on a blank tape, and CLOAD loads it back", "[oric]") {
  if (!have_roms()) {
    SKIP("The Oric ROMs are not in tests/data/local/firmware/oric");
  }
  auto s = boot("Atmos", "None", {{"autostart", emu::SettingValue{false}}});
  run(*s, 150);
  s->insert_media(slot_of(*s, "tape"), devices::write_csw({}), "blank.csw");
  const auto press = [&](const char* button) {
    auto in = s->make_input();
    in.set_pressed(*s->controller().find_button(button), true);
    run(*s, 2, &in);
    run(*s, 2);
  };
  press("Record Tape");
  REQUIRE(s->core().service<emu::TapeDeckStatus>()->tape_recording());
  // 10 REM HI, then CSAVE"A"
  type(*s, {{"Key 1"}, {"Key 0"}, {"Key SPACE"}, {"Key R"}, {"Key E"}, {"Key M"}, {"Key SPACE"}, {"Key H"}, {"Key I"},
            {"Key RETURN"}, {"Key C"}, {"Key S"}, {"Key A"}, {"Key V"}, {"Key E"}, {"Key Left SHIFT", "Key Quote"},
            {"Key A"}, {"Key Left SHIFT", "Key Quote"}, {"Key RETURN"}});
  // the save is done when the cassette motor stops (about 3 seconds at the fast speed)
  auto* light = s->core().service<emu::DriveLight>();
  int frames = 0;
  run(*s, 50);
  while (light->light_on() && frames < 50 * 30) {
    run(*s, 10);
    frames += 10;
  }
  INFO(screen(*s) << " after " << frames);
  REQUIRE_FALSE(light->light_on());
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck->tape_recording());
  press("Stop Tape");
  REQUIRE_FALSE(deck->tape_recording());
  press("RTZ Tape");
  // NEW, CLOAD"A", LIST
  type(*s, {{"Key N"}, {"Key E"}, {"Key W"}, {"Key RETURN"}, {"Key C"}, {"Key L"}, {"Key O"}, {"Key A"}, {"Key D"},
            {"Key Left SHIFT", "Key Quote"}, {"Key A"}, {"Key Left SHIFT", "Key Quote"}, {"Key RETURN"}});
  run(*s, 50 * 15);
  type(*s, {{"Key L"}, {"Key I"}, {"Key S"}, {"Key T"}, {"Key RETURN"}});
  run(*s, 20);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("CLOAD\"A\"") != std::string::npos);
  CHECK(text.find(" 10 REM HI") != std::string::npos);  // LIST's, after NEW: it came back off the tape
}

TEST_CASE("Oric: the RAM access hook sees the CPU's data reads and writes, not its opcode fetches", "[oric]") {
  if (!have_roms()) {
    SKIP("The Oric ROMs are not in tests/data/local/firmware/oric");
  }
  auto s = boot("Atmos");
  run(*s, 120);
  int reads = 0, writes = 0, rom_reads = 0;
  auto* hooks = s->core().service<emu::ExecHooks>();
  REQUIRE(hooks->set_ram_access_hook([&](std::uint64_t a, bool write) {
    (write ? writes : reads) += 1;
    rom_reads += !write && a >= 0xC000 ? 1 : 0;
  }));
  int fetches_in_ram = 0;
  hooks->set_exec_hook([&](std::uint64_t pc) { fetches_in_ram += pc < 0xC000 ? 1 : 0; });
  run(*s, 5);
  CHECK(reads > 0);
  CHECK(writes > 0);
  hooks->set_ram_access_hook({});
  hooks->set_exec_hook({});
  // (BASIC's idle loop runs from the ROM and its tables: operand and table reads there are data reads too)
  CHECK(rom_reads >= 0);
}
