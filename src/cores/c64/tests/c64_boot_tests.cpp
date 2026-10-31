// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The C64 boots to BASIC's READY. with the MEGA65 Open ROMs (shipped) and with Commodore's (local only:
// tests/data/local/firmware/c64; without them that part skips), on every model, and replays
// deterministically.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace vitrine;

std::filesystem::path local_firmware() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "c64";
}

host::SessionOptions options() {
  const auto* f = cores::find_core("c64");
  static host::FirmwareManager fw(local_firmware(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model, const std::string& roms) {
  const auto* f = cores::find_core("c64");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("rom_set", roms);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& roms) {
  const auto* f = cores::find_core("c64");
  REQUIRE(f != nullptr);
  emu::SettingsValues settings(f->settings_schema());
  return std::make_unique<host::Session>(*f, sync_for(model, roms), settings, options());
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// The text screen at $0400 as ASCII (screen codes: 1-26 letters, 32-63 as ASCII).
std::string screen(host::Session& s) {
  auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  std::string out;
  for (int r = 0; r < 25; ++r) {
    for (int c = 0; c < 40; ++c) {
      const int v = ram->peek(static_cast<std::uint64_t>(0x0400 + r * 40 + c)) & 0x7F;
      out += v == 0 ? '@' : v < 27 ? static_cast<char>('A' + v - 1) : v < 64 ? static_cast<char>(v) : '?';
    }
    out += '\n';
  }
  return out;
}

} // namespace

TEST_CASE("C64: every model boots to READY. with the Open ROMs", "[c64]") {
  for (const char* model : {"C64Ntsc", "C64Pal", "C64NtscEarly", "C64PalEarly", "C64cNtsc", "C64cPal", "C64PalN"}) {
    auto s = boot(model, "OpenRoms");
    run(*s, 200);
    const auto text = screen(*s);
    INFO(model << "\n" << text);
    CHECK(text.find("READY.") != std::string::npos);
  }
}

TEST_CASE("C64: boots to Commodore's banner with the original ROMs", "[c64]") {
  if (!std::filesystem::exists(local_firmware())) {
    SKIP("Commodore's ROMs are local only");
  }
  auto s = boot("C64Ntsc", "Commodore");
  run(*s, 200);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("COMMODORE 64 BASIC V2") != std::string::npos);
  CHECK(text.find("38911 BASIC BYTES FREE") != std::string::npos);
  CHECK(text.find("READY.") != std::string::npos);
}

// The SX-64, with its own KERNAL (251104-04, local only): its banner, in its own colours.
TEST_CASE("C64: the SX-64 boots to its banner", "[c64]") {
  if (!std::filesystem::exists(local_firmware())) {
    SKIP("Commodore's ROMs are local only");
  }
  auto s = boot("C64Sx", "Commodore");
  run(*s, 200);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("SX-64 BASIC V2.0") != std::string::npos);
  CHECK(text.find("READY.") != std::string::npos);
}

TEST_CASE("C64: a frame is the VIC's frame, at its clock", "[c64]") {
  auto s = boot("C64Ntsc", "OpenRoms");
  const auto rate = s->core().refresh_rate();
  CHECK(rate.num * 263 * 65 == 1'022'727 * rate.den);
  auto pal = boot("C64Pal", "OpenRoms");
  const auto pr = pal->core().refresh_rate();
  CHECK(pr.num * 312 * 63 == 985'248 * pr.den);
  // the picture: through the monitor (the 1702's), two rows a line of the 288 active less 6% overscan
  const auto v = pal->core().video();
  CHECK(v.height == 541);
  // the Drean (PAL-N): the 6567R8's 65-cycle line, PAL's 312 lines, its own crystal (about 50.46 Hz)
  auto drean = boot("C64PalN", "OpenRoms");
  const auto dr = drean->core().refresh_rate();
  CHECK(dr.num * 312 * 65 == 1'023'440 * dr.den);
}

TEST_CASE("C64: replays deterministically from a savestate", "[c64]") {
  const auto* f = cores::find_core("c64");
  for (const char* model : {"C64Ntsc", "C64Pal", "C64PalN"}) {
    const auto report = host::verify_determinism(*f, sync_for(model, "OpenRoms"), 200, 1, options());
    INFO(model << ": " << report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("C64: the 6510's trace, registers and exec hook", "[c64]") {
  auto s = boot("C64Pal", "OpenRoms");
  auto* tracer = s->core().service<emu::Tracer>();
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* debug = s->core().service<emu::Debuggable>();
  auto* dis = s->core().service<emu::Disassembler>();
  REQUIRE(tracer != nullptr);
  REQUIRE(hooks != nullptr);
  REQUIRE(debug != nullptr);
  REQUIRE(dis != nullptr);
  int lines = 0, executed = 0, interrupts = 0;
  std::string first;
  tracer->set_trace_sink([&](const emu::TraceLine& l) {
    if (l.registers.empty()) {
      ++interrupts;
      return;
    }
    if (first.empty()) {
      first = l.disassembly;
    }
    ++lines;
  });
  hooks->set_exec_hook([&](std::uint64_t) { ++executed; });
  run(*s, 3);
  tracer->set_trace_sink({});
  hooks->set_exec_hook({});
  CHECK(lines > 10'000);       // three frames of instructions
  CHECK(executed == lines);
  CHECK(interrupts >= 2);      // the KERNAL's 60 Hz timer
  CHECK(first.rfind("$", 0) == 0);
  bool has_pc = false;
  for (const auto& r : debug->registers()) {
    has_pc = has_pc || r.name == "PC";
  }
  CHECK(has_pc);
  CHECK(dis->cpu_name() == "6510");
  // the trace changes nothing: a run with it and one without end the same
  auto a = boot("C64Pal", "OpenRoms");
  auto b = boot("C64Pal", "OpenRoms");
  a->core().service<emu::Tracer>()->set_trace_sink([](const emu::TraceLine&) {});
  run(*a, 20);
  run(*b, 20);
  CHECK(a->save_state() == b->save_state());
}

TEST_CASE("C64GS: its own KERNAL (local only)", "[c64][local]") {
  if (!std::filesystem::exists(local_firmware() / "kernal-390852-01.bin")) {
    SKIP("the C64GS KERNAL (390852-01) is not in tests/data/local/firmware/c64");
  }
  auto s = boot("C64Gs", "Commodore");
  run(*s, 10);
  // the byte cartridges look for ($38: SEC), where the C64's KERNAL has another
  const auto* dis = s->core().service<emu::Disassembler>();
  REQUIRE(dis != nullptr);
  CHECK(dis->disassemble(0xF72C).text.rfind("SEC", 0) == 0);
  auto c = boot("C64Pal", "Commodore");
  CHECK(c->core().service<emu::Disassembler>()->disassemble(0xF72C).text.rfind("SEC", 0) != 0);
  // the console had no keyboard: its controls are the joysticks (and no on-screen keyboard), the C64's keep theirs
  CHECK_FALSE(s->controller().find_button("Key Space").has_value());
  CHECK(s->controller().find_button("P2 Button").has_value());
  CHECK(s->core().service<emu::OnScreenKeyboard>() == nullptr);
  CHECK(c->controller().find_button("Key Space").has_value());
  CHECK(c->core().service<emu::OnScreenKeyboard>() != nullptr);
}
