// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TRS-80 MC-10 and the Matra Alice: each model boots to BASIC and takes typing, replays deterministically,
// and the debugger's services work. The ROMs are local only (tests/data/local/firmware/mc10); without them these
// skip.

#include "cores/mc10/keyboard.h"
#include "cores/registry.h"
#include "devices/cpu/m6801/m6801_disassembler.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <tuple>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "mc10";
}

bool have_roms() {
  return std::filesystem::exists(firmware_dir() / "mc10_mc10.rom") &&
         std::filesystem::exists(firmware_dir() / "mc10_alice_alice.rom");
}

bool have_alice32_roms() {
  return std::filesystem::exists(firmware_dir() / "alice32_alice32.rom") &&
         std::filesystem::exists(firmware_dir() / "alice32_charset.rom");
}

host::SessionOptions options() {
  const auto* f = cores::find_core("mc10");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model, const std::string& ram = "4K", bool accelerate = true,
                             bool printer = false) {
  const auto* f = cores::find_core("mc10");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("ram", ram);
  sync.set("accelerate_loaders", accelerate);
  sync.set("printer", printer);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model = "MC10", const std::string& ram = "4K",
                                    bool accelerate = true, bool printer = false) {
  const auto* f = cores::find_core("mc10");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(model, ram, accelerate, printer),
                                         emu::SettingsValues(f->settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// Runs frames with rendering off (for long tape loads: the state is identical).
void run_plain(host::Session& s, int frames = 1) {
  emu::RunFlags flags;
  flags.render_video = false;
  flags.render_audio = false;
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle, flags);
  }
}

// The 32 x 16 text screen at &4000 as ASCII: the MC-10 stores the 6847's 6-bit character code in bits 0-5 and
// bit 6 as the inverse-video line (1 for normal bright-background text).
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  std::string out;
  for (int r = 0; r < 16; ++r) {
    for (int x = 0; x < 32; ++x) {
      int c = bus->peek(0x4000 + static_cast<std::uint64_t>(r * 32 + x)) & 0x3F;
      out.push_back(static_cast<char>(c < 0x20 ? c + 0x40 : c));
    }
    out.push_back('\n');
  }
  return out;
}

// The EF9345's character plane as rows of text (the Alice 32/90's 24x40 long-code layout: 32 rows of 64
// bytes, 40 columns used; characters are the 7-bit code indices).
std::string ef9345_text(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* vram = mem->find("Video RAM");
  REQUIRE(vram != nullptr);
  std::string out;
  for (int r = 0; r < 32; ++r) {
    for (int x = 0; x < 40; ++x) {
      const int c = vram->peek(static_cast<std::uint64_t>(r * 64 + x));
      out.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : ' ');
    }
    out.push_back('\n');
  }
  return out;
}

void press(host::Session& s, std::initializer_list<const char*> keys, int frames = 4) {
  auto in = s.make_input();
  for (const char* k : keys) {
    const auto b = s.controller().find_button(k);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
}

void type(host::Session& s, std::initializer_list<std::initializer_list<const char*>> keys) {
  for (const auto& chord : keys) {
    press(s, chord);
  }
}

} // namespace

TEST_CASE("MC-10: each model boots to BASIC (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const char* model : {"MC10", "Alice"}) {
    INFO(model);
    auto s = boot(model);
    run(*s, 60);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("MICROCOLOR BASIC") != std::string::npos);
    CHECK(text.find("OK") != std::string::npos);
    // the cursor/OK is near the top of the screen, with the border drawn around it
    CHECK(s->core().video().width == 720);
    CHECK(s->core().video().height == (std::string(model) == "Alice" ? 280 : 240));
  }
}

TEST_CASE("MC-10: BASIC answers PRINT 6*7 with 42 on both models (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const char* model : {"MC10", "Alice"}) {
    INFO(model);
    auto s = boot(model);
    run(*s, 80);
    // PRINT 6*7 ENTER: '*' is SHIFT+colon on the MC-10's keyboard
    type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key SPACE"}, {"Key 6"},
              {"Key SHIFT", "Key Colon"}, {"Key 7"}, {"Key ENTER"}});
    run(*s, 20);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("PRINT 6*7") != std::string::npos);
    CHECK(text.find("42") != std::string::npos);
  }
}

TEST_CASE("MC-10: BASIC prints LPRINT through the serial printer (local)", "[mc10][printer]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  auto s = boot("MC10", "4K", true, true);
  std::string out;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
  run(*s, 80);
  type(*s, {{"Key L"},
            {"Key P"},
            {"Key R"},
            {"Key I"},
            {"Key N"},
            {"Key T"},
            {"Key SPACE"},
            {"Key SHIFT", "Key 2"},
            {"Key H"},
            {"Key E"},
            {"Key L"},
            {"Key L"},
            {"Key O"},
            {"Key SHIFT", "Key 2"},
            {"Key ENTER"}});
  run(*s, 100);
  CHECK(out == "HELLO\r");
  CHECK(out.find("\r") != std::string::npos);
}

TEST_CASE("MC-10: replays deterministically from a savestate (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  const auto* f = cores::find_core("mc10");
  for (const auto& [model, ram] : {std::pair{"MC10", "4K"}, std::pair{"MC10", "20K"}, std::pair{"Alice", "4K"}}) {
    INFO(model << " " << ram);
    const auto report = host::verify_determinism(*f, sync_for(model, ram), 120, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("MC-10: the debugger's services: registers, disassembly, trace, hooks, memory domains (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  auto s = boot("MC10");
  run(*s, 60);
  auto* dbg = s->core().service<emu::Debuggable>();
  auto* dis = s->core().service<emu::Disassembler>();
  auto* tracer = s->core().service<emu::Tracer>();
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* mem = s->core().service<emu::MemoryDomains>();
  REQUIRE((dbg && dis && tracer && hooks && mem));
  CHECK(dis->cpu_name() == "6803");
  std::uint64_t pc = 0;
  for (const auto& r : dbg->registers()) {
    if (r.name == "PC") {
      pc = r.value;
    }
  }
  CHECK(pc >= 0xE000);
  const auto d = dis->disassemble(pc);
  CHECK_FALSE(d.text.empty());
  CHECK(d.length >= 1);
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  CHECK(bus->endian() == emu::Endian::Big);
  const auto reset = (bus->peek(0xFFFE) << 8) | bus->peek(0xFFFF);
  CHECK(reset >= 0xE000);
  // the RAM domain is the 4K at &4000
  CHECK(mem->main_memory()->size() == 4096);
  // a write through the bus reaches RAM (and not through it to the ROM)
  bus->poke(0x4100, 0xA5);
  CHECK(mem->main_memory()->peek(0x0100) == 0xA5);
  CHECK(dbg->set_register("X", 0x1234));
  int traced = 0, executed = 0, port_writes = 0, ram_writes = 0;
  tracer->set_trace_sink([&](const emu::TraceLine& l) {
    if (!l.registers.empty()) {
      ++traced;
    }
  });
  hooks->set_exec_hook([&](std::uint64_t) { ++executed; });
  hooks->set_port_write_hook([&](std::uint64_t, std::uint8_t) { ++port_writes; });
  hooks->set_ram_access_hook([&](std::uint64_t, bool write) {
    if (write) {
      ++ram_writes;
    }
  });
  run(*s, 1);
  tracer->set_trace_sink({});
  hooks->set_exec_hook({});
  hooks->set_port_write_hook({});
  hooks->set_ram_access_hook({});
  CHECK(traced > 500);
  CHECK(executed == traced);
  CHECK(ram_writes > 0);
  (void)port_writes;
  // the on-screen keyboard is in the real rows, with legends
  auto* osk = s->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  const auto rows = osk->keyboard_layout();
  CHECK(rows.size() == 5);
  CHECK(osk->keyboard_style().shape == "mc10");
  bool saw_legend = false;
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      for (const auto& l : key.legends) {
        if (l.text == "THEN" || l.text == "CLS" || l.text == "INKEY$") {
          saw_legend = true;
        }
      }
    }
  }
  CHECK(saw_legend);
  // every key has a controller button and a PC binding
  const auto* f = cores::find_core("mc10");
  const auto bindings = f->default_bindings();
  for (const auto& k : cores::mc10::keys(cores::mc10::Model::Mc10)) {
    CHECK(s->controller().find_button(k.control).has_value());
    CHECK(bindings.contains(k.control));
  }
}

TEST_CASE("MC-10: the picture has the VDG's border, and the sound is 1-bit (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const char* model : {"MC10", "Alice"}) {
    auto s = boot(model);
    run(*s, 20);
    const auto v = s->core().video();
    // corner is the border (black), the active area inside is the text mode's colour
    CHECK(v.pixels[0] == 0xFF000000u);
    CHECK(v.pixels[static_cast<std::size_t>(v.height / 2) * v.pitch + 20] == 0xFF000000u);
    const auto centre = v.pixels[static_cast<std::size_t>(v.height / 2) * v.pitch + v.width / 2];
    CHECK(centre != 0xFF000000u);
    const auto a = s->core().audio();
    const auto rate = s->core().refresh_rate();
    // a frame of audio is the frame's length at 48 kHz (within a sample)
    const double expected = 48000.0 * static_cast<double>(rate.den) / static_cast<double>(rate.num);
    INFO(model << ": samples " << a.frames() << ", expected " << expected);
    CHECK(static_cast<double>(a.frames()) >= expected - 2.0);
    CHECK(static_cast<double>(a.frames()) <= expected + 2.0);
  }
}

TEST_CASE("MC-10: clean is the default and composite changes only the MC6847 picture (local)", "[mc10][local]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  const auto* f = cores::find_core("mc10");
  REQUIRE(f != nullptr);
  const auto* signal = f->settings_schema().find("signal");
  REQUIRE(signal != nullptr);
  CHECK(signal->default_value == emu::SettingValue{std::string("Clean")});

  for (const char* model : {"MC10", "Alice"}) {
    auto clean = boot(model);
    run(*clean, 20);
    const auto clean_view = clean->core().video();

    auto explicit_clean = boot(model);
    emu::SettingsValues clean_settings(f->settings_schema());
    clean_settings.set("signal", "Clean");
    explicit_clean->put_settings(clean_settings);
    run(*explicit_clean, 20);
    const auto explicit_view = explicit_clean->core().video();

    auto composite = boot(model);
    emu::SettingsValues composite_settings(f->settings_schema());
    composite_settings.set("signal", "Composite");
    composite->put_settings(composite_settings);
    run(*composite, 20);
    const auto composite_view = composite->core().video();

    bool clean_matches = true;
    bool composite_differs = false;
    for (int y = 0; y < clean_view.height; ++y) {
      for (int x = 0; x < clean_view.width; ++x) {
        const auto i = static_cast<std::size_t>(y) * clean_view.pitch + x;
        clean_matches = clean_matches && clean_view.pixels[i] == explicit_view.pixels[i];
        composite_differs = composite_differs || clean_view.pixels[i] != composite_view.pixels[i];
      }
    }
    CHECK(clean_matches);
    CHECK(composite_differs);
    CHECK(clean->core().counters().frame == 20);
    CHECK(composite->core().counters().frame == 20);
    CHECK(composite_view.width == 720);
    CHECK(composite_view.height == clean_view.height);
  }
}

namespace {

std::filesystem::path tosec() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "mc10" / "tosec-2025" /
         "Tandy Radio Shack" / "TRS-80 MC-10";
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
}

void type_line(host::Session& s, const std::string& text) {
  for (const char c : text) {
    const std::string k = std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    press(s, {k.c_str()});
  }
  press(s, {"Key ENTER"});
}

} // namespace

TEST_CASE("MC-10: Breakout loads from cassette with CLOAD (local)", "[mc10]") {
  const auto tape = tosec() / "Various" / "Breakout (19xx)(-)" / "Breakout (19xx)(-).c10";
  if (!have_roms() || !std::filesystem::exists(tape)) {
    SKIP("The MC-10 ROM or Breakout tape is not in tests/data/local");
  }
  auto s = boot("MC10", "4K", false);
  run(*s, 80);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  CHECK_FALSE(deck->playing());
  type_line(*s, "CLOAD");
  press(*s, {"Play Tape"});
  CHECK(deck->playing());
  run(*s, 1600);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("?IO ERROR") == std::string::npos);
  // loaded: the program's first bytes (the C10 data block) are at &4346 and the prompt is back
  const auto bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x4346) == 0x43);
  CHECK(bus->peek(0x4347) == 0x5A);
}


TEST_CASE("MC-10: accelerated and real-time CLOAD give the same memory (local)", "[mc10]") {
  const auto tape = tosec() / "Various" / "Breakout (19xx)(-)" / "Breakout (19xx)(-).c10";
  if (!have_roms() || !std::filesystem::exists(tape)) {
    SKIP("The MC-10 ROM or Breakout tape is not in tests/data/local");
  }
  const auto load = [&](bool accelerate) {
    auto s = boot("MC10", "4K", accelerate);
    run(*s, 80);
    s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
    type_line(*s, "CLOAD");
    press(*s, {"Play Tape"});
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    const int limit = 1000;
    int frames = 0;
    while (deck->playing() && frames < limit) {
      run(*s, 1);
      ++frames;
    }
    INFO((accelerate ? "accelerated " : "real time ") << frames << " frames");
    // both then run to the same machine frame, so the cursor's blink phase and the BASIC workspace match
    run(*s, limit - frames);
    const auto text = screen(*s);
    INFO(text);
    CHECK_FALSE(deck->playing());
    CHECK(text.find("OK") != std::string::npos);
    CHECK(text.find("?IO ERROR") == std::string::npos);
    auto* mem = s->core().service<emu::MemoryDomains>();
    auto* bus = mem->find("System Bus");
    std::vector<std::uint8_t> image;
    // BASIC's loaded program (the data blocks start at &4346; the system's random/cursor variables below it and
    // the stack residue at the top of RAM depend on when the load ended, so neither is compared)
    for (std::uint64_t a = 0x4346; a < 0x4F00; ++a) {
      image.push_back(bus->peek(a));
    }
    return std::make_pair(std::move(s), std::move(image));
  };
  auto [fast_session, fast] = load(true);
  auto [slow_session, slow] = load(false);
  REQUIRE(fast.size() == slow.size());
  int diffs = 0;
  std::uint64_t first_diff = 0;
  for (std::size_t i = 0; i < fast.size(); ++i) {
    if (fast[i] != slow[i]) {
      if (diffs == 0) {
        first_diff = 0x4346 + i;
      }
      ++diffs;
    }
  }
  INFO("RAM differences " << diffs << ", first at $" << std::hex << first_diff);
  std::string details;
  for (std::size_t i = 0; i < fast.size(); ++i) {
    if (fast[i] != slow[i]) {
      char buf[80];
      std::snprintf(buf, sizeof buf, " $%04zx fast=%02x slow=%02x", 0x4346 + i, fast[i], slow[i]);
      details += buf;
    }
  }
  INFO("differences:" << details);
  CHECK(diffs == 0);
}

TEST_CASE("MC-10: the models' rates, video geometry and RAM sizes (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  auto m = boot("MC10");
  CHECK(m->core().refresh_rate() == Rational{14'318'180, 238'944});
  CHECK(m->core().video().width == 720);
  CHECK(m->core().video().height == 240);
  CHECK(m->core().video().virtual_width == 617);
  CHECK(m->core().video().virtual_height == 480);
  CHECK(m->core().service<emu::MemoryDomains>()->main_memory()->size() == 4096);
  auto* bus4 = m->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus4->peek(0x5000) == 0xFF);

  auto a = boot("Alice");
  CHECK(a->core().refresh_rate() == Rational{14'318'180, 284'544});
  CHECK(a->core().video().height == 280);
  CHECK(a->core().video().virtual_width == 747);
  CHECK(a->core().video().virtual_height == 560);

  auto big = boot("MC10", "20K");
  CHECK(big->core().service<emu::MemoryDomains>()->main_memory()->size() == 20 * 1024);
  auto* bus20 = big->core().service<emu::MemoryDomains>()->find("System Bus");
  bus20->poke(0x8FFF, 0xA5);
  CHECK(bus20->peek(0x8FFF) == 0xA5);
  CHECK(bus20->peek(0x9000) == 0xFF);
}

TEST_CASE("MC-10: the 1-bit DAC sounds through the synth (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  auto s = boot("MC10");
  run(*s, 60);
  // POKE 49151,128: latch &BFFF bit 7 high (49151 = &BFFF), the DAC's 1
  const std::initializer_list<const char*> poke_hi = {"Key P", "Key O", "Key K", "Key E", "Key SPACE",
                                                      "Key 4", "Key 9", "Key 1", "Key 5", "Key 1", "Key Comma",
                                                      "Key 1", "Key 2", "Key 8", "Key ENTER"};
  for (const char* k : poke_hi) {
    press(*s, {k});
  }
  int peak = 0;
  for (int i = 0; i < 12; ++i) {
    run(*s, 1);
    for (const auto sample : s->core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
  INFO("peak " << peak);
  CHECK(peak > 100);
  CHECK(s->core().service<emu::Debuggable>() != nullptr);
}

TEST_CASE("MC-10: the on-screen keyboards are in the real rows, with the machines' legends (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10/Alice ROMs are not in tests/data/local/firmware/mc10");
  }
  auto check = [](const std::string& model, const std::string& shape, const char* first_row2) {
    auto s = boot(model);
    auto* osk = s->core().service<emu::OnScreenKeyboard>();
    REQUIRE(osk != nullptr);
    CHECK(osk->keyboard_style().shape == shape);
    const auto rows = osk->keyboard_layout();
    REQUIRE(rows.size() == 5);
    CHECK(rows[0].keys.size() == 12);
    CHECK(rows[0].keys.front().control == "Key 1");
    CHECK(rows[0].keys.back().control == "Key Minus");
    CHECK(rows[1].keys.size() == 11);
    CHECK(rows[1].keys.front().control == first_row2);
    CHECK(rows[2].keys.size() == 11);
    CHECK(rows[2].keys.back().control == "Key ENTER");
    CHECK(rows[2].keys.back().width >= 1.5f);
    CHECK(rows[3].keys.size() == 11);
    CHECK(rows[3].keys.front().control == "Key SHIFT");
    CHECK(rows[3].keys.front().width >= 1.5f);
    CHECK(rows[4].keys.size() == 3);
    CHECK(rows[4].keys[0].control == "Key CONTROL");
    CHECK(rows[4].keys[1].control == "Key SPACE");
    CHECK(rows[4].keys[1].width >= 5.0f);
    CHECK(rows[4].keys[2].control == "Key BREAK");
    // the MC-10's BASIC keywords are printed as legends on the keys
    bool found_then = false, found_cls = false;
    for (const auto& row : rows) {
      for (const auto& key : row.keys) {
        for (const auto& l : key.legends) {
          if (l.text == "THEN") found_then = true;
          if (l.text == "CLS") found_cls = true;
        }
      }
    }
    CHECK(found_then);
    CHECK(found_cls);
  };
  check("MC10", "mc10", "Key Q");
  check("Alice", "alice", "Key A");
}

TEST_CASE("MC-10: Ascend loads as machine code with CLOADM and runs with EXEC on the 20K machine (local)", "[mc10]") {
  const auto tape = tosec() / "Games" / "[C10]" / "Ascend (2022-04-01)(Inufuto)(JP)" /
                    "Ascend (2022-04-01)(Inufuto)(JP).c10";
  if (!have_roms() || !std::filesystem::exists(tape)) {
    SKIP("The MC-10 ROM or Ascend tape is not in tests/data/local");
  }
  auto s = boot("MC10", "20K", true);
  run(*s, 80);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  type_line(*s, "CLOADM");
  press(*s, {"Play Tape"});
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  int frames = 0;
  while (deck->playing() && frames < 600) {
    run(*s, 1);
    ++frames;
  }
  int loaded = 0;
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::uint64_t a = 0x5000; a < 0x7000; ++a) {
    if (bus->peek(a) != 0) {
      ++loaded;
    }
  }
  INFO("loaded bytes at &5000: " << loaded << ", frames " << frames);
  CHECK(loaded > 2000);
  CHECK(screen(*s).find("OK") != std::string::npos);
  // EXEC 20480 (&5000): the game's title, in colour
  for (const char* k : {"Key E", "Key X", "Key E", "Key C", "Key SPACE", "Key 2", "Key 0", "Key 4", "Key 8",
                        "Key 0", "Key ENTER"}) {
    press(*s, {k});
  }
  run(*s, 60);
  const auto v = s->core().video();
  bool blue = false, green = false, yellow = false;
  for (int y = 0; y < v.height; y += 3) {
    for (int x = 0; x < v.width; x += 3) {
      const auto p = v.pixels[static_cast<std::size_t>(y) * v.pitch + x];
      blue = blue || p == 0xFF0000FFu;
      green = green || p == 0xFF00C000u;
      yellow = yellow || p == 0xFFFFFF00u;
    }
  }
  CHECK(blue);
  CHECK(green);
  CHECK(yellow);
}

TEST_CASE("MC-10: a TOSEC WAV recording loads into the 20K machine (local)", "[mc10]") {
  const auto tape = tosec() / "Games" / "[WAV]" / "Ascend (2022-04-01)(Inufuto)(JP)" /
                    "Ascend (2022-04-01)(Inufuto)(JP).wav";
  if (!have_roms() || !std::filesystem::exists(tape)) {
    SKIP("The MC-10 ROM or the Ascend WAV is not in tests/data/local");
  }
  auto s = boot("MC10", "20K", true);
  run(*s, 80);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  type_line(*s, "CLOADM");
  press(*s, {"Play Tape"});
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  int frames = 0;
  while (frames < 1800) {
    run(*s, 5);
    frames += 5;
    if (bus->peek(0x5000) == 0x36 && bus->peek(0x5001) == 0x37) {
      break;
    }
  }
  INFO("frames " << frames << ", bytes " << static_cast<int>(bus->peek(0x5000)) << " "
                 << static_cast<int>(bus->peek(0x5001)));
  CHECK(bus->peek(0x5000) == 0x36);
  CHECK(bus->peek(0x5001) == 0x37);
}

TEST_CASE("MC-10: CSAVE records a program onto a blank tape and CLOAD reads it back (local)", "[mc10]") {
  if (!have_roms()) {
    SKIP("The MC-10 ROMs are not in tests/data/local/firmware/mc10");
  }
  auto source = boot("MC10");
  run(*source, 80);
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE((deck != nullptr && bay != nullptr));
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.csw");
  press(*source, {"Record Tape"});
  CHECK(deck->tape_recording());

  // 10 PRINT 42, then CSAVE"X"
  type_line(*source, "10PRINT42");
  for (const char* k : {"Key C", "Key S", "Key A", "Key V", "Key E"}) {
    press(*source, {k});
  }
  press(*source, {"Key SHIFT", "Key 2"});
  press(*source, {"Key X"});
  press(*source, {"Key SHIFT", "Key 2"});
  press(*source, {"Key ENTER"});
  run(*source, 240);
  press(*source, {"Stop Tape"});
  CHECK_FALSE(deck->tape_recording());

  const auto recorded = bay->written(deck->media_slot(), 0);
  REQUIRE(recorded.has_value());
  CHECK(recorded->extension == "csw");
  CHECK_FALSE(recorded->image.empty());

  auto target = boot("MC10");
  run(*target, 80);
  target->insert_media(slot_of(*target, "tape"), recorded->image, "saverec.csw");
  type_line(*target, "CLOAD");
  press(*target, {"Play Tape"});
  auto* target_deck = target->core().service<emu::TapeDeckStatus>();
  int frames = 0;
  while (target_deck->playing() && frames < 600) {
    run(*target, 1);
    ++frames;
  }
  run(*target, 10);
  type_line(*target, "RUN");
  run(*target, 40);
  const auto text = screen(*target);
  INFO("after CLOAD/RUN:\n" << text);
  CHECK(text.find("?IO ERROR") == std::string::npos);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("MC-10: a TOSEC C10 game loads on the Alice (local)", "[mc10]") {
  const auto tape = tosec() / "Various" / "Breakout (19xx)(-)" / "Breakout (19xx)(-).c10";
  if (!have_roms() || !std::filesystem::exists(tape)) {
    SKIP("The Alice ROM or Breakout tape is not in tests/data/local");
  }
  auto s = boot("Alice", "4K", true);
  run(*s, 80);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  type_line(*s, "CLOAD");
  press(*s, {"Play Tape"});
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  int frames = 0;
  while (deck->playing() && frames < 500) {
    run(*s, 1);
    ++frames;
  }
  run(*s, 10);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("BREAKOUT") != std::string::npos);
  CHECK(text.find("OK") != std::string::npos);
  CHECK(text.find("?IO ERROR") == std::string::npos);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x4346) == 0x43);
  // RUN: the game's walls (graphics) appear
  type_line(*s, "RUN");
  run(*s, 120);
  const auto v = s->core().video();
  int non_black = 0;
  for (int y = 0; y < v.height; y += 4) {
    for (int x = 0; x < v.width; x += 4) {
      if (v.pixels[static_cast<std::size_t>(y) * v.pitch + x] != 0xFF000000u) {
        ++non_black;
      }
    }
  }
  INFO("non-black sampled pixels " << non_black);
  CHECK(non_black > 100);
}

TEST_CASE("MC-10: Alice 32 and Alice 90 boot to BASIC (local)", "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const auto& [model, ram, ram_kb] :
       {std::tuple{"Alice32", "8K", 8}, std::tuple{"Alice90", "32K", 32}}) {
    INFO(model);
    auto s = boot(model, ram);
    run(*s, 120);
    const auto text = ef9345_text(*s);
    INFO(text);
    CHECK(text.find("MICROCOLOR BASIC") != std::string::npos);
    CHECK(text.find("OK") != std::string::npos);
    CHECK(s->core().video().width == 336);
    CHECK(s->core().video().height == 270);
    CHECK(s->core().video().virtual_width == 336);
    CHECK(s->core().video().virtual_height == 252);
    CHECK(s->core().refresh_rate() == Rational{14'318'180, 284'544});
    CHECK(s->core().service<emu::MemoryDomains>()->main_memory()->size() ==
          static_cast<std::size_t>(ram_kb) * 1024);
  }
}

TEST_CASE("MC-10: Alice 32 and Alice 90 answer PRINT 6*7 with 42 (local)", "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const auto& [model, ram] : {std::pair{"Alice32", "8K"}, std::pair{"Alice90", "32K"}}) {
    INFO(model);
    auto s = boot(model, ram);
    run(*s, 120);
    type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key SPACE"}, {"Key 6"},
              {"Key SHIFT", "Key Colon"}, {"Key 7"}, {"Key ENTER"}});
    run(*s, 20);
    const auto text = ef9345_text(*s);
    INFO(text);
    CHECK(text.find("PRINT 6*7") != std::string::npos);
    CHECK(text.find("42") != std::string::npos);
  }
}

namespace {

std::filesystem::path alice32_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "mc10" / "tosec-2025" /
         "Matra Hachette" / "Alice 32";
}

std::filesystem::path alice90_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "mc10" / "tosec-2025" /
         "Matra Hachette" / "Alice 90";
}

std::filesystem::path mur_de_briques() {
  return alice32_dir() / "Compilations" / "Games" /
         "Jouez avec Alice (1984)(Ediciel)(FR)(Tape 1 of 3)(Mur de Briques)" /
         "Jouez avec Alice (1984)(Ediciel)(FR)(Tape 1 of 3)(Mur de Briques).k7";
}

std::filesystem::path modecls_cas() {
  return alice32_dir() / "Applications" / "[CAS]" /
         "ModeCLS (2008)(Lapierre, Patrice)(FR)(Tape 1 of 2)" /
         "ModeCLS (2008)(Lapierre, Patrice)(FR)(Tape 1 of 2).cas";
}

std::filesystem::path galixian_k7() {
  return alice90_dir() / "Games" / "Galixian (1984)(Sprites)(FR)" /
         "Galixian (1984)(Sprites)(FR).k7";
}

std::filesystem::path iva_k7() {
  return alice90_dir() / "Applications" / "IVA - Incrustation Video (1985)(Matra Datasysteme)(FR)(Tape 2 of 2)" /
         "IVA - Incrustation Video (1985)(Matra Datasysteme)(FR)(Tape 2 of 2).k7";
}

// Types CLOAD, starts the tape and runs until the EF9345 screen shows both the loaded program's name and the
// prompt's OK. Returns the frames taken after Play Tape (or -1 if it did not load within the limit).
int cload_alice(host::Session& s, const std::filesystem::path& tape, const std::string& marker, int limit) {
  s.insert_media(slot_of(s, "tape"), read_file(tape), tape.filename().string());
  type_line(s, "CLOAD");
  press(s, {"Play Tape"});
  for (int frames = 0; frames < limit; ++frames) {
    run_plain(s, 1);
    const auto text = ef9345_text(s);
    if (text.find(marker) != std::string::npos && text.find("OK") != std::string::npos) {
      return frames + 1;
    }
  }
  return -1;
}

bool has_colour(const emu::VideoView& v, std::uint32_t colour) {
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      if (p == colour) {
        return true;
      }
    }
  }
  return false;
}

// Loads the tape with acceleration on or off, stops the tape after the load, and copies a RAM range.
struct LoadedRam {
  int frames = -1;
  std::string text;
  std::vector<std::uint8_t> ram;
};

LoadedRam load_alice_ram(const std::string& model, const std::string& ram, const std::filesystem::path& tape,
                         const std::string& marker, bool accelerate, int limit, std::uint64_t from,
                         std::uint64_t to) {
  auto s = boot(model, ram, accelerate);
  run_plain(*s, 120);
  LoadedRam out;
  out.frames = cload_alice(*s, tape, marker, limit);
  press(*s, {"Stop Tape"});
  run_plain(*s, 10);
  out.text = ef9345_text(*s);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  for (std::uint64_t a = from; a < to; ++a) {
    out.ram.push_back(bus->peek(a));
  }
  return out;
}

} // namespace

TEST_CASE("MC-10: Alice 32 loads a TOSEC K7 game with CLOAD and runs its title screen (local)", "[mc10][alice32]") {
  const auto tape = mur_de_briques();
  if (!have_alice32_roms() || !std::filesystem::exists(tape)) {
    SKIP("The Alice 32 ROM or Mur de Briques tape is not in tests/data/local");
  }
  auto s = boot("Alice32", "8K", true);
  run_plain(*s, 120);
  const int frames = cload_alice(*s, tape, "BRIQUES", 1000);
  INFO("frames " << frames);
  REQUIRE(frames > 0);
  const auto text = ef9345_text(*s);
  INFO(text);
  CHECK(text.find("BRIQUES") != std::string::npos);
  CHECK(text.find("OK") != std::string::npos);
  CHECK(text.find("IO ERROR") == std::string::npos);
  press(*s, {"Stop Tape"});
  type_line(*s, "RUN");
  run(*s, 120);
  const auto v = s->core().video();
  CHECK(v.width == 336);
  CHECK(v.height == 270);
  // the title's coloured bricks: blue, red, yellow, green and cyan
  CHECK(has_colour(v, 0xFF0000FFu));
  CHECK(has_colour(v, 0xFFFF0000u));
  CHECK(has_colour(v, 0xFFFFFF00u));
  CHECK(has_colour(v, 0xFF00FF00u));
  CHECK(has_colour(v, 0xFF00FFFFu));
}

TEST_CASE("MC-10: Alice 32 loads a TOSEC CAS tape with CLOAD (local)", "[mc10][alice32]") {
  const auto tape = modecls_cas();
  if (!have_alice32_roms() || !std::filesystem::exists(tape)) {
    SKIP("The Alice 32 ROM or ModeCLS tape is not in tests/data/local");
  }
  auto s = boot("Alice32", "8K", true);
  run_plain(*s, 120);
  const int frames = cload_alice(*s, tape, "MODE-CLS", 600);
  INFO("frames " << frames);
  REQUIRE(frames > 0);
  const auto text = ef9345_text(*s);
  INFO(text);
  CHECK(text.find("MODE-CLS") != std::string::npos);
  CHECK(text.find("OK") != std::string::npos);
  CHECK(text.find("IO ERROR") == std::string::npos);
}

TEST_CASE("MC-10: Alice 90 loads a TOSEC K7 game with CLOAD and runs its title screen (local)", "[mc10][alice32]") {
  const auto tape = galixian_k7();
  if (!have_alice32_roms() || !std::filesystem::exists(tape)) {
    SKIP("The Alice 32/90 ROM or Galixian tape is not in tests/data/local");
  }
  auto s = boot("Alice90", "32K", true);
  run_plain(*s, 120);
  const int frames = cload_alice(*s, tape, "GALIXIAN", 1500);
  INFO("frames " << frames);
  REQUIRE(frames > 0);
  const auto text = ef9345_text(*s);
  INFO(text);
  CHECK(text.find("GALIXIAN") != std::string::npos);
  CHECK(text.find("OK") != std::string::npos);
  CHECK(text.find("IO ERROR") == std::string::npos);
  press(*s, {"Stop Tape"});
  type_line(*s, "RUN");
  run(*s, 200);
  const auto v = s->core().video();
  // the Sprites title/loading screen: yellow lettering in a magenta frame
  CHECK(has_colour(v, 0xFFFFFF00u));
  CHECK(has_colour(v, 0xFFFF00FFu));
}

TEST_CASE("MC-10: Alice 32 and Alice 90 accelerated and real-time CLOAD give the same memory (local)", "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  struct Case {
    const char* model;
    const char* ram;
    std::filesystem::path tape;
    const char* marker;
    std::uint64_t from, to;
    int limit;
  };
  std::vector<Case> cases;
  if (std::filesystem::exists(modecls_cas())) {
    cases.push_back({"Alice32", "8K", modecls_cas(), "MODE-CLS", 0x3300, 0x4F00, 800});
  }
  if (std::filesystem::exists(iva_k7())) {
    cases.push_back({"Alice90", "32K", iva_k7(), "F 80", 0x3300, 0xAF00, 4000});
  }
  if (cases.empty()) {
    SKIP("No Alice 32/90 tape is in tests/data/local");
  }
  for (const auto& c : cases) {
    INFO(c.model << " " << c.tape.filename().string());
    const auto fast = load_alice_ram(c.model, c.ram, c.tape, c.marker, true, c.limit, c.from, c.to);
    const auto slow = load_alice_ram(c.model, c.ram, c.tape, c.marker, false, c.limit, c.from, c.to);
    INFO("accelerated frames " << fast.frames << ", real time frames " << slow.frames);
    INFO(fast.text);
    REQUIRE(fast.frames > 0);
    REQUIRE(slow.frames > 0);
    CHECK(fast.frames < slow.frames);
    CHECK(fast.ram.size() == slow.ram.size());
    int diffs = 0;
    std::uint64_t first = 0;
    std::string details;
    for (std::size_t i = 0; i < fast.ram.size(); ++i) {
      if (fast.ram[i] != slow.ram[i]) {
        if (diffs == 0) {
          first = c.from + i;
        }
        if (diffs < 12) {
          char buf[64];
          std::snprintf(buf, sizeof buf, " $%04llx fast=%02x slow=%02x",
                        static_cast<unsigned long long>(c.from + i), fast.ram[i], slow.ram[i]);
          details += buf;
        }
        ++diffs;
      }
    }
    INFO("RAM differences " << diffs << ", first at $" << std::hex << first << details);
    CHECK(diffs == 0);
  }
}

TEST_CASE("MC-10: Alice 32 and Alice 90 replay deterministically from a savestate (local)",
          "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  const auto* f = cores::find_core("mc10");
  for (const auto& [model, ram] :
       {std::pair{"Alice32", "8K"}, std::pair{"Alice32", "24K"}, std::pair{"Alice90", "32K"}}) {
    INFO(model << " " << ram);
    const auto report = host::verify_determinism(*f, sync_for(model, ram), 120, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("MC-10: the EF9345 picture, border, sound and audio frame length on the Alice 32/90 (local)", "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const auto& [model, ram] : {std::pair{"Alice32", "8K"}, std::pair{"Alice90", "32K"}}) {
    INFO(model);
    auto s = boot(model, ram);
    run(*s, 120);
    const auto v = s->core().video();
    CHECK(v.width == 336);
    CHECK(v.height == 270);
    CHECK(v.virtual_width == 336);
    CHECK(v.virtual_height == 252);  // 4:3
    // the black border round the green 32x16 text window (the ROM clears it with a green block character)
    CHECK(v.pixels[0] == 0xFF000000u);
    const auto centre = v.pixels[static_cast<std::size_t>(135) * v.pitch + 168];
    CHECK(centre == 0xFF00FF00u);
    CHECK(has_colour(v, 0xFF000000u));
    CHECK(has_colour(v, 0xFF00FF00u));
    // a frame of audio is the frame's length at 48 kHz (within a sample)
    const auto a = s->core().audio();
    const auto rate = s->core().refresh_rate();
    CHECK(rate == Rational{14'318'180, 284'544});
    const double expected = 48000.0 * static_cast<double>(rate.den) / static_cast<double>(rate.num);
    INFO("samples " << a.frames() << ", expected " << expected);
    CHECK(static_cast<double>(a.frames()) >= expected - 2.0);
    CHECK(static_cast<double>(a.frames()) <= expected + 2.0);
  }
}

TEST_CASE("MC-10: the 1-bit DAC sounds through the synth on the Alice 32/90 (local)", "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const auto& [model, ram] : {std::pair{"Alice32", "8K"}, std::pair{"Alice90", "32K"}}) {
    INFO(model);
    auto s = boot(model, ram);
    run(*s, 120);
    // POKE 49151,128: latch &BFFF bit 7 high (49151 = &BFFF), the 1-bit DAC's 1
    const std::initializer_list<const char*> poke_hi = {"Key P", "Key O", "Key K", "Key E", "Key SPACE",
                                                        "Key 4", "Key 9", "Key 1", "Key 5", "Key 1", "Key Comma",
                                                        "Key 1", "Key 2", "Key 8", "Key ENTER"};
    for (const char* k : poke_hi) {
      press(*s, {k});
    }
    int peak = 0;
    for (int i = 0; i < 12; ++i) {
      run(*s, 1);
      for (const auto sample : s->core().audio().samples) {
        peak = std::max(peak, std::abs(static_cast<int>(sample)));
      }
    }
    INFO("peak " << peak);
    CHECK(peak > 100);
  }
}

TEST_CASE("MC-10: Alice 32 and Alice 90 memory maps, EF9345 ports and debug services (local)", "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  for (const auto& [model, ram, ram_kb] :
       {std::tuple{"Alice32", "8K", 8}, std::tuple{"Alice90", "32K", 32}}) {
    INFO(model);
    auto s = boot(model, ram);
    run_plain(*s, 120);
    auto* mem = s->core().service<emu::MemoryDomains>();
    auto* dbg = s->core().service<emu::Debuggable>();
    auto* dis = s->core().service<emu::Disassembler>();
    auto* tracer = s->core().service<emu::Tracer>();
    auto* hooks = s->core().service<emu::ExecHooks>();
    REQUIRE((mem && dbg && dis && tracer && hooks));
    CHECK(mem->main_memory()->size() == static_cast<std::size_t>(ram_kb) * 1024);
    auto* bus = mem->find("System Bus");
    REQUIRE(bus != nullptr);
    CHECK(bus->endian() == emu::Endian::Big);
    // 16K BASIC ROM at &C000-&FFFF (MICROCOLOR BASIC string at &F810)
    auto* rom = mem->find("BASIC ROM");
    REQUIRE(rom != nullptr);
    CHECK(rom->size() == 16384);
    CHECK(rom->peek(0) == 0xBF);
    CHECK(bus->peek(0xF810) == 'M');
    const auto reset = (bus->peek(0xFFFE) << 8) | bus->peek(0xFFFF);
    CHECK(reset >= 0xC000);
    // RAM at &3000, and nothing past it
    bus->poke(0x3000, 0x5A);
    CHECK(bus->peek(0x3000) == 0x5A);
    bus->poke(static_cast<std::uint64_t>(0x3000) + static_cast<std::uint64_t>(ram_kb) * 1024 - 1, 0xA5);
    CHECK(bus->peek(static_cast<std::uint64_t>(0x3000) + static_cast<std::uint64_t>(ram_kb) * 1024 - 1) == 0xA5);
    CHECK(bus->peek(static_cast<std::uint64_t>(0x3000) + static_cast<std::uint64_t>(ram_kb) * 1024) == 0xFF);
    // EF9345 on &BF20-&BF29, its 16K video RAM and 8K character ROM as domains
    auto* vram = mem->find("Video RAM");
    REQUIRE(vram != nullptr);
    CHECK(vram->size() == 16384);
    auto* charset = mem->find("Character ROM");
    REQUIRE(charset != nullptr);
    CHECK(charset->size() == 8192);
    // R1 (&BF21) holds the EF9345's TGS byte after the ROM's display init
    CHECK(bus->peek(0xBF21) == 0x2F);
    CHECK(dis->cpu_name() == "6803");
    std::uint64_t pc = 0;
    for (const auto& r : dbg->registers()) {
      if (r.name == "PC") {
        pc = r.value;
      }
    }
    CHECK(pc >= 0xC000);
    const auto d = dis->disassemble(pc);
    CHECK(d.length >= 1);
    int traced = 0;
    tracer->set_trace_sink([&](const emu::TraceLine& l) {
      if (!l.registers.empty()) {
        ++traced;
      }
    });
    run(*s, 1);
    tracer->set_trace_sink({});
    CHECK(traced > 500);
  }
}

TEST_CASE("MC-10: Alice 32 and Alice 90 on-screen keyboard, legends and bindings (local)", "[mc10][alice32]") {
  if (!have_alice32_roms()) {
    SKIP("The Alice 32/90 ROMs are not in tests/data/local/firmware/mc10");
  }
  const auto* f = cores::find_core("mc10");
  const auto bindings = f->default_bindings();
  for (const auto& [model, ram] : {std::pair{"Alice32", "8K"}, std::pair{"Alice90", "32K"}}) {
    INFO(model);
    auto s = boot(model, ram);
    auto* osk = s->core().service<emu::OnScreenKeyboard>();
    REQUIRE(osk != nullptr);
    // the Alice 32/90 use the same AZERTY matrix and keytop legends as the Alice (MAME's `alice` ports)
    CHECK(osk->keyboard_style().shape == "alice");
    const auto rows = osk->keyboard_layout();
    REQUIRE(rows.size() == 5);
    CHECK(rows[0].keys.size() == 12);
    CHECK(rows[1].keys.size() == 11);
    CHECK(rows[1].keys.front().control == "Key A");
    CHECK(rows[2].keys.size() == 11);
    CHECK(rows[2].keys.back().control == "Key ENTER");
    CHECK(rows[2].keys.back().width >= 1.5f);
    CHECK(rows[3].keys.size() == 11);
    CHECK(rows[3].keys.front().control == "Key SHIFT");
    CHECK(rows[3].keys.front().width >= 1.5f);
    CHECK(rows[4].keys.size() == 3);
    CHECK(rows[4].keys[0].control == "Key CONTROL");
    CHECK(rows[4].keys[1].control == "Key SPACE");
    CHECK(rows[4].keys[1].width >= 5.0f);
    CHECK(rows[4].keys[2].control == "Key BREAK");
    bool then_legend = false, cls_legend = false;
    for (const auto& row : rows) {
      for (const auto& key : row.keys) {
        for (const auto& l : key.legends) {
          if (l.text == "THEN") then_legend = true;
          if (l.text == "CLS") cls_legend = true;
        }
      }
    }
    CHECK(then_legend);
    CHECK(cls_legend);
    const auto model_enum = std::string_view(model) == "Alice32" ? cores::mc10::Model::Alice32 : cores::mc10::Model::Alice90;
    for (const auto& k : cores::mc10::keys(model_enum)) {
      CHECK(s->controller().find_button(k.control).has_value());
      CHECK(bindings.contains(k.control));
    }
  }
}
