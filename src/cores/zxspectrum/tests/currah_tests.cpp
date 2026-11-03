// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Currah's MicroSpeech (the "Currah MicroSpeech" setting): its ROM pages in at the interrupt and speaks BASIC's s$.
// Local: its ROM (TOSEC's) and the SP0256-AL2's in tests/data/local/firmware/zxspectrum/currah; otherwise skips.

#include "cores/registry.h"
#include "cores/zxspectrum/hardware/currah.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/zxspectrum",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

bool have(const char* id) {
  for (const auto& r : zx().firmware()) {
    if (r.id == id) {
      return firmware().resolve(r).found();
    }
  }
  return false;
}

// The sound's energy over `frames` frames: the sum of the samples' distance from their mean, frame by frame.
std::int64_t run_energy(host::Session& s, int frames) {
  const auto idle = s.make_input();
  std::int64_t energy = 0;
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
    const auto a = s.core().audio().samples;
    std::int64_t sum = 0;
    for (const auto v : a) {
      sum += v;
    }
    const auto mean = a.empty() ? 0 : sum / static_cast<std::int64_t>(a.size());
    for (const auto v : a) {
      energy += std::llabs(v - mean);
    }
  }
  return energy;
}

void key(host::Session& s, std::initializer_list<const char*> names) {
  auto in = s.make_input();
  for (const auto* n : names) {
    bool found = false;
    for (std::size_t i = 0; i < s.controller().buttons().size(); ++i) {
      if (s.controller().buttons()[i].name == n) {
        in.set_pressed(i, true);
        found = true;
      }
    }
    REQUIRE(found);
  }
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  const auto idle = s.make_input();
  for (int i = 0; i < 3; ++i) {
    s.run_frame(idle);
  }
}

} // namespace

TEST_CASE("Currah MicroSpeech: the ROM's paging and the chip's addresses", "[zx][currah]") {
  std::vector<std::uint8_t> rom(cores::zx::CurrahSpeech::kRomSize);
  for (std::size_t i = 0; i < rom.size(); ++i) {
    rom[i] = static_cast<std::uint8_t>(i);
  }
  std::vector<std::uint8_t> al2(2048, 0);  // (silence: no allophone's data)
  cores::zx::CurrahSpeech c(rom, al2, 3'500'000);
  devices::StereoSynth synth;
  CHECK(!c.paged());
  c.on_fetch(0x0039);
  CHECK(!c.paged());
  c.on_fetch(0x0038);  // the interrupt's fetch pages it in
  CHECK(c.paged());
  CHECK(c.peek(0x0005) == 0x05);
  CHECK(c.peek(0x0805) == 0x05);  // seen twice over &0000-&0FFF
  CHECK(c.peek(0x2000) == 0xFF);
  CHECK(c.read(0x1000, 0, synth) == 0x00);  // ready
  c.on_fetch(0x0038);  // and the fetch from &0038 again pages it out
  CHECK(!c.paged());
  c.on_in(0x0138);
  CHECK(!c.paged());
  c.on_in(0x0038);  // IN from &0038
  CHECK(c.paged());
  c.reset();
  CHECK(!c.paged());
}

// LET s$="hello" in BASIC: the MicroSpeech's interrupt handler finds s$ and speaks it. Without one fitted, the same
// keys make no sound beyond the keyboard's.
TEST_CASE("Currah MicroSpeech: BASIC's s$ is spoken (local)", "[zx][currah][local]") {
  if (!have("zx.currah") || !have("zx.sp0256al2")) {
    SKIP("the MicroSpeech's ROMs are local only");
  }
  std::int64_t energy[2] = {};
  for (const bool fitted : {false, true}) {
    INFO("fitted " << fitted);
    host::SessionOptions o;
    o.firmware = firmware().provider(zx().firmware());
    emu::SettingsValues sync(zx().sync_schema());
    sync.set("machine", std::string("ZXSpectrum48"));
    sync.set("currah_speech", fitted);
    host::Session s(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
    run_energy(s, 150);
    key(s, {"Key L"});  // LET
    key(s, {"Key S"});
    key(s, {"Key Symbol Shift", "Key 4"});  // $
    key(s, {"Key Symbol Shift", "Key L"});  // =
    key(s, {"Key Symbol Shift", "Key P"});  // "
    for (const auto* k : {"Key H", "Key E", "Key L", "Key L", "Key O"}) {
      key(s, {k});
    }
    key(s, {"Key Symbol Shift", "Key P"});
    run_energy(s, 5);
    key(s, {"Key Return"});
    energy[fitted ? 1 : 0] = run_energy(s, 100);
  }
  INFO("without " << energy[0] << ", with " << energy[1]);
  CHECK(energy[1] > 10 * (energy[0] + 1000));
}

// With the MicroSpeech fitted, a state saved at N/2 and reloaded runs the same.
TEST_CASE("Currah MicroSpeech: determinism (local)", "[zx][currah][local]") {
  if (!have("zx.currah") || !have("zx.sp0256al2")) {
    SKIP("the MicroSpeech's ROMs are local only");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("currah_speech", true);
  const auto report = host::verify_determinism(zx(), sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}
