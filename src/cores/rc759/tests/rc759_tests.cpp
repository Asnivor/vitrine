// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The RC759 Piccoline: its self-test, Concurrent CP/M-86 and a menu from a disk, and replay. With
// Regnecentralen's ROMs and disks, which stay local.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "rc759" / "disks";

// Whether the words that the display chip reads hold this text: a character's code is a word's low byte.
bool shows(TestMachine& machine, std::string_view wanted) {
  const auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(memory != nullptr);
  const std::uint64_t last = memory->size() - wanted.size() * 2;
  for (std::uint64_t at = 0; at < last; at += 2) {
    std::size_t same = 0;
    while (same < wanted.size() && memory->peek(at + same * 2) == static_cast<std::uint8_t>(wanted[same]) &&
           memory->peek(at + same * 2 + 1) < 0x80) {
      ++same;
    }
    if (same == wanted.size()) {
      return true;
    }
  }
  return false;
}
bool wait_for(TestMachine& machine, std::string_view wanted, int seconds) {
  for (int second = 0; second < seconds; ++second) {
    if (shows(machine, wanted)) {
      return true;
    }
    machine.run(50);
  }
  return false;
}

} // namespace

TEST_CASE("RC759: the self-test, and then it waits for a disk (local)", "[rc759][local]") {
  for (const char* model : {"type2", "type1"}) {
    for (const char* monitor : {"22", "15"}) {
      INFO(model << " " << monitor);
      TestMachine machine("rc759", "", {{"model", model}, {"monitor", monitor}});
      CHECK(wait_for(machine, "LOADMEDIUM", 40));
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("RC759: Concurrent CP/M-86 starts from Regnecentralen's demonstration disk with its menu (local)",
          "[rc759][local]") {
  TestMachine machine("rc759", "");
  machine.insert_file("drive_a", kDisks / "30002663.img");
  REQUIRE(wait_for(machine, "Eksempler", 90));
  machine.press({"Key Enter"}, 4, 4); // the first line of the menu, COMAL-80
  CHECK(wait_for(machine, "med grafik", 20));
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{frame % 40 < 20 ? "Key B" : "Key Esc"} : std::vector<std::string>{};
  });
}

TEST_CASE("RC759: 77-track and 80-track sector disks keep their geometry", "[rc759]") {
  TestMachine machine("rc759", "");
  for (const int cylinders : {77, 80}) {
    const std::size_t bytes = static_cast<std::size_t>(cylinders) * 2 * 8 * 1024;
    std::vector<std::uint8_t> image(bytes, 0);
    const std::size_t last_track = static_cast<std::size_t>(cylinders - 1) * 2 * 8 * 1024 + 8 * 1024;
    image[last_track] = 0xA5;
    machine.insert("drive_a", image, "tracks.img");
    machine.run(120); // a disk takes a moment to arrive
    const auto* disk_info = machine.session().core().service<emu::DiskInfo>();
    REQUIRE(disk_info != nullptr);
    const auto report = disk_info->disk_report(0);
    REQUIRE(report.has_value());
    CHECK(report->cylinders == cylinders);
    CHECK(report->sides == 2);
  }

  CHECK_THROWS_WITH(machine.insert("drive_a", std::vector<std::uint8_t>(1310721), "wrong.img"),
                    "This isn't the size of any PC disk, nor an image of a kind that is known.");
}
