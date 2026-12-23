// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/atarist.h"
#include "cores/atarist/disks.h"
#include "cores/atarist/mega_ste.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>

using namespace vitrine;
using cores::atarist::Disks;
using cores::atarist::MegaSte;

namespace {

constexpr std::uint32_t kControl = 0xff8e21, kSystemMask = 0xff8e01, kSystemState = 0xff8e03, kSoftware = 0xff8e05,
                        kVmeMask = 0xff8e0d, kVmeState = 0xff8e0f;

std::vector<std::uint8_t> numbered(std::size_t sectors) {
  std::vector<std::uint8_t> image(sectors * 512);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i / 512 * 7 + i);
  }
  return image;
}

} // namespace

TEST_CASE("The Mega STE's cache keeps words by their address and is emptied by the rest of the board", "[atarist]") {
  MegaSte board(8010700);
  board.reset();
  int waiting = 0;
  CHECK_FALSE(board.fast());
  // at 8 MHz the cache can't be turned on
  board.access(kControl, true, 0xfd, waiting);
  CHECK(board.access(kControl, false, 0, waiting) == 0xfc);
  board.access(kControl, true, 3, waiting);
  CHECK(board.fast());

  CHECK_FALSE(board.cached(0x1000, false, true));
  CHECK(board.cached(0x1000, false, true));
  CHECK(board.cached(0x1001, false, false)); // the other byte of the same word
  // 16K further on is the same line
  CHECK_FALSE(board.cached(0x5000, false, true));
  CHECK_FALSE(board.cached(0x1000, false, true));
  // a write takes its turn on the bus; a word stays in the cache, a byte doesn't come in by itself
  CHECK_FALSE(board.cached(0x2000, true, true));
  CHECK(board.cached(0x2000, false, true));
  CHECK_FALSE(board.cached(0x2100, true, false));
  CHECK_FALSE(board.cached(0x2100, false, true));
  board.flush_cache();
  CHECK_FALSE(board.cached(0x2000, false, true));
  // turning it off empties it too
  board.access(kControl, true, 2, waiting);
  board.access(kControl, true, 3, waiting);
  CHECK_FALSE(board.cached(0x2000, false, true));
}

TEST_CASE("The Mega STE's control unit masks the interrupts", "[atarist]") {
  MegaSte board(8010700);
  board.reset();
  int waiting = MegaSte::kHblank | MegaSte::kVblank | MegaSte::kMfp;
  CHECK(board.level(waiting) == 0);
  board.access(kVmeMask, true, 0x60, waiting);
  CHECK(waiting == (MegaSte::kHblank | MegaSte::kVblank | MegaSte::kMfp));
  CHECK(board.level(waiting) == 6);
  CHECK(board.access(kVmeState, false, 0, waiting) == 0x40);
  CHECK(board.access(kSystemState, false, 0, waiting) == 0x14);
  // reaching the system mask forgets the blanks
  board.access(kSystemMask, true, 0x16, waiting);
  CHECK(waiting == MegaSte::kMfp);
  CHECK(board.level(MegaSte::kHblank | MegaSte::kVblank) == 4);
  CHECK(board.level(MegaSte::kHblank) == 2);
  board.access(kSoftware, true, 1, waiting);
  CHECK(board.level(0) == 1);
}

TEST_CASE("A 1.44 MB disc is read and written at the controller's high speed only", "[atarist]") {
  const auto image = numbered(80 * 2 * 18);
  CHECK(devices::write_st(devices::load_st(image)) == image);

  Disks disks(8010700);
  disks.reset();
  disks.add(0, image, "disc.st");
  std::vector<std::uint8_t> ram(65536);
  const auto command = [&](unsigned mode, std::uint8_t value) {
    disks.access(3, true, static_cast<std::uint8_t>(mode));
    disks.access(1, true, value);
  };
  const auto finish = [&] {
    for (int i = 0; i < 30'000'000 && !disks.intrq(); i += 4) {
      disks.advance(4, ram);
    }
    REQUIRE(disks.intrq());
    disks.access(3, true, 0x80);
    return disks.access(1, false, 0);
  };
  // `count` sectors of track 0, side 0 from `sector`
  const auto transfer = [&](int sector, int count, std::uint32_t address, bool write) {
    const unsigned direction = write ? 1 : 0;
    for (const auto& [at, shift] : {std::pair{9u, 0}, {7u, 8}, {5u, 16}}) {
      disks.access(at, true, static_cast<std::uint8_t>(address >> shift));
    }
    disks.access(2, true, static_cast<std::uint8_t>(direction ^ 1));
    disks.access(2, true, static_cast<std::uint8_t>(direction));
    command(0x90, static_cast<std::uint8_t>(count));
    std::uint8_t status = 0;
    for (int i = 0; i < count; ++i) {
      command(0x84, static_cast<std::uint8_t>(sector + i));
      command(0x80, write ? 0xa0 : 0x80);
      status |= finish();
    }
    return status & 0x1c; // record not found, CRC error, lost data
  };
  disks.select_lines(0x05); // drive A, side 0
  command(0x80, 0x00);
  finish();

  CHECK(transfer(1, 1, 0, false) == 0x10); // at 8 MHz it finds nothing
  disks.set_high_density(true);
  CHECK(transfer(1, 18, 0x1000, false) == 0);
  CHECK(std::equal(image.begin(), image.begin() + 18 * 512, ram.begin() + 0x1000));
  std::fill_n(ram.begin(), 512, std::uint8_t{0x5a});
  CHECK(transfer(18, 1, 0, true) == 0);
  const auto written = disks.written(0, 0);
  REQUIRE(written);
  CHECK(std::all_of(written->image.begin() + 17 * 512, written->image.begin() + 18 * 512,
                    [](std::uint8_t b) { return b == 0x5a; }));
  CHECK(std::equal(image.begin() + 18 * 512, image.end(), written->image.begin() + 18 * 512));
}

TEST_CASE("TOS 2.06 knows the Mega STE, and its cache doubles the speed (local)", "[atarist]") {
  const auto& factory = cores::atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("atarist.tos206.bin") || !options.firmware("atarist.keyboard")) {
    SKIP("Local TOS 2.06 unavailable");
  }
  // A program in the AUTO folder: at 8 MHz, at 16 and at 16 with the cache, count turns of a loop between two frames.
  constexpr std::uint16_t kProgram[] = {
      0x601a, 0,      60,     0,      0,      0,      0,
      0,      0,      0,      0,      0,      0,      1, // the header: 60 bytes, nothing to relocate
      0x42a7, 0x3f3c, 0x0020, 0x4e41,                    // Super(0)
      0x41fa, 0x002e, 0x43f9, 0x0006, 0x0000, 0x7e02,    // lea modes(pc),a0; lea $60000,a1; moveq #2,d7
      0x11d8, 0x8e21,                                    // each: move.b (a0)+,$ffff8e21.w
      0x2038, 0x0466, 0xb0b8, 0x0466, 0x67fa,            // wait for the next frame
      0x2038, 0x0466, 0x7200,                            //
      0x5281, 0xb0b8, 0x0466, 0x67f8,                    // count: addq.l #1,d1; cmp.l $466.w,d0; beq count
      0x22c1, 0x51cf, 0xffe0, 0x60fe,                    // move.l d1,(a1)+; dbra d7,each; bra *
      0x0002, 0x0300};                                   // modes
  std::vector<std::uint8_t> program;
  for (const auto word : kProgram) {
    program.push_back(static_cast<std::uint8_t>(word >> 8));
    program.push_back(static_cast<std::uint8_t>(word));
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string("megaste"));
  host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  session.insert_media(0, std::move(program), "count.prg");
  const auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
  const auto word32 = [&](std::uint32_t at) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
      value = value << 8 | memory->peek(at + static_cast<std::uint32_t>(i));
    }
    return value;
  };
  auto input = session.make_input();
  // TOS's memory test fills the place with patterns first, all of them larger or smaller than any count
  const auto counted = [&](std::uint32_t at) { return word32(at) > 1000 && word32(at) < 0x100000; };
  for (int frame = 0; frame < 3000 && !(counted(0x60000) && counted(0x60004) && counted(0x60008)); ++frame) {
    // a key ends TOS's minute of waiting for a hard disk to start
    input.set_pressed(session.controller().find_button("Key Space").value(), frame > 400 && frame % 100 < 4);
    session.run_frame(input, {});
  }
  const auto slow = word32(0x60000), fast = word32(0x60004), cached = word32(0x60008);
  CAPTURE(slow, fast, cached);
  CHECK(slow > 4000);
  CHECK(fast >= slow);
  CHECK(fast * 10 < slow * 14);
  CHECK(cached * 100 > slow * 190);
  CHECK(cached * 100 < slow * 210); // over twice: the cache is spared the waits for the video as well
  CHECK(word32(0x42e) == 2u << 20);
  // the cookie jar: _MCH is the machine, 1 the STE's and 0010 the Mega STE
  constexpr std::uint32_t kMachine = 0x5f4d4348;
  std::uint32_t jar = word32(0x5a0);
  REQUIRE(jar != 0);
  while (word32(jar) != 0 && word32(jar) != kMachine) {
    jar += 8;
  }
  CHECK(word32(jar) == kMachine);
  CHECK(word32(jar + 4) == 0x00010010);

  const auto state = session.save_state();
  const auto run = [&] {
    for (int i = 0; i < 50; ++i) {
      session.run_frame(input, {});
    }
    return session.digest();
  };
  const auto expected = run();
  session.load_state(state);
  CHECK(run() == expected);
}
