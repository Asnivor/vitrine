// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/lisa/lisa.h"
#include "cores/lisa/mmu.h"
#include "cores/lisa/video.h"
#include "cores/shared/tests/local_session.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using lisa::Mmu;

constexpr std::uint32_t kBlack = 0xff000000;

std::unique_ptr<host::Session> make_session(const std::string& model) {
  const auto& factory = lisa_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  host::apply_model_defaults(factory, sync);
  return start_or_skip(factory, sync, options);
}

void wait(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

// How much of the picture is lit, in thousandths.
int lit(host::Session& session) {
  const auto view = session.core().video();
  std::int64_t count = 0;
  for (int y = 0; y < view.height; ++y) {
    const auto row = view.row(y);
    count += std::ranges::count_if(row, [](std::uint32_t pixel) { return pixel != kBlack; });
  }
  return static_cast<int>(count * 1000 / (std::int64_t{view.width} * view.height));
}

constexpr std::size_t kFloppy = 0;
constexpr std::size_t kDiskCopyHeader = 84;
constexpr std::size_t kBlock = 532;

std::filesystem::path local_path(const std::string& name) {
  auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/lisa/extracted" / name;
  if (!std::filesystem::exists(path)) {
    SKIP("No local file " + name);
  }
  return path;
}
std::vector<std::uint8_t> read_all(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Whether the start of a block is in the memory.
bool in_memory(host::Session& session, std::span<const std::uint8_t> block, std::size_t enough = 64) {
  const auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(memory->size()));
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = memory->peek(i);
  }
  return !std::ranges::search(bytes, block.first(enough)).empty();
}

} // namespace

TEST_CASE("Lisa: the memory management unit's segments, contexts and faults", "[lisa]") {
  constexpr std::uint32_t kSegment = 0x20000;
  constexpr std::uint32_t kLimitRegister = 0x8000;
  constexpr std::uint32_t kOriginRegister = 0x8008;
  constexpr std::uint16_t kAll = 0xffff;
  Mmu mmu;
  mmu.reset();
  const auto set = [&](std::uint32_t segment, std::uint16_t origin, std::uint16_t limit) {
    mmu.write_register(segment * kSegment + kOriginRegister, origin, kAll);
    mmu.write_register(segment * kSegment + kLimitRegister, limit, kAll);
  };
  set(1, 0x0010, 0x0700);  // all of it
  set(2, 0x0100, 0x05ff);  // one page, for reading
  set(3, 0x0200, 0x0601);  // a stack of two pages
  set(4, 0x0000, 0x0900);  // I/O
  set(5, 0x0000, 0x0c00);  // nothing
  mmu.set_context_bit(0, true);
  set(1, 0x0020, 0x0700);
  mmu.set_context_bit(0, false);

  // while it is set up, the address goes to the ROM and the registers, unless line 14 is high
  CHECK(mmu.translate(0x20000, true, false).space == Mmu::Space::kSpecial);
  CHECK(mmu.translate(0x24000, true, false).space == Mmu::Space::kRam);
  CHECK(mmu.read_register(kSegment + kOriginRegister) == 0x0010);
  mmu.set_setup(false);

  const auto whole = mmu.translate(0x21234, true, true);
  CHECK(whole.space == Mmu::Space::kRam);
  CHECK(whole.address == 0x2000 + 0x1234);
  CHECK(mmu.translate(0x401ff, true, false).space == Mmu::Space::kRam);
  CHECK(mmu.translate(0x40200, true, false).space == Mmu::Space::kFault);
  CHECK(mmu.translate(0x40000, true, true).space == Mmu::Space::kFault);
  CHECK(mmu.translate(0x7fc00, true, true).space == Mmu::Space::kRam);
  CHECK(mmu.translate(0x7fbff, true, true).space == Mmu::Space::kFault);
  CHECK(mmu.translate(0x8d901, true, false).space == Mmu::Space::kIo);
  CHECK(mmu.translate(0xa0000, true, false).space == Mmu::Space::kFault);

  // the Office System's loader puts a segment below the start of the memory, for its later pages to be at the start
  set(6, 0x0fe4, 0x07db);
  CHECK(mmu.translate(0xc4000, true, true).space == Mmu::Space::kRam);
  CHECK(mmu.translate(0xc4000, true, true).address == 0x800);
  CHECK(mmu.translate(0xc4a00, true, true).space == Mmu::Space::kFault);

  // a user has the context chosen, and the supervisor the first
  mmu.set_context_bit(0, true);
  CHECK(mmu.translate(0x20000, true, false).address == 0x2000);
  CHECK(mmu.translate(0x20000, false, false).address == 0x4000);
  CHECK(mmu.translate(0x40000, false, false).space == Mmu::Space::kFault);
}

TEST_CASE("Lisa: a video PROM that never ends a frame, or shows nothing, is refused", "[lisa]") {
  std::vector<std::uint8_t> prom(lisa::Raster::kPromBytes, 0x20);
  CHECK_THROWS(lisa::Raster(prom));
  std::ranges::fill(prom, std::uint8_t{0x28});
  CHECK_THROWS(lisa::Raster(prom));
}

TEST_CASE("Lisa: every model passes its own tests and shows its picture (local)", "[lisa]") {
  struct Case {
    const char* model;
    int width;
    int height;
    int frame_clocks;
  };
  const Case machine =
      GENERATE(Case{"2-10", 720, 364, 84896}, Case{"xl", 608, 431, 86400}, Case{"2-5", 720, 364, 84896},
               Case{"1", 720, 364, 84896});
  CAPTURE(machine.model);
  auto session = make_session(machine.model);
  const auto view = session->core().video();
  CHECK(view.width == machine.width);
  CHECK(view.height == machine.height);

  wait(*session, 1);
  const auto* debug = session->core().service<emu::Debuggable>();
  const auto start = debug->total_cycles();
  std::size_t samples = 0;
  constexpr int kFrames = 300;
  for (int i = 0; i < kFrames; ++i) {
    wait(*session, 1);
    samples += session->core().audio().samples.size() / 2;
  }
  // a frame ends at the end of an instruction
  CHECK(std::llabs(static_cast<long long>(debug->total_cycles() - start) - kFrames * machine.frame_clocks) < 200);
  const long long expected =
      static_cast<long long>(emu::kAudioSampleRate) * kFrames * machine.frame_clocks / 5093760;
  CHECK(std::llabs(static_cast<long long>(samples) - expected) <= 2);

  wait(*session, 3000);
  CHECK(lit(*session) > 300);
  // the keyboard's own number reached the boot ROM, through both of the microcontrollers
  constexpr std::uint64_t kKeyboardId = 0x1b2;
  constexpr int kUnitedStates = 0xbf;
  auto* memory = session->core().service<emu::MemoryDomains>();
  CHECK(memory->domains().front()->peek(kKeyboardId) == kUnitedStates);
  // and so did the serial number, a bit at a time through the vertical retrace: two marks of F F, twelve digits each
  constexpr std::uint64_t kSerialNumber = 0x240;
  constexpr std::array<std::uint8_t, 28> kDigits = {15, 15, 0, 5, 8, 3, 2, 5, 8, 0, 2, 3, 2, 0,
                                                    15, 15, 0, 0, 1, 0, 6, 9, 1, 6, 0, 6, 1, 0};
  if (machine.width == 720) {
    for (std::size_t i = 0; i < kDigits.size(); ++i) {
      CAPTURE(i);
      CHECK(memory->domains().front()->peek(kSerialNumber + i) == kDigits[i]);
    }
  }

  const auto state = session->save_state();
  wait(*session, 120);
  const auto digest = session->digest();
  session->load_state(state);
  wait(*session, 120);
  CHECK(session->digest() == digest);
}

TEST_CASE("Lisa: every model starts a disk from its floppy drive (local)", "[lisa]") {
  struct Case {
    const char* model;
    const char* disk;
    const char* key;  // with Command in the boot ROM's menu
  };
  const Case machine =
      GENERATE(Case{"2-10", "sl/lisa/lofsys31/lod31d1.image", "Key 2"},
               Case{"xl", "sl/lisa/macwrk3/boot.image", "Key 2"}, Case{"2-5", "sl/lisa/lisatest/testd1.image", "Key 2"},
               Case{"1", "media/t001.dc42", "Key 1"});
  CAPTURE(machine.model, machine.disk);
  const auto path = local_path(machine.disk);
  const auto disk = read_all(path);
  auto session = make_session(machine.model);
  CHECK(host::media_slot_for(path, *session->core().service<emu::MediaBay>()) == kFloppy);
  session->insert_media(kFloppy, disk, "disk.image");

  // with no hard disk the boot ROM shows its menu, where Command and a number mean a drive
  const auto& controls = session->controller();
  auto keys = session->make_input();
  keys.set_pressed(controls.find_button("Key Command").value(), true);
  auto both = keys;
  both.set_pressed(controls.find_button(machine.key).value(), true);
  const auto block = std::span(disk).subspan(kDiskCopyHeader);
  constexpr int kLongest = 100;
  bool started = false;
  for (int second = 0; second < kLongest && !started; ++second) {
    session->run_frame(keys, {});
    session->run_frame(keys, {});
    for (int i = 0; i < 4; ++i) {
      session->run_frame(both, {});
    }
    wait(*session, 54);
    started = in_memory(*session, block);
  }
  CHECK(started);
}

TEST_CASE("Lisa: the Office System's hard disk starts by itself (local)", "[lisa]") {
  const auto path = local_path("media/los1.0_noTools.img");
  const auto disk = read_all(path);
  auto session = make_session("1");  // version 1.0 knows no other disk controller
  constexpr std::size_t kHardDisk = 2;  // after the two floppy drives
  CHECK(host::media_slot_for(path, *session->core().service<emu::MediaBay>()) == kHardDisk);
  CHECK_THROWS(session->insert_media(kFloppy, disk, "office.img"));
  session->insert_media(kHardDisk, disk, "office.img");
  // Two pages of the loader, one after the other in memory, are there only if every block came from its right place.
  // The image's first block describes the drive, and the loader's page 1 is the disk's block 9.
  constexpr std::size_t kPage = 512;
  constexpr std::size_t kFirst = 1 + 10;
  std::vector<std::uint8_t> pages(disk.begin() + kFirst * kBlock, disk.begin() + kFirst * kBlock + kPage);
  pages.insert(pages.end(), disk.begin() + (kFirst + 1) * kBlock, disk.begin() + (kFirst + 1) * kBlock + kPage);
  bool started = false;
  for (int i = 0; i < 300 && !started; ++i) {
    wait(*session, 20);
    started = in_memory(*session, pages, pages.size());
  }
  CHECK(started);
}

// Version 3 moved the memory to where the machine has it, so the segments in an older state point elsewhere.
TEST_CASE("Lisa: a state from before the memory moved is refused by its version (local)", "[lisa]") {
  auto session = make_session("2-10");
  wait(*session, 5);
  auto state = session->save_state();
  constexpr std::array kSection{std::byte{4}, std::byte{'L'}, std::byte{'i'}, std::byte{'s'}, std::byte{'a'}};
  const auto section = std::ranges::search(state, kSection);
  REQUIRE_FALSE(section.empty());
  const auto version = section.end();  // two bytes, the low one first
  REQUIRE(*version == std::byte{3});
  *version = std::byte{2};
  CHECK_THROWS_WITH(session->load_state(state), Catch::Matchers::ContainsSubstring("older Lisa core"));
  *version = std::byte{3};
  CHECK_NOTHROW(session->load_state(state));
}

// The keyboard and the COP421 each have a program that times the line between them, so one key in eight was lost while
// the 8049 looked at the line a cycle too soon.
TEST_CASE("Lisa: every key typed arrives (local)", "[lisa]") {
  const auto path = local_path("sl/lisa/xenixos/boot.image");
  auto session = make_session("2-10");
  session->insert_media(kFloppy, read_all(path), "boot.image");
  constexpr int kUntilPrompt = 6000;
  wait(*session, kUntilPrompt);

  const std::string line = "qwertyuiopasdfghjklzxcvbnmpoiuytrewqlkjhgfdsamnbvcxz";
  const auto& controls = session->controller();
  int gap = 0;
  for (const char letter : line) {
    auto keys = session->make_input();
    const std::string name = std::string("Key ") + static_cast<char>(letter - 'a' + 'A');
    keys.set_pressed(controls.find_button(name).value(), true);
    for (int i = 0; i < 5; ++i) {
      session->run_frame(keys, {});
    }
    wait(*session, 5 + gap);
    gap = (gap + 1) % 4;
  }
  wait(*session, 30);
  const std::vector<std::uint8_t> bytes(line.begin(), line.end());
  CHECK(in_memory(*session, bytes, bytes.size()));
}

} // namespace vitrine::cores
