// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Electron boots to BASIC (with its Plus 1 and Plus 3 too), takes typing through the GUI's default bindings,
// and replays deterministically. The ROMs are local only (tests/data/local/firmware/electron); without them these
// skip.

#include "cores/electron/tests/electron_test_support.h"

#include "host/input/input_chain.h"
#include "host/runner.h"

#include <filesystem>

#include <catch2/catch_test_macros.hpp>

using namespace vitrine;
using namespace vitrine::electron_test;

TEST_CASE("Electron: boots to BASIC, bare and with each expansion (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  struct Case {
    bool plus1;
    const char* plus3;
    const char* banner;
  };
  for (const auto& c : {Case{false, "None", "Acorn Electron"}, Case{true, "None", "Acorn Electron"},
                        Case{true, "ADFS", "Acorn ADFS"}, Case{false, "ADFSDFS", "Acorn Electron"}}) {
    INFO("Plus 1 " << c.plus1 << ", Plus 3 " << c.plus3);
    auto s = boot(c.plus1, c.plus3);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find(c.banner) != std::string::npos);
    CHECK(text.find("BASIC") != std::string::npos);
    CHECK(text.find(">") != std::string::npos);
  }
}

TEST_CASE("Electron: BASIC takes typing through the default bindings (PRINT 6*7) (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  for (const bool plus1 : {false, true}) {
    INFO("Plus 1 " << plus1);
    auto s = boot(plus1, "None");
    run(*s, 100);
    host::InputChain chain(s->controller());
    chain.set_bindings(s->factory().default_bindings());
    const auto press = [&](std::initializer_list<const char*> keys) {
      host::HostInput in;
      for (const char* k : keys) in.pressed.insert(k);
      const auto frame = chain.latch(in);
      for (int i = 0; i < 3; ++i) s->run_frame(frame);
      run(*s, 3);
    };
    for (const char* k : {"P", "R", "I", "N", "T", "6"}) press({k});
    press({"Left Shift", "'"});  // * is SHIFT and : on the Electron
    press({"7"});
    press({"Return"});
    run(*s, 10);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("PRINT6*7") != std::string::npos);
    CHECK(text.find("42") != std::string::npos);
  }
}

TEST_CASE("Electron: replays deterministically from a savestate (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  const auto* f = cores::find_core("electron");
  for (const auto& [plus1, plus3] : {std::pair{false, "None"}, std::pair{true, "ADFSDFS"}}) {
    INFO("Plus 1 " << plus1 << ", Plus 3 " << plus3);
    const auto report = host::verify_determinism(*f, sync_for(plus1, plus3), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("Electron: the CAPS lamp follows the ULA latch", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  auto s = boot(false, "None");
  auto* keyboard = s->core().service<emu::OnScreenKeyboard>();
  auto* debug = s->core().service<emu::Debuggable>();
  REQUIRE(keyboard != nullptr);
  REQUIRE(debug != nullptr);

  REQUIRE(debug->set_register("CAPS", 0x80));
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key CAPS LK"});

  REQUIRE(debug->set_register("CAPS", 0x00));
  CHECK(keyboard->lit_keys().empty());
}

TEST_CASE("Electron: a field is 312 or 313 lines, 50 Hz exactly (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  auto s = boot(false, "None");
  CHECK(s->core().refresh_rate() == Rational{2'000'000, 40'000});
  run(*s, 10);
  std::uint64_t two = 0;
  for (int i = 0; i < 2; ++i) {
    two += s->run_frame(s->make_input()).cycles;
  }
  CHECK(two == 80'000);  // 312 + 313 lines of 128 ticks
}

TEST_CASE("Electron: the debugger's services: registers, disassembly, trace, exec hooks, memory domains (local)",
          "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  auto s = boot(true, "None");
  run(*s, 60);
  auto* dbg = s->core().service<emu::Debuggable>();
  auto* dis = s->core().service<emu::Disassembler>();
  auto* tracer = s->core().service<emu::Tracer>();
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* mem = s->core().service<emu::MemoryDomains>();
  REQUIRE((dbg && dis && tracer && hooks && mem));
  CHECK(dis->cpu_name() == "6502");
  std::uint64_t pc = 0;
  for (const auto& r : dbg->registers()) {
    if (r.name == "PC") pc = r.value;
  }
  CHECK(pc >= 0x8000);  // in the OS or BASIC, waiting for a key
  CHECK_FALSE(dis->disassemble(pc).text.empty());
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  const auto reset = bus->peek(0xFFFC) | (bus->peek(0xFFFD) << 8);
  CHECK(reset >= 0xC000);
  int traced = 0, executed = 0;
  tracer->set_trace_sink([&](const emu::TraceLine& l) {
    if (!l.registers.empty()) ++traced;
  });
  hooks->set_exec_hook([&](std::uint64_t) { ++executed; });
  run(*s, 1);
  tracer->set_trace_sink({});
  hooks->set_exec_hook({});
  CHECK(traced > 1000);
  CHECK(executed == traced);
  bus->poke(0x2000, 0xA5);
  CHECK(mem->main_memory()->peek(0x2000) == 0xA5);
  CHECK(dbg->set_register("X", 0x12));
  // data reads and writes only: a write to RAM seen as one
  int writes = 0;
  hooks->set_ram_access_hook([&](std::uint64_t, bool write) { writes += write ? 1 : 0; });
  run(*s, 1);
  hooks->set_ram_access_hook({});
  CHECK(writes > 0);
}

TEST_CASE("Electron: the Electron 64's Master RAM Board: OS 3.00, and RAM at 2 MHz in its 64K mode (local)", "[electron]") {
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "os300.rom")) {
    SKIP("The Electron ROMs (with OS 3.00) are not in tests/data/local/firmware/electron");
  }
  const auto* f = cores::find_core("electron");
  // a loop in RAM (INC &70: JMP), counted over ten frames in MODE 0: on the Electron the ULA holds it for most of each
  // line; the board's RAM answers at 2 MHz whatever the mode
  const auto loop = [&](const char* model, const char* mrb) {
    auto sync = sync_for(false, "None");
    sync.set("model", std::string(model));
    sync.set("mrb_mode", std::string(mrb));
    host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
    run(s, 150);
    const auto text = screen(s);
    INFO(text);
    CHECK(text.find("BASIC") != std::string::npos);
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    const std::uint8_t code[] = {0x78, 0xE6, 0x70, 0x4C, 0x01, 0x20};
    for (std::size_t i = 0; i < sizeof code; ++i) bus->poke(0x2000 + i, code[i]);
    // MODE 0 then CALL &2000, typed
    auto* dbg = s.core().service<emu::Debuggable>();
    (void)dbg;
    host::InputChain chain(s.controller());
    chain.set_bindings(f->default_bindings());
    const auto press = [&](std::initializer_list<const char*> keys) {
      host::HostInput in;
      for (const char* k : keys) in.pressed.insert(k);
      const auto frame = chain.latch(in);
      for (int i = 0; i < 3; ++i) s.run_frame(frame);
      run(s, 3);
    };
    for (const char* k : {"M", "O", "D", "E", "0"}) press({k});
    press({"Return"});
    run(s, 10);
    for (const char* k : {"C", "A", "L", "L"}) press({k});
    press({"Left Shift", "6"});
    for (const char* k : {"2", "0", "0", "0"}) press({k});
    press({"Return"});
    run(s, 2);
    int count = 0;
    auto* hooks = s.core().service<emu::ExecHooks>();
    hooks->set_exec_hook([&](std::uint64_t) { ++count; });
    run(s, 10);
    hooks->set_exec_hook({});
    return count;
  };
  const int plain = loop("Electron", "Shadow");
  const int shadow = loop("Electron64", "Shadow");
  const int turbo = loop("ElectronTurbo", "Shadow");  // (Slogger's Turbo-Driver: the loop is in its bottom 12K)
  INFO("instructions in 10 frames in MODE 0: Electron " << plain << ", Electron 64 (64K mode) " << shadow
                                                        << ", Turbo-Driver " << turbo);
  CHECK(turbo > plain * 3);
  // 8 cycles a loop at 2 MHz: 100,000 instructions in ten frames
  CHECK(shadow > 90000);
  CHECK(shadow > plain * 3);
  // and it replays deterministically
  auto sync = sync_for(true, "None");
  sync.set("model", std::string("Electron64"));
  const auto report = host::verify_determinism(*f, sync, 200, 1, options());
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}
