// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/debug/debugger.h"
#include "host/debug/ram_search.h"
#include "host/debug/ram_watch.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> spectrum48() {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

emu::MemoryDomain& bus(host::Session& s) {
  auto* d = s.core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(d != nullptr);
  return *d;
}

std::uint64_t reg(host::Session& s, std::string_view name) {
  std::optional<std::uint64_t> value;
  for (const auto& r : s.core().service<emu::Debuggable>()->registers()) {
    if (r.name == name) {
      value = r.value;
    }
  }
  REQUIRE(value.has_value());
  return *value;
}

// 8000 DI; LD A,0; loop: INC A; LD (9000),A; CALL 8010; JR loop.  8010 NOP; RET
void load_program(host::Session& s) {
  const auto idle = s.make_input();
  for (int i = 0; i < 60; ++i) {
    s.run_frame(idle); // past the ROM's start-up
  }
  const std::vector<std::uint8_t> code = {0xF3, 0x3E, 0x00, 0x3C, 0x32, 0x00, 0x90, 0xCD, 0x10, 0x80, 0x18, 0xF7};
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus(s).poke(0x8000 + i, code[i]);
  }
  bus(s).poke(0x8010, 0x00);
  bus(s).poke(0x8011, 0xC9);
  auto* dbg = s.core().service<emu::Debuggable>();
  REQUIRE(dbg->set_register("SP", 0xA000));
  REQUIRE(dbg->set_register("PC", 0x8000));
}

// Runs frames until the debugger stops (at most `limit`).
bool run_until_stopped(host::Session& s, host::Debugger& d, int limit = 5) {
  const auto idle = s.make_input();
  for (int i = 0; i < limit && !d.stopped(); ++i) {
    s.run_frame(idle);
  }
  return d.stopped();
}

} // namespace

TEST_CASE("Debugger: classify_flow reads calls and returns on every CPU", "[debugger]") {
  using host::FlowKind;
  CHECK(host::classify_flow("CALL 8010h") == FlowKind::Call);
  CHECK(host::classify_flow("call nz,1234") == FlowKind::Call);
  CHECK(host::classify_flow("RST 38h") == FlowKind::Call);
  CHECK(host::classify_flow("JSR $FFEE") == FlowKind::Call);
  CHECK(host::classify_flow("LBSR $1234") == FlowKind::Call);
  CHECK(host::classify_flow("RET") == FlowKind::Return);
  CHECK(host::classify_flow("RET Z") == FlowKind::Return);
  CHECK(host::classify_flow("RETI") == FlowKind::Return);
  CHECK(host::classify_flow("RTS") == FlowKind::Return);
  CHECK(host::classify_flow("RTI") == FlowKind::Return);
  CHECK(host::classify_flow("PULS A,B,PC") == FlowKind::Return);
  CHECK(host::classify_flow("PULS A,B") == FlowKind::Other);
  CHECK(host::classify_flow("JP 1234") == FlowKind::Other);
  CHECK(host::classify_flow("LD A,(HL)") == FlowKind::Other);
}

TEST_CASE("Debugger: a breakpoint stops mid-frame, and stepping into, over and out works", "[debugger]") {
  auto s = spectrum48();
  load_program(*s);
  host::Debugger d(*s);
  REQUIRE(d.available());
  d.toggle_breakpoint(0x8010);
  REQUIRE(run_until_stopped(*s, d));
  CHECK(d.mid_frame());
  CHECK(reg(*s, "PC") == 0x8010);
  CHECK(d.stop_reason() == "Breakpoint at 8010");
  const auto first = *d.position();

  // into: NOP, then RET back to the JR
  REQUIRE(d.step_into() == host::Debugger::Next::Stopped);
  CHECK(reg(*s, "PC") == 0x8011);
  CHECK(d.position()->instruction == first.instruction + 1);
  REQUIRE(d.step_into() == host::Debugger::Next::Stopped);
  CHECK(reg(*s, "PC") == 0x800A);

  // run to the CALL, then over it
  REQUIRE(d.run_to(0x8007) == host::Debugger::Next::Stopped);
  CHECK(reg(*s, "PC") == 0x8007);
  d.toggle_breakpoint(0x8010); // (cleared, or stepping over would stop inside)
  REQUIRE(!d.has_breakpoint(0x8010));
  REQUIRE(d.step_over() == host::Debugger::Next::Stopped);
  CHECK(reg(*s, "PC") == 0x800A);

  // into the routine, then out of it
  REQUIRE(d.run_to(0x8010) == host::Debugger::Next::Stopped);
  REQUIRE(d.step_out() == host::Debugger::Next::Stopped);
  CHECK(reg(*s, "PC") == 0x800A);
  CHECK(d.stop_reason() == "Step out");
}

TEST_CASE("Debugger: a change watchpoint stops after the instruction that wrote", "[debugger]") {
  auto s = spectrum48();
  load_program(*s);
  host::Debugger d(*s);
  d.add_breakpoint({host::Breakpoint::Kind::Change, 0x9000, "System Bus", true});
  REQUIRE(run_until_stopped(*s, d));
  CHECK(reg(*s, "PC") == 0x8007); // after LD (9000),A
  const auto a = reg(*s, "A");
  CHECK(bus(*s).peek(0x9000) == a);
  // and again on the next write
  REQUIRE(d.resume() == host::Debugger::Next::Stopped);
  CHECK(reg(*s, "PC") == 0x8007);
  CHECK(bus(*s).peek(0x9000) == ((a + 1) & 0xFF));
}

TEST_CASE("Debugger: Read and Write watchpoints stop after the instruction that touched the address", "[debugger]") {
  auto s = spectrum48();
  load_program(*s);
  host::Debugger d(*s);
  REQUIRE(d.supports_access_watch());
  d.add_breakpoint({host::Breakpoint::Kind::Write, 0x9000, {}, true});
  REQUIRE(run_until_stopped(*s, d));
  CHECK(reg(*s, "PC") == 0x8007); // after LD (9000),A
  CHECK(d.stop_reason() == "Write 9000");
  d.clear_breakpoints();
  // the RET reads its return address from 9FFE (SP was A000; the CALL pushed it)
  d.add_breakpoint({host::Breakpoint::Kind::Read, 0x9FFE, {}, true});
  REQUIRE(d.resume() == host::Debugger::Next::Stopped);
  CHECK(reg(*s, "PC") == 0x800A); // after the RET
  CHECK(d.stop_reason() == "Read 9FFE");
}

TEST_CASE("Debugger: stopping and resuming leaves the machine exactly as an undisturbed run", "[debugger]") {
  auto plain = spectrum48();
  load_program(*plain);
  auto debugged = spectrum48();
  load_program(*debugged);
  const auto idle = plain->make_input();
  {
    host::Debugger d(*debugged);
    d.toggle_breakpoint(0x8010);
    int stops = 0;
    for (int frame = 0; frame < 10; ++frame) {
      plain->run_frame(idle);
      debugged->run_frame(idle);
      // step about a bit at each stop, then carry on
      while (d.stopped() && stops < 40) {
        ++stops;
        if (stops % 3 == 0) {
          (void)d.step_into();
        }
        if (d.resume() == host::Debugger::Next::Run) {
          break;
        }
      }
    }
    CHECK(stops >= 10);
    d.clear_breakpoints();
  } // the debugger settles the core as it goes
  CHECK(debugged->save_state() == plain->save_state());
}

TEST_CASE("Debugger: an edit while stopped mid-frame takes effect there, and in the rest of the frame", "[debugger]") {
  auto reference = spectrum48();
  load_program(*reference);
  auto s = spectrum48();
  load_program(*s);
  host::Debugger d(*s);
  d.toggle_breakpoint(0x8004); // before LD (9000),A
  REQUIRE(run_until_stopped(*s, d));
  const auto a_before = reg(*s, "A");
  REQUIRE(d.set_register("A", 0x77));
  CHECK(reg(*s, "A") == 0x77);
  REQUIRE(d.step_into() == host::Debugger::Next::Stopped); // the replay makes the edit again at the same place
  CHECK(bus(*s).peek(0x9000) == 0x77);
  d.clear_breakpoints();
  REQUIRE(d.resume() == host::Debugger::Next::Run);
  CHECK(!d.stopped());
  // The frame ran to its end from the edited A: the counter is the undisturbed run's, moved on by the edit.
  const auto idle = reference->make_input();
  while (reference->core().counters().frame < s->core().counters().frame) {
    reference->run_frame(idle);
  }
  const auto expected = (bus(*reference).peek(0x9000) + 0x77 - a_before) & 0xFF;
  CHECK(bus(*s).peek(0x9000) == expected);
}

TEST_CASE("Debugger: step into from a paused frame boundary stops in the next frame", "[debugger]") {
  auto s = spectrum48();
  load_program(*s);
  host::Debugger d(*s);
  REQUIRE(d.step_into() == host::Debugger::Next::Run);
  REQUIRE(run_until_stopped(*s, d, 1));
  CHECK(d.position()->instruction == 1); // the instruction at the PC ran
  CHECK(reg(*s, "PC") == 0x8001);
  // a state saved while stopped is the frame's end
  const auto state = s->save_state();
  CHECK(!d.stopped());
  CHECK(!d.mid_frame());
  s->load_state(state);
}

TEST_CASE("RAM Watch: values, previous values, change counts and freezing", "[debugger][ramwatch]") {
  auto s = spectrum48();
  load_program(*s);
  auto* domains = s->core().service<emu::MemoryDomains>();
  host::RamWatch w;
  w.add({host::Watch::Size::Byte, host::Watch::Display::Unsigned, false, "System Bus", 0x9000, "counter"});
  w.add({host::Watch::Size::Word, host::Watch::Display::Hex, false, "System Bus", 0x8000, "code"});
  w.update(domains);
  CHECK(w.watches()[1].value == 0x3EF3);
  CHECK(w.watches()[1].valid);
  const auto idle = s->make_input();
  s->run_frame(idle);
  w.update(domains);
  CHECK(w.watches()[0].changes == 1);
  CHECK(w.watches()[0].value == bus(*s).peek(0x9000));
  CHECK(w.watches()[1].changes == 0);

  REQUIRE(w.write(domains, 1, 0x1234));
  CHECK(bus(*s).peek(0x8000) == 0x34);
  CHECK(bus(*s).peek(0x8001) == 0x12);
  w.watches()[1].big_endian = true;
  w.update(domains);
  CHECK(w.watches()[1].value == 0x3412);

  w.watches()[0].frozen = true;
  w.watches()[0].freeze_value = 5;
  w.apply_freezes(domains);
  CHECK(bus(*s).peek(0x9000) == 5);
}

TEST_CASE("RAM Watch: values format and parse in every notation", "[ramwatch]") {
  host::Watch b{host::Watch::Size::Byte, host::Watch::Display::Signed};
  CHECK(host::format_watch_value(b, 0xFF) == "-1");
  CHECK(host::parse_watch_value(b, "-1") == 0xFFu);
  CHECK(!host::parse_watch_value(b, "200"));
  b.display = host::Watch::Display::Binary;
  CHECK(host::format_watch_value(b, 0xA5) == "1010 0101");
  CHECK(host::parse_watch_value(b, "1010 0101") == 0xA5u);
  host::Watch w{host::Watch::Size::Word, host::Watch::Display::Hex};
  CHECK(host::format_watch_value(w, 0xBEEF) == "BEEF");
  CHECK(host::parse_watch_value(w, "$beef") == 0xBEEFu);
  w.display = host::Watch::Display::Fixed12_4;
  CHECK(host::format_watch_value(w, 0x0018) == "1.5");
  CHECK(host::parse_watch_value(w, "1.5") == 0x18u);
  host::Watch f{host::Watch::Size::DWord, host::Watch::Display::Float};
  CHECK(host::format_watch_value(f, 0x3FC00000) == "1.5");
  CHECK(host::parse_watch_value(f, "1.5") == 0x3FC00000u);
}

TEST_CASE("RAM Watch: BizHawk's .wch files round-trip", "[ramwatch]") {
  host::RamWatch w;
  w.add({host::Watch::Size::Byte, host::Watch::Display::Unsigned, false, "Main RAM", 0x1A, "lives"});
  w.add({host::Watch::Size::Separator});
  w.add({host::Watch::Size::Word, host::Watch::Display::Hex, true, "System Bus", 0x5C78, "FRAMES"});
  const auto text = w.to_wch("ZXSpectrum");
  CHECK(text.starts_with("SystemID ZXSpectrum\n001A\tb\tu\t0\tMain RAM\tlives\n"));
  host::RamWatch back;
  REQUIRE(back.from_wch(text) == 3);
  REQUIRE(back.watches().size() == 3);
  CHECK(back.watches()[0].address == 0x1A);
  CHECK(back.watches()[0].notes == "lives");
  CHECK(back.watches()[1].is_separator());
  CHECK(back.watches()[2].big_endian);
  CHECK(back.watches()[2].domain == "System Bus");
  CHECK(back.watches()[2].display == host::Watch::Display::Hex);
  // a BizHawk file written on Windows, with CRLF and an unknown line
  REQUIRE(back.from_wch("SystemID NES\r\n0300\tw\ts\t0\tRAM\tx speed\r\ngarbage\r\n", true) == 1);
  CHECK(back.watches().back().size == host::Watch::Size::Word);
  CHECK(back.watches().back().display == host::Watch::Display::Signed);
}

// Every core with a CPU: break in, step, step over and out, resume; the machine must end exactly as a run the
// debugger never touched. (Cores whose required firmware isn't here are skipped: the local ROMs.)
TEST_CASE("Debugger: works on every core, and leaves each exactly as an undisturbed run", "[debugger][allcores]") {
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  for (const auto* f : cores::all_cores()) {
    DYNAMIC_SECTION(f->info().id) {
      host::SessionOptions o;
      o.firmware = fw.provider(f->firmware());
      if (f->info().id == "psx") {
        std::ifstream file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/psx/psx.bin", std::ios::binary);
        const std::vector<std::uint8_t> bios{std::istreambuf_iterator<char>(file), {}};
        REQUIRE(bios.size() == 524288);
        o.firmware = [bios](std::string_view) { return bios; };
      }
      auto make = [&] {
        return std::make_unique<host::Session>(*f, emu::SettingsValues(f->sync_schema()),
                                               emu::SettingsValues(f->settings_schema()), o);
      };
      std::unique_ptr<host::Session> plain;
      try {
        plain = make();
      } catch (const std::exception& e) {
        WARN(f->info().id << " skipped: " << e.what());
        continue;
      }
      auto debugged = make();
      if (f->info().id == "pcengine") {
        // INC A, BRA back. A populated reset vector keeps both sessions on the HuCard.
        std::vector<std::uint8_t> card(8192);
        card[0] = 0x1a;
        card[1] = 0x80;
        card[2] = 0xfd;
        card[8191] = 0xe0;
        plain->insert_media(0, card, "step.pce");
        debugged->insert_media(0, card, "step.pce");
      }
      if (debugged->core().service<emu::ExecHooks>() == nullptr) {
        continue; // (testcore: no CPU)
      }
      // consoles without a cartridge read nothing but FF, which stops an Atari 2600's processor and has the others call
      // without end; and a Microvision and a Select-A-Game have their processors in the cartridge
      static const std::map<std::string, const char*> kCartridges = {{"atari2600", "atari2600/banks.bin"},
                                                                     {"atari7800", "atari7800/atari7800.bin"},
                                                                     {"ctvboy", "ctvboy/ctvboy.bin"},
                                                                     {"megaduck", "megaduck/megaduck.bin"},
                                                                     {"microvision", "microvision/tms1100.bin"},
                                                                     {"myvision", "myvision/myvision.bin"},
                                                                     {"neogeo", "neogeo/cartridge.neo"},
                                                                     {"cpschanger", "cpschanger/music.cps"},
                                                                     {"vboy", "vboy/vboy.vb"},
                                                                     {"wonderswan", "wonderswan/wonderswan.ws"},
                                                                     {"nes", "nes/nes.bin"},
                                                                     {"snes", "snes/snes.bin"},
                                                                     {"megadrive", "megadrive/megadrive.bin"},
                                                                     {"pico", "pico/pico.bin"},
                                                                     {"jaguar", "jaguar/cartridge.j64"},
                                                                     {"n64", "n64/n64.z64"},
                                                                     {"lk3000", "lk3000/words.bin"},
                                                                     {"cassvisn", "cassvisn/cassvisn.bin"},
                                                                     {"gameboy", "gameboy/gameboy.bin"},
                                                                     {"atarilynx", "atarilynx/atarilynx.o"},
                                                                     {"pv1000", "pv1000/pv1000.bin"},
                                                                     {"selectagame", "selectagame/hd38800.bin"},
                                                                     {"sms", "sms/sms.bin"}};
      const auto found = kCartridges.find(f->info().id);
      const char* cartridge = found != kCartridges.end() ? found->second : nullptr;
      if (cartridge != nullptr) {
        std::ifstream file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms" / cartridge, std::ios::binary);
        const std::vector<std::uint8_t> image{std::istreambuf_iterator<char>(file), {}};
        plain->insert_media(0, image, "banks.bin", "banks.bin");
        debugged->insert_media(0, image, "banks.bin", "banks.bin");
      }
      const auto idle = plain->make_input();
      // a Kaypro without a disk soon halts its processor, until the controller has a sector for it, and an FM-11
      // until a key, and an Octopus's memory test has string instructions that take four frames each: stop them before
      // that; a Neo6502's processor waits for some seconds while its firmware looks for a USB stick
      const auto core = f->info().id;
      const int settling = core == "kaypro" || core == "fm11" || core == "octopus" ? 2 : core == "neo6502" ? 300 : 30;
      for (int i = 0; i < settling; ++i) {
        plain->run_frame(idle);
        debugged->run_frame(idle);
      }
      {
        host::Debugger d(*debugged);
        REQUIRE(d.available());
        d.stop_at_next_instruction();
        // the next frame, but for a NewBrain, which holds its processor in reset for two seconds, and an FP-1100, whose
        // processor is halted for some frames while the second one starts; an Altair's RUN switch comes after a second,
        // and a SWTPC and an Altair 680 wait as long for their terminal to be ready
        const auto id = f->info().id;
        const bool waits = id == "altair" || id == "swtpc" || id == "altair680" || id == "horizon" || id == "cromemco";
        const int frames = id == "newbrain" ? 150 : waits ? 60 : id == "fp1100" ? 10 : 1;
        for (int frame = 0; frame < frames && !d.stopped(); ++frame) {
          plain->run_frame(idle);
          debugged->run_frame(idle);
        }
        REQUIRE(d.stopped());
        CHECK(d.position()->instruction == 0);
        for (int i = 0; i < 20; ++i) {
          REQUIRE(d.step_into() == host::Debugger::Next::Stopped);
          CHECK(d.position()->instruction == static_cast<std::uint64_t>(i + 1));
        }
        // a Super Vision 8000 without a cartridge reads nothing but calls, which never return
        if (id != "sv8000") {
          (void)d.step_over();
          (void)d.step_over();
          CHECK(d.stopped());
        }
        // out of whatever routine this is: found in this frame or a later one
        for (int frame = 0; frame < 3 && d.step_out() == host::Debugger::Next::Run; ++frame) {
          plain->run_frame(idle);
          debugged->run_frame(idle);
          if (d.stopped()) {
            break;
          }
        }
        REQUIRE(d.resume() == host::Debugger::Next::Run); // no breakpoints: carry on
      }
      for (int i = 0; i < 5; ++i) {
        plain->run_frame(idle);
        debugged->run_frame(idle);
      }
      CHECK(debugged->core().counters().frame == plain->core().counters().frame);
      CHECK(debugged->save_state() == plain->save_state());
    }
  }
}

TEST_CASE("RAM Search: narrows a domain down to the address that holds a value", "[ramwatch][ramsearch]") {
  auto s = spectrum48();
  load_program(*s);
  auto* domains = s->core().service<emu::MemoryDomains>();
  host::RamSearch search;
  REQUIRE(search.start(domains, "System Bus", host::Watch::Size::Byte, host::Watch::Display::Unsigned, false, false));
  CHECK(search.candidates().size() == 0x10000);
  const auto idle = s->make_input();
  // the counter at 9000 changes every frame; most of memory doesn't
  for (int round = 0; round < 3; ++round) {
    s->run_frame(idle);
    search.update(domains);
    search.search(host::RamSearch::Compare::Previous, host::RamSearch::Op::NotEqual);
  }
  const auto& left = search.candidates();
  CHECK(left.size() < 200);
  CHECK(std::ranges::any_of(left, [](const auto& c) { return c.address == 0x9000; }));
  // then by its value
  const auto value = bus(*s).peek(0x9000);
  search.search(host::RamSearch::Compare::Value, host::RamSearch::Op::Equal, value);
  CHECK(std::ranges::any_of(search.candidates(), [](const auto& c) { return c.address == 0x9000; }));
  const auto narrowed = search.candidates().size();
  REQUIRE(search.undo());
  CHECK(search.candidates().size() >= narrowed);
  // a candidate becomes a watch
  const auto w = search.watch(search.candidates().front());
  CHECK(w.domain == "System Bus");
  CHECK(w.size == host::Watch::Size::Byte);
  // words, aligned: half as many
  REQUIRE(search.start(domains, "System Bus", host::Watch::Size::Word, host::Watch::Display::Hex, false, true));
  CHECK(search.candidates().size() == 0x8000);
}
