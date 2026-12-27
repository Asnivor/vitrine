// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Psion Series 3 and its relatives: the disks' protocol, the first chips' standby, and the machines themselves with
// their own ROMs and Solid State Disks.

#include "cores/psion3/asic12.h"
#include "cores/psion3/models.h"
#include "cores/psion3/serial_bus.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::psion3::Asic12;
using cores::psion3::DiskDrive;
using cores::psion3::DiskImage;
using cores::psion3::Frame;
using cores::testing::TestMachine;

const std::filesystem::path kCards = cores::testing::kLocalData / "psion3/cards";

// An address as the system sends it: the middle byte, which clears the low one, and then the high byte.
void send_address(DiskDrive& drive, std::uint32_t address) {
  drive.take(Frame::Control, 0x82); // port B counts
  drive.take(Frame::Data, 0x00);
  drive.take(Frame::Control, 0x93);
  drive.take(Frame::Data, static_cast<std::uint8_t>(address >> 8));
  drive.take(Frame::Data, static_cast<std::uint8_t>(address >> 16));
}

int frames_to_ready(const std::string& model) {
  return model == "siena" || model.starts_with("3c") || model.starts_with("3mx") ? 1200 : 1000;
}

// Types what Vitrine types for a disk that has been put in.
void start_disk(TestMachine& machine, const std::string& model, const std::string& name,
                const std::vector<std::uint8_t>& disk) {
  const auto& factory = machine.session().factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  for (const auto& [key, value] : factory.model_sync_defaults(model)) {
    sync.set(key, value);
  }
  host::Typist typist(machine.session().core(), "psion3");
  typist.type(host::loading_script(factory, sync, name, disk));
  constexpr int kMostFrames = 4000;
  for (int frame = 0; frame < kMostFrames && typist.busy(); ++frame) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  CHECK_FALSE(typist.busy());
}

struct Disk {
  const char* model;
  const char* file;
};
void check_disks(std::initializer_list<Disk> disks) {
  for (const auto& [model, file] : disks) {
    DYNAMIC_SECTION(model << " " << file) {
      const auto path = kCards / file;
      if (!std::filesystem::exists(path)) {
        SKIP("Local software is missing: " << path.string());
      }
      const std::string name = path.filename().string();
      const auto disk = cores::testing::read_file(path);
      constexpr int kStartsItself = 900;
      TestMachine machine("psion3", model);
      machine.insert("a", disk, name);
      start_disk(machine, model, name, disk);
      machine.run(kStartsItself);
      // The same keys without the disk come to something else.
      TestMachine without("psion3", model);
      start_disk(without, model, name, disk);
      without.run(kStartsItself);
      CHECK(machine.lit_pixels() > 0);
      CHECK(machine.rows_changed(without.picture()) > 20);
    }
  }
}

} // namespace

TEST_CASE("Psion Series 3: a RAM disk is written and read by the serial bus's frames", "[psion3]") {
  DiskImage disk = DiskImage::new_ram(0x20000);
  DiskDrive drive;
  drive.insert(&disk);
  drive.take(Frame::Null, 0);
  drive.take(Frame::Control, 0x42);
  CHECK(drive.answer() == 0x03); // RAM, one chip of 128K

  send_address(drive, 0x012300);
  drive.take(Frame::Control, 0x90);
  for (const int value : {0x11, 0x22, 0x33}) {
    drive.take(Frame::Data, static_cast<std::uint8_t>(value));
  }
  CHECK(disk.changed);
  CHECK(disk.bytes[0x12300] == 0x11);
  CHECK(disk.bytes[0x12302] == 0x33);

  send_address(drive, 0x012300);
  drive.take(Frame::Control, 0xD0);
  CHECK(drive.answer() == 0x11);
  CHECK(drive.answer() == 0x22);
  CHECK(drive.answer() == 0x33);
}

TEST_CASE("Psion Series 3: a flash disk can't be written, and an empty drive says nothing", "[psion3]") {
  std::vector<std::uint8_t> bytes(0x40000, 0xFF);
  bytes[0] = 0xA5;
  bytes[1] = 0xF1;
  DiskImage disk = DiskImage::from_file(bytes);
  CHECK(disk.flash);
  DiskDrive drive;
  drive.take(Frame::Control, 0x42);
  CHECK(drive.answer() == 0);
  drive.insert(&disk);
  drive.take(Frame::Control, 0x42);
  CHECK(drive.answer() == 0xEB); // read only, two chips of 128K
  send_address(drive, 0);
  drive.take(Frame::Control, 0x90);
  drive.take(Frame::Data, 0x00);
  CHECK_FALSE(disk.changed);
  CHECK(disk.bytes[0] == 0xA5);
  CHECK_THROWS(DiskImage::from_file(std::vector<std::uint8_t>(0x30000)));
}

TEST_CASE("Psion Series 3: every key of every keyboard has a button and a binding (local)", "[psion3][local]") {
  for (const auto& model : cores::psion3::models()) {
    DYNAMIC_SECTION(model.id) {
      TestMachine machine("psion3", std::string(model.id));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Psion Series 3: the pocket computers start (local)", "[psion3][local]") {
  for (const char* model : {"3a2", "3a", "3", "3s", "3c", "3mx", "pocketbook", "pocketbook2", "siena"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("psion3", model);
      machine.run(frames_to_ready(model));
      CHECK(machine.lit_pixels() > 1500);
    }
  }
}

TEST_CASE("Psion Series 3: the Workabouts, HCs and MCs start (local)", "[psion3][local]") {
  for (const char* model : {"workabout", "workaboutmx", "hc100", "hc110", "hc120", "mc200", "mc400", "mcword"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("psion3", model);
      machine.run(900);
      CHECK(machine.lit_pixels() > 300);
    }
  }
}

TEST_CASE("Psion Series 3: every version of the ROMs starts (local)", "[psion3][local]") {
  for (const auto& rom : cores::psion3::roms()) {
    const std::string model(rom.models.substr(0, rom.models.find(',')));
    if (cores::psion3::find_model(model).default_rom == rom.version) {
      continue; // the tests above
    }
    DYNAMIC_SECTION(model << " " << rom.version) {
      TestMachine machine("psion3", model, {{"rom", std::string(rom.version)}});
      machine.run(std::max(900, frames_to_ready(model)));
      CHECK(machine.lit_pixels() > 300);
    }
  }
}

TEST_CASE("Psion Series 3: it goes off, stays off and comes back as it was (local)", "[psion3][local]") {
  for (const char* model : {"3a2", "3s"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("psion3", model);
      machine.run(1000);
      const auto before = machine.picture();
      machine.press_shifted("Key Psion", "Key 1", 6, 100);
      CHECK(machine.lit_pixels() == 0);
      machine.run(600);
      CHECK(machine.lit_pixels() == 0);
      machine.press({"Key Esc"}, 6, 60);
      CHECK(machine.lit_pixels() > 1500);
      CHECK(machine.rows_changed(before) < 40); // its clock may have moved on
    }
  }
}

TEST_CASE("Psion Series 3: states replay on each chip set (local)", "[psion3][local]") {
  struct Machine {
    const char* model;
    TestMachine::Sync sync;
  };
  for (const auto& [model, sync] :
       {Machine{"3a2", {{"disk_a", std::string("ram128")}}}, Machine{"3s", {}}, Machine{"mc400", {}}}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("psion3", model, sync);
      machine.run(1000);
      cores::testing::check_replay(machine, 240, [](int frame) -> std::vector<std::string> {
        constexpr const char* kKeys[] = {"Key Right", "Key Enter", "Key H", "Key I", "Key Tab", "Key Down"};
        return frame % 20 < 6 ? std::vector<std::string>{kKeys[(frame / 20) % 6]} : std::vector<std::string>{};
      });
    }
  }
}

TEST_CASE("Psion Series 3: the battery keeps the machine as it was (local)", "[psion3][local]") {
  TestMachine machine("psion3", "3s");
  machine.run(1000);
  const auto kept = machine.session().save_ram();
  REQUIRE(kept.has_value());
  const auto picture = machine.picture();
  TestMachine again("psion3", "3s");
  again.session().load_save_ram(*kept);
  again.run(1);
  CHECK(again.rows_changed(picture) < 40);
  again.session().load_save_ram(std::vector<std::uint8_t>(100, 0x55)); // not one of its own: it starts afresh
  again.run(100);
}

TEST_CASE("Psion Series 3: the first ones' disks start by what is typed for them (local)", "[psion3][local]") {
  check_disks({{"3", "chess/Chess.rom"}, {"3s", "games1/Games_1.rom"}, {"pocketbook", "schedule/Acorn_Schedule.rom"}});
}

TEST_CASE("Psion Series 3: the later ones' disks start by what is typed for them (local)", "[psion3][local]") {
  check_disks({{"3a2", "3achess/Chess_3a.rom"}, {"3c", "games3a/Games_3a.rom"}, {"siena", "3achess/Chess_3a.rom"}});
}

TEST_CASE("Psion Series 3: the working machines' disks start themselves (local)", "[psion3][local]") {
  check_disks({{"workaboutmx", "sidepdt/SidePDT-V1.01F.rom"},
               {"hc120", "sidepdt/SidePDT-V1.01F.rom"},
               {"mc400", "mcmissile/MC_Missile.bin"}});
}

TEST_CASE("Psion Series 3: what is typed comes out in the word processor (local)", "[psion3][local]") {
  TestMachine machine("psion3", "3a2");
  machine.run(1000);
  machine.press({"Key Word"}, 6, 200);
  const auto empty = machine.picture();
  host::Typist typist(machine.session().core(), "psion3");
  typist.type("Hello, World [1]");
  for (int frame = 0; frame < 1000 && typist.busy(); ++frame) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  machine.run(30);
  CHECK(machine.rows_changed(empty) > 5);
}
