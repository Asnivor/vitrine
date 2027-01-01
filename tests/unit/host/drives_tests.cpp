// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/drives.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> start(const emu::CoreFactory& factory, const emu::SettingsValues& sync) {
  const std::filesystem::path source = VITRINE_SOURCE_DIR;
  static host::FirmwareManager firmware(source / "tests/data/local/firmware", source / "firmware");
  host::SessionOptions options;
  options.firmware = firmware.provider(factory.firmware());
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception&) {
    return nullptr; // its firmware isn't here
  }
}

const emu::CoreFactory& core(std::string_view id) {
  const auto all = cores::all_cores();
  return **std::ranges::find_if(all, [id](const auto* factory) { return factory->info().id == id; });
}

// Extensions that only a disk, a hard disk or a CD has.
bool is_disk_slot(const emu::MediaSlot& slot) {
  return std::ranges::any_of(slot.extensions, [](std::string_view extension) {
    constexpr std::string_view kDisks[] = {"hfe", "d64", "d81", "adf",  "hdf", "hdd", "hdi", "iso", "cue", "chd",
                                           "imd", "woz", "atr", "dc42", "ssd", "mdv", "mdr", "ddp", "qdf"};
    return std::ranges::find(kDisks, extension) != std::end(kDisks);
  });
}

} // namespace

TEST_CASE("Drives: the panel has every machine's disk drives, hard disks and CDs", "[host][drives]") {
  for (const auto* factory : cores::all_cores()) {
    if (factory->info().id == "testcore") {
      continue; // its tape is only a file to insert
    }
    std::vector<std::string> models{""};
    for (const auto& field : factory->sync_schema().fields()) {
      if (field.key == "model") {
        for (const auto& option : field.options) {
          models.push_back(option.value);
        }
      }
    }
    for (const auto& model : models) {
      emu::SettingsValues sync(factory->sync_schema());
      if (!model.empty()) {
        sync.set("model", model);
      }
      const auto session = start(*factory, sync);
      const auto* bay = session ? session->core().service<emu::MediaBay>() : nullptr;
      if (bay == nullptr) {
        continue;
      }
      const auto drives = host::machine_drives(session->core());
      for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
        INFO(factory->info().id << " " << model << ": " << bay->slots()[slot].id);
        const auto shown = std::ranges::count_if(drives, [slot](const auto& drive) { return drive.slot == slot; });
        CHECK(shown <= 1);
        CHECK((shown == 1 || !is_disk_slot(bay->slots()[slot])));
        if (bay->slots()[slot].id.starts_with("cart")) {
          CHECK(host::has_cartridge_slot(session->core()));
        }
        if (bay->slots()[slot].id.starts_with("tape")) {
          CHECK(session->core().service<emu::TapeDeckStatus>() != nullptr);
        }
      }
    }
  }
}

TEST_CASE("Drives: a disk that the core doesn't describe is read by the media library", "[host][drives]") {
  const auto& factory = core("amiga");
  const auto session = start(factory, emu::SettingsValues(factory.sync_schema()));
  if (!session) {
    SKIP("The Amiga's Kickstart isn't here");
  }
  const auto drives = host::machine_drives(session->core());
  REQUIRE(drives.size() >= 2);
  CHECK(drives[0].kind == host::Drive::Kind::Floppy);
  host::DriveReports reports;
  CHECK_FALSE(reports.report(*session, drives[0], true).report);
  session->add_media(*drives[0].slot, std::vector<std::uint8_t>(901120), "blank.adf");
  const auto read = reports.report(*session, drives[0], true);
  REQUIRE(read.report);
  CHECK(read.report->name == "blank.adf");
  CHECK(read.report->cylinders == 80);
  CHECK(read.report->sides == 2);
  CHECK(read.report->tracks.size() == 160);
  const auto live = host::DriveReports::live(*session, drives[0]);
  REQUIRE(live);
  CHECK(live->cylinder >= 0);
}

TEST_CASE("Drives: a catalogue that the core doesn't know is the media library's (local)", "[host][drives][local]") {
  const std::filesystem::path disk = std::filesystem::path(VITRINE_SOURCE_DIR) /
                                     "tests/data/local/einstein/tosec-2025/Tatung/Einstein TC-01/Games/[DSK]"
                                     "/Oh Mummy! (1984)(Tatung Einsoft)/Oh Mummy! (1984)(Tatung Einsoft).dsk";
  if (!std::filesystem::is_regular_file(disk)) {
    SKIP("the Einstein's disk isn't here");
  }
  const auto& factory = core("einstein");
  auto session = start(factory, emu::SettingsValues(factory.sync_schema()));
  if (session == nullptr) {
    SKIP("the Einstein's firmware isn't here");
  }
  std::ifstream file(disk, std::ios::binary);
  session->insert_media(0, std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file), {}), "Oh Mummy!.dsk");
  session->run_frame(session->make_input());
  const auto drives = host::machine_drives(session->core());
  REQUIRE_FALSE(drives.empty());
  host::DriveReports reports;
  const auto report = reports.report(*session, drives.front(), true).report;
  REQUIRE(report);
  CHECK(report->cylinders == 40);
  CHECK(report->filesystem == "Xtal DOS (Tatung Einstein)");
  REQUIRE(report->files.size() == 1);
  CHECK(report->files[0].name.starts_with("OH"));
}

TEST_CASE("Media: a file too large to be read first goes whole to a core that can't read it by itself",
          "[media][large]") {
  const auto path = std::filesystem::temp_directory_path() / "vitrine-large-medium.tap";
  const std::vector<std::uint8_t> bytes(5000, 0x5A);
  {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  const auto start_it = [] { return start(core("testcore"), emu::SettingsValues(core("testcore").sync_schema())); };
  auto session = start_it();
  REQUIRE(session);
  session->insert_media_file(0, path, "large.tap");
  const auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->current(0) == 0);
  const auto state = session->save_state();

  auto again = start_it();
  again->insert_media_file(0, path, "large.tap");
  again->load_state(state);
  CHECK(again->core().service<emu::MediaBay>()->current(0) == 0);
  std::filesystem::remove(path);
  CHECK_THROWS(again->insert_media_file(0, path, "large.tap"));
}
