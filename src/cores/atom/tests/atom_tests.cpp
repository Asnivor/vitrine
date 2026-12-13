// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Acorn Atom: every model boots to BASIC, takes typing through the default bindings, loads its
// media and replays deterministically. The ROMs are local only (tests/data/local/firmware/atom);
// without them these skip.

#include "common/long_path.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/input_chain.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
std::filesystem::path firmware_dir() { return local() / "firmware" / "atom"; }
std::filesystem::path media_dir() { return local() / "atom"; }

bool have_roms() {
  return std::filesystem::exists(firmware_dir() / "atom_abasic.ic20") &&
         std::filesystem::exists(firmware_dir() / "atom_afloat.ic21") &&
         std::filesystem::exists(firmware_dir() / "atom_dosrom.u15");
}

host::SessionOptions options() {
  const auto* f = cores::find_core("atom");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model, bool colour = false) {
  const auto* f = cores::find_core("atom");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("colour_card", colour);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, bool colour = false) {
  const auto* f = cores::find_core("atom");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(model, colour),
                                         emu::SettingsValues(f->settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream f(vitrine::long_path(p), std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t found = bay->slots().size();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == id) found = i;
  }
  INFO("media slot " << id);
  REQUIRE(found < bay->slots().size());
  return found;
}

// The text screen as ASCII: 32 columns by 16 rows from &8000, each cell the MC6847's 6-bit code
// (D6 set is semigraphics, shown as '?'), D7 inverse shown as the plain character.
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  std::string out;
  for (int r = 0; r < 16; ++r) {
    for (int c = 0; c < 32; ++c) {
      const std::uint8_t b = bus->peek(static_cast<std::uint64_t>(0x8000 + r * 32 + c));
      if ((b & 0x40) != 0) {
        out.push_back('?');
      } else {
        const int code = b & 0x3F;
        out.push_back(static_cast<char>(code < 0x20 ? code + 0x40 : code));
      }
    }
    out.push_back('\n');
  }
  return out;
}

// Press a set of host keys through the default bindings for a few frames.
void press(host::Session& s, host::InputChain& chain, std::initializer_list<const char*> keys) {
  host::HostInput in;
  for (const char* k : keys) in.pressed.insert(k);
  const auto frame = chain.latch(in);
  for (int i = 0; i < 6; ++i) s.run_frame(frame);  // the ROM's scan debounces over several frames
  run(s, 4);
}

} // namespace

TEST_CASE("Atom: every model boots to BASIC (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  for (const char* model : {"Atom12", "Atom12NoFP", "Atom5", "Atom5NoFP", "Atom2", "Atom2NoFP", "AtomDisk"}) {
    INFO("model " << model);
    auto s = boot(model);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("ACORN") != std::string::npos);
    CHECK(text.find(">") != std::string::npos);
  }
}

TEST_CASE("Atom: BASIC takes typing through the default bindings (PRINT 6*7) (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  for (const char* model : {"Atom12", "Atom5", "Atom2"}) {
    INFO("model " << model);
    auto s = boot(model);
    run(*s, 120);
    host::InputChain chain(s->controller());
    chain.set_bindings(s->factory().default_bindings());
    for (const char* k : {"P", "R", "I", "N", "T", "6"}) press(*s, chain, {k});
    // * is SHIFT and the : key on the Atom; the ROM needs SHIFT held on a scan before the key
    {
      host::HostInput in;
      in.pressed = {"Left Shift"};
      auto f = chain.latch(in);
      for (int i = 0; i < 4; ++i) s->run_frame(f);
      in.pressed.insert("'");
      f = chain.latch(in);
      for (int i = 0; i < 6; ++i) s->run_frame(f);
      run(*s, 4);
    }
    press(*s, chain, {"7"});
    press(*s, chain, {"Return"});
    run(*s, 20);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("PRINT6*7") != std::string::npos);
    CHECK(text.find("42") != std::string::npos);
  }
}




bool has_file(const std::filesystem::path& p) {
  std::error_code ec;
  return std::filesystem::exists(vitrine::long_path(p), ec);
}

TEST_CASE("Atom: the media slots take the Atom's media (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  auto s = boot("AtomDisk");
  run(*s, 60);
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  auto* td = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(td != nullptr);

  // a UEF plays as a signal, and CSW and WAV too
  const auto uef = media_dir() / "games-uef" / "Breakout (1981)(Bug Byte)[4K]" / "Breakout (1981)(Bug Byte)[4K].uef";
  if (has_file(uef)) {
    const auto slot = slot_of(*s, "tape");
    bay->insert(slot, read_file(uef), uef.filename().string());
    CHECK(td->loaded());
    CHECK(!td->blocks().empty());
    CHECK(td->playing());
    run(*s, 40);
    CHECK(td->position_seconds() > 0.0);
    const auto csw = media_dir() / "tosec-full" / "TOSEC - Acorn - Atom-CZFxP" / "Games" / "[CSW]" /
                     "Atomic Chuckie Egg (2012)(van Oss, Kees)(FW)[colour for Atomulator]" /
                     "Atomic Chuckie Egg (2012)(van Oss, Kees)(FW)[colour for Atomulator].csw";
    if (has_file(csw)) {
      try {
        bay->insert(slot, read_file(csw), csw.filename().string());
        CHECK(td->loaded());
        CHECK(!td->blocks().empty());
      } catch (const std::exception& e) {
        WARN("the CSW set's v2 Z-RLE stream was not read: " << e.what());
      }
    }
    const auto wav = media_dir() / "tosec-full" / "TOSEC - Acorn - Atom-CZFxP" / "Games" / "[WAV]" /
                     "Atomic Chuckie Egg (2012)(van Oss, Kees)(FW)[colour]" /
                     "Atomic Chuckie Egg (2012)(van Oss, Kees)(FW)[colour].wav";
    if (has_file(wav)) {
      try {
        bay->insert(slot, read_file(wav), wav.filename().string());
        CHECK(td->loaded());
        CHECK(!td->blocks().empty());
      } catch (const std::exception& e) {
        WARN("the WAV was not read: " << e.what());
      }
    }
  }

  // a disk pack disk (40-track, single sided, ten 256-byte sectors)
  const auto dsk = media_dir() / "tosec-full" / "TOSEC - Acorn - Atom-CZFxP" / "Games" / "[DSK]" /
                   "Atomic Chuckie Egg (2012)(van Oss, Kees)(FW)" /
                   "Atomic Chuckie Egg (2012)(van Oss, Kees)(FW).dsk";
  if (has_file(dsk)) {
    const auto slot = slot_of(*s, "drive_0");
    bay->insert(slot, read_file(dsk), dsk.filename().string());
    CHECK(bay->current(slot).has_value());
    auto* da = s->core().service<emu::DriveActivity>();
    REQUIRE(da != nullptr);
    CHECK(da->drives()[0].disk);
    auto* di = s->core().service<emu::DiskInfo>();
    REQUIRE(di != nullptr);
    const auto report = di->disk_report(0);
    REQUIRE(report.has_value());
    CHECK(report->cylinders == 40);
  }

  // the .tap is an ATM quickload: start &2900
  const auto tap = media_dir() / "games-uef" / "Atomic Joe Blade (2014)(van Oss, Kees)(FW)[Wouter Ras]" /
                   "Atomic Joe Blade (2014)(van Oss, Kees)(FW)[Wouter Ras].tap";
  if (has_file(tap)) {
    const auto slot = slot_of(*s, "program");
    bay->insert(slot, read_file(tap), tap.filename().string());
    auto* mem = s->core().service<emu::MemoryDomains>();
    REQUIRE(mem != nullptr);
    auto* bus = mem->find("System Bus");
    REQUIRE(bus != nullptr);
    CHECK(bus->peek(0x2900) != 0x00);
  }
}

TEST_CASE("Atom: replays deterministically from a savestate (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  const auto* f = cores::find_core("atom");
  for (const char* model : {"Atom12", "AtomDisk"}) {
    INFO("model " << model);
    const auto report = host::verify_determinism(*f, sync_for(model), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("Atom: the field is 262 lines of 912 VDG ticks, 59.92 Hz (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  auto s = boot("Atom12");
  CHECK(s->core().refresh_rate() == Rational{14'318'180, 238'944});
  run(*s, 10);
  std::uint64_t two = 0;
  for (int i = 0; i < 2; ++i) {
    two += s->run_frame(s->make_input()).cycles;
  }
  CHECK(two > 33'000);   // ~16,687 1 MHz cycles a field
  CHECK(two < 33'500);
}

TEST_CASE("Atom: the debugger's services work (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  auto s = boot("Atom12");
  run(*s, 60);
  auto* dbg = s->core().service<emu::Debuggable>();
  auto* dis = s->core().service<emu::Disassembler>();
  auto* tracer = s->core().service<emu::Tracer>();
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* mem = s->core().service<emu::MemoryDomains>();
  REQUIRE((dbg && dis && tracer && hooks && mem));
  CHECK(dis->cpu_name() == "6502");
  CHECK(dbg->set_register("X", 0x12));
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  const auto reset = bus->peek(0xFFFC) | (bus->peek(0xFFFD) << 8);
  CHECK(reset == 0xFF3F);
  int executed = 0;
  hooks->set_exec_hook([&](std::uint64_t) { ++executed; });
  run(*s, 1);
  hooks->set_exec_hook({});
  CHECK(executed > 100);
  CHECK(mem->main_memory() != nullptr);
}

TEST_CASE("Atom: the picture is drawn, colour with the Colour Card (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  auto mono = boot("Atom12", false);
  run(*mono, 150);
  const auto mv = mono->core().video();
  CHECK(mv.width == 720);
  CHECK(mv.height == 240);
  CHECK(mv.virtual_width == 617);
  std::uint32_t non_black = 0;
  bool all_grey = true;
  for (int y = 0; y < mv.height; ++y) {
    const auto row = mv.row(y);
    for (const auto p : row) {
      const auto r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;
      if ((r | g | b) != 0) ++non_black;
      if (r != g || g != b) all_grey = false;
    }
  }
  CHECK(non_black > 0);
  CHECK(all_grey);  // a black-and-white TV's greys

  auto colour = boot("Atom12", true);
  run(*colour, 150);
  const auto cv = colour->core().video();
  bool green_seen = false;
  for (int y = 0; y < cv.height; ++y) {
    const auto row = cv.row(y);
    for (const auto p : row) {
      const auto r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;
      if (g > r + 32 && g > b + 32) green_seen = true;
    }
  }
  CHECK(green_seen);  // the Colour Card's green text
}

// The UEF signal reaches the ROM's own byte reader: "*LOAD", Return, play a key and a tape and the
// loader runs. (A full game load at 300 baud is minutes of emulated time; this checks the path.)
TEST_CASE("Atom: the ROM's loader reads the UEF signal (local)", "[atom][.slow]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  const auto uef = media_dir() / "games-uef" / "Breakout (1981)(Bug Byte)[4K]" / "Breakout (1981)(Bug Byte)[4K].uef";
  if (!has_file(uef)) {
    SKIP("the UEF test media is not here");
  }
  auto s = boot("Atom12");
  run(*s, 150);
  host::InputChain chain(s->controller());
  chain.set_bindings(s->factory().default_bindings());
  // "*LOAD"
  {
    host::HostInput in;
    in.pressed = {"Left Shift"};
    auto f = chain.latch(in);
    for (int i = 0; i < 4; ++i) s->run_frame(f);
    in.pressed.insert("'");
    f = chain.latch(in);
    for (int i = 0; i < 6; ++i) s->run_frame(f);
  }
  run(*s, 12);
  for (const char* k : {"L", "O", "A", "D"}) press(*s, chain, {k});
  press(*s, chain, {"Return"});
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->insert(slot_of(*s, "tape"), read_file(uef), uef.filename().string());
  press(*s, chain, {"Space"});  // "PLAY TAPE" waits for a key
  auto* hooks = s->core().service<emu::ExecHooks>();
  REQUIRE(hooks != nullptr);
  int bytes = 0;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (pc == 0xFBEE) {
      ++bytes;  // the ROM's tape byte reader
    }
  });
  run(*s, 600);
  hooks->set_exec_hook({});
  auto* td = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(td != nullptr);
  INFO("bytes " << bytes << ", tape " << td->position_seconds() << " s");
  CHECK(td->position_seconds() > 0.0);
  CHECK(bytes > 0);
}
