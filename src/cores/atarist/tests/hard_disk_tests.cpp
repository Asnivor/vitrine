// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/acsi.h"
#include "cores/atarist/atarist.h"
#include "cores/atarist/disks.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "media/create/blank.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>

using namespace vitrine;
using cores::atarist::Disks;

namespace {

constexpr std::size_t kHardDisk = Disks::kFloppyDrives;
constexpr unsigned kRead = 0x000, kWrite = 0x100;

// The DMA chip as a driver uses it ("Atari ACSI/DMA Integration Guide").
struct Port {
  explicit Port(Disks& d) : disks(d) {}
  void word(unsigned at, unsigned value) {
    disks.access(at, true, static_cast<std::uint8_t>(value >> 8));
    disks.access(at + 1, true, static_cast<std::uint8_t>(value));
  }
  bool wait() {
    for (int i = 0; i < 2'000'000; i += 4) {
      if (disks.intrq()) {
        return true;
      }
      disks.advance(4, ram);
    }
    return false;
  }
  // The status, or -1 if nobody answers.
  int command(std::span<const std::uint8_t> bytes, unsigned direction, std::uint32_t address, unsigned blocks) {
    for (const auto& [at, shift] : {std::pair{9u, 0}, {7u, 8}, {5u, 16}}) {
      disks.access(at, true, static_cast<std::uint8_t>(address >> shift));
    }
    word(2, 0x90 | (direction ^ kWrite));
    word(2, 0x90 | direction);
    word(0, blocks);
    word(2, 0x88 | direction);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      word(0, bytes[i]);
      word(2, (i + 1 == bytes.size() ? 0x0A : 0x8A) | direction);
      if (!wait()) {
        return -1;
      }
    }
    word(2, 0x8A);
    return disks.access(1, false, 0);
  }
  Disks& disks;
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(65536);
};

std::vector<std::uint8_t> numbered(std::size_t blocks) {
  std::vector<std::uint8_t> image(blocks * 512);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i / 512 * 7 + i);
  }
  return image;
}

} // namespace

TEST_CASE("Atari ST hard disk port: blocks go both ways, and an absent disk says nothing", "[atarist][acsi]") {
  Disks disks(8010700);
  disks.reset();
  const auto image = numbered(64);
  disks.add(kHardDisk, image, "disk.hd");
  Port port(disks);

  CHECK(port.command(std::array<std::uint8_t, 6>{0x20, 0, 0, 0, 0, 0}, kRead, 0, 1) == -1);
  CHECK(port.command(std::array<std::uint8_t, 6>{0, 0, 0, 0, 0, 0}, kRead, 0, 1) == 0);
  REQUIRE(port.command(std::array<std::uint8_t, 6>{8, 0, 0, 5, 2, 0}, kRead, 0x1000, 2) == 0);
  CHECK(std::equal(image.begin() + 5 * 512, image.begin() + 7 * 512, port.ram.begin() + 0x1000));

  std::fill_n(port.ram.begin() + 0x2000, 512, std::uint8_t{0x5A});
  REQUIRE(port.command(std::array<std::uint8_t, 6>{10, 0, 0, 9, 1, 0}, kWrite, 0x2000, 1) == 0);
  const auto written = disks.written(kHardDisk, 0);
  REQUIRE(written);
  CHECK(written->extension == "hd");
  CHECK(std::all_of(written->image.begin() + 9 * 512, written->image.begin() + 10 * 512,
                    [](std::uint8_t b) { return b == 0x5A; }));
  CHECK(std::equal(image.begin(), image.begin() + 9 * 512, written->image.begin()));

  // past the end: a check condition, with its reason after
  CHECK(port.command(std::array<std::uint8_t, 6>{8, 0, 0, 64, 1, 0}, kRead, 0, 1) == 2);
  REQUIRE(port.command(std::array<std::uint8_t, 6>{3, 0, 0, 0, 16, 0}, kRead, 0x3000, 1) == 0);
  CHECK((port.ram[0x3002] & 15) == 5);
  // ICD's long commands: READ CAPACITY. Its eight bytes stay in the DMA chip until eight more come.
  const std::array<std::uint8_t, 11> capacity{0x1F, 0x25};
  REQUIRE(port.command(capacity, kRead, 0x4000, 1) == 0);
  CHECK(port.ram[0x4003] == 0);
}

TEST_CASE("Atari ST hard disk images are made, read and written", "[atarist][media]") {
  for (const std::uint32_t megabytes : {5u, 20u, 100u, 300u}) {
    CAPTURE(megabytes);
    media::BlankOptions options;
    options.label = "WORK";
    options.megabytes = megabytes;
    const auto image = media::make_blank(*media::find_blank("st-hard-disk"), options);
    const auto m = media::open_medium(image, "work.hd");
    REQUIRE(m.format());
    CHECK(m.format()->id == "ahdi");
    REQUIRE(m.volumes.size() == (megabytes > 256 ? 2u : 1u));
    CHECK(m.volumes[0].name == "C");
    CHECK(m.volumes[0].type == (megabytes < 16 ? "GEM" : "BGM"));
    for (const auto& v : m.volumes) {
      REQUIRE(v.files);
      CHECK(v.files->name() == "FAT16");
      CHECK(v.files->free_bytes() > v.size / 100 * 97);
    }
    CHECK(m.volumes[0].files->label() == "WORK");
  }
}

TEST_CASE("EmuTOS finds a hard disk's partition on the ST and the STE", "[atarist][acsi]") {
  const auto& factory = cores::atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware",
                                       {std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware"});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("atarist.keyboard")) {
    SKIP("The keyboard's ROM isn't here");
  }
  media::BlankOptions blank;
  blank.label = "WORK";
  const auto image = media::make_blank(*media::find_blank("st-hard-disk"), blank);
  for (const std::string model : {"1040stfm", "1040ste"}) {
    CAPTURE(model);
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", model);
    sync.set("rom", std::string("emutos"));
    sync.set("ste_rom", std::string("emutos"));
    std::array<std::vector<std::uint32_t>, 2> desktop;
    for (std::size_t with = 0; with < 2; ++with) {
      host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
      if (with == 1) {
        session.insert_media(kHardDisk, image, "work.hd");
      }
      const auto input = session.make_input();
      for (int frame = 0; frame < 1300; ++frame) {
        session.run_frame(input, {});
      }
      const auto video = session.core().video();
      for (int row = 0; row < video.height; ++row) {
        const auto line = video.row(row);
        desktop[with].insert(desktop[with].end(), line.begin(), line.end());
      }
    }
    // the drive has an icon on the desktop
    CHECK(std::ranges::count(desktop[0], desktop[0].front()) != std::ssize(desktop[0]));
    CHECK(desktop[0] != desktop[1]);
  }
}
