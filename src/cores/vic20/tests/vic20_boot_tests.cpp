// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC-20 boots to BASIC on each model and memory expansion, takes typing through the GUI's default bindings,
// keeps its frame rates, and replays deterministically; the debugger's services. The ROMs are local only
// (tests/data/local/firmware/vic20, and the 1541's in .../c64); without them these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/input_chain.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace {

using namespace vitrine;

std::filesystem::path firmware_root() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware";
}

bool have_roms() {
  const auto d = firmware_root() / "vic20";
  return std::filesystem::exists(d / "kernal.901486-07.bin") && std::filesystem::exists(d / "kernal.901486-06.bin") &&
         std::filesystem::exists(d / "basic.901486-01.bin") && std::filesystem::exists(d / "characters.901460-03.bin");
}

host::SessionOptions options() {
  const auto* f = cores::find_core("vic20");
  static host::FirmwareManager fw(firmware_root(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model, const std::string& memory = "None", const std::string& drive = "None") {
  const auto* f = cores::find_core("vic20");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("memory", memory);
  sync.set("drive", drive);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& memory = "None") {
  const auto* f = cores::find_core("vic20");
  REQUIRE(f != nullptr);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", "Clean");  // (the monitor's decoding is slow in a debug build, and not what these test)
  return std::make_unique<host::Session>(*f, sync_for(model, memory), settings, options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// The text screen (22 x 23 at the page in $0288) as ASCII: screen codes 1-26 are letters, reversed ones have bit 7.
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  const auto base = static_cast<std::uint64_t>(bus->peek(0x0288)) << 8;
  std::string out;
  for (int r = 0; r < 23; ++r) {
    for (int x = 0; x < 22; ++x) {
      int c = bus->peek(base + static_cast<std::uint64_t>(r * 22 + x)) & 0x7F;
      c = c < 0x20 ? c + 0x40 : c;
      out.push_back(static_cast<char>(c));
    }
    out.push_back('\n');
  }
  return out;
}

// Types on the host's keys through the core's default bindings, as the GUI does: each key down for a few frames.
void type_host(host::Session& s, std::initializer_list<std::initializer_list<const char*>> keys) {
  host::InputChain chain(s.controller());
  chain.set_bindings(s.factory().default_bindings());
  for (const auto& chord : keys) {
    host::HostInput in;
    for (const char* k : chord) {
      in.pressed.insert(k);
    }
    const auto frame = chain.latch(in);
    run(s, 4, &frame);
    run(s, 4);
  }
}

} // namespace

TEST_CASE("VIC-20: each model boots to BASIC's banner (local)", "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  for (const char* model : {"VicPal", "VicNtsc"}) {
    INFO(model);
    auto s = boot(model);
    run(*s, 200);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("CBM BASIC V2") != std::string::npos);
    CHECK(text.find("3583 BYTES FREE") != std::string::npos);
    CHECK(text.find("READY.") != std::string::npos);
  }
  if (std::filesystem::exists(firmware_root() / "vic20" / "kernal.901486-02.bin")) {
    auto s = boot("Vic1001");
    run(*s, 200);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("READY.") != std::string::npos);
  }
}

TEST_CASE("VIC-20: the memory expansions give BASIC their bytes (local)", "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  struct Case {
    const char* memory;
    const char* free;
  };
  for (const auto& c : {Case{"3K", "6655 BYTES FREE"}, Case{"8K", "11775 BYTES FREE"}, Case{"16K", "19967 BYTES FREE"},
                        Case{"24K", "28159 BYTES FREE"}, Case{"35K", "28159 BYTES FREE"}}) {
    INFO(c.memory);
    auto s = boot("VicPal", c.memory);
    run(*s, 250);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find(c.free) != std::string::npos);
  }
  // the Super Expander: its 3K, less the 136 bytes its ROM keeps for itself
  if (std::filesystem::exists(firmware_root() / "vic20" / "super-expander-a000.bin")) {
    auto s = boot("VicPal", "SuperExpander");
    run(*s, 250);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("6519 BYTES FREE") != std::string::npos);
  }
}

TEST_CASE("VIC-20: BASIC takes typing from the GUI's default bindings (local)", "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  for (const char* model : {"VicPal", "VicNtsc"}) {
    INFO(model);
    auto s = boot(model);
    run(*s, 200);
    // PRINT 6*7 (the asterisk is its own key, on ']' by position)
    type_host(*s, {{"P"}, {"R"}, {"I"}, {"N"}, {"T"}, {"6"}, {"]"}, {"7"}, {"Return"}});
    run(*s, 10);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("PRINT6*7") != std::string::npos);
    CHECK(text.find(" 42") != std::string::npos);
    // shifted: PRINT "A" (SHIFT and 2 for the quote)
    type_host(*s, {{"P"}, {"R"}, {"I"}, {"N"}, {"T"}, {"Left Shift", "2"}, {"A"}, {"Left Shift", "2"}, {"Return"}});
    run(*s, 10);
    const auto after = screen(*s);
    INFO(after);
    CHECK(after.find("PRINT\"A\"") != std::string::npos);
  }
}

TEST_CASE("VIC-20: the frame rates (local)", "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  // (the rates come reduced)
  auto pal = boot("VicPal");
  const auto r = pal->core().refresh_rate();
  CHECK(r.num * (71u * 312u) == r.den * 1'108'405u);
  auto ntsc = boot("VicNtsc");
  const auto n = ntsc->core().refresh_rate();
  CHECK(n.num * (65u * 261u) == n.den * 1'022'727u);
  run(*pal, 3);
  const auto v = pal->core().video();
  CHECK(v.width > 200);
  CHECK(v.height > 250);
}

TEST_CASE("VIC-20: replays deterministically from a savestate (local)", "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  const auto* f = cores::find_core("vic20");
  for (const auto& [model, memory] : {std::pair{"VicPal", "None"}, std::pair{"VicNtsc", "8K"}}) {
    INFO(model << " " << memory);
    const auto report = host::verify_determinism(*f, sync_for(model, memory), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("VIC-20: the debugger's services: registers, disassembly, trace, exec hooks, memory domains (local)",
          "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  auto s = boot("VicPal");
  run(*s, 120);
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
  CHECK(pc >= 0xC000);  // in the KERNAL or BASIC, waiting for a key
  CHECK_FALSE(dis->disassemble(pc).text.empty());
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  const auto reset = bus->peek(0xFFFC) | (bus->peek(0xFFFD) << 8);
  CHECK(reset == 0xFD22);
  int traced = 0, executed = 0, ram_reads = 0;
  tracer->set_trace_sink([&](const emu::TraceLine& l) {
    if (!l.registers.empty()) ++traced;
  });
  hooks->set_exec_hook([&](std::uint64_t) { ++executed; });
  CHECK(hooks->set_ram_access_hook([&](std::uint64_t a, bool) {
    if (a < 0x2000) ++ram_reads;
  }));
  run(*s, 1);
  tracer->set_trace_sink({});
  hooks->set_exec_hook({});
  hooks->set_ram_access_hook({});
  CHECK(traced > 1000);
  CHECK(executed == traced);
  CHECK(ram_reads > 0);
  bus->poke(0x1000, 0xA5);
  CHECK(mem->main_memory()->peek(0x1000) == 0xA5);
  CHECK(dbg->set_register("X", 0x12));
}
