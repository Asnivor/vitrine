// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(const std::string& issue) {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum48");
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

// How many IN A,(C) from `port` fit in one frame. An IM 2 handler at &9393 counts interrupts in D,
// and the loop runs from one interrupt to the next. Everything (code, table, counter) is in
// uncontended memory, so only the IN's own contention changes the count: a contended memory access in
// the loop would lock it to the ULA's 8-T-state cycle and hide the IN's.
int ins_per_frame(const std::string& issue, std::uint16_t port) {
  auto s = boot(issue);
  run(*s, 300);  // to BASIC
  const std::vector<std::uint8_t> program = {
      0xF3,                    // DI
      0x3E, 0x91, 0xED, 0x47,  // LD A,&91 : LD I,A (the vector table at &9100-&9200 holds &93s)
      0xED, 0x5E,              // IM 2
      0x01, static_cast<std::uint8_t>(port & 0xFF), static_cast<std::uint8_t>(port >> 8),  // LD BC,port
      0xFB,                    // EI
      0x76,                    // HALT
      0x16, 0x00,              // LD D,0
      0x21, 0x00, 0x00,        // LD HL,0
      0xED, 0x78,              // loop: IN A,(C)
      0x23,                    // INC HL
      0x7A,                    // LD A,D
      0xB7,                    // OR A
      0x28, 0xF9,              // JR Z,loop
      0xF3,                    // DI
      0x22, 0x00, 0x90,        // LD (&9000),HL
      0x18, 0xFE,              // JR $
  };
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  for (std::size_t i = 0; i < program.size(); ++i) {
    bus->poke(0x8000 + i, program[i]);
  }
  for (std::uint16_t a = 0x9100; a <= 0x9200; ++a) {
    bus->poke(a, 0x93);
  }
  const std::uint8_t handler[] = {0x14, 0xFB, 0xC9};  // &9393: INC D : EI : RET
  for (std::size_t i = 0; i < sizeof handler; ++i) {
    bus->poke(0x9393 + i, handler[i]);
  }
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  run(*s, 4);
  return bus->peek(0x9000) | (bus->peek(0x9001) << 8);
}

}  // namespace

TEST_CASE("I/O contention: odd ports stall at the ULA only on an Issue 2 board without the spider mod", "[zx][io]") {
  // Issue 3 (and Issue 2 with the mod): TR6 hides odd ports from the ULA, so they run faster.
  const int even3 = ins_per_frame("Issue3", 0x00FE);
  const int odd3 = ins_per_frame("Issue3", 0x00FF);
  CHECK(even3 > 0);
  CHECK(odd3 > even3);
  CHECK(ins_per_frame("Issue2", 0x00FF) == odd3);
  // Without the mod the ULA sees every /IORQ: an odd port stalls exactly as an even one.
  CHECK(ins_per_frame("Issue2NoMod", 0x00FF) == even3);
  CHECK(ins_per_frame("Issue2NoMod", 0x00FE) == even3);
}
