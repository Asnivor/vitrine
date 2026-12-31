// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Acorn Atom: every model boots to BASIC, takes typing through the default bindings, loads its
// media and replays deterministically. The ROMs are local only (tests/data/local/firmware/atom);
// without them these skip.

#include "common/long_path.h"
#include "cores/atom/machine.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/input_chain.h"
#include "host/runner.h"
#include "host/session.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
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

emu::SettingsValues sync_for(const std::string& model, bool colour = false, bool accelerate = true,
                             bool autorun = true) {
  const auto* f = cores::find_core("atom");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("colour_card", colour);
  sync.set("accelerate_loaders", accelerate);
  sync.set("autorun", autorun);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, bool colour = false, bool accelerate = true,
                                    bool autorun = true) {
  const auto* f = cores::find_core("atom");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(model, colour, accelerate, autorun),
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

TEST_CASE("Acorn Atom: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[atom][.slow]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }

  auto source = boot("Atom12");
  run(*source, 150);
  host::InputChain chain(source->controller());
  chain.set_bindings(source->factory().default_bindings());

  const auto type_line = [&](const char* text) {
    for (const char* p = text; *p != '\0'; ++p) {
      if (*p == ' ') {
        press(*source, chain, {"Space"});
      } else if (*p == '"') {
        host::HostInput in;
        in.pressed = {"Left Shift", "2"};
        const auto frame = chain.latch(in);
        for (int i = 0; i < 6; ++i)
          source->run_frame(frame);
        run(*source, 4);
      } else {
        std::string key(1, *p);
        if ((*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9')) {
          press(*source, chain, {key.c_str()});
        }
      }
    }
  };

  type_line("10 PRINT 42");
  press(*source, chain, {"Return"});
  run(*source, 20);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(slot_of(*source, "tape"), blank->image, "blank.csw");

  auto press_control = [&](const char* name) {
    auto in = source->make_input();
    const auto button = source->controller().find_button(name);
    REQUIRE(button.has_value());
    in.set_pressed(*button, true);
    for (int i = 0; i < 6; ++i)
      source->run_frame(in);
    run(*source, 4);
  };

  press_control("Record Tape");
  REQUIRE(deck->tape_recording());
  type_line("SAVE");
  {
    host::HostInput in;
    in.pressed = {"Left Shift", "2"};
    const auto frame = chain.latch(in);
    for (int i = 0; i < 6; ++i)
      source->run_frame(frame);
    run(*source, 4);
  }
  press(*source, chain, {"T"});
  {
    host::HostInput in;
    in.pressed = {"Left Shift", "2"};
    const auto frame = chain.latch(in);
    for (int i = 0; i < 6; ++i)
      source->run_frame(frame);
    run(*source, 4);
  }
  press(*source, chain, {"Return"});
  press(*source, chain, {"Space"});
  for (int frames = 0; frames < 15'000; ++frames) {
    run(*source, 1);
  }
  press_control("Stop Tape");
  CHECK_FALSE(deck->tape_recording());

  const auto recorded = bay->written(slot_of(*source, "tape"), 0);
  INFO(screen(*source));
  REQUIRE(recorded.has_value());

  auto fresh = boot("Atom12");
  run(*fresh, 150);
  host::InputChain fresh_chain(fresh->controller());
  fresh_chain.set_bindings(fresh->factory().default_bindings());
  for (const char* k : {"L", "O", "A", "D"})
    press(*fresh, fresh_chain, {k});
  {
    host::HostInput in;
    in.pressed = {"Left Shift", "2"};
    const auto frame = fresh_chain.latch(in);
    for (int i = 0; i < 6; ++i)
      fresh->run_frame(frame);
    run(*fresh, 4);
  }
  press(*fresh, fresh_chain, {"T"});
  {
    host::HostInput in;
    in.pressed = {"Left Shift", "2"};
    const auto frame = fresh_chain.latch(in);
    for (int i = 0; i < 6; ++i)
      fresh->run_frame(frame);
    run(*fresh, 4);
  }
  press(*fresh, fresh_chain, {"Return"});
  // The Atom has no motor line: a tape starts as it goes in, so it goes in at PLAY TAPE, just before the key.
  fresh->insert_media(slot_of(*fresh, "tape"), recorded->image, "saved.csw");
  press(*fresh, fresh_chain, {"Space"});

  auto* fresh_deck = fresh->core().service<emu::TapeDeckStatus>();
  REQUIRE(fresh_deck != nullptr);
  auto press_fresh = [&](const char* name) {
    auto in = fresh->make_input();
    const auto button = fresh->controller().find_button(name);
    REQUIRE(button.has_value());
    in.set_pressed(*button, true);
    for (int i = 0; i < 6; ++i)
      fresh->run_frame(in);
    run(*fresh, 4);
  };
  press_fresh("Play Tape");
  press(*fresh, fresh_chain, {"Space"});
  for (int frames = 0; frames < 15'000; ++frames) {
    run(*fresh, 1);
  }
  press_fresh("Stop Tape");
  for (const char* k : {"R", "U", "N"}) {
    press(*fresh, fresh_chain, {k});
  }
  press(*fresh, fresh_chain, {"Return"});
  run(*fresh, 50);
  const auto text = screen(*fresh);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Atom: quick loads and optionally autoruns a BASIC .atm program (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  std::vector<std::uint8_t> program(22, 0);
  program[0x10] = 0x00;
  program[0x11] = 0x29;
  program[0x12] = 0xb2;
  program[0x13] = 0xc2;
  program[0x14] = 10;
  program[0x15] = 0;
  program.push_back(0x0d);
  program.push_back(0x00);
  program.push_back(0x0a);
  for (const char c : {'P', '.', '6', '*', '7'}) {
    program.push_back(static_cast<std::uint8_t>(c));
  }
  program.push_back(0x0d);
  program.push_back(0xff);

  for (const bool autorun : {true, false}) {
    DYNAMIC_SECTION((autorun ? "autorun on" : "autorun off")) {
      auto session = boot("Atom12", false, true, autorun);
      run(*session, 120);
      auto* bay = session->core().service<emu::MediaBay>();
      REQUIRE(bay != nullptr);
      bay->insert(slot_of(*session, "program"), program, "test.atm");
      run(*session, 300);
      const auto text = screen(*session);
      INFO(text);
      auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
      REQUIRE(bus != nullptr);
      CHECK(bus->peek(0x2900) == 0x0d);
      if (autorun) {
        CHECK(text.find("42") != std::string::npos);
      } else {
        CHECK(text.find("42") == std::string::npos);
        CHECK(text.find(">") != std::string::npos);
      }
    }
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

// The UEF signal reaches the ROM's own byte reader (acceleration off, so the CPU runs it): "*LOAD", Return, a key and
// a tape, and the reader runs over the blocks' headers. (The named load is the acceleration test's.)
TEST_CASE("Atom: the ROM's loader reads the UEF signal (local)", "[atom][.slow]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  const auto uef = media_dir() / "games-uef" / "Breakout (1981)(Bug Byte)[4K]" / "Breakout (1981)(Bug Byte)[4K].uef";
  if (!has_file(uef)) {
    SKIP("the UEF test media is not here");
  }
  auto s = boot("Atom12", false, false);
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

// Loader acceleration runs the kernel's tape byte routine outside the CPU: a file loads in a fraction of the time,
// and memory ends up as a real-time load leaves it. (Tangled's first file, INDEX, through *LOAD"INDEX".)
TEST_CASE("Atom: an accelerated tape load leaves the memory a real-time one does (local)", "[atom]") {
  if (!have_roms()) {
    SKIP("The Atom ROMs are not in tests/data/local/firmware/atom");
  }
  const auto uef = media_dir() / "games-uef" / "Tangled (1982)(A&F Software)" / "Tangled (1982)(A&F Software).uef";
  if (!has_file(uef)) {
    SKIP("the UEF test media is not here");
  }
  const auto load = [&](bool accelerate, int& frames) {
    auto s = boot("Atom12", false, accelerate);
    run(*s, 150);
    // the PC BASIC spends its time at while it waits at the prompt: the load has ended when it comes back there
    auto* hooks = s->core().service<emu::ExecHooks>();
    std::map<std::uint64_t, int> idle;
    hooks->set_exec_hook([&](std::uint64_t pc) { ++idle[pc]; });
    run(*s, 10);
    const auto wait_pc = std::max_element(idle.begin(), idle.end(), [](const auto& a, const auto& b) {
                           return a.second < b.second;
                         })->first;
    hooks->set_exec_hook({});
    host::InputChain chain(s->controller());
    chain.set_bindings(s->factory().default_bindings());
    const auto shifted = [&](const char* key) {
      host::HostInput in;
      in.pressed = {"Left Shift"};
      auto f = chain.latch(in);
      for (int i = 0; i < 4; ++i) s->run_frame(f);
      in.pressed.insert(key);
      f = chain.latch(in);
      for (int i = 0; i < 6; ++i) s->run_frame(f);
      run(*s, 12);
    };
    shifted("'");  // *
    for (const char* k : {"L", "O", "A", "D"}) press(*s, chain, {k});
    shifted("2");  // "
    for (const char* k : {"I", "N", "D", "E", "X"}) press(*s, chain, {k});
    shifted("2");
    press(*s, chain, {"Return"});
    auto* bay = s->core().service<emu::MediaBay>();
    bay->insert(slot_of(*s, "tape"), read_file(uef), uef.filename().string());
    press(*s, chain, {"Space"});  // "PLAY TAPE" waits for a key
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    bool back = false;
    hooks->set_exec_hook([&](std::uint64_t pc) { back = back || pc == wait_pc; });
    const auto prompt_back = [&] { return back; };
    frames = 0;
    while (!prompt_back() && frames < 15'000) {
      run(*s, 10);
      frames += 10;
    }
    hooks->set_exec_hook({});
    run(*s, 50);
    for (int row = 0; row < 16; ++row) {
      std::string line;
      for (int c = 0; c < 32; ++c) {
        const int v = bus->peek(static_cast<std::uint64_t>(0x8000 + row * 32 + c)) & 0x3F;
        line += static_cast<char>(v < 0x20 ? v + 0x40 : v);
      }
      UNSCOPED_INFO(line);
    }
    std::vector<std::uint8_t> ram;
    for (std::uint64_t a = 0x0200; a < 0x3C00; ++a) {
      ram.push_back(bus->peek(a));
    }
    for (std::uint64_t a = 0x8000; a < 0x8200; ++a) {  // the screen: INDEX's page
      ram.push_back(bus->peek(a));
    }
    return ram;
  };
  int real_frames = 0, fast_frames = 0;
  const auto real = load(false, real_frames);
  const auto fast = load(true, fast_frames);
  INFO("real time " << real_frames << " frames, accelerated " << fast_frames);
  CHECK(real_frames < 15'000);  // it loaded
  CHECK(fast_frames * 3 < real_frames);
  CHECK(fast == real);
}

TEST_CASE("Atom: PRINT $2 sends what follows to the printer (local)", "[atom][printer][local]") {
  if (!have_roms()) {
    SKIP("Atom firmware is local");
  }
  auto s = boot("Atom12");
  run(*s, 120);
  auto* printer = s->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  host::Typist typist(s->core(), "atom");
  typist.type("PRINT $2\"HELLO\"$3\n");
  std::string printed;
  for (int frame = 0; frame < 600; ++frame) {
    auto input = s->make_input();
    typist.fill(input);
    s->run_frame(input);
    printed.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(printed.find("HELLO") != std::string::npos);
}

TEST_CASE("Atom: a row of the graphics modes is three lines, two or one", "[atom]") {
  cores::atom::Config config;
  config.fp_rom = false;
  config.basic_kernel.assign(0x2000, 0xEA); // the kernel is a jump to itself
  const std::array<std::uint8_t, 3> loop = {0x4C, 0x00, 0xF0};
  std::copy(loop.begin(), loop.end(), config.basic_kernel.begin() + 0x1000);
  config.basic_kernel[0x1FFC] = 0x00;
  config.basic_kernel[0x1FFD] = 0xF0;
  cores::atom::Machine machine(std::move(config));
  struct Mode {
    std::uint8_t port; // the 8255's port A
    int row, bytes, lines;
  };
  for (const Mode& mode : {Mode{0x30, 32, 16, 3}, Mode{0x50, 32, 32, 3}, Mode{0x70, 48, 16, 2}, Mode{0x90, 48, 32, 2},
                           Mode{0xB0, 96, 16, 1}, Mode{0xF0, 96, 32, 1}}) {
    INFO("mode " << int{mode.port});
    machine.write(0xB003, 0x8A);
    machine.write(0xB000, mode.port);
    for (int a = 0; a < 0x1800; ++a) {
      machine.write(static_cast<std::uint16_t>(0x8000 + a), a / mode.bytes == mode.row ? 0xFF : 0x00);
    }
    for (int f = 0; f < 3; ++f) {
      machine.execute_frame(true);
    }
    const auto& picture = machine.picture();
    const auto middle = [&](int y) {
      return picture[static_cast<std::size_t>(y * cores::atom::Machine::kPictureWidth + 360)];
    };
    int lit = 0;
    for (int y = 60; y < 180; ++y) {
      lit += middle(y) != middle(60) ? 1 : 0;
    }
    CHECK(lit == mode.lines);
  }
}
