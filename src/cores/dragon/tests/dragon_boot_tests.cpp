// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon 32 and 64 boot to BASIC (and their disk systems' banners), take typing, and replay
// deterministically. The ROMs are local only (tests/data/local/firmware/dragon); without them these skip.

#include "cores/registry.h"
#include "cores/dragon/machine.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "dragon";
}

bool have_roms() {
  return std::filesystem::exists(firmware_dir() / "d32.rom") && std::filesystem::exists(firmware_dir() / "d64_1.rom") &&
         std::filesystem::exists(firmware_dir() / "ddos10.rom");
}

host::SessionOptions options() {
  const auto* f = cores::find_core("dragon");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model, const std::string& dos, const std::string& disk_drives = "2") {
  const auto* f = cores::find_core("dragon");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("dos", dos);
  sync.set("disk_drives", disk_drives);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& dos = "None",
                                    const std::string& disk_drives = "2") {
  const auto* f = cores::find_core("dragon");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(model, dos, disk_drives),
                                         emu::SettingsValues(f->settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// The text screen (32 x 16 at &0400) as ASCII: the VDG's characters are &00-&3F inverse (lower case on a Dragon
// shows so), &40-&7F normal.
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  std::string out;
  for (int r = 0; r < 16; ++r) {
    for (int x = 0; x < 32; ++x) {
      int c = bus->peek(0x0400 + static_cast<std::uint64_t>(r * 32 + x)) & 0x7F;
      c &= 0x3F;
      c = c < 0x20 ? c + 0x40 : c;
      out.push_back(static_cast<char>(c));
    }
    out.push_back('\n');
  }
  return out;
}

void type(host::Session& s, std::initializer_list<std::initializer_list<const char*>> keys) {
  for (const auto& chord : keys) {
    auto in = s.make_input();
    for (const char* k : chord) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    run(s, 4, &in);
    run(s, 4);
  }
}

} // namespace

TEST_CASE("Dragon: each model boots to BASIC, with its disk system (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  struct Case {
    const char* model;
    const char* dos;
    const char* banner;
  };
  for (const auto& c : {Case{"Dragon32", "None", "(C) 1982 DRAGON DATA LTD"}, Case{"Dragon64", "None", "16K BASIC INTERPRETER"},
                        Case{"Dragon32", "DragonDOS", "DRAGONDOS 1.0"}, Case{"Dragon64", "DragonDOS", "DRAGONDOS 1.0"}}) {
    INFO(c.model << " " << c.dos);
    auto s = boot(c.model, c.dos);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find(c.banner) != std::string::npos);
    CHECK(text.find("OK") != std::string::npos);
  }
}

TEST_CASE("Dragon: BASIC takes typing (PRINT 6*7) (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("Dragon32");
  run(*s, 120);
  type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key 6"}, {"Key SHIFT", "Key Colon"}, {"Key 7"},
            {"Key ENTER"}});
  run(*s, 10);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("PRINT6*7") != std::string::npos);
  CHECK(text.find(" 42") != std::string::npos);
}

TEST_CASE("Dragon: the Dragon 64 goes to its 64K BASIC on EXEC (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  // The Dragon 64's 32K-mode BASIC points EXEC at the switch to its 64K mode: the second ROM (PIA1 PB2 low) copied
  // into RAM, and map type 1.
  auto s = boot("Dragon64");
  run(*s, 120);
  type(*s, {{"Key E"}, {"Key X"}, {"Key E"}, {"Key C"}, {"Key ENTER"}});
  run(*s, 120);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("(C) 1983 DRAGON DATA LTD") != std::string::npos);
}

TEST_CASE("Dragon: replays deterministically from a savestate (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  const auto* f = cores::find_core("dragon");
  for (const auto& [model, dos] :
       {std::pair{"Dragon32", "None"}, std::pair{"Dragon64", "DragonDOS"}, std::pair{"CoCo", "RSDOS"}}) {
    if (std::string(model) == "CoCo" && !std::filesystem::exists(firmware_dir() / "disk11.rom")) continue;
    INFO(model << " " << dos);
    const auto report = host::verify_determinism(*f, sync_for(model, dos), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("Dragon: RS-DOS select bits reach drives 2 and 3 only with four fitted", "[dragon]") {
  cores::dragon::Config four_config;
  four_config.model = cores::dragon::Model::CoCo;
  four_config.ram_kb = 64;
  four_config.cart = cores::dragon::CartKind::RsDos;
  four_config.drives = 4;
  cores::dragon::Machine four(four_config);
  four.cpu_cycle(false, 0xFF40, 0x04);
  CHECK(four.fdc.selected_drive() == 2);
  four.cpu_cycle(false, 0xFF40, 0x40);
  CHECK(four.fdc.selected_drive() == 3);

  cores::dragon::Config two_config = four_config;
  two_config.drives = 2;
  cores::dragon::Machine two(two_config);
  two.cpu_cycle(false, 0xFF40, 0x04);
  CHECK(two.fdc.selected_drive() == -1);
  two.cpu_cycle(false, 0xFF40, 0x40);
  CHECK(two.fdc.selected_drive() == -1);
}

TEST_CASE("Dragon: four disk drives add drive 3 and 4 media slots and services (local)", "[dragon]") {
  if (!std::filesystem::exists(firmware_dir() / "bas12.rom") ||
      !std::filesystem::exists(firmware_dir() / "extbas11.rom") ||
      !std::filesystem::exists(firmware_dir() / "disk11.rom")) {
    SKIP("The CoCo ROMs are not in tests/data/local/firmware/dragon");
  }
  auto four = boot("CoCo", "RSDOS", "4");
  auto* bay = four->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->slots().size() == 6);
  auto* info = four->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 4);

  auto two = boot("CoCo", "RSDOS", "2");
  bay = two->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->slots().size() == 4);
  info = two->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 2);
}

TEST_CASE("Dragon: DragonDOS turns its drive's motor off when idle (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("Dragon32", "DragonDOS");
  auto* light = s->core().service<emu::DriveLight>();
  REQUIRE(light != nullptr);
  run(*s, 800);
  CHECK_FALSE(light->light_on());
}

TEST_CASE("Dragon: the debugger's services: registers, disassembly, trace, exec hooks, memory domains (local)",
          "[dragon]") {
  if (!have_roms()) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("Dragon32");
  run(*s, 60);
  auto* dbg = s->core().service<emu::Debuggable>();
  auto* dis = s->core().service<emu::Disassembler>();
  auto* tracer = s->core().service<emu::Tracer>();
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* mem = s->core().service<emu::MemoryDomains>();
  REQUIRE((dbg && dis && tracer && hooks && mem));
  CHECK(dis->cpu_name() == "6809");
  std::uint64_t pc = 0;
  for (const auto& r : dbg->registers()) {
    if (r.name == "PC") pc = r.value;
  }
  CHECK(pc >= 0x8000);  // in BASIC's ROM, waiting for a key
  const auto d = dis->disassemble(pc);
  CHECK_FALSE(d.text.empty());
  CHECK(d.length >= 1);
  // the reset vector, read through the system bus
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  CHECK(bus->endian() == emu::Endian::Big);
  const auto reset = (bus->peek(0xFFFE) << 8) | bus->peek(0xFFFF);
  CHECK(reset >= 0x8000);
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
  // RAM poked through the bus shows in the RAM domain
  bus->poke(0x3000, 0xA5);
  CHECK(mem->main_memory()->peek(0x3000) == 0xA5);
  CHECK(dbg->set_register("X", 0x1234));
}

TEST_CASE("Dragon: POKE 65495,0 speeds the CPU up (the SAM's address-dependent rate) (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("Dragon32");
  run(*s, 100);
  auto* hooks = s->core().service<emu::ExecHooks>();
  int count = 0;
  hooks->set_exec_hook([&](std::uint64_t) { ++count; });
  run(*s, 10);
  const int slow = count;
  hooks->set_exec_hook({});
  // POKE 65495,0
  type(*s, {{"Key P"}, {"Key O"}, {"Key K"}, {"Key E"}, {"Key SPACE"}, {"Key 6"}, {"Key 5"}, {"Key 4"}, {"Key 9"},
            {"Key 5"}, {"Key Comma"}, {"Key 0"}, {"Key ENTER"}});
  run(*s, 10);
  count = 0;
  hooks->set_exec_hook([&](std::uint64_t) { ++count; });
  run(*s, 10);
  hooks->set_exec_hook({});
  INFO("instructions in 10 frames: " << slow << " slow, " << count << " fast");
  // BASIC's keyboard loop runs in ROM: almost all of it at double speed
  CHECK(count > slow * 3 / 2);
}
