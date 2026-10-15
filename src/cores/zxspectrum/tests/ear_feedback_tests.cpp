// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& issue) {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", model);
  sync.set("board_issue", issue);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// OUTs &00, &08 (MIC), &10 (speaker) and &18 to port &FE, reading port &FE back after each into
// &7000-&7003 (below &8000, for the 16K). No tape is playing, so bit 6 is the machine's own output read back.
std::array<bool, 4> ear_after_outs(const std::string& model, const std::string& issue) {
  auto s = boot(model, issue);
  run(*s, 300);  // to BASIC
  std::vector<std::uint8_t> program = {0xF3};  // DI
  const std::array<std::uint8_t, 4> values = {0x00, 0x08, 0x10, 0x18};
  for (std::size_t i = 0; i < values.size(); ++i) {
    const std::vector<std::uint8_t> step = {
        0x3E, values[i], 0xD3, 0xFE,                       // LD A,v : OUT (&FE),A
        0x3E, 0xFF, 0xDB, 0xFE,                            // LD A,&FF : IN A,(&FE)
        0x32, static_cast<std::uint8_t>(i), 0x70,          // LD (&700i),A
    };
    program.insert(program.end(), step.begin(), step.end());
  }
  program.insert(program.end(), {0x18, 0xFE});  // JR $
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  for (std::size_t i = 0; i < program.size(); ++i) {
    bus->poke(0x6000 + i, program[i]);
  }
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x6000));
  run(*s, 2);
  std::array<bool, 4> ear{};
  for (std::size_t i = 0; i < ear.size(); ++i) {
    ear[i] = (bus->peek(0x7000 + i) & 0x40) != 0;
  }
  return ear;
}

} // namespace

TEST_CASE("EAR reads back the ULA's output: MIC alone counts on an Issue 2 board only", "[zx][ula]") {
  // OUT &00, &08 (MIC), &10 (speaker), &18
  CHECK(ear_after_outs("ZXSpectrum48", "Issue3") == std::array<bool, 4>{false, false, true, true});
  CHECK(ear_after_outs("ZXSpectrum48", "Issue2") == std::array<bool, 4>{false, true, true, true});
  CHECK(ear_after_outs("ZXSpectrum16", "Issue2") == std::array<bool, 4>{false, true, true, true});
  // the 128 is always as Issue 3, whatever the setting
  CHECK(ear_after_outs("ZXSpectrum128", "Issue2") == std::array<bool, 4>{false, false, true, true});
}
