// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Flash loading (hardware/flash_load.h): the ROM's LD-BYTES, called on a stopped tape, loads a
// standard block at once and returns as the ROM would; with flash loading off, nothing loads until
// the tape plays.

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(const std::string& model, bool flash) {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", model);
  sync.set("flash_load", flash);
  sync.set("auto_load_tape", false);  // the tape stays stopped unless the test plays it
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// A .tap block: flag, body, parity.
void add_block(std::vector<std::uint8_t>& tap, std::uint8_t flag, const std::vector<std::uint8_t>& body) {
  std::vector<std::uint8_t> b{flag};
  b.insert(b.end(), body.begin(), body.end());
  std::uint8_t x = 0;
  for (const auto v : b) {
    x ^= v;
  }
  b.push_back(x);
  tap.push_back(static_cast<std::uint8_t>(b.size() & 0xFF));
  tap.push_back(static_cast<std::uint8_t>(b.size() >> 8));
  tap.insert(tap.end(), b.begin(), b.end());
}

std::vector<std::uint8_t> pattern(std::size_t n) {
  std::vector<std::uint8_t> v(n);
  for (std::size_t i = 0; i < n; ++i) {
    v[i] = static_cast<std::uint8_t>(i * 7 + 3);
  }
  return v;
}

// Runs `frames` with the CPU sent to `pc` (the stack at &7F00) at the first instruction boundary
// outside the frame interrupt's handler: set between frames, the registers could land part way
// through an instruction or the interrupt, whose own steps would undo them. The exec hook runs just
// before each opcode is fetched, so PC set there is the next one fetched.
void run_from(host::Session& s, std::uint16_t pc, int frames) {
  auto* hooks = s.core().service<emu::ExecHooks>();
  auto* d = s.core().service<emu::Debuggable>();
  bool sent = false;
  hooks->set_exec_hook([&](std::uint64_t at) {
    if (!sent && (at < 0x0038 || at > 0x0052)) {
      d->set_register("SP", 0x7F00);
      d->set_register("PC", pc);
      sent = true;
    }
  });
  run(s, frames);
  hooks->set_exec_hook({});
  REQUIRE(sent);
}

std::uint64_t reg(host::Session& s, const std::string& name) {
  std::optional<std::uint64_t> value;
  for (const auto& r : s.core().service<emu::Debuggable>()->registers()) {
    if (r.name == name) {
      value = r.value;
    }
  }
  INFO("register " << name);
  REQUIRE(value.has_value());
  return value.value_or(0);
}

// Calls LD-BYTES from RAM at &7000 for `length` bytes at &8000, flag &FF, loading (carry set), then
// DI : JR $ at kEnd, and runs `frames`. Interrupts stay off around it (LD-BYTES returns with them
// on): the 48K ROM paged in by hand on a +3 has the +3's interrupt handler, which needs the +3's own
// set-up, and an interrupt's keyboard scan would change the registers being checked.
constexpr std::uint16_t kEnd = 0x700F;
void call_ld_bytes(host::Session& s, std::uint16_t length, int frames) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  const std::uint8_t code[] = {0xF3,                                 // DI
                               0xDD, 0x21, 0x00, 0x80,               // LD IX,&8000
                               0x11, static_cast<std::uint8_t>(length & 0xFF),
                               static_cast<std::uint8_t>(length >> 8),  // LD DE,length
                               0x3E, 0xFF,                           // LD A,&FF
                               0x37,                                 // SCF
                               0xCD, 0x56, 0x05,                     // CALL LD-BYTES
                               0xF3,                                 // DI
                               0x18, 0xFE};                          // JR $
  for (std::size_t i = 0; i < sizeof code; ++i) {
    bus->poke(0x7000 + i, code[i]);
  }
  run_from(s, 0x7000, frames);
}

} // namespace

TEST_CASE("Flash loading loads a ROM block at once and returns as the ROM does", "[zx][tape][flash]") {
  for (const char* model : {"ZXSpectrum48", "ZXSpectrum128", "ZXSpectrum128Plus3"}) {
    INFO(model);
    auto s = boot(model, true);
    run(*s, 200);
    const auto body = pattern(300);
    std::vector<std::uint8_t> tap;
    add_block(tap, 0xFF, body);
    add_block(tap, 0x00, std::vector<std::uint8_t>(17, 0x20));  // something after it
    s->insert_media(0, tap, "flash.tap");
    if (std::string(model) != "ZXSpectrum48") {
      // the 128s run BASIC from their 48K ROM only in 48 BASIC; page it as USR 0 would: &7FFD bit 4,
      // and on the +3 &1FFD bit 2 too (a 128 decodes &1FFD as &7FFD, so it gets only the first)
      auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
      std::vector<std::uint8_t> page = {0xF3, 0x01, 0xFD, 0x7F, 0x3E, 0x10, 0xED, 0x79};  // DI : LD BC,&7FFD : LD A,&10 : OUT (C),A
      if (std::string(model) == "ZXSpectrum128Plus3") {
        page.insert(page.end(), {0x01, 0xFD, 0x1F, 0x3E, 0x04, 0xED, 0x79});  // LD BC,&1FFD : LD A,&04 : OUT (C),A
      }
      page.insert(page.end(), {0x18, 0xFE});  // JR $
      for (std::size_t i = 0; i < page.size(); ++i) {
        bus->poke(0x7100 + i, page[i]);
      }
      run_from(*s, 0x7100, 2);
    }
    call_ld_bytes(*s, 300, 2);
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    for (std::size_t i = 0; i < body.size(); ++i) {
      REQUIRE(bus->peek(0x8000 + i) == body[i]);
    }
    CHECK((reg(*s, "F") & 0x01) == 1);  // carry: loaded
    CHECK(reg(*s, "DE") == 0);
    CHECK(reg(*s, "IX") == 0x8000 + 300);
    CHECK(reg(*s, "PC") >= kEnd);  // back from the CALL, in the JR $
    CHECK(reg(*s, "PC") <= kEnd + 2);  // part way through it, PC may be past its opcode or operand
    const auto* deck = s->core().service<emu::TapeDeckStatus>();
    CHECK(deck->current_block() == 1);  // on to the next block
    CHECK_FALSE(deck->playing());
  }
}

TEST_CASE("Flash loading: a wrong flag byte fails as the ROM does; off, nothing loads", "[zx][tape][flash]") {
  SECTION("wrong flag") {
    auto s = boot("ZXSpectrum48", true);
    run(*s, 200);
    std::vector<std::uint8_t> tap;
    add_block(tap, 0x00, pattern(300));  // flag 0, the call asks for &FF
    s->insert_media(0, tap, "flag.tap");
    call_ld_bytes(*s, 300, 2);
    CHECK((reg(*s, "F") & 0x01) == 0);  // no carry: failed
    CHECK(reg(*s, "DE") == 300);
    CHECK(reg(*s, "IX") == 0x8000);
  }
  SECTION("flash loading off") {
    auto s = boot("ZXSpectrum48", false);
    run(*s, 200);
    std::vector<std::uint8_t> tap;
    add_block(tap, 0xFF, pattern(300));
    s->insert_media(0, tap, "off.tap");
    call_ld_bytes(*s, 300, 2);
    CHECK(reg(*s, "DE") == 300);  // still waiting for the tape (or given up), nothing loaded
    CHECK(s->core().service<emu::TapeDeckStatus>()->current_block() == 0);
  }
}
