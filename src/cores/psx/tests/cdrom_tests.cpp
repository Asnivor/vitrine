// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/cdrom.h"
#include "cores/psx/disc_id.h"
#include "cores/shared/disc_slot.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <set>
#include <vector>

namespace {
using vitrine::cores::psx::Cdrom;

Cdrom::Disc disc_image(std::string_view region) {
  std::vector<std::uint8_t> data(2048 * 32);
  std::copy(region.begin(), region.end(), data.begin() + 4 * 2048);
  for (unsigned n = 0; n < 2048; ++n) {
    data[2048 + n] = static_cast<std::uint8_t>(n);
  }
  return Cdrom::Disc::from_iso(std::move(data));
}

TEST_CASE("PlayStation recognises licence lines split across columns", "[psx][psxcd]") {
  CHECK(Cdrom::disc_region(disc_image("Amer  ica")) == 'A');
  CHECK(Cdrom::disc_region(disc_image("Euro pe")) == 'E');
  CHECK(Cdrom::disc_region(disc_image("Inc.\n")) == 'I');
  CHECK(Cdrom::disc_region(disc_image("")) == 0);
}

void acknowledge(Cdrom& drive, unsigned code) {
  drive.write(0, 1);
  CHECK(drive.read(3) == (0xe0 | code));
  drive.write(3, 0x1f);
  CHECK_FALSE(drive.irq());
  drive.write(0, 0);
}

TEST_CASE("PlayStation CD controller queues GetID behind the command interrupt", "[psx][psxcd]") {
  Cdrom drive;
  const auto disc = disc_image("America");
  drive.insert(&disc, false, true);
  drive.write(0, 1);
  drive.write(2, 31);
  drive.write(0, 0);
  CHECK(drive.read(0) == 0x18);
  drive.write(1, 0x1a);
  drive.advance(0xc4e0);
  CHECK(drive.command() == 0x1a);
  CHECK(drive.position() == 0);
  CHECK(drive.interrupt() == 0);
  CHECK(drive.read(0) == 0x98);
  drive.advance(1);
  CHECK(drive.irq());
  CHECK(drive.read(1) == 2);
  drive.advance(0x5000);
  acknowledge(drive, 3);
  drive.advance(1);
  REQUIRE(drive.irq());
  for (unsigned byte : {2, 0, 0x20, 0, 83, 67, 69, 65}) {
    CHECK(drive.read(1) == byte);
  }
  acknowledge(drive, 2);
  drive.insert(nullptr, false, false);
  CHECK(drive.interrupt() == 5);
  CHECK(drive.status() == 0x10);
  CHECK(drive.read(1) == 0x11);
  CHECK(drive.read(1) == 8);
  acknowledge(drive, 5);
  const auto pal = disc_image("Europe");
  drive.insert(&pal, false, false);
  drive.write(1, 0x1a);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.advance(0x4a00);
  CHECK(drive.read(1) == 10);
  CHECK(drive.read(1) == 128);
  acknowledge(drive, 5);
}

TEST_CASE("PlayStation CD Setloc and double-speed ReadN fill a separate DMA FIFO", "[psx][psxcd]") {
  Cdrom drive;
  const auto disc = disc_image("America");
  drive.insert(&disc, false, true);
  drive.write(2, 0x80);
  drive.write(1, 14);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  for (unsigned byte : {0, 2, 1}) {
    drive.write(2, byte);
  }
  drive.write(1, 2);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.write(1, 6);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  // To the place and through the first sector. Stop at INT1
  // so the following period starts at a known phase.
  drive.advance(Cdrom::kRestart + Cdrom::kLeastSeek + Cdrom::kSector / 2);
  CHECK(drive.read(1) == 0x22);
  CHECK_FALSE(drive.request());
  drive.write(3, 128);
  CHECK(drive.request());
  CHECK(drive.dma_read() == 0x03020100);
  acknowledge(drive, 1);
  drive.advance(1234);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  drive.sync_state(writer);
  drive.advance(Cdrom::kSector / 2 - 1234);
  acknowledge(drive, 1);
  CHECK(drive.dma_read() == 0x07060504);
  auto reader = vitrine::emu::StateArchive::reader(state);
  drive.sync_state(reader);
  reader.finish();
  drive.advance(Cdrom::kSector / 2 - 1235);
  CHECK((drive.read(0) & 32) == 0);
  drive.advance(1);
  acknowledge(drive, 1);
  CHECK(drive.dma_read() == 0x07060504);
  for (unsigned i = 2; i < 512; ++i) {
    drive.dma_read();
  }
  CHECK_FALSE(drive.request());
}

TEST_CASE("PlayStation CD licence marks are confined to the lead-in", "[psx][psxcd]") {
  const auto disc = disc_image("America");
  Cdrom drive;
  drive.insert(&disc, false, true);
  const auto test = [&](unsigned code, unsigned expected) {
    drive.write(2, code);
    drive.write(1, 0x19);
    drive.advance(0xc4e1);
    CHECK(drive.read(1) == expected);
    if (code == 5) {
      CHECK(drive.read(1) == expected);
    }
    acknowledge(drive, 3);
  };
  test(4, 2);
  test(5, 0);
  test(4, 2);
  drive.advance(75 * Cdrom::kSector);
  test(5, 1);
  drive.write(1, 0x15);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.advance(2 * Cdrom::kSector);
  acknowledge(drive, 2);
  test(4, 2);
  drive.advance(75 * Cdrom::kSector);
  test(5, 0);
  drive.write(1, 0x1a);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.advance(0x4a00);
  acknowledge(drive, 2);
}

TEST_CASE("PlayStation GetlocP passes over the positions that LibCrypt spoilt", "[psx][psxcd][cd]") {
  auto disc = disc_image("Europe");
  const std::array<std::uint8_t, 18> sbi{'S', 'B', 'I', 0, 0, 2, 0, 2, 0, 0, 0xf8, 0, 2, 0, 3, 0, 2, 0x81};
  disc.load_subcode(sbi, true);
  CHECK(disc.subcode_q(0).absolute.frame == 0);
  CHECK(disc.position_q(1)[9] == 1);
  Cdrom drive;
  drive.insert(&disc, false, true);
  CHECK_FALSE(disc.position_valid(0));
  CHECK(disc.position_valid(1));
  drive.write(1, 0x11);
  drive.advance(0xc4e1);
  for (unsigned byte : {1, 0, 0, 0, 1, 0, 1, 0x74}) { // the sector before, as if the head hadn't moved on
    CHECK(drive.read(1) == byte);
  }
  acknowledge(drive, 3);
  CHECK_THROWS(disc.load_subcode(std::span(sbi).first(17), true));
  CHECK(disc.position_q(0)[9] == 0x81);
  const std::array<std::uint8_t, 15> lsd{0, 2, 0, 0x41, 1, 1, 0, 0, 0x88, 0, 0, 2, 0x91, 0xaa, 0xbb};
  disc.load_subcode(lsd, false);
  CHECK(disc.position_q(0)[5] == 0x88);
  CHECK(disc.position_q(0)[9] == 0x91);
  CHECK_FALSE(disc.position_valid(0));
  const std::array<std::uint8_t, 15> whole{0, 2, 0, 0x41, 1, 1, 0, 0, 0, 0, 0, 2, 0, 0x28, 0x32}; // nothing altered
  disc.load_subcode(whole, false);
  CHECK(disc.position_valid(0));
  CHECK_THROWS(disc.load_subcode(std::span(lsd).first(14), false));
}

TEST_CASE("PlayStation disc bundles opt into matching subcode files", "[psx][psxcd][cd]") {
  using namespace vitrine::devices::optical;
  const std::vector<std::uint8_t> iso(2048 * 10);
  const std::array<std::uint8_t, 18> sbi{'S', 'B', 'I', 0, 0, 2, 1, 1, 0x41, 1, 1, 0, 0, 9, 0, 0, 2, 0x41};
  const std::array<vitrine::emu::NamedFile, 2> files{{{"Game.iso", iso}, {"GAME.SBI", sbi}}};
  CHECK_FALSE(cd_bundle_from_files(files).has_value());
  const auto bundle = cd_bundle_from_files(files, true);
  REQUIRE(bundle.has_value());
  const auto disc = cd_from_image(*bundle, true);
  CHECK(disc->position_q(1)[9] == 0x41);
  CHECK(disc->subcode_q(1).absolute.frame == 1);
}

TEST_CASE("PlayStation finds a protected disc's subchannel file in the firmware", "[psx][cdrom]") {
  constexpr std::size_t kSector = 2048;
  std::vector<std::uint8_t> image(30 * kSector);
  const auto text = [&](std::size_t at, std::string_view value) {
    std::ranges::copy(value, image.begin() + static_cast<std::ptrdiff_t>(at));
  };
  image[16 * kSector] = 1;
  text(16 * kSector + 1, "CD001");
  text(16 * kSector + 813, "2000101215300000");
  image[16 * kSector + 156 + 2] = 20;
  image[20 * kSector] = 46; // the directory's one record
  image[20 * kSector + 2] = 22;
  image[20 * kSector + 32] = 12;
  text(20 * kSector + 33, "SYSTEM.CNF;1");
  text(22 * kSector, "BOOT = cdrom:\\sces_028.35;1\r\nTCB = 4\r\n");
  const auto id = vitrine::cores::psx::disc_id(vitrine::devices::optical::CdImage::from_iso(image));
  CHECK(id.serial == "SCES-02835");
  CHECK(id.date == "20001012");

  const std::vector<std::uint8_t> sbi{'S', 'B', 'I', 0, 0, 2, 1, 1, 0x41, 1, 1, 0, 0, 9, 0, 0, 2, 0x41};
  std::string asked;
  bool altered = false;
  vitrine::cores::DiscSlot slot(
      "cdrom", "CD-ROM",
      [&](const vitrine::devices::optical::CdImage* disc, bool) {
        altered = disc != nullptr && !disc->position_valid(1);
      },
      true);
  slot.find_subcode([&](const auto&, std::string_view name) {
    asked = name;
    return sbi;
  });
  slot.select(slot.add(image, "Game (Europe).iso"));
  CHECK(asked == "Game (Europe).iso");
  CHECK(altered);
}

TEST_CASE("PlayStation LibCrypt checks are noticed on a disc without its subchannel data", "[psx][psxcd]") {
  using vitrine::cores::psx::LibcryptWatch;
  auto disc = Cdrom::Disc::from_iso(std::vector<std::uint8_t>(2048 * 16'100));
  LibcryptWatch watch;
  const auto check = [&] {
    for (const int sector : LibcryptWatch::kSectors) {
      for (int at = sector - 3; at <= sector + 5; ++at) {
        watch.asked(disc, at);
      }
    }
    return watch.data_missing();
  };
  CHECK_FALSE(watch.data_missing());
  CHECK(check());
  watch.reset();
  for (int sector = 13'000; sector < 16'100; ++sector) { // a game that streams through
    watch.asked(disc, sector);
  }
  CHECK_FALSE(watch.data_missing());
  // 03:08:05 with a bit changed in each time, as an .sbi has it
  const std::array<std::uint8_t, 18> sbi{'S', 'B', 'I', 0, 3, 8, 5, 1, 0x41, 1, 1, 3, 6, 4, 0, 3, 8, 4};
  disc.load_subcode(sbi, true);
  watch.reset();
  CHECK_FALSE(check());
}

TEST_CASE("PlayStation modchips send the licence mark in the disc's place", "[psx][psxcd]") {
  using vitrine::cores::psx::Modchip;
  const auto unmarked = disc_image("");
  const auto european = disc_image("Europe");
  const auto count_marks = [](Cdrom& drive) { // as games that look for a chip do, once past the lead-in
    const auto ask = [&](unsigned function) {
      drive.write(0, 0);
      drive.write(2, function);
      drive.write(1, 0x19);
      drive.advance(0xc4e1);
    };
    ask(4);
    acknowledge(drive, 3);
    for (int part = 0; part < 100; ++part) {
      drive.advance(Cdrom::kSector);
    }
    ask(5);
    const auto marks = drive.read(1);
    acknowledge(drive, 3);
    return marks;
  };
  for (const auto chip : {Modchip::None, Modchip::Permanent, Modchip::Stealth}) {
    for (const auto* disc : {&unmarked, &european}) {
      Cdrom drive;
      drive.configure(vitrine::cores::psx::kModels[0], chip); // an American console
      drive.insert(disc, false, true);
      drive.write(1, 0x1a);
      drive.advance(0xc4e1);
      acknowledge(drive, 3);
      drive.advance(0x4a00);
      if (chip == Modchip::None) {
        acknowledge(drive, 5);
        continue;
      }
      for (unsigned byte : {2u, 0u, 0x20u, 0u, unsigned{'S'}, unsigned{'C'}, unsigned{'E'}, unsigned{'A'}}) {
        CHECK(drive.read(1) == byte);
      }
      acknowledge(drive, 2);
      drive.write(1, 0x15); // a seek leaves the lead-in
      drive.advance(0xc4e1);
      acknowledge(drive, 3);
      for (int part = 0; part < 100; ++part) {
        drive.advance(Cdrom::kSector);
      }
      acknowledge(drive, 2);
      CHECK((count_marks(drive) != 0) == (chip == Modchip::Permanent));
    }
  }
}

TEST_CASE("PlayStation models select the controller date and disc region", "[psx][psxcd][psxmodels]") {
  const auto pal = disc_image("Europe");
  for (const auto& model : vitrine::cores::psx::kModels) {
    CAPTURE(model.id);
    Cdrom drive;
    drive.configure(model);
    drive.insert(&pal, false, true);
    drive.write(2, 0x20);
    drive.write(1, 0x19);
    drive.advance(0xc4e1);
    for (unsigned shift : {24, 16, 8, 0}) {
      CHECK(drive.read(1) == ((model.controller >> shift) & 255));
    }
    acknowledge(drive, 3);
    drive.write(1, 0x1a);
    drive.advance(0xc4e1);
    acknowledge(drive, 3);
    drive.advance(0x4a00);
    if (model.region == 'A' || model.region == 'I') {
      acknowledge(drive, 5);
    } else {
      for (unsigned byte : {2, 0, 0x20, 0, 83, 67, 69, 69}) {
        CHECK(drive.read(1) == byte);
      }
      acknowledge(drive, 2);
    }
  }
}

TEST_CASE("PlayStation CD controller date and empty drive", "[psx][psxcd]") {
  Cdrom drive;
  drive.write(2, 0x20);
  drive.write(1, 0x19);
  drive.advance(0x5cf4);
  for (unsigned byte : {0x97, 1, 0x10, 0xc2}) {
    CHECK(drive.read(1) == byte);
  }
  acknowledge(drive, 3);
  drive.write(1, 6);
  drive.advance(0x5cf4);
  CHECK(drive.read(1) == 1);
  CHECK(drive.read(1) == 128);
  acknowledge(drive, 5);
}

TEST_CASE("PlayStation XA resamples all coding modes and resumes mid-sector", "[psx][psxcd]") {
  using vitrine::cores::psx::Xa;
  std::array<std::uint8_t, 2352> sector{};
  for (unsigned coding : {0, 1, 4, 5, 16, 17, 20, 21}) {
    CAPTURE(coding);
    Xa xa;
    const bool wide = (coding & 16) != 0;
    const bool stereo = (coding & 1) != 0;
    sector[19] = static_cast<std::uint8_t>(coding);
    for (unsigned group = 0; group < 18; ++group) {
      for (unsigned byte = 0; byte < 112; ++byte) {
        sector[40 + group * 128 + byte] = wide ? (byte & 1 ? 0xc0 : 0x40) : 0xc4;
      }
    }
    xa.decode(sector);
    const unsigned length = 4704u * ((coding & 4) ? 2 : 1) / (wide ? 2 : 1) / (stereo ? 2 : 1);
    CHECK(xa.available() == length);
    for (int i = 0; i < 45; ++i) {
      xa.sample();
    }
    const auto pair = xa.sample();
    if (stereo) {
      CHECK(pair[0] > 14000);
      CHECK(pair[1] < -14000);
    } else {
      CHECK(pair[0] == pair[1]);
    }
    std::vector<std::byte> state;
    auto writer = vitrine::emu::StateArchive::writer(state);
    xa.sync_state(writer);
    const auto next = xa.sample();
    xa.reset();
    auto reader = vitrine::emu::StateArchive::reader(state);
    xa.sync_state(reader);
    reader.finish();
    CHECK(xa.sample() == next);
    CHECK(xa.available() == length - 47);
  }
}

TEST_CASE("PlayStation CD routes selected real-time audio away from the data FIFO", "[psx][psxcd]") {
  const auto disc = Cdrom::Disc::from_cue("FILE \"test.bin\" BINARY\n TRACK 01 MODE2/2352\n INDEX 01 00:00:00\n",
      [](std::string_view) {
        std::vector<std::uint8_t> bytes(2352 * 5);
        bytes[2352 * 4 + 15] = 2;
        std::copy_n("America", 7, bytes.begin() + 2352 * 4 + 24);
        for (unsigned i = 0; i < 3; ++i) {
          const unsigned start = 2352 * i;
          bytes[start + 15] = 2;
          bytes[start + 16] = 7;
          bytes[start + 17] = static_cast<std::uint8_t>(i);
          bytes[start + 18] = i == 2 ? 8 : 0x64;
          bytes[start + 19] = 1;
          for (unsigned group = 0; group < 18; ++group) {
            std::fill_n(bytes.begin() + start + 40 + group * 128, 112, 0xc4);
          }
        }
        return bytes;
      });
  Cdrom drive;
  drive.insert(&disc, false, true);
  drive.write(2, 7);
  drive.write(2, 1);
  drive.write(1, 13);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.write(2, 0x48);
  drive.write(1, 14);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.write(1, 6);
  drive.advance(0xc4e1);
  CHECK(drive.read(1) == 2);
  acknowledge(drive, 3);
  drive.advance(2 * Cdrom::kRestart + Cdrom::kLeastSeek + Cdrom::kSector);
  CHECK((drive.read(0) & 0x64) == 0);
  drive.advance(Cdrom::kSector);
  CHECK((drive.read(0) & 0x64) == 4);
  for (int i = 0; i < 40; ++i) {
    drive.sample();
  }
  CHECK(drive.sample()[0] > 14000);
  drive.write(0, 3);
  drive.write(3, 1);
  CHECK(drive.sample()[0] == 0);
  drive.write(3, 0);
  CHECK(drive.sample()[1] < -14000);
  drive.advance(Cdrom::kSector);
  acknowledge(drive, 1);
}

// Street Fighter Alpha 3's first tune crackled: the game asks for the head's place all the time, and each answer that
// waited when a sector was due put the whole disc behind.
TEST_CASE("PlayStation CD keeps its pace while an answer waits to be taken", "[psx][psxcd]") {
  const bool sound = GENERATE(true, false);
  const auto disc = Cdrom::Disc::from_cue(
      "FILE \"test.bin\" BINARY\n TRACK 01 MODE2/2352\n INDEX 01 00:00:00\n", [&](std::string_view) {
        std::vector<std::uint8_t> bytes(2352 * 60);
        for (std::size_t start = 0; start < bytes.size(); start += 2352) {
          bytes[start + 15] = 2;
          bytes[start + 18] = sound ? 0x64 : 8;
          bytes[start + 19] = 1;
          for (std::size_t group = 0; group < 18; ++group) {
            std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(start + 40 + group * 128), 112, std::uint8_t{0xc4});
          }
        }
        // The licence text, without which the drive refuses to read, takes the place of some of the sound.
        std::copy_n("America", 7, bytes.begin() + 2352 * 4 + 24);
        return bytes;
      });
  Cdrom drive;
  drive.insert(&disc, false, true);
  constexpr unsigned kAnswer = 0xc4e1, kHeld = 5000;
  drive.write(2, 0x40);
  drive.write(1, 14);
  drive.advance(kAnswer);
  acknowledge(drive, 3);
  drive.write(1, 6);
  drive.advance(kAnswer);
  acknowledge(drive, 3);
  drive.advance(2 * Cdrom::kRestart + Cdrom::kLeastSeek + Cdrom::kSector);
  const auto interrupt = [&] {
    drive.write(0, 1);
    const unsigned code = drive.read(3) & 7;
    drive.write(0, 0);
    return code;
  };
  const auto answered = [&] {
    REQUIRE(interrupt() == 1);
    acknowledge(drive, 1);
  };
  if (!sound) {
    answered();
  }
  drive.advance(kHeld);
  // Each time the head's place is asked for, so that the answer comes a little before a sector and is taken a little
  // after.
  for (int sector = 0; sector < 40; ++sector) {
    INFO("sector " << sector);
    drive.advance(Cdrom::kSector - kAnswer - 2 * kHeld);
    drive.write(1, 0x11);
    drive.advance(kAnswer);
    REQUIRE(interrupt() == 3);
    for (int i = 0; i < 4096; ++i) {
      drive.sample();
    }
    drive.advance(kHeld - 1);
    REQUIRE(drive.sample()[0] == 0);
    drive.advance(1); // the sector is due
    int loudest = 0;
    for (int i = 0; i < 100; ++i) {
      loudest = std::max(loudest, drive.sample()[0]);
    }
    CHECK((loudest > 10000) == sound);
    drive.advance(kHeld - 1);
    acknowledge(drive, 3);
    REQUIRE(interrupt() == 0);
    drive.advance(1);
    if (!sound) {
      answered();
    }
  }
}

TEST_CASE("PlayStation CD-DA read permission is independent of Play", "[psx][psxcd]") {
  const auto audio = Cdrom::Disc::from_cue(
      "FILE \"tone.bin\" BINARY\n TRACK 01 AUDIO\n INDEX 01 00:00:00\n",
      [](std::string_view) { return std::vector<std::uint8_t>(2352); });
  const auto foreign = disc_image("Europe");
  for (const auto* disc : {&audio, &foreign}) {
    for (unsigned command : {6u, 0x1bu}) {
      Cdrom drive;
      drive.insert(disc, false, true);
      drive.write(1, command);
      drive.advance(0xc4e1);
      CHECK(drive.read(1) == 3);
      CHECK(drive.read(1) == 0x40);
      acknowledge(drive, 5);
      drive.advance(Cdrom::kSector);
      CHECK(drive.interrupt() == 0);
      drive.write(2, 0x21);
      drive.write(1, 14);
      drive.advance(0xc4e1);
      acknowledge(drive, 3);
      CHECK(drive.mode() == 0x21);
      drive.write(1, command);
      drive.advance(0xc4e1);
      acknowledge(drive, 3);
      drive.advance(2 * Cdrom::kRestart + Cdrom::kLeastSeek + Cdrom::kSector);
      acknowledge(drive, 1);
    }
  }
}

TEST_CASE("PlayStation CD-DA crosses the implicit first pregap with autopause enabled", "[psx][psxcd]") {
  const auto disc = Cdrom::Disc::from_cue(
      "FILE \"tone.bin\" BINARY\n TRACK 01 AUDIO\n INDEX 01 00:00:00\n",
      [](std::string_view) { return std::vector<std::uint8_t>(2352, 1); });
  Cdrom drive;
  drive.insert(&disc, false, true);
  drive.write(2, 2);
  drive.write(1, 14);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  for (unsigned byte : {0, 1, 0x70}) {
    drive.write(2, byte);
  }
  drive.write(1, 2);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.write(1, 3);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  CHECK(drive.position() == -5);
  drive.advance(2 * Cdrom::kRestart + Cdrom::kLeastSeek);
  for (int i = -5; i < 0; ++i) {
    drive.advance(Cdrom::kSector);
    CHECK(drive.interrupt() == 0);
    CHECK(drive.position() == i + 1);
    CHECK(drive.sample()[0] == 0);
  }
  drive.advance(Cdrom::kSector);
  CHECK(drive.interrupt() == 0);
  CHECK(drive.sample()[0] == 257);
}

TEST_CASE("PlayStation CD-DA reports peaks and pauses at the next track", "[psx][psxcd]") {
  const auto disc = Cdrom::Disc::from_cue(
      "FILE \"test.bin\" BINARY\n TRACK 01 AUDIO\n INDEX 01 00:00:00\n TRACK 02 AUDIO\n INDEX 01 00:00:61\n",
      [](std::string_view) {
        std::vector<std::uint8_t> bytes(2352 * 62);
        for (unsigned i = 0; i < 2352 * 61; i += 4) {
          bytes[i + 1] = 0xe0;
          bytes[i + 3] = 0x10;
        }
        return bytes;
      });
  Cdrom drive;
  drive.insert(&disc, false, true);
  drive.write(2, 6);
  drive.write(1, 14);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.write(1, 3);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.advance(2 * Cdrom::kRestart + Cdrom::kLeastSeek + 61 * Cdrom::kSector);
  for (unsigned byte : {0x82, 1, 1, 0, 2, 0x60, 0, 0x20}) { // the first a while after the seek
    CHECK(drive.read(1) == byte);
  }
  acknowledge(drive, 1);
  drive.write(0, 2);
  drive.write(2, 64);
  CHECK(drive.sample()[0] == -8192);
  drive.write(0, 3);
  drive.write(3, 32);
  for (int i = 1; i < 588; ++i) {
    const auto pair = drive.sample();
    REQUIRE(pair[0] == -4096);
    REQUIRE(pair[1] == 4096);
  }
  CHECK(drive.sample()[0] == 0);
  drive.advance(Cdrom::kSector);
  CHECK(drive.read(1) == 2);
  acknowledge(drive, 4);
}

TEST_CASE("PlayStation CD-DA sends its first report a while after a seek", "[psx][psxcd]") {
  const auto disc = Cdrom::Disc::from_cue("FILE \"tone.bin\" BINARY\n TRACK 01 AUDIO\n INDEX 01 00:00:00\n",
                                          [](std::string_view) { return std::vector<std::uint8_t>(2352 * 300, 1); });
  Cdrom drive;
  drive.insert(&disc, false, true);
  const auto command = [&drive](unsigned number, std::initializer_list<unsigned> bytes) {
    for (const unsigned byte : bytes) {
      drive.write(2, byte);
    }
    drive.write(1, number);
    drive.advance(0xc4e1);
    acknowledge(drive, 3);
  };
  command(14, {4});
  command(2, {0, 2, 0x20});
  command(3, {});
  unsigned sectors = 0;
  for (; drive.interrupt() == 0 && sectors < 200; ++sectors) {
    drive.advance(Cdrom::kSector);
  }
  CHECK(sectors > 50);
  CHECK(sectors < 75);
}

TEST_CASE("PlayStation CD head goes round just before the place it was sent to", "[psx][psxcd]") {
  const auto disc = Cdrom::Disc::from_cue("FILE \"tone.bin\" BINARY\n TRACK 01 AUDIO\n INDEX 01 00:00:00\n",
                                          [](std::string_view) { return std::vector<std::uint8_t>(2352 * 300, 1); });
  Cdrom drive;
  drive.insert(&disc, false, true);
  for (const unsigned byte : {0, 3, 0}) {
    drive.write(2, byte);
  }
  drive.write(1, 2);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  drive.write(1, 0x16);
  drive.advance(0xc4e1);
  acknowledge(drive, 3);
  while (drive.interrupt() == 0) {
    drive.advance(Cdrom::kSector);
  }
  acknowledge(drive, 2);
  std::set<unsigned> seen;
  for (int look = 0; look < 20; ++look) {
    drive.advance(Cdrom::kSector);
    drive.write(1, 0x11);
    drive.advance(0xc4e1);
    std::array<unsigned, 8> place{};
    for (unsigned& byte : place) {
      byte = drive.read(1);
    }
    acknowledge(drive, 3);
    CHECK(place[6] == 2); // a second and some sectors, of the disc
    seen.insert(place[7]);
  }
  CHECK(seen == std::set<unsigned>{0x66, 0x67, 0x68, 0x69, 0x70, 0x71, 0x72, 0x73, 0x74});
}

TEST_CASE("PlayStation CD goes back a few sectors when it pauses", "[psx][psxcd]") {
  std::vector<std::uint8_t> bytes(2352 * 40);
  for (unsigned sector = 0; sector < 40; ++sector) {
    std::uint8_t* at = &bytes[std::size_t{sector} * 2352];
    std::fill(at + 1, at + 11, std::uint8_t{0xff});
    at[13] = 2;
    at[14] = static_cast<std::uint8_t>(sector / 10 * 16 + sector % 10);
    at[15] = 2;
  }
  const auto disc = Cdrom::Disc::from_cue("FILE \"data.bin\" BINARY\n TRACK 01 MODE2/2352\n INDEX 01 00:00:00\n",
                                          [&bytes](std::string_view) { return bytes; });
  Cdrom drive;
  drive.insert(&disc, false, true);
  const auto send = [&drive](unsigned number, std::initializer_list<unsigned> parameters) {
    for (const unsigned byte : parameters) {
      drive.write(2, byte);
    }
    drive.write(1, number);
    drive.advance(0xc4e1);
  };
  const auto header = [&](unsigned interrupt) {
    send(0x10, {});
    std::array<unsigned, 8> place{};
    for (unsigned& byte : place) {
      byte = drive.read(1);
    }
    acknowledge(drive, interrupt);
    return place[2];
  };
  header(5); // nothing read yet
  send(14, {1});
  acknowledge(drive, 3);
  send(2, {0, 2, 0x20});
  acknowledge(drive, 3);
  send(6, {});
  acknowledge(drive, 3);
  while (drive.interrupt() == 0) {
    drive.advance(1000);
  }
  for (int sector = 0; sector < 6; ++sector) {
    acknowledge(drive, 1);
    drive.advance(Cdrom::kSector);
  }
  acknowledge(drive, 1); // 20 to 26
  send(9, {});
  acknowledge(drive, 3);
  while (drive.interrupt() == 0) {
    drive.advance(1000);
  }
  acknowledge(drive, 2);
  std::set<unsigned> seen;
  for (int look = 0; look < 30; ++look) {
    drive.advance(Cdrom::kSector / 2);
    seen.insert(header(3));
  }
  CHECK(seen == std::set<unsigned>{0x16, 0x17, 0x18, 0x19, 0x20, 0x21, 0x22, 0x23, 0x24});
  send(6, {}); // on, without a new place
  acknowledge(drive, 3);
  drive.advance(2 * Cdrom::kRestart + Cdrom::kLeastSeek + Cdrom::kSector);
  acknowledge(drive, 1);
  CHECK(header(3) == 0x23);
}

TEST_CASE("PlayStation PU-18 reports switches and CD chipset", "[psx][psxcd]") {
  Cdrom drive;
  drive.insert(nullptr, false, false);
  acknowledge(drive, 5);
  for (unsigned command : {0x21, 0x23, 0x24, 0x25}) {
    drive.write(2, command);
    drive.write(1, 0x19);
    drive.advance(0x5cf4);
    if (command == 0x21) {
      CHECK(drive.read(1) == 3);
    } else {
      for (char byte : std::string_view(command == 0x25 ? "CXD1815Q" : "CXD2545Q")) {
        CHECK(drive.read(1) == static_cast<unsigned>(byte));
      }
    }
    acknowledge(drive, 3);
  }
}

} // namespace
