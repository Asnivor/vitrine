// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VTech Laser/VZ machines: the models boot to BASIC, take typing, and replay deterministically. The ROMs are
// local only (tests/data/local/firmware/vtech); without them these skip.

#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "cores/vtech/keyboard.h"
#include "cores/vtech/tape.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "vtech";
}

bool have_roms() { return std::filesystem::exists(firmware_dir() / "laser200_vtechv12.u09"); }

host::SessionOptions options() {
  const auto* f = cores::find_core("vtech");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model) {
  const auto* f = cores::find_core("vtech");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& memexp = "None") {
  const auto* f = cores::find_core("vtech");
  REQUIRE(f != nullptr);
  auto sync = sync_for(model);
  sync.set("memexp", memexp);
  return cores::start_or_skip(*f, sync, options());
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) session.run_frame(idle);
}

// The 32 x 16 text screen at &7000, the VDG's six-bit character codes as ASCII.
std::string screen(host::Session& session) {
  auto* memory = session.core().service<emu::MemoryDomains>();
  REQUIRE(memory != nullptr);
  auto* bus = memory->find("System Bus");
  REQUIRE(bus != nullptr);
  std::string out;
  for (int row = 0; row < 16; ++row) {
    for (int column = 0; column < 32; ++column) {
      int c = bus->peek(0x7000 + static_cast<std::uint64_t>(row * 32 + column)) & 0x3F;
      out.push_back(static_cast<char>(c < 0x20 ? c + 0x40 : c));
    }
    out.push_back('\n');
  }
  return out;
}

std::filesystem::path local() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local";
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::size_t slot_of(host::Session& session, const std::string& id) {
  auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) return i;
  }
  FAIL("no slot " << id);
  return 0;
}

void press(host::Session& session, const std::string& control, int frames) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(control);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < frames; ++i) session.run_frame(input);
  for (int i = 0; i < 4; ++i) session.run_frame(session.make_input());
}

void type(host::Session& session, std::initializer_list<std::initializer_list<const char*>> keys) {
  for (const auto& chord : keys) {
    auto input = session.make_input();
    for (const char* key : chord) {
      const auto button = session.controller().find_button(key);
      REQUIRE(button.has_value());
      input.set_pressed(*button, true);
    }
    for (int i = 0; i < 4; ++i) session.run_frame(input);
    for (int i = 0; i < 4; ++i) session.run_frame(session.make_input());
  }
}

} // namespace

TEST_CASE("VTech: the Laser 200 boots to BASIC (local)", "[vtech]") {
  if (!have_roms()) {
    SKIP("The VTech ROMs are not in tests/data/local/firmware/vtech");
  }
  auto session = boot("Laser200");
  run(*session, 120);
  const auto text = screen(*session);
  INFO(text);
  CHECK(!text.empty());
  CHECK(text.find("READY") != std::string::npos);
}

TEST_CASE("VTech: clean and composite pictures keep the frame count", "[vtech][picture]") {
  if (!have_roms()) {
    SKIP("The VTech ROMs are not in tests/data/local/firmware/vtech");
  }
  auto session = boot("Laser200");
  run(*session, 20);
  const auto clean = session->core().video();
  std::vector<std::uint32_t> clean_pixels(clean.pixels, clean.pixels + clean.width * clean.height);
  const std::uint64_t clean_frames = session->core().counters().frame;

  auto settings = session->settings();
  CHECK(settings.get_string("signal") == "Clean");
  settings.set("signal", "Composite");
  session->put_settings(settings);
  run(*session, 20);
  const auto composite = session->core().video();
  std::vector<std::uint32_t> composite_pixels(composite.pixels, composite.pixels + composite.width * composite.height);
  const bool same = composite_pixels == clean_pixels;
  CHECK_FALSE(same);
  CHECK(session->core().counters().frame == clean_frames + 20);
}

TEST_CASE("VTech: every model boots to BASIC (local)", "[vtech]") {
  if (!have_roms()) {
    SKIP("The VTech ROMs are not in tests/data/local/firmware/vtech");
  }
  struct Case {
    const char* model;
    const char* banner;
  };
  for (const auto& c : {Case{"Laser110", "BASIC V1.2"}, Case{"Laser200", "BASIC V1.2"}, Case{"Laser210", "BASIC V2.0"},
                        Case{"VZ200", "VZ-200 ENHANCED BASIC V1.01"}, Case{"Laser310", "BASIC V2.0"}}) {
    INFO(c.model);
    auto session = boot(c.model);
    run(*session, 150);
    const auto text = screen(*session);
    INFO(text);
    CHECK(text.find(c.banner) != std::string::npos);
    CHECK(text.find("READY") != std::string::npos);
  }
}

TEST_CASE("VTech: BASIC takes typing (PRINT 6*7) (local)", "[vtech]") {
  if (!have_roms()) {
    SKIP("The VTech ROMs are not in tests/data/local/firmware/vtech");
  }
  for (const char* model : {"Laser200", "Laser310"}) {
    INFO(model);
    auto session = boot(model);
    run(*session, 150);
    type(*session, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key Space"}, {"Key 6"},
                    {"Key Shift", "Key Colon"}, {"Key 7"}, {"Key Return"}});
    run(*session, 10);
    const auto text = screen(*session);
    INFO(text);
    CHECK(text.find("PRINT 6*7") != std::string::npos);
    CHECK(text.find(" 42") != std::string::npos);
  }
}

TEST_CASE("VTech: a .vz snapshot runs a BASIC game (local)", "[vtech]") {
  const auto file = local() / "vtech" / "tosec" / "VTech" / "Laser 200" / "Demos" / "[VZ]" / "3D Pyramids (19xx)(-)" /
                    "3D Pyramids (19xx)(-).vz";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The VTech ROMs or the snapshot are not in tests/data/local");
  }
  auto session = boot("Laser200");
  run(*session, 100);
  session->insert_media(slot_of(*session, "snapshot"), read_file(file), file.filename().string());
  type(*session, {{"Key R"}, {"Key U"}, {"Key N"}, {"Key Return"}});
  run(*session, 150);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("PYRAMID HEIGHT") != std::string::npos);
}

TEST_CASE("VTech: a .vz machine-code snapshot runs (local)", "[vtech]") {
  const auto file = local() / "vtech" / "tosec" / "VTech" / "Laser 200" / "Demos" / "[VZ]" /
                    "Cat, The (2002-07-12)(Maunder, Dave)" / "Cat, The (2002-07-12)(Maunder, Dave).vz";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The VTech ROMs or the snapshot are not in tests/data/local");
  }
  auto session = boot("Laser200", "64K");
  run(*session, 100);
  session->insert_media(slot_of(*session, "snapshot"), read_file(file), file.filename().string());
  run(*session, 150);
  const auto text = screen(*session);
  INFO(text);
  // The program is running: the screen is no longer the BASIC prompt.
  CHECK(text.find("READY") == std::string::npos);
}

TEST_CASE("VTech: VZ DOS boots and lists a disk (local)", "[vtech][.slow]") {
  const auto file = local() / "vtech" / "tosec" / "VTech" / "Laser 200" / "Magazines" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions)" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions).dsk";
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "vtech_fdc_vzdos.rom") ||
      !std::filesystem::exists(file)) {
    SKIP("The VTech ROMs, VZ DOS ROM or disk are not in tests/data/local");
  }
  const auto* f = cores::find_core("vtech");
  auto sync = sync_for("Laser200");
  sync.set("disk", true);
  sync.set("memexp", "64K");
  auto session = cores::start_or_skip(*f, sync, options());
  session->insert_media(slot_of(*session, "drive_1"), read_file(file), file.filename().string());
  run(*session, 250);
  type(*session, {{"Key D"}, {"Key I"}, {"Key R"}, {"Key Return"}});
  run(*session, 400);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("DISKMAG") != std::string::npos);
}

TEST_CASE("VTech: VZ DOS loads and runs a program from disk (local)", "[vtech][.slow]") {
  const auto file = local() / "vtech" / "tosec" / "VTech" / "Laser 200" / "Magazines" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions)" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions).dsk";
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "vtech_fdc_vzdos.rom") ||
      !std::filesystem::exists(file)) {
    SKIP("The VTech ROMs, VZ DOS ROM or disk are not in tests/data/local");
  }
  const auto* f = cores::find_core("vtech");
  auto sync = sync_for("Laser200");
  sync.set("disk", true);
  sync.set("memexp", "64K");
  auto session = cores::start_or_skip(*f, sync, options());
  session->insert_media(slot_of(*session, "drive_1"), read_file(file), file.filename().string());
  run(*session, 250);
  type(*session, {{"Key L"}, {"Key O"}, {"Key A"}, {"Key D"}, {"Key Space"}, {"Key Shift", "Key 2"},
                  {"Key D"}, {"Key I"}, {"Key S"}, {"Key K"}, {"Key M"}, {"Key A"}, {"Key G"}, {"Key Shift", "Key 2"},
                  {"Key Return"}});
  run(*session, 300);
  type(*session, {{"Key R"}, {"Key U"}, {"Key N"}, {"Key Return"}});
  run(*session, 400);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("READY") == std::string::npos);
}

TEST_CASE("VTech: VZ DOS loads a .vz program that the media tool put on a disk (local)", "[vtech][vzedit]") {
  const auto file = local() / "vtech" / "tosec" / "VTech" / "Laser 200" / "Magazines" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions)" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions).dsk";
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "vtech_fdc_vzdos.rom") ||
      !std::filesystem::exists(file)) {
    SKIP("The VTech ROMs, VZ DOS ROM or disk are not in tests/data/local");
  }
  // 10 PRINT 6*7*1001, as the ROM keeps it from 7AE9
  std::vector<std::uint8_t> program = {'V', 'Z', 'F', '0', 'S', 'U', 'M'};
  program.resize(21);
  program.insert(program.end(), {0xF0, 0xE9, 0x7A});
  program.insert(program.end(), {0xF9, 0x7A, 10, 0, 0xB2, ' ', '6', 0xCF, '7', 0xCF, '1', '0', '0', '1', 0, 0, 0, 0});
  program[24] = 0xF8;
  media::ImageEdit edit(media::open_medium(read_file(file), "disk.dsk"));
  CHECK(edit.add(0, "", {"SUM.vz", program, {}, {}}) == "SUM");
  CHECK_THROWS(edit.add(0, "", {"SUM.vz", program, {}, {}}));
  CHECK_THROWS(edit.add(0, "", {"LARGE", std::vector<std::uint8_t>(60'000), {}, {}}));
  const auto before = edit.medium().volumes[0].files->free_bytes();
  CHECK(edit.add(0, "", {"NOTES", std::vector<std::uint8_t>(500, 0x41), {}, {}}) == "NOTES");
  CHECK(edit.rename(0, "NOTES", "OTHER") == "OTHER");
  edit.remove(0, "OTHER");
  CHECK(edit.medium().volumes[0].files->free_bytes() == before);

  const auto* f = cores::find_core("vtech");
  auto sync = sync_for("Laser200");
  sync.set("disk", true);
  sync.set("memexp", "64K");
  auto session = cores::start_or_skip(*f, sync, options());
  session->insert_media(slot_of(*session, "drive_1"), edit.image(), "disk.dsk");
  run(*session, 250);
  type(*session, {{"Key L"},
                  {"Key O"},
                  {"Key A"},
                  {"Key D"},
                  {"Key Space"},
                  {"Key Shift", "Key 2"},
                  {"Key S"},
                  {"Key U"},
                  {"Key M"},
                  {"Key Shift", "Key 2"},
                  {"Key Return"}});
  run(*session, 400);
  type(*session, {{"Key R"}, {"Key U"}, {"Key N"}, {"Key Return"}});
  run(*session, 60);
  type(*session, {{"Key L"}, {"Key I"}, {"Key S"}, {"Key T"}, {"Key Return"}});
  run(*session, 100);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("10 PRINT 6*7*1001") != std::string::npos);
  CHECK(text.find("42042") != std::string::npos);
}

TEST_CASE("VTech: VZ DOS saves a program to disk and writes it back (local)", "[vtech][.slow]") {
  const auto file = local() / "vtech" / "tosec" / "VTech" / "Laser 200" / "Magazines" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions)" /
                    "VZED Disk Magazine 1 (1990)(Oakley, Jason - Sapphire Productions).dsk";
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "vtech_fdc_vzdos.rom") ||
      !std::filesystem::exists(file)) {
    SKIP("The VTech ROMs, VZ DOS ROM or disk are not in tests/data/local");
  }
  const auto* f = cores::find_core("vtech");
  auto sync = sync_for("Laser200");
  sync.set("disk", true);
  sync.set("memexp", "64K");
  auto session = cores::start_or_skip(*f, sync, options());
  const auto slot = slot_of(*session, "drive_1");
  const auto original = read_file(file);
  session->insert_media(slot, original, file.filename().string());
  run(*session, 250);
  const auto before_save = session->save_state();
  type(*session, {{"Key 1"}, {"Key 0"}, {"Key Space"}, {"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"},
                  {"Key Space"}, {"Key 9"}, {"Key 8"}, {"Key 7"}, {"Key 6"}, {"Key Return"}});
  type(*session, {{"Key S"}, {"Key A"}, {"Key V"}, {"Key E"}, {"Key Space"}, {"Key Shift", "Key 2"},
                  {"Key T"}, {"Key E"}, {"Key S"}, {"Key T"}, {"Key Shift", "Key 2"}, {"Key Return"}});
  run(*session, 1200);
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(slot, 0);
  REQUIRE(written.has_value());
  const bool changed = written->image.size() == original.size() &&
                       std::mismatch(written->image.begin(), written->image.end(), original.begin()).first !=
                           written->image.end();
  CHECK(changed);
  CHECK(written->extension == "dsk");

  // The running DOS sees the new file in its directory.
  type(*session, {{"Key D"}, {"Key I"}, {"Key R"}, {"Key Return"}});
  run(*session, 400);
  const auto listing = screen(*session);
  INFO(listing);
  CHECK(listing.find("TEST") != std::string::npos);

  // A fresh machine boots the written image and loads the program back.
  const auto state = session->save_state();
  auto check = cores::start_or_skip(*f, sync, options());
  check->insert_media(slot_of(*check, "drive_1"), written->image, "saved.dsk");
  run(*check, 250);
  type(*check, {{"Key L"}, {"Key O"}, {"Key A"}, {"Key D"}, {"Key Space"}, {"Key Shift", "Key 2"},
                {"Key T"}, {"Key E"}, {"Key S"}, {"Key T"}, {"Key Shift", "Key 2"}, {"Key Return"}});
  run(*check, 400);
  type(*check, {{"Key L"}, {"Key I"}, {"Key S"}, {"Key T"}, {"Key Return"}});
  run(*check, 100);
  const auto listed = screen(*check);
  INFO(listed);
  CHECK(listed.find("PRINT 9876") != std::string::npos);

  // The state saved after the write keeps the written track; the one saved before it puts the image back.
  session->load_state(state);
  CHECK(bay->written(slot, 0).has_value());
  session->load_state(before_save);
  CHECK_FALSE(bay->written(slot, 0).has_value());
}

TEST_CASE("VTech: replays deterministically from a savestate (local)", "[vtech]") {
  if (!have_roms()) {
    SKIP("The VTech ROMs are not in tests/data/local/firmware/vtech");
  }
  const auto* f = cores::find_core("vtech");
  for (const char* model : {"Laser200", "Laser310"}) {
    INFO(model);
    const auto report = host::verify_determinism(*f, sync_for(model), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("VTech: the cassette waveform reads back the same twice", "[vtech]") {
  const std::vector<std::uint8_t> data = {0x80, 0x80, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xF0, 'T', 'E', 'S', 'T', 0, 0xE9, 0x7A};
  const auto first = vitrine::cores::vtech::read_vtech_tape(data, "test");
  const auto second = vitrine::cores::vtech::read_vtech_tape(data, "test");
  REQUIRE(first.size() == 1);
  REQUIRE(second.size() == 1);
  CHECK(!first[0].periods.empty());
  CHECK(first[0].periods == second[0].periods);
  CHECK(first[0].levels == second[0].levels);
}

TEST_CASE("VTech: the on-screen keyboard has all 45 keys", "[vtech]") {
  const auto rows = vitrine::cores::vtech::keyboard_rows();
  std::vector<std::string> seen;
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      seen.push_back(key.control);
      CHECK(!key.label.empty());
    }
  }
  CHECK(seen.size() == 45);
  for (const auto& key : vitrine::cores::vtech::keys()) {
    CHECK(std::count(seen.begin(), seen.end(), key.control) == 1);
  }
}

TEST_CASE("VTech: the tape transport loads and plays a cassette", "[vtech]") {
  auto session = boot("Laser200");
  run(*session, 50);
  const std::vector<std::uint8_t> image = {0x80, 0x80, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xF0, 'T', 0};
  session->insert_media(slot_of(*session, "tape"), image, "synthetic.cas");
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  press(*session, "Play Tape", 4);
  CHECK(deck->playing());
  press(*session, "Stop Tape", 4);
  CHECK(!deck->playing());
}

// The recording loads back and runs. (It was hidden as failing because the test waited for the deck to stop, which it
// never does on a machine without a motor relay: the blank tape plays on.)
TEST_CASE("VTech: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[vtech][local]") {
  if (!have_roms()) {
    SKIP("The VTech ROMs are not in tests/data/local/firmware/vtech");
  }

  auto session = boot("Laser200");
  run(*session, 150);
  type(*session, {{"Key 1"},
                  {"Key 0"},
                  {"Key Space"},
                  {"Key P"},
                  {"Key R"},
                  {"Key I"},
                  {"Key N"},
                  {"Key T"},
                  {"Key Space"},
                  {"Key 4"},
                  {"Key 2"},
                  {"Key Return"}});
  run(*session, 120);

  const auto tape_slot = slot_of(*session, "tape");
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  session->insert_media(tape_slot, blank->image, "blank." + blank->extension);

  press(*session, "Record Tape", 4);
  type(*session, {{"Key C"},
                  {"Key S"},
                  {"Key A"},
                  {"Key V"},
                  {"Key E"},
                  {"Key Space"},
                  {"Key Shift", "Key 2"},
                  {"Key T"},
                  {"Key Shift", "Key 2"},
                  {"Key Return"}});

  bool save_started = false;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*session, 1);
    if (deck->tape_recording()) {
      save_started = true;
    }
    if (save_started && !deck->tape_recording()) {
      break;
    }
  }
  REQUIRE(save_started);
  press(*session, "Stop Tape", 4);

  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(tape_slot, 0);
  REQUIRE(written.has_value());

  auto fresh = boot("Laser200");
  run(*fresh, 150);
  fresh->insert_media(tape_slot, written->image, "saved." + written->extension);
  type(*fresh, {{"Key C"},
                {"Key L"},
                {"Key O"},
                {"Key A"},
                {"Key D"},
                {"Key Space"},
                {"Key Shift", "Key 2"},
                {"Key T"},
                {"Key Shift", "Key 2"},
                {"Key Return"}});
  press(*fresh, "Play Tape", 4);

  // the VZ has no motor relay: the deck plays on past the program (the blank tape's rest), so give the load its time
  auto* fresh_deck = fresh->core().service<emu::TapeDeckStatus>();
  REQUIRE(fresh_deck != nullptr);
  run(*fresh, 4000);
  CHECK(fresh_deck->playing());
  press(*fresh, "Stop Tape", 4);
  type(*fresh, {{"Key R"}, {"Key U"}, {"Key N"}, {"Key Return"}});
  run(*fresh, 120);
  const auto text = screen(*fresh);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("VTech: CLOAD loads a TOSEC tape through the ROM and RUN runs it (local)", "[vtech][.slow]") {
  const auto tape = local() / "vtech" / "tosec" / "VTech" / "Laser 200" / "Demos" / "[CVZ]" /
                    "Demonstration Tape - Bar Chart 1 (19xx)(-)(File 04 of 18)" /
                    "Demonstration Tape - Bar Chart 1 (19xx)(-)(File 04 of 18).cvz";
  if (!have_roms() || !std::filesystem::exists(tape)) {
    SKIP("The VTech ROMs or the tape are not in tests/data/local");
  }
  // The tape's bytes: a leader of &80, five &FE, the type (&F0, BASIC), the name and a zero, the start and end
  // addresses, then the program as it sits in memory.
  const auto image = read_file(tape);
  const auto name_end = std::find(image.begin() + 0x105, image.end(), 0);
  REQUIRE(name_end != image.end());
  const auto data = static_cast<std::size_t>(name_end - image.begin()) + 5;
  const int start = image[data - 4] | (image[data - 3] << 8);
  auto session = boot("Laser200");
  run(*session, 150);
  session->insert_media(slot_of(*session, "tape"), image, tape.filename().string());
  type(*session, {{"Key C"}, {"Key L"}, {"Key O"}, {"Key A"}, {"Key D"}, {"Key Return"}});
  press(*session, "Play Tape", 4);
  run(*session, 1500);
  CHECK(screen(*session).find("LOADING") != std::string::npos);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < 32; ++i) {
    CHECK(bus->peek(static_cast<std::uint64_t>(start) + i) == image[data + i]);
  }
  type(*session, {{"Key R"}, {"Key U"}, {"Key N"}, {"Key Return"}});
  run(*session, 200);
  CHECK(screen(*session).find("BAR CHART") != std::string::npos);
}

TEST_CASE("VTech: the joystick interface adds its controls", "[vtech]") {
  const auto* f = cores::find_core("vtech");
  auto sync = sync_for("Laser200");
  sync.set("joystick", true);
  auto session = cores::start_or_skip(*f, sync, options());
  for (const char* control : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire", "P1 Fire 2", "P2 Up", "P2 Fire"}) {
    CHECK(session->controller().find_button(control).has_value());
  }
}
