// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Atari 8-bit core: every model boots to BASIC's READY (Atari's ROMs are local only: tests/data/local/firmware/
// atari800; AltirraOS and Altirra BASIC are shipped), replays deterministically, and loads real software from each
// medium (local only: tests/data/local/atari800).

#include "cores/atari800/tape.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local_firmware() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "atari800";
}
std::filesystem::path local_media() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "atari800";
}

host::SessionOptions options() {
  const auto* f = cores::find_core("atari800");
  static host::FirmwareManager fw(local_firmware(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model, const std::string& os = "Auto",
                             const std::string& basic_rom = "Auto") {
  const auto* f = cores::find_core("atari800");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("os", os);
  sync.set("basic_rom", basic_rom);
  return sync;
}

std::unique_ptr<host::Session> boot(const emu::SettingsValues& sync) {
  const auto* f = cores::find_core("atari800");
  REQUIRE(f != nullptr);
  emu::SettingsValues settings(f->settings_schema());
  return std::make_unique<host::Session>(*f, sync, settings, options());
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

std::uint8_t peek(host::Session& s, std::uint16_t a) {
  return s.core().service<emu::MemoryDomains>()->find("System Bus")->peek(a);
}

// The text screen (SAVMSC, 24 rows of 40) as ASCII, from the internal character codes.
std::string screen(host::Session& s) {
  const auto base = static_cast<std::uint16_t>(peek(s, 0x58) | (peek(s, 0x59) << 8));
  std::string out;
  for (int r = 0; r < 24; ++r) {
    for (int c = 0; c < 40; ++c) {
      const int v = peek(s, static_cast<std::uint16_t>(base + r * 40 + c)) & 0x7F;
      out += v < 0x40 ? static_cast<char>(v + 0x20) : v < 0x60 ? static_cast<char>(v - 0x40) : static_cast<char>(v);
    }
    out += '\n';
  }
  return out;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

bool have_atari_roms() { return std::filesystem::exists(local_firmware() / "atarixl-rev2.rom"); }

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 3) {
  auto in = s.make_input();
  for (const auto& name : names) {
    in.set_pressed(*s.controller().find_button(name), true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Return"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '*') {
      press(s, {"Key *"});
    } else if (c == '.') {
      press(s, {"Key ."});
    } else if (c == ',') {
      press(s, {"Key ,"});
    } else if (c == '/') {
      press(s, {"Key /"});
    } else if (c == ';') {
      press(s, {"Key ;"});
    } else if (c == '-') {
      press(s, {"Key -"});
    } else if (c == '=') {
      press(s, {"Key ="});
    } else if (c >= 'a' && c <= 'z') {
      press(s, {std::string("Key ") + static_cast<char>(c - 'a' + 'A')});
    } else {
      press(s, {std::string("Key ") + c});
    }
  }
}

} // namespace

TEST_CASE("Atari800: boots to READY on AltirraOS and Altirra BASIC (shipped)", "[atari800]") {
  for (const char* model : {"800XL", "800", "130XE"}) {
    auto s = boot(sync_for(model, "Altirra", "Altirra"));
    run(*s, 240);
    const auto text = screen(*s);
    INFO(model << "\n" << text);
    CHECK(text.find("Altirra 8K BASIC") != std::string::npos);
    CHECK(text.find("Ready") != std::string::npos);
  }
}

TEST_CASE("Atari800: every model boots its own OS to READY (local)", "[atari800][local]") {
  if (!have_atari_roms()) {
    SKIP("Atari's ROMs are local only");
  }
  for (const char* model : {"400", "800", "600XL", "800XL", "65XE", "130XE", "800XE", "XEGS"}) {
    auto s = boot(sync_for(model));
    run(*s, 300);
    const auto text = screen(*s);
    INFO(model << "\n" << text);
    CHECK(text.find("READY") != std::string::npos);
  }
  // the 1200XL has no BASIC: its logo screen, with the display list running from the OS
  auto s = boot(sync_for("1200XL"));
  run(*s, 300);
  CHECK(peek(*s, 0x230) != 0);
}

TEST_CASE("Atari800: frame rates and the picture's size", "[atari800]") {
  auto ntsc = boot(sync_for("800XL", "Altirra", "Altirra"));
  const auto r = ntsc->core().refresh_rate();
  CHECK(r.num * 2 * 114 * 262 == 3579545 * r.den);
  auto pal = boot(sync_for("800XE", "Altirra", "Altirra"));
  const auto p = pal->core().refresh_rate();
  CHECK(p.num * 10 * 114 * 312 == 17734475 * p.den);
  const auto v = pal->core().video();
  CHECK(v.width == 376);
  CHECK(v.height == 240);
}

TEST_CASE("Atari800: replays deterministically from a savestate", "[atari800]") {
  const auto* f = cores::find_core("atari800");
  for (const char* model : {"800XL", "800", "130XE"}) {
    const auto report = host::verify_determinism(*f, sync_for(model, "Altirra", "Altirra"), 200, 1, options());
    INFO(model << ": " << report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("Atari800: the 6502's trace, registers and exec hook", "[atari800]") {
  auto s = boot(sync_for("800XL", "Altirra", "Altirra"));
  auto* tracer = s->core().service<emu::Tracer>();
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* debug = s->core().service<emu::Debuggable>();
  auto* dis = s->core().service<emu::Disassembler>();
  REQUIRE(tracer != nullptr);
  REQUIRE(hooks != nullptr);
  REQUIRE(debug != nullptr);
  REQUIRE(dis != nullptr);
  int lines = 0, executed = 0, interrupts = 0;
  tracer->set_trace_sink([&](const emu::TraceLine& l) {
    if (l.registers.empty()) {
      ++interrupts;
    } else {
      ++lines;
    }
  });
  run(*s, 120);  // (past the OS's start: the vertical blank NMIs on)
  lines = interrupts = 0;
  hooks->set_exec_hook([&](std::uint64_t) { ++executed; });
  run(*s, 3);
  tracer->set_trace_sink({});
  hooks->set_exec_hook({});
  CHECK(lines > 5'000);
  CHECK(executed == lines);
  CHECK(interrupts >= 2);  // the vertical blank NMIs
  CHECK(dis->cpu_name() == "6502");
  auto* domains = s->core().service<emu::MemoryDomains>();
  CHECK(domains->find("Main RAM") != nullptr);
  CHECK(domains->find("System Bus") != nullptr);
  CHECK(domains->find("OS ROM") != nullptr);
  // the trace changes nothing
  auto a = boot(sync_for("800XL", "Altirra", "Altirra"));
  auto b = boot(sync_for("800XL", "Altirra", "Altirra"));
  a->core().service<emu::Tracer>()->set_trace_sink([](const emu::TraceLine&) {});
  run(*a, 20);
  run(*b, 20);
  CHECK(a->save_state() == b->save_state());
}

TEST_CASE("Atari800: a disk, a copy-protected disk, a program and a cartridge (local)", "[atari800][local]") {
  if (!have_atari_roms() || !std::filesystem::exists(local_media())) {
    SKIP("Atari's ROMs and the test media are local only");
  }
  struct Case {
    const char* file;
    std::size_t slot;  // the media slots: disk 0, tape 1, cartridge 2, program 3
    int frames;
  };
  for (const Case& c : {Case{"Jumpman (1983)(Epyx)(US).atr", 0, 900}, Case{"Bruce Lee (1984)(Datasoft)(US).atx", 0, 1500},
                        Case{"Boulder Dash (1984)(First Star Software)(US).xex", 3, 1800}}) {
    const auto path = local_media() / c.file;
    if (!std::filesystem::exists(path)) {
      continue;
    }
    auto s = boot(sync_for("800XL"));
    s->insert_media(c.slot, read_file(path), c.file);
    run(*s, c.frames);
    INFO(c.file);
    // the drive read the program (the boot sectors and on), and the OS didn't give up
    CHECK(s->core().service<emu::DriveActivity>()->drives().front().steps > 0);
    CHECK(screen(*s).find("BOOT ERROR") == std::string::npos);
  }
  const auto cart = local_media() / "Pac-Man (1982)(Atari)[!][CXL4022].bin";
  if (std::filesystem::exists(cart)) {
    auto s = boot(sync_for("800XL"));
    s->insert_media(2, read_file(cart), cart.filename().string());
    run(*s, 200);
    // the cartridge took over: the CPU in its ROM or its display list, not BASIC's READY
    CHECK(screen(*s).find("READY") == std::string::npos);
    CHECK(s->core().service<emu::CartridgeInfo>()->cartridge_report().has_value());
  }
}

TEST_CASE("Atari800: a program file becomes a disk that boots it", "[atari800]") {
  // a tiny program: one segment at $2000 (LDA #$34; STA $02C8 (COLOR4); JMP $2005) and RUNAD
  const std::vector<std::uint8_t> xex = {0xFF, 0xFF, 0x00, 0x20, 0x07, 0x20, 0xA9, 0x34, 0x8D, 0xC8, 0x02,
                                         0x4C, 0x05, 0x20, 0xE0, 0x02, 0xE1, 0x02, 0x00, 0x20};
  auto s = boot(sync_for("800XL", "Altirra", "Altirra"));
  s->insert_media(3, xex, "test.xex");
  run(*s, 600);
  CHECK(peek(*s, 0x2C8) == 0x34);
  CHECK(peek(*s, 0x2000) == 0xA9);
}

// An 800XL for the tape tests, with autostart off: a tape put in is CSAVEd to or CLOADed from, not booted.
namespace {
emu::SettingsValues tape_sync() {
  auto sync = sync_for("800XL");
  sync.set("autostart", false);
  return sync;
}
} // namespace

TEST_CASE("Atari800: BASIC CSAVE recordings reload as CLOAD programs (local)", "[atari800][atari800-tape][local]") {
  if (!have_atari_roms()) {
    SKIP("Atari's ROMs are local only");
  }

  auto source = boot(tape_sync());
  run(*source, 300);
  type(*source, "10 PRINT 6*7\n");
  run(*source, 20);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.cas");

  press(*source, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type(*source, "CSAVE");
  press(*source, {"Key Return"});
  run(*source, 60);
  press(*source, {"Key Return"});
  run(*source, 3000); // (the OS's leader is about 20 s, then the records)
  press(*source, {"Stop Tape"});
  CHECK_FALSE(deck->tape_recording());

  const auto saved = bay->written(deck->media_slot(), 0);
  INFO(screen(*source));
  REQUIRE(saved.has_value());
  CHECK(saved->extension == "cas");
  CHECK(cores::atari800::is_cas(saved->image));
  std::vector<devices::TapeBlock> blocks;
  CHECK_NOTHROW(blocks = cores::atari800::tape_blocks(saved->image, "recorded.cas", 1789773));
  CHECK_FALSE(blocks.empty());

  auto target = boot(tape_sync());
  run(*target, 300);
  target->insert_media(deck->media_slot(), saved->image, "recorded.cas");
  type(*target, "CLOAD");
  press(*target, {"Key Return"});
  press(*target, {"Play Tape"});
  run(*target, 60);
  press(*target, {"Key Return"}); // (the key for the OS's beep, as on the CSAVE side)
  run(*target, 3000);
  INFO("AFTER CLOAD\n" << screen(*target));
  CHECK(screen(*target).find("READY") != std::string::npos);
  type(*target, "RUN\n");
  run(*target, 30);
  CHECK(screen(*target).find("42") != std::string::npos);
}

TEST_CASE("Atari800: a halfway CSAVE savestate preserves the recording", "[atari800][atari800-tape][local]") {
  if (!have_atari_roms()) {
    SKIP("Atari's ROMs are local only");
  }

  auto source = boot(tape_sync());
  run(*source, 300);
  type(*source, "10 PRINT 6*7\n");
  run(*source, 20);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.cas");
  press(*source, {"Record Tape"});
  type(*source, "CSAVE");
  press(*source, {"Key Return"});
  run(*source, 60);
  press(*source, {"Key Return"});
  run(*source, 300);

  const auto state = source->save_state();
  auto reloaded = boot(tape_sync());
  reloaded->insert_media(deck->media_slot(), blank->image, "blank.cas");
  reloaded->load_state(state);

  run(*source, 2700);
  press(*source, {"Stop Tape"});
  run(*reloaded, 2700);
  press(*reloaded, {"Stop Tape"});

  const auto original = bay->written(deck->media_slot(), 0);
  auto* reloaded_bay = reloaded->core().service<emu::MediaBay>();
  REQUIRE(original.has_value());
  REQUIRE(reloaded_bay != nullptr);
  const auto restored = reloaded_bay->written(reloaded->core().service<emu::TapeDeckStatus>()->media_slot(), 0);
  REQUIRE(restored.has_value());
  CHECK(restored->image == original->image);
}

// A tool, not a check: which frames the drive steps (and how far) or switches its motor while a disk boots, as the
// drive sounds hear it. Prints to stdout.
TEST_CASE("Atari: drive activity log while booting (local)", "[.atari-drive-log]") {
  if (!have_atari_roms() || !std::filesystem::exists(local_media())) {
    SKIP("Atari's ROMs and the test media are local only");
  }
  for (const char* file : {"Jumpman (1983)(Epyx)(US).atr", "Bruce Lee (1984)(Datasoft)(US).atx"}) {
    const auto path = local_media() / file;
    if (!std::filesystem::exists(path)) {
      continue;
    }
    auto s = boot(sync_for("800XL"));
    s->insert_media(0, read_file(path), file);
    std::printf("%s\n", file);
    std::uint64_t steps = 0;
    bool motor = false;
    for (int f = 0; f < 1500; ++f) {
      run(*s, 1);
      const auto d = s->core().service<emu::DriveActivity>()->drives().front();
      if (d.steps != steps || d.motor != motor) {
        std::printf("  frame %4d: +%llu steps (step %d ms), motor %s\n", f, static_cast<unsigned long long>(d.steps - steps),
                    d.step_ms, d.motor ? "on" : "off");
        steps = d.steps;
        motor = d.motor;
      }
    }
  }
}
