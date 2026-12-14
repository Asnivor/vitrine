// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/jupace/deep_thought.h"
#include "cores/jupace/dti.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot_disk(std::string_view model = "Ace16K") {
  const auto* factory = cores::find_core("jupace");
  REQUIRE(factory);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto declarations = factory->firmware();
  if (!firmware.resolve(declarations[0]).found() || !firmware.resolve(declarations[1]).found()) {
    SKIP("Local Jupiter Ace firmware is missing");
  }
  const auto dos = std::ranges::find_if(declarations, [](const emu::FirmwareRequirement& r) {
    return r.id == "jupace.dos";
  });
  REQUIRE(dos != declarations.end());
  if (!firmware.resolve(*dos).found()) {
    SKIP("Local Deep Thought DOS ROM is missing");
  }
  host::SessionOptions options;
  options.firmware = firmware.provider(declarations);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string(model));
  sync.set("deepthought", true);
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void key(host::Session& session, std::string_view name, bool shift = false, bool symbol = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(*session.controller().find_button("Key Shift"), true);
  }
  if (symbol) {
    input.set_pressed(*session.controller().find_button("Key Symbol Shift"), true);
  }
  if (shift || symbol) {
    session.run_frame(input);
  }
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  input.set_pressed(*button, false);
  if (shift) {
    input.set_pressed(*session.controller().find_button("Key Shift"), false);
  }
  if (symbol) {
    input.set_pressed(*session.controller().find_button("Key Symbol Shift"), false);
  }
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
}

void press_control(host::Session& session, std::string_view name) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  input.clear();
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
}

emu::MemoryDomain& bus(host::Session& session) {
  return *session.core().service<emu::MemoryDomains>()->find("System Bus");
}

std::string screen_text(host::Session& session) {
  auto& memory = bus(session);
  std::string text;
  for (int i = 0; i < 24 * 32; ++i) {
    const auto code = memory.peek(0x2400 + i);
    text.push_back(code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ');
  }
  return text;
}

bool screen_has(host::Session& session, std::string_view words) {
  return screen_text(session).find(words) != std::string::npos;
}

void type_line(host::Session& session, std::string_view line) {
  for (const char c : line) {
    if (c == ' ') {
      key(session, "Key Space");
    } else if (c == '*') {
      key(session, "Key B", false, true);
    } else if (c == '.') {
      key(session, "Key M", false, true);
    } else if (c == ':') {
      key(session, "Key Z", false, true);
    } else if (c == ';') {
      key(session, "Key O", false, true);
    } else if (c == '"') {
      key(session, "Key P", false, true);
    } else if (c == '@') {
      key(session, "Key 2", false, true);
    } else if (c >= '0' && c <= '9') {
      key(session, std::string("Key ") + c);
    } else if (c >= 'A' && c <= 'Z') {
      key(session, std::string("Key ") + c, true);
    } else if (c >= 'a' && c <= 'z') {
      key(session, std::string("Key ") + static_cast<char>(c - 'a' + 'A'));
    }
  }
  key(session, "Key Enter");
}

std::size_t disk_slot(host::Session& session) {
  const auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  const auto it = std::ranges::find_if(slots, [](const emu::MediaSlot& s) { return s.id == "disk"; });
  REQUIRE(it != slots.end());
  return static_cast<std::size_t>(std::distance(slots.begin(), it));
}

void insert_blank_disk(host::Session& session) {
  const auto image = cores::jupace::write_dti(cores::jupace::blank_dti());
  session.insert_media(disk_slot(session), image, "blank.dti");
}

bool wait_for(host::Session& session, std::string_view marker, int max_frames = 2000) {
  int frames = 0;
  while (frames < max_frames && !screen_has(session, marker)) {
    run(session, 10);
    frames += 10;
  }
  return screen_has(session, marker);
}

void clear_screen(host::Session& session);

void format_disk(host::Session& session) {
  clear_screen(session);
  type_line(session, "2048 40 xformat");
  const bool ok = wait_for(session, "OK", 3000);
  INFO(screen_text(session));
  REQUIRE(ok);
}

} // namespace

TEST_CASE("Deep Thought disk: XFORMAT and CAT (local)", "[jupace][local]") {
  auto session = boot_disk();
  run(*session, 60);
  insert_blank_disk(*session);
  type_line(*session, "2048 40 xformat");
  const bool formatted = wait_for(*session, "OK", 3000);
  INFO(screen_text(*session));
  CHECK(formatted);
  type_line(*session, "cat");
  const bool cat = wait_for(*session, "bytes free", 3000);
  INFO(screen_text(*session));
  CHECK(cat);
}

namespace {

std::uint16_t word_at(host::Session& session, int address) {
  auto& memory = bus(session);
  return static_cast<std::uint16_t>(memory.peek(address) | (memory.peek(address + 1) << 8));
}

void clear_screen(host::Session& session) {
  auto& memory = bus(session);
  for (int i = 0; i < 24 * 32; ++i) {
    memory.poke(0x2400 + i, 0x20);
  }
  run(session, 1);
}

template <class Predicate>
bool wait_until(host::Session& session, Predicate predicate, int max_frames = 2000) {
  int frames = 0;
  while (frames < max_frames && !predicate()) {
    run(session, 10);
    frames += 10;
  }
  return predicate();
}

} // namespace

TEST_CASE("Deep Thought disk: DSAVE, CAT, reset and DLOAD, with write-back (local)", "[jupace][local]") {
  auto session = boot_disk();
  run(*session, 60);
  insert_blank_disk(*session);

  // format the disk
  type_line(*session, "2048 40 xformat");
  REQUIRE(wait_for(*session, "OK", 3000));

  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slot = disk_slot(*session);
  const auto formatted = bay->written(slot, 0);
  REQUIRE(formatted.has_value());
  CHECK(formatted->extension == "dti");
  const auto formatted_image = cores::jupace::read_dti(formatted->image);
  const auto formatted_cat = cores::jupace::dti_catalogue(formatted_image);
  REQUIRE(formatted_cat.has_value());
  CHECK(formatted_cat->tracks == 40);
  CHECK(formatted_cat->block_length == 2048);
  CHECK(formatted_cat->files.empty());
  CHECK(formatted_cat->free_bytes == 38 * 2048);

  // define a word and save the dictionary
  clear_screen(*session);
  const auto dictionary_before = word_at(*session, 0x3C37);
  type_line(*session, ": hi 42 . ;");
  CHECK(wait_for(*session, "OK", 500));
  CHECK(word_at(*session, 0x3C37) != dictionary_before);
  clear_screen(*session);
  type_line(*session, "dsave hi");
  const bool saved = wait_for(*session, "OK", 4000);
  INFO(screen_text(*session));
  CHECK(saved);

  // CAT lists the file and its type
  clear_screen(*session);
  type_line(*session, "cat");
  const bool cat = wait_for(*session, "bytes free", 3000);
  INFO(screen_text(*session));
  CHECK(cat);
  CHECK(screen_has(*session, "hi"));
  CHECK(screen_has(*session, "dict"));

  // the written disk comes back through MediaBay, with the catalogue in track 0
  const auto written = bay->written(slot, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "dti");
  const auto written_image = cores::jupace::read_dti(written->image);
  const auto written_cat = cores::jupace::dti_catalogue(written_image);
  REQUIRE(written_cat.has_value());
  REQUIRE(written_cat->files.size() == 1);
  CHECK(written_cat->files[0].name == "hi");
  CHECK(written_cat->files[0].address == 0);  // a DICT file
  CHECK(written_cat->files[0].length > 0);
  CHECK(written_cat->free_bytes == 38 * 2048 - 2048);
  // a .dti the core writes reads back identically
  CHECK(cores::jupace::write_dti(cores::jupace::read_dti(written->image)) == written->image);

  // the DiskInfo service shows the catalogue
  auto* info = session->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 1);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->filesystem == "Deep Thought DOS");
  CHECK(report->layout == "40 tracks of 2048 bytes");
  REQUIRE(report->files.size() == 1);
  CHECK(report->files[0].name == "hi");
  CHECK(report->files[0].size == written_cat->files[0].length);
  CHECK(report->files[0].detail == "DICT");
  CHECK(report->free_bytes == 38 * 2048 - 2048);

  // reset the machine: the word is gone from the dictionary until DLOAD brings it back
  press_control(*session, "Reset");
  run(*session, 80);
  clear_screen(*session);
  type_line(*session, "dload hi");
  const bool loaded = wait_for(*session, "OK", 4000);
  INFO(screen_text(*session));
  CHECK(loaded);
  clear_screen(*session);
  type_line(*session, "hi");
  CHECK(wait_for(*session, "42", 500));
  INFO(screen_text(*session));
  CHECK(screen_has(*session, "42"));
}

TEST_CASE("Deep Thought interface is optional and its disk slot is there when fitted (local)", "[jupace][local]") {
  const auto* factory = cores::find_core("jupace");
  REQUIRE(factory);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto declarations = factory->firmware();
  if (!firmware.resolve(declarations[0]).found() || !firmware.resolve(declarations[1]).found()) {
    SKIP("Local Jupiter Ace firmware is missing");
  }
  host::SessionOptions options;
  options.firmware = firmware.provider(declarations);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string("Ace16K"));
  host::Session plain(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
  auto* bay = plain.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->slots().size() == 2);
  CHECK(plain.core().service<emu::DriveActivity>() == nullptr);
  CHECK(plain.core().service<emu::DiskInfo>() == nullptr);

  auto disk = boot_disk();
  auto* disk_bay = disk->core().service<emu::MediaBay>();
  REQUIRE(disk_bay != nullptr);
  REQUIRE(disk_bay->slots().size() == 3);
  CHECK(disk_bay->slots()[2].id == "disk");
  CHECK(disk_bay->slots()[2].extensions == std::vector<std::string>{"dti"});
  CHECK(disk->core().service<emu::DriveActivity>() != nullptr);
  CHECK(disk->core().service<emu::DiskInfo>() != nullptr);
  // the boot ROM patches and the DOS ROM are in the machine's map
  auto& memory = bus(*disk);
  CHECK(memory.peek(0x002F) == 0xC3);
  CHECK(memory.peek(0x0030) == 0x15);
  CHECK(memory.peek(0x0031) == 0xF8);
  CHECK(memory.peek(0x0096) == 0xFD);
  CHECK(memory.peek(0x0097) == 0xFF);
  CHECK(memory.peek(0xF000) == 0x44);  // the DOS ROM's first byte
  CHECK(disk->core().service<emu::MemoryDomains>()->find("DOS ROM") != nullptr);
}

TEST_CASE("Deep Thought disk: drive activity, light, disk info and write protect (local)", "[jupace][local]") {
  auto session = boot_disk();
  run(*session, 60);
  insert_blank_disk(*session);
  const auto slot = disk_slot(*session);

  auto* bay = session->core().service<emu::MediaBay>();
  auto* activity = session->core().service<emu::DriveActivity>();
  auto* info = session->core().service<emu::DiskInfo>();
  auto* light = session->core().service<emu::DriveLight>();
  REQUIRE(bay != nullptr);
  REQUIRE(activity != nullptr);
  REQUIRE(info != nullptr);
  REQUIRE(light != nullptr);

  CHECK(bay->write_protected(slot) == false);
  CHECK(bay->set_write_protected(slot, true));
  CHECK(bay->write_protected(slot) == true);
  CHECK(bay->set_write_protected(slot, false));
  CHECK(bay->write_protected(slot) == false);

  // before a format, the drive is there but the disk has no catalogue
  {
    const auto drives = activity->drives();
    REQUIRE(drives.size() == 1);
    CHECK(drives[0].kind == "5.25inch");
    CHECK(drives[0].disk);
    CHECK_FALSE(drives[0].motor);
    CHECK(info->disk_drives() == 1);
    const auto report = info->disk_report(0);
    REQUIRE(report.has_value());
    CHECK(report->files.empty());
    CHECK(report->filesystem.empty());
    CHECK(report->cylinders == 40);
  }

  format_disk(*session);

  // CAT turns the motor on; the drive light and activity report it
  clear_screen(*session);
  type_line(*session, "cat");
  const auto drives_running = activity->drives();
  REQUIRE(drives_running.size() == 1);
  CHECK(drives_running[0].motor);
  CHECK(drives_running[0].steps > 0);
  CHECK(light->light_on());
  CHECK(light->light_label() == "Disk");
  CHECK(info->disk_live(0).motor);
  CHECK(wait_for(*session, "bytes free", 3000));
  run(*session, 5);
  CHECK_FALSE(activity->drives()[0].motor);

  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->name == "blank.dti");
  CHECK(report->filesystem == "Deep Thought DOS");
  CHECK(report->layout == "40 tracks of 2048 bytes");
  CHECK(report->free_bytes == 38 * 2048);

  // a protected disk refuses to be formatted again and does not change
  const auto before = bay->written(slot, 0);
  REQUIRE(before.has_value());
  CHECK(bay->set_write_protected(slot, true));
  clear_screen(*session);
  type_line(*session, "1024 40 xformat");
  const bool refused = wait_for(*session, "write protected", 3000);
  INFO(screen_text(*session));
  CHECK(refused);
  run(*session, 20);
  const auto after = bay->written(slot, 0);
  REQUIRE(after.has_value());
  CHECK(after->image == before->image);
  CHECK(bay->set_write_protected(slot, false));
}

TEST_CASE("Deep Thought disk: writes are in savestates and the interface is deterministic (local)", "[jupace][local]") {
  // determinism with the interface fitted and a disk in the drive
  auto first = boot_disk();
  auto second = boot_disk();
  insert_blank_disk(*first);
  insert_blank_disk(*second);
  run(*first, 70);
  run(*second, 70);
  const auto state = first->save_state();
  type_line(*first, "6 7 * .");
  run(*first, 30);
  type_line(*second, "6 7 * .");
  run(*second, 30);
  CHECK(first->digest() == second->digest());
  second->load_state(state);
  type_line(*second, "6 7 * .");
  run(*second, 30);
  CHECK(first->digest() == second->digest());
  CHECK(first->save_state() == second->save_state());

  // save a file, take a state, then restore it over a fresh machine holding the same blank image
  auto session = boot_disk();
  run(*session, 60);
  insert_blank_disk(*session);
  format_disk(*session);
  clear_screen(*session);
  type_line(*session, ": hi 42 . ;");
  REQUIRE(wait_for(*session, "OK", 500));
  clear_screen(*session);
  type_line(*session, "dsave hi");
  REQUIRE(wait_for(*session, "OK", 4000));
  const auto saved_state = session->save_state();
  const auto slot = disk_slot(*session);
  const auto saved_disk = session->core().service<emu::MediaBay>()->written(slot, 0);
  REQUIRE(saved_disk.has_value());

  auto fresh = boot_disk();
  run(*fresh, 20);
  insert_blank_disk(*fresh);
  fresh->load_state(saved_state);
  run(*fresh, 5);
  const auto restored_disk = fresh->core().service<emu::MediaBay>()->written(slot, 0);
  REQUIRE(restored_disk.has_value());
  CHECK(restored_disk->image == saved_disk->image);
  clear_screen(*fresh);
  type_line(*fresh, "cat");
  CHECK(wait_for(*fresh, "bytes free", 3000));
  INFO(screen_text(*fresh));
  CHECK(screen_has(*fresh, "hi"));
  clear_screen(*fresh);
  type_line(*fresh, "dload hi");
  CHECK(wait_for(*fresh, "OK", 4000));
  clear_screen(*fresh);
  type_line(*fresh, "hi");
  CHECK(wait_for(*fresh, "42", 500));
}

TEST_CASE("Deep Thought .dti format round-trips and its catalogue parses", "[jupace]") {
  using namespace cores::jupace;
  auto image = blank_dti(4, 1, 64);
  REQUIRE(image.tracks.size() == 4);
  image.tracks[0].flags = 0x02;
  image.tracks[0].data = {0xFF, 0xFF, 0x2A, 0x01, 0x02};
  image.tracks[3].data = {0x41, 0x42, 0x43};
  const auto bytes = write_dti(image);
  REQUIRE(is_dti(bytes));
  const auto decoded = read_dti(bytes);
  CHECK(decoded.tracks_per_side == 4);
  CHECK(decoded.sides == 1);
  CHECK(decoded.track_block_size == 64);
  CHECK(decoded.tracks[0].flags == 0x02);
  CHECK(decoded.tracks[0].data == image.tracks[0].data);
  CHECK(decoded.tracks[2].data.empty());
  CHECK(decoded.tracks[3].data == image.tracks[3].data);
  CHECK(write_dti(decoded) == bytes);

  // the alternative layout: the header followed by track_block_size bytes of data
  std::vector<std::uint8_t> other(bytes.begin(), bytes.begin() + 8);
  for (int t = 0; t < 4; ++t) {
    const std::size_t base = 8 + static_cast<std::size_t>(t) * 64;
    other.insert(other.end(), bytes.begin() + static_cast<std::ptrdiff_t>(base),
                 bytes.begin() + static_cast<std::ptrdiff_t>(base + 64));
    other.insert(other.end(), 3, std::uint8_t{0});
  }
  const auto alternative = read_dti(other);
  CHECK(alternative.tracks[0].data == image.tracks[0].data);
  CHECK(alternative.tracks[3].data == image.tracks[3].data);

  // a synthetic Deep Thought DOS catalogue: 4 tracks, 256-byte blocks, one file on track 2
  auto formatted = blank_dti(4, 1, 64);
  std::vector<std::uint8_t> block;
  block.insert(block.end(), 6, 0xFF);
  block.push_back(0x2A);
  block.push_back(4);     // tracks
  block.push_back(0x00);  // block length 256
  block.push_back(0x01);
  block.push_back(1);     // track 2 used by file 1
  block.push_back(0);     // track 3 free
  block.push_back(2);     // name length
  block.push_back('H');
  block.push_back('I');
  block.push_back(0x10);  // length 16
  block.push_back(0x00);
  block.push_back(0x00);  // address 0: a DICT file
  block.push_back(0x00);
  block.push_back(0);  // end of names
  block.push_back(0xAA);  // checksum (not checked by the catalogue reader)
  formatted.tracks[0].data = block;
  const auto catalogue = dti_catalogue(formatted);
  REQUIRE(catalogue.has_value());
  CHECK(catalogue->tracks == 4);
  CHECK(catalogue->block_length == 256);
  REQUIRE(catalogue->files.size() == 1);
  CHECK(catalogue->files[0].name == "HI");
  CHECK(catalogue->files[0].length == 16);
  CHECK(catalogue->files[0].address == 0);
  CHECK(catalogue->free_bytes == 256);

  CHECK_THROWS_AS(read_dti(std::vector<std::uint8_t>{'N', 'O', 'P', 'E'}), std::runtime_error);
  CHECK_THROWS_AS(read_dti(std::vector<std::uint8_t>(bytes.begin(), bytes.begin() + 12)), std::runtime_error);
}
