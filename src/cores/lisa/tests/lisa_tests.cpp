// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/lisa/lisa.h"
#include "cores/lisa/mmu.h"
#include "cores/lisa/video.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <memory>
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
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& error) {
    SKIP(std::string("No local Lisa ROMs: ") + error.what());
  }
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
      GENERATE(Case{"2-10", 720, 364, 83104}, Case{"xl", 608, 431, 83904}, Case{"2-5", 720, 364, 83104});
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

  const auto state = session->save_state();
  wait(*session, 120);
  const auto digest = session->digest();
  session->load_state(state);
  wait(*session, 120);
  CHECK(session->digest() == digest);
}

} // namespace vitrine::cores
