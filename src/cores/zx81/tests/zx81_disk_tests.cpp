// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/zx81/zx81_disk.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot_larken(std::string_view ram = "auto") {
  const auto* factory = cores::find_core("zx81");
  REQUIRE(factory);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto declarations = factory->firmware();
  for (const auto& declaration : declarations) {
    if (declaration.id == "zx81.rom_larken" || declaration.id == "zx81.larken") {
      if (!firmware.resolve(declaration).found()) {
        SKIP("Local ZX81 or Larken firmware is missing");
      }
    }
  }
  host::SessionOptions options;
  options.firmware = firmware.provider(declarations);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string("zx81"));
  sync.set("ram", std::string(ram));
  sync.set("disk", std::string("larken"));
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void key(host::Session& session, std::string_view name, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(*session.controller().find_button("Key Shift"), true);
    session.run_frame(input);
  }
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 5; ++i) {
    session.run_frame(input);
  }
  run(session, 5);
}

emu::MemoryDomain& bus(host::Session& session) {
  return *session.core().service<emu::MemoryDomains>()->find("System Bus");
}

std::uint16_t word(emu::MemoryDomain& memory, int address) {
  return memory.peek(address) | (memory.peek(address + 1) << 8);
}

bool display_contains(host::Session& session, std::uint8_t code) {
  auto& memory = bus(session);
  const int start = word(memory, 0x400C);
  const int end = word(memory, 0x4010);
  for (int address = start + 1; start >= 0x407D && address < end && address <= start + 24 * 33 + 33; ++address) {
    if (memory.peek(address) == code) {
      return true;
    }
  }
  return false;
}

bool display_contains_text(host::Session& session, std::string_view text) {
  auto& memory = bus(session);
  const int start = word(memory, 0x400C);
  const int end = word(memory, 0x4010);
  std::vector<std::uint8_t> wanted;
  wanted.reserve(text.size());
  for (const char c : text) {
    if (c >= 'A' && c <= 'Z') {
      wanted.push_back(static_cast<std::uint8_t>(0x26 + (c - 'A')));
    } else if (c >= '0' && c <= '9') {
      wanted.push_back(static_cast<std::uint8_t>(0x1C + (c - '0')));
    } else if (c == '.') {
      wanted.push_back(0x1B);
    } else if (c == ' ') {
      wanted.push_back(0x00);
    } else if (c == '/') {
      wanted.push_back(0x18);
    } else {
      FAIL("display text helper cannot encode " << c);
    }
  }
  for (int address = start + 1; address + static_cast<int>(wanted.size()) <= end &&
                                address + static_cast<int>(wanted.size()) <= start + 24 * 33 + 34;
       ++address) {
    bool match = true;
    for (std::size_t i = 0; i < wanted.size() && match; ++i) {
      match = memory.peek(address + static_cast<int>(i)) == wanted[i];
    }
    if (match) {
      return true;
    }
  }
  return false;
}

void wait_ready(host::Session& session) {
  for (int i = 0; i < 500 && !display_contains(session, 0xB0); ++i) {
    run(session, 1);
  }
  run(session, 6);
}

void type_text(host::Session& session, std::string_view text) {
  for (const char c : text) {
    if (c == ' ') {
      key(session, "Key Space");
    } else if (c == '.') {
      key(session, "Key Period");
    } else if (c == '"') {
      key(session, "Key P", true);
    } else if (c == '+') {
      key(session, "Key K", true);
    } else if (c >= '0' && c <= '9') {
      key(session, std::string("Key ") + c);
    } else if (c >= 'A' && c <= 'Z') {
      key(session, std::string("Key ") + c);
    } else {
      FAIL("unhandled character " << c);
    }
  }
}

void enter(host::Session& session) { key(session, "Key NewLine"); }

std::size_t disk_slot(host::Session& session, std::string_view id) {
  const auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == id) {
      return i;
    }
  }
  FAIL("no media slot " << id);
}

void enter_ldos(host::Session& session) {
  key(session, "Key P");
  key(session, "Key NewLine", true); // FUNCTION mode
  key(session, "Key L");             // the USR token
  type_text(session, "14336");
  enter(session);
  for (int i = 0; i < 200 && !(display_contains(session, 0x17) && display_contains_text(session, "LDOS")); ++i) {
    run(session, 1);
  }
  run(session, 10);
  REQUIRE(display_contains(session, 0x17));
}

// Runs until LDOS has formatted all 80 tracks, then gives it time to return to the monitor prompt.
void format_disk(host::Session& session, std::size_t slot) {
  auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  type_text(session, "FORMAT");
  enter(session);
  bool last = false;
  const auto idle = session.make_input();
  for (int i = 0; i < 12000; ++i) {
    session.run_frame(idle);
    if (i % 20 == 0) {
      const auto current = bay->current(slot);
      const auto written = current ? bay->written(slot, *current) : std::nullopt;
      if (written) {
        const auto track = static_cast<std::size_t>(79) * cores::zx81::kLarkenTrackBytes;
        last = written->image[track] == 0xFF && (written->image[track + 1] & 0x7F) == 79;
      }
    }
    if (last && i > 50) {
      run(session, 200);
      return;
    }
  }
  FAIL("LDOS FORMAT did not finish in 12,000 frames");
}

std::optional<emu::MediaBay::Written> disk_written(host::Session& session, std::size_t slot) {
  auto* bay = session.core().service<emu::MediaBay>();
  const auto current = bay->current(slot);
  return current ? bay->written(slot, *current) : std::nullopt;
}

std::uint64_t current_pc(host::Session& session) {
  const auto* dbg = session.core().service<emu::Debuggable>();
  if (dbg == nullptr) {
    return 0;
  }
  for (const auto& reg : dbg->registers()) {
    if (reg.name == "PC") {
      return reg.value;
    }
  }
  return 0;
}

// BASIC waits for a key: the display is refreshed (a frame ends in the ROM's own field routine or in the display file),
// and the K cursor or a report is on it.
bool wait_for_basic(host::Session& session) {
  const auto idle = session.make_input();
  for (int i = 0; i < 3000; ++i) {
    session.run_frame(idle);
    const auto pc = current_pc(session);
    if ((pc >= 0x04C0 && pc <= 0x04E0) || display_contains(session, 0xB0) || display_contains_text(session, "0/0")) {
      run(session, 10);
      return true;
    }
  }
  return false;
}

} // namespace

TEST_CASE("ZX81 Larken disk format, controller and catalogue", "[zx81]") {
  auto image = cores::zx81::blank_larken_image();
  REQUIRE(cores::zx81::is_larken_image(image));
  CHECK_FALSE(cores::zx81::is_larken_image(std::vector<std::uint8_t>(100)));

  // A directory track with one file using tracks 1 and 2, as the ROM lays it out.
  constexpr int kTrack0 = 0;
  constexpr int kDirectory = 24;
  constexpr int kCells = kDirectory + 80;
  auto& disk = image;
  disk[kTrack0 * 1984 + 0] = 0xFF;
  disk[kTrack0 * 1984 + kDirectory + 0] = 0x80;
  for (int track = 1; track < 80; ++track) {
    disk[kTrack0 * 1984 + kDirectory + track] = static_cast<std::uint8_t>(track);
  }
  disk[kTrack0 * 1984 + kDirectory + 1] = 0x81;
  disk[kTrack0 * 1984 + kDirectory + 2] = 0x82;
  const char* name = "TEST.B1";
  for (int i = 0; i < 7; ++i) {
    const char c = name[i];
    const std::uint8_t code = c == '.'               ? 0x1B
                              : c >= '0' && c <= '9' ? static_cast<std::uint8_t>(0x1C + (c - '0'))
                                                     : static_cast<std::uint8_t>(0x26 + (c - 'A'));
    disk[kTrack0 * 1984 + kCells + 1 + i] = code;
  }
  disk[kTrack0 * 1984 + kCells] = 0xFF;
  disk[kTrack0 * 1984 + kCells + 10] = 0xFD;
  disk[kTrack0 * 1984 + kCells + 11] = 0x81;
  disk[kTrack0 * 1984 + kCells + 12] = 0x82;
  disk[kTrack0 * 1984 + kCells + 13] = 0xF9;
  for (int track = 1; track <= 2; ++track) {
    auto& header = disk[static_cast<std::size_t>(track * 1984)];
    header = 0xFF;
    disk[static_cast<std::size_t>(track * 1984 + 1)] = static_cast<std::uint8_t>(track);
    disk[static_cast<std::size_t>(track * 1984 + 14)] = static_cast<std::uint8_t>(track == 1 ? 0x34 : 0x00);
    disk[static_cast<std::size_t>(track * 1984 + 15)] = static_cast<std::uint8_t>(track == 1 ? 0x12 : 0x01);
  }
  const auto directory = cores::zx81::read_larken_directory(disk);
  REQUIRE(directory.files.size() == 1);
  CHECK(directory.files[0].name == "TEST.B1");
  CHECK(directory.files[0].tracks == std::vector<int>{1, 2});
  CHECK(directory.files[0].blocks == 2);
  CHECK(directory.files[0].size == 0x1234 + 0x0100);
  CHECK(directory.free_tracks == 77);

  // The controller's drive latch, stepping, status bits, write protect and byte transfer.
  cores::zx81::LarkenDisk larken(cores::zx81::blank_larken_image());
  cores::zx81::LarkenController controller;
  controller.bind_disk(0, &larken);
  controller.reset();
  controller.write(0x0845, 0x08, 0); // motor on, side 0
  CHECK((controller.read(0x0843, 0) & cores::zx81::LarkenController::kReady) != 0);
  CHECK((controller.read(0x0843, 0) & cores::zx81::LarkenController::kTrackZero) != 0);
  controller.write(0x0B45, 0x09, 0); // pulse, outward dir
  controller.write(0x0845, 0x08, 0);
  CHECK(controller.cylinder(0) == 0);
  CHECK(controller.bumps(0) == 1);
  controller.write(0x0B45, 0x0B, 0); // pulse, inward dir
  controller.write(0x0A45, 0x0A, 0);
  CHECK(controller.cylinder(0) == 1);
  CHECK((controller.read(0x0843, 0) & cores::zx81::LarkenController::kTrackZero) == 0);
  CHECK(controller.steps(0) == 2);
  larken.write_protected = true;
  CHECK((controller.read(0x0843, 0) & cores::zx81::LarkenController::kWriteProtected) != 0);
  larken.write_protected = false;

  // Track transfer: the window opens after the index delay, then 1,984 bytes move.
  controller.reset();
  controller.write(0x0845, 0x08, 0);
  CHECK((controller.read(0x0843, 0) & cores::zx81::LarkenController::kTrackWindow) == 0);
  CHECK((controller.read(0x0843, cores::zx81::LarkenController::kIndexDelay) &
         cores::zx81::LarkenController::kTrackWindow) != 0);
  controller.write(0x0341, 0x03, 0);
  controller.write(0x1441, 0x14, 0);
  CHECK((controller.read(0x0041, 0) & cores::zx81::LarkenController::kReadReady) != 0);
  for (int i = 0; i < cores::zx81::kLarkenTrackBytes; ++i) {
    controller.write(0x1045, 0x18, 0); // motor, side 0, write enable
    controller.write(0x1049, static_cast<std::uint8_t>(i & 0xFF), 0);
  }
  larken.write_protected = false;
  CHECK((controller.read(0x0043, 0) & cores::zx81::LarkenController::kTrackWindow) == 0);

  // Drive select (the manual's port 87) picks the second drive's disk.
  controller.write(0x0045, 0x00, 0); // motor off
  cores::zx81::LarkenDisk disk2(cores::zx81::blank_larken_image());
  controller.bind_disk(1, &disk2);
  controller.write(0x0257, 0x02, 0);
  CHECK((controller.read(0x0043, 0) & cores::zx81::LarkenController::kReady) == 0);
  controller.write(0x0845, 0x08, 0);
  CHECK((controller.read(0x0043, 0) & cores::zx81::LarkenController::kReady) != 0);
}

TEST_CASE("ZX81 Larken enters LDOS and formats a disk (local)", "[zx81][local]") {
  auto session = boot_larken();
  wait_ready(*session);
  CHECK(bus(*session).peek(0x3800) == 0xAF); // the LDOS ROM at &3800
  CHECK(bus(*session).peek(0x3000) == 0x00); // the 2K buffer at &3000

  enter_ldos(*session);
  CHECK(display_contains(*session, 0x17)); // the LDOS '*' prompt
  CHECK(display_contains_text(*session, "LDOS"));

  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slot = disk_slot(*session, "disk");
  const auto slot2 = disk_slot(*session, "disk2");
  CHECK(bay->slots()[slot].extensions == std::vector<std::string>{"lark"});
  CHECK(bay->slots()[slot2].extensions == std::vector<std::string>{"lark"});
  session->insert_media(slot, cores::zx81::blank_larken_image(), "blank.lark");
  CHECK(bay->write_protected(slot) == std::optional<bool>(false));
  CHECK(bay->set_write_protected(slot, true));
  CHECK(bay->write_protected(slot) == std::optional<bool>(true));
  CHECK(bay->set_write_protected(slot, false));

  auto* activity = session->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  const auto drives_before = activity->drives();
  REQUIRE(drives_before.size() == 2);
  CHECK(drives_before[0].kind == "5.25inch");
  CHECK_FALSE(drives_before[0].motor);
  CHECK(drives_before[0].disk);

  bool saw_motor = false;
  bool saw_step = false;
  bool saw_light = false;
  type_text(*session, "FORMAT");
  enter(*session);
  bool last = false;
  const auto idle = session->make_input();
  for (int i = 0; i < 12000 && !(last && i > 50); ++i) {
    session->run_frame(idle);
    const auto d = activity->drives();
    saw_motor = saw_motor || d[0].motor;
    saw_step = saw_step || d[0].steps > 0;
    saw_light = saw_light || session->core().service<emu::DriveLight>()->light_on();
    if (i % 20 == 0) {
      const auto written = disk_written(*session, slot);
      if (written) {
        const auto track = static_cast<std::size_t>(79) * cores::zx81::kLarkenTrackBytes;
        last = written->image[track] == 0xFF && (written->image[track + 1] & 0x7F) == 79;
      }
    }
  }
  REQUIRE(last);
  run(*session, 200);
  CHECK(saw_motor);
  CHECK(saw_step);
  CHECK(saw_light);

  const auto written = disk_written(*session, slot);
  REQUIRE(written.has_value());
  CHECK(written->extension == "lark");
  CHECK(written->image.size() == static_cast<std::size_t>(cores::zx81::kLarkenImageBytes));
  for (int track = 0; track < cores::zx81::kLarkenTracks; ++track) {
    const auto offset = static_cast<std::size_t>(track) * cores::zx81::kLarkenTrackBytes;
    CAPTURE(track);
    CHECK(written->image[offset] == 0xFF);
    CHECK((written->image[offset + 1] & 0x7F) == track);
  }
  CHECK(written->image[24] == 0x80);
  for (int track = 1; track < 80; ++track) {
    CHECK(written->image[24 + static_cast<std::size_t>(track)] == track);
  }
  const auto directory = cores::zx81::read_larken_directory(written->image);
  CHECK(directory.files.empty());
  CHECK(directory.free_tracks == 79);
  CHECK(display_contains(*session, 0x17)); // back at the LDOS prompt

  const auto* disk_info = session->core().service<emu::DiskInfo>();
  REQUIRE(disk_info != nullptr);
  const auto report = disk_info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->filesystem == "Larken LDOS");
  CHECK(report->cylinders == 40);
  CHECK(report->sides == 2);
  CHECK(report->free_bytes == 79 * 1960);
}

TEST_CASE("ZX81 Larken SAVEs, lists and LOADs a BASIC program (local)", "[zx81][local]") {
  auto session = boot_larken();
  wait_ready(*session);

  // Enter the BASIC program 10 PRINT 6+6 (it prints 12 when run).
  key(*session, "Key 1");
  key(*session, "Key 0");
  key(*session, "Key P");
  key(*session, "Key 6");
  key(*session, "Key K", true);
  key(*session, "Key 6");
  enter(*session);
  run(*session, 60);

  enter_ldos(*session);
  const auto slot = disk_slot(*session, "disk");
  session->insert_media(slot, cores::zx81::blank_larken_image(), "blank.lark");
  run(*session, 10);
  format_disk(*session, slot);

  type_text(*session, "SAVE \"TEST.B1\"");
  enter(*session);
  // SAVE returns to BASIC (JP 0207).
  CHECK(wait_for_basic(*session));

  const auto written = disk_written(*session, slot);
  REQUIRE(written.has_value());
  CHECK(written->extension == "lark");
  const auto media_written = session->written_media();
  REQUIRE(media_written.size() == 1);
  CHECK(media_written[0].extension == "lark");
  CHECK(media_written[0].image == written->image);
  const auto directory = cores::zx81::read_larken_directory(written->image);
  REQUIRE(directory.files.size() == 1);
  CHECK(directory.files[0].name == "TEST.B1");
  CHECK_FALSE(directory.files[0].tracks.empty());
  CHECK(directory.files[0].size > 0);
  CHECK(directory.free_tracks == 79 - static_cast<int>(directory.files[0].tracks.size()));

  // DIRECTORY from the monitor shows the name.
  enter_ldos(*session);
  type_text(*session, "DIRECTORY");
  enter(*session);
  for (int i = 0; i < 1200 && !display_contains_text(*session, "TEST.B1"); ++i) {
    run(*session, 1);
  }
  CHECK(display_contains_text(*session, "TEST.B1"));
  for (int i = 0; i < 1200 && !display_contains_text(*session, "FREE"); ++i) {
    run(*session, 1);
  }
  CHECK(display_contains_text(*session, "FREE"));
  run(*session, 20);
  type_text(*session, "EXIT");
  enter(*session);
  CHECK(wait_for_basic(*session));

  // A fresh machine (power lost) loads the saved disk with the program still on it.
  auto loaded = boot_larken();
  wait_ready(*loaded);
  const auto loaded_slot = disk_slot(*loaded, "disk");
  loaded->insert_media(loaded_slot, written->image, "saved.lark");
  enter_ldos(*loaded);
  type_text(*loaded, "LOAD \"TEST.B1\"");
  enter(*loaded);
  CHECK(wait_for_basic(*loaded));
  // The program was loaded into BASIC; RUN prints 12 (the program line has no '2').
  key(*loaded, "Key R");
  enter(*loaded);
  run(*loaded, 100);
  CHECK(display_contains(*loaded, 0x1E)); // digit 2
  CHECK(display_contains(*loaded, 0x1D)); // digit 1

  // The disk-info catalogue also reads the saved image.
  const auto* disk_info = loaded->core().service<emu::DiskInfo>();
  REQUIRE(disk_info != nullptr);
  const auto report = disk_info->disk_report(0);
  REQUIRE(report.has_value());
  REQUIRE(report->files.size() == 1);
  CHECK(report->files[0].name == "TEST.B1");
  CHECK(report->files[0].size == directory.files[0].size);
}

TEST_CASE("ZX81 Larken state and determinism include the disk (local)", "[zx81][local]") {
  auto first = boot_larken();
  wait_ready(*first);
  enter_ldos(*first);
  const auto slot = disk_slot(*first, "disk");
  first->insert_media(slot, cores::zx81::blank_larken_image(), "blank.lark");
  run(*first, 10);
  type_text(*first, "FORMAT");
  enter(*first);
  run(*first, 300); // in the middle of formatting
  const auto state = first->save_state();
  REQUIRE(disk_written(*first, slot).has_value());
  run(*first, 120);
  const auto digest = first->digest();

  auto second = boot_larken();
  wait_ready(*second);
  const auto second_slot = disk_slot(*second, "disk");
  second->insert_media(second_slot, cores::zx81::blank_larken_image(), "blank.lark");
  second->load_state(state);
  run(*second, 120);
  CHECK(second->digest() == digest);
  const auto first_disk = disk_written(*first, slot);
  const auto second_disk = disk_written(*second, second_slot);
  REQUIRE(first_disk.has_value());
  REQUIRE(second_disk.has_value());
  CHECK(first_disk->image == second_disk->image);
}
