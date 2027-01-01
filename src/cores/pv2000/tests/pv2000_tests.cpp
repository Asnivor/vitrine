// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Casio PV-2000 core: the BIOS boots to its built-in menu and BASIC, BASIC runs PRINT 6*7 as 42, a run is
// deterministic and savestates replay, cartridges (MAME's software list and the TOSEC set) run, and a program
// saved to tape loads back from the same deck, from its CSW and from a WAV.

#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "devices/cpu/z80/z80_disassembler.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kMameSl = kLocal / "pv2000/mame-sl/pv2000/pv2000";
const std::filesystem::path kTosec = kLocal / "pv2000/tosec-2025/Casio/PV-2000/Games";

bool have_bios() {
  const auto* f = cores::find_core("pv2000");
  REQUIRE(f != nullptr);
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.id == "pv2000.bios") {
      return fw.resolve(r).found();
    }
  }
  return false;
}

std::unique_ptr<host::Session> boot(
    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("pv2000");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", {});
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return cores::start_or_skip(*f, sync, o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> read_zip(const std::filesystem::path& p) {
  const auto bytes = read_file(p);
  mz_zip_archive archive{};
  REQUIRE(mz_zip_reader_init_mem(&archive, bytes.data(), bytes.size(), 0));
  mz_zip_archive_file_stat stat{};
  REQUIRE(mz_zip_reader_file_stat(&archive, 0, &stat));
  std::vector<std::uint8_t> data(static_cast<std::size_t>(stat.m_uncomp_size));
  const bool ok = mz_zip_reader_extract_to_mem(&archive, 0, data.data(), data.size(), 0) != 0;
  mz_zip_reader_end(&archive);
  REQUIRE(ok);
  return data;
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 3) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    if (n == "Key Shift") {
      in.set_pressed(*b, true);
    }
  }
  s.run_frame(in);
  for (const auto& n : names) {
    in.set_pressed(*s.controller().find_button(n), true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

// Types a BASIC line through the controller's named keys: capitals unshifted (the PV-2000's unshifted letters
// are upper case), lower case with Shift, and the symbols' shifted legends as the keytops print them.
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Return"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c >= 'a' && c <= 'z') {
      press(s, {"Key Shift", std::string("Key ") + static_cast<char>(c - 'a' + 'A')});
    } else if (c == '*') {
      press(s, {"Key Shift", "Key Colon"});
    } else if (c == '(') {
      press(s, {"Key Shift", "Key 8"});
    } else if (c == ')') {
      press(s, {"Key Shift", "Key 9"});
    } else if (c == '"') {
      press(s, {"Key Shift", "Key 2"});
    } else if (c == ':') {
      press(s, {"Key Semicolon"});
    } else if (c == ';') {
      press(s, {"Key Shift", "Key Semicolon"});
    } else if (c == ',') {
      press(s, {"Key Comma"});
    } else if (c == '.') {
      press(s, {"Key Period"});
    } else if (c == '/') {
      press(s, {"Key Slash"});
    } else if (c == '-') {
      press(s, {"Key Minus"});
    } else if (c == '=') {
      press(s, {"Key Minus"});
    } else if (c == '+') {
      press(s, {"Key Shift", "Key Semicolon"});
    } else {
      press(s, {std::string("Key ") + c});
    }
  }
}

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  return s.core().service<emu::MemoryDomains>()->find(name);
}

// The BIOS draws its screen as a linear bitmap in Graphics II's pattern table (768 8x8 cells, the name table
// selecting them in order), with the 5x7 font at BIOS &1437 (5 bytes a glyph, expanded by its output routine
// at &0A8F to 8 bytes). Decode the cells back to characters for the tests.
std::array<std::uint8_t, 8> expand_glyph(const std::array<std::uint8_t, 5>& src) {
  std::array<std::uint8_t, 8> buf = {src[0], src[1], src[2], src[3], src[4], 0, 0, 0};
  std::array<std::uint8_t, 8> out{};
  for (int row = 0; row < 8; ++row) {
    std::uint8_t a = 0;
    for (int i = 4; i >= 0; --i) {
      const unsigned carry = buf[static_cast<std::size_t>(i)] & 1u;
      buf[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(buf[static_cast<std::size_t>(i)] >> 1);
      a = static_cast<std::uint8_t>((carry << 7) | (a >> 1));
    }
    a = static_cast<std::uint8_t>((a >> 2) | ((a & 3u) << 6));
    out[static_cast<std::size_t>(row)] = a;
  }
  return out;
}

std::string screen_text(host::Session& s) {
  auto* vram = domain(s, "VRAM");
  auto* rom = domain(s, "BIOS ROM");
  REQUIRE(vram != nullptr);
  REQUIRE(rom != nullptr);
  std::map<std::array<std::uint8_t, 8>, char> glyphs;
  for (int c = 0x20; c < 0x80; ++c) {
    const auto base = 0x1437 + static_cast<std::uint64_t>(c - 0x20) * 5;
    std::array<std::uint8_t, 5> g{};
    for (std::size_t i = 0; i < 5; ++i) {
      g[i] = rom->peek(base + i);
    }
    glyphs[expand_glyph(g)] = static_cast<char>(c);
  }
  std::string out;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t col = 0; col < 32; ++col) {
      std::array<std::uint8_t, 8> cell{};
      for (std::size_t y = 0; y < 8; ++y) {
        cell[y] = vram->peek(((row * 32 + col) * 8 + y) & 0x3FFF);
      }
      const auto it = glyphs.find(cell);
      out += it != glyphs.end() ? it->second : ' ';
    }
    out += '\n';
  }
  return out;
}

int non_backdrop(host::Session& s) {
  const auto v = s.core().video();
  const auto backdrop = v.row(0)[0];
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += p != backdrop;
    }
  }
  return n;
}

// Boots the machine, chooses 0 (BASIC) on its boot menu and waits for "Ready".
std::unique_ptr<host::Session> boot_basic(
    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  auto s = boot(settings);
  run(*s, 200);
  REQUIRE(screen_text(*s).find("CHOICE") != std::string::npos);
  press(*s, {"Key 0"});
  run(*s, 20);
  press(*s, {"Key Return"});
  for (int f = 0; f < 180; ++f) {
    run(*s, 1);
    if (screen_text(*s).find("Ready") != std::string::npos) {
      break;
    }
  }
  REQUIRE(screen_text(*s).find("Ready") != std::string::npos);
  return s;
}

void insert_bytes(host::Session& s, std::size_t slot, std::vector<std::uint8_t> image, const std::string& name) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->insert(slot, std::move(image), name);
}

struct SavedTape {
  std::vector<std::uint8_t> csw;
  std::vector<std::uint8_t> wav;
};

// Records a program with the machine's own SAVE onto a blank tape; returns its CSW (what the deck offers) and
// a WAV of the same signal.
SavedTape record_program(const char* program_line, const char* save_command) {
  auto s = boot_basic();
  auto* bay = s->core().service<emu::MediaBay>();
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(bay != nullptr);
  REQUIRE(deck != nullptr);
  auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  insert_bytes(*s, 1, blank->image, "blank.csw");
  press(*s, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type(*s, std::string(program_line) + "\n");
  type(*s, std::string(save_command) + "\n");
  run(*s, 1100);
  INFO(screen_text(*s));
  REQUIRE(screen_text(*s).find("Ready") != std::string::npos);
  press(*s, {"Stop Tape"});
  auto written = bay->written(1, 0);
  REQUIRE(written.has_value());
  REQUIRE(written->extension == "csw");
  SavedTape out;
  out.csw = std::move(written->image);

  // A WAV (mono, 16-bit, 44.1 kHz) of the same tape signal.
  const auto blocks = devices::read_csw(out.csw);
  const auto runs = devices::tape_signal(blocks);
  constexpr int kRate = 44100;
  const double csw_fix = 1.0; // (the CSW reader's T-states are real time, as the WAV's)
  const double tstates_per_sample = 3'500'000.0 / kRate;
  double total_tstates = 0;
  for (const auto& r : runs) {
    total_tstates += static_cast<double>(r.tstates) * csw_fix;
  }
  const auto frames = static_cast<std::size_t>(total_tstates / tstates_per_sample) + 1;
  const std::size_t lead = 4410; // 0.1 s of silence (many recordings start on a high level, which the adaptive
                                 // threshold needs a transition from)
  std::vector<std::int16_t> pcm(lead + frames, 0);
  std::size_t run = 0;
  double run_end = runs.empty() ? 0.0 : static_cast<double>(runs[0].tstates) * csw_fix;
  for (std::size_t i = 0; i < frames; ++i) {
    const double at = static_cast<double>(i) * tstates_per_sample;
    while (run + 1 < runs.size() && at >= run_end) {
      ++run;
      run_end += static_cast<double>(runs[run].tstates) * csw_fix;
    }
    pcm[lead + i] = run < runs.size() && runs[run].level ? 16000 : -16000;
  }
  const auto data_bytes = static_cast<std::uint32_t>(pcm.size() * 2);
  out.wav.resize(44 + data_bytes);
  auto put32 = [&](std::size_t at, std::uint32_t v) {
    for (int k = 0; k < 4; ++k) {
      out.wav[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v >> (8 * k));
    }
  };
  auto put16 = [&](std::size_t at, std::uint16_t v) {
    out.wav[at] = static_cast<std::uint8_t>(v & 0xFF);
    out.wav[at + 1] = static_cast<std::uint8_t>(v >> 8);
  };
  std::memcpy(out.wav.data(), "RIFF", 4);
  put32(4, 36 + data_bytes);
  std::memcpy(out.wav.data() + 8, "WAVEfmt ", 8);
  put32(16, 16);
  put16(20, 1); // PCM
  put16(22, 1); // mono
  put32(24, kRate);
  put32(28, kRate * 2);
  put16(32, 2);
  put16(34, 16);
  std::memcpy(out.wav.data() + 36, "data", 4);
  put32(40, data_bytes);
  std::memcpy(out.wav.data() + 44, pcm.data(), data_bytes);
  return out;
}

// Puts an image in the tape slot, types the load command and waits for LOAD to report the program found and
// return to Ready; the screen then shows what LIST prints.
std::string load_program(const std::vector<std::uint8_t>& image, const std::string& name, const char* load_command) {
  auto s = boot_basic();
  insert_bytes(*s, 1, image, name);
  type(*s, std::string(load_command) + "\n");
  std::string text;
  for (int f = 0; f < 2200; ++f) {
    run(*s, 1);
    if ((f & 7) == 0) {
      text = screen_text(*s);
      const auto found = text.find("Found");
      if (found != std::string::npos && text.find("Ready", found) != std::string::npos) {
        break;
      }
    }
  }
  INFO(text);
  REQUIRE(text.find("Found") != std::string::npos);
  type(*s, "LIST\n");
  run(*s, 40);
  return screen_text(*s);
}

} // namespace

TEST_CASE("PV-2000: the launcher shows it", "[pv2000]") {
  const auto* f = cores::find_core("pv2000");
  REQUIRE(f != nullptr);
  CHECK(f->info().id == "pv2000");
  CHECK(f->info().maker == "Casio");
  CHECK(f->info().name.find("PV-2000") != std::string::npos);
  CHECK(f->info().description.find("PV-2000") != std::string::npos);
  CHECK(f->info().description.find("Rakuga") != std::string::npos);
  const auto& model = f->sync_schema().find("model");
  REQUIRE(model != nullptr);
  CHECK(model->options.size() == 1);
  CHECK(model->options[0].value == "PV2000");
}

TEST_CASE("PV-2000: the BIOS boots to its menu and BASIC (local)", "[pv2000][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  auto s = boot();
  run(*s, 200);
  const auto menu = screen_text(*s);
  INFO(menu);
  CHECK(menu.find("0.BASIC") != std::string::npos);
  CHECK(menu.find("2.PICTURE") != std::string::npos);
  CHECK(menu.find("CHOICE") != std::string::npos);
  // the menu sits inside the TMS9928A's border (blue surround, green display)
  const auto v = s->core().video();
  CHECK(v.width == 284);
  CHECK(v.height == 243);
  CHECK(v.row(0)[0] != v.row(100)[142]);
  press(*s, {"Key 0"});
  run(*s, 20);
  press(*s, {"Key Return"});
  run(*s, 80);
  const auto basic = screen_text(*s);
  INFO(basic);
  CHECK(basic.find("C83-BASIC") != std::string::npos);
  CHECK(basic.find("Ready") != std::string::npos);
}

TEST_CASE("PV-2000: BASIC answers PRINT 6*7 with 42 (local)", "[pv2000][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  auto s = boot_basic();
  type(*s, "PRINT 6*7\n");
  run(*s, 60);
  const auto text = screen_text(*s);
  INFO(text);
  CHECK(text.find("PRINT 6*7") != std::string::npos);
  CHECK(text.find(" 42 ") != std::string::npos);
}

TEST_CASE("PV-2000: BASIC finds the memory cartridges' memory (local)", "[pv2000][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  const auto top = [](const char* cartridge) {
    auto s = boot_basic({{"memory_cartridge", cartridge}});
    const auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    REQUIRE(bus != nullptr);
    return bus->peek(0x74B7) | (bus->peek(0x74B8) << 8); // where the BIOS keeps the last address it found
  };
  CHECK(top("none") == 0x7FFF);
  CHECK(top("or104") == 0x8FFF);
  CHECK(top("or116") == 0xBFFF);
}

TEST_CASE("PV-2000: the frame rate is NTSC and sound fills the frame", "[pv2000]") {
  auto s = boot();
  const auto rate = s->core().refresh_rate();
  const double fps = static_cast<double>(rate.num) / static_cast<double>(rate.den);
  CHECK(fps > 59.9);
  CHECK(fps < 60.0);
  const auto v = s->core().video();
  // 284 x 243 (with borders) at the TMS9928A's 5.369 MHz dots, drawn as 4:3
  CHECK(v.width == 284);
  CHECK(v.height == 243);
  CHECK(v.virtual_width == 649);
  CHECK(v.virtual_height == 486);
  int samples = 0;
  const auto idle = s->make_input();
  for (int f = 0; f < 60; ++f) {
    s->run_frame(idle);
    samples += static_cast<int>(s->core().audio().frames());
  }
  CHECK(samples > 47000);
  CHECK(samples < 49000);
}

TEST_CASE("PV-2000: clean is the default and composite changes only the picture (local)", "[pv2000][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  const auto* f = cores::find_core("pv2000");
  REQUIRE(f != nullptr);
  const auto* signal = f->settings_schema().find("signal");
  REQUIRE(signal != nullptr);
  CHECK(signal->default_value == emu::SettingValue{std::string("Clean")});

  auto clean = boot();
  run(*clean, 200);
  const auto clean_view = clean->core().video();

  auto explicit_clean = boot();
  emu::SettingsValues clean_settings(f->settings_schema());
  clean_settings.set("signal", "Clean");
  explicit_clean->put_settings(clean_settings);
  run(*explicit_clean, 200);
  const auto explicit_view = explicit_clean->core().video();

  auto composite = boot();
  emu::SettingsValues composite_settings(f->settings_schema());
  composite_settings.set("signal", "Composite");
  composite->put_settings(composite_settings);
  run(*composite, 200);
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
  CHECK(clean->core().counters().frame == 200);
  CHECK(composite->core().counters().frame == 200);
  CHECK(composite_view.width == 284);
  CHECK(composite_view.height == 243);
}

TEST_CASE("PV-2000: a run is deterministic and a savestate halfway replays it (local)", "[pv2000][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  auto a = boot();
  run(*a, 150);
  const auto state = a->save_state();
  run(*a, 150);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 300);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 150);
  CHECK(c->digest() == expected);
}

TEST_CASE("PV-2000: a savestate round-trips (local)", "[pv2000][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  auto s = boot_basic();
  run(*s, 60);
  const auto state = s->save_state();
  run(*s, 90);
  s->load_state(state);
  CHECK(s->save_state() == state);
}

TEST_CASE("PV-2000: the on-screen keyboard is the machine's own", "[pv2000]") {
  auto s = boot();
  const auto* osk = s->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  CHECK(osk->keyboard_style().shape == "pv2000");
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() >= 5);
  int keys = 0;
  bool space_wide = false, return_wide = false, shift_wide = false, kana = false, yen = false;
  for (const auto& row : rows) {
    for (const auto& k : row.keys) {
      if (k.control.empty()) {
        continue;
      }
      ++keys;
      REQUIRE(s->controller().find_button(k.control).has_value());
      if (k.control == "Key Space") {
        space_wide = k.width >= 4.0f;
      }
      if (k.control == "Key Return") {
        return_wide = k.width >= 1.5f;
      }
      if (k.control == "Key Shift") {
        shift_wide = shift_wide || k.width >= 1.5f;
      }
      if (k.control == "Key Hiragana") {
        kana = true;
      }
      if (k.control == "Key Yen") {
        yen = true;
      }
    }
  }
  CHECK(keys > 40);
  CHECK(space_wide);
  CHECK(return_wide);
  CHECK(shift_wide);
  CHECK(kana);
  CHECK(yen);
  // the rows put the number and letter rows in the machine's QWERTY order
  const auto has_in_row = [&](std::size_t r, const char* control) {
    return r < rows.size() && std::ranges::any_of(rows[r].keys, [&](const emu::KeyCap& k) { return k.control == control; });
  };
  CHECK(has_in_row(1, "Key 1"));
  CHECK(has_in_row(2, "Key Q"));
  CHECK(has_in_row(3, "Key A"));
}

TEST_CASE("PV-2000: every control has a default binding", "[pv2000]") {
  const auto* f = cores::find_core("pv2000");
  REQUIRE(f != nullptr);
  const auto bindings = f->default_bindings();
  auto s = boot();
  for (const auto& b : s->controller().buttons()) {
    if (b.name == "Play Tape" || b.name == "Stop Tape" || b.name == "RTZ Tape" ||
        b.name == "Next Tape Block" || b.name == "Prev Tape Block" || b.name == "Record Tape" ||
        b.name == "Reset" || b.name == "Power") {
      continue; // the transport is on the tape panel; Reset/Power are the host's controls
    }
    INFO(b.name);
    CHECK(bindings.contains(b.name));
  }
  CHECK(s->controller().find_button("Attack 0").has_value());
  CHECK(s->controller().find_button("Attack 3").has_value());
  CHECK(s->controller().find_button("P1 Up").has_value());
  CHECK(s->controller().find_button("Key CRSR Up+Left").has_value());
}

TEST_CASE("PV-2000: a cartridge from MAME's software list boots to its title (local)", "[pv2000][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  const auto galaga = kMameSl / "galaga.zip";
  if (!std::filesystem::exists(galaga)) {
    SKIP("the MAME PV-2000 software list is absent");
  }
  auto s = boot();
  insert_bytes(*s, 0, read_zip(galaga), "galaga.bin");
  run(*s, 240);
  CHECK(non_backdrop(*s) > 1000);
  const auto* info = s->core().service<emu::CartridgeInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->cartridge_report();
  REQUIRE(report.has_value());
  CHECK(report->type == "Plain ROM");
  CHECK(report->rom == "8K");

  // a 16K cartridge too (Casio's Pachinko - UFO has its own picture)
  auto t = boot();
  insert_bytes(*t, 0, read_zip(kMameSl / "pachiufo.zip"), "pachiufo.bin");
  run(*t, 240);
  CHECK(non_backdrop(*t) > 1000);
}

TEST_CASE("PV-2000: SAVE writes a CSW and a WAV that LOAD reads back (local)", "[pv2000][tape][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  const auto saved = record_program("10 PRINT 123", "SAVE \"(S)A\"");
  CHECK(saved.csw.size() > 40);
  const auto text_csw = load_program(saved.csw, "saved.csw", "LOAD \"(S)A\"");
  INFO(text_csw);
  CHECK(text_csw.find("10 PRINT 123") != std::string::npos);
  const auto text_wav = load_program(saved.wav, "saved.wav", "LOAD \"(S)A\"");
  INFO(text_wav);
  CHECK(text_wav.find("10 PRINT 123") != std::string::npos);
}

// A hidden survey (local): every MAME software-list cartridge and every TOSEC game, 600 frames, its picture's
// drawn pixel count and (for the TOSEC set) whether it stays on the menu. VITRINE_PV2000_ONLY filters names.
TEST_CASE("PV-2000: survey the cartridges (local)", "[.pv2000games]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  const char* only = std::getenv("VITRINE_PV2000_ONLY");
  for (const auto& entry : std::filesystem::directory_iterator(kMameSl)) {
    if (entry.path().extension() != ".zip" || (only != nullptr && entry.path().filename().string().find(only) == std::string::npos)) {
      continue;
    }
    auto s = boot();
    insert_bytes(*s, 0, read_zip(entry.path()), entry.path().filename().string());
    run(*s, 600);
    std::fprintf(stderr, "%-45s drawn=%d\n", entry.path().filename().string().c_str(), non_backdrop(*s));
  }
  if (std::filesystem::exists(kTosec)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(kTosec)) {
      if (entry.path().extension() != ".bin" ||
          (only != nullptr && entry.path().filename().string().find(only) == std::string::npos)) {
        continue;
      }
      auto s = boot();
      insert_bytes(*s, 0, read_file(entry.path()), entry.path().filename().string());
      run(*s, 600);
      std::fprintf(stderr, "%-60s drawn=%d\n", entry.path().filename().string().c_str(), non_backdrop(*s));
    }
  }
}

// A tool (hidden; local): loads VITRINE_PV2000_FILE in the cartridge slot, runs VITRINE_PV2000_FRAMES frames
// (default 600), writes its picture as a PPM to VITRINE_PV2000_OUT (default build/pv2000_cart.ppm).
TEST_CASE("PV-2000: run a cartridge to a picture (tool)", "[.pv2000pic]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  const char* file = std::getenv("VITRINE_PV2000_FILE");
  if (file == nullptr) {
    SKIP("set VITRINE_PV2000_FILE");
  }
  const char* frames_env = std::getenv("VITRINE_PV2000_FRAMES");
  const int frames = frames_env != nullptr ? std::atoi(frames_env) : 600;
  auto s = boot();
  insert_bytes(*s, 0, read_file(file), std::filesystem::path(file).filename().string());
  run(*s, frames);
  const auto v = s->core().video();
  const auto path = std::getenv("VITRINE_PV2000_OUT") != nullptr
                        ? std::filesystem::path(std::getenv("VITRINE_PV2000_OUT"))
                        : std::filesystem::path("build/pv2000_cart.ppm");
  std::FILE* f = std::fopen(path.string().c_str(), "wb");
  REQUIRE(f != nullptr);
  std::fprintf(f, "P6 %d %d 255\n", v.width, v.height);
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      const unsigned char rgb[3] = {static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8),
                                    static_cast<unsigned char>(p)};
      std::fwrite(rgb, 1, 3, f);
    }
  }
  std::fclose(f);
}

TEST_CASE("PV-2000: the fast tape mode saves and loads (local)", "[pv2000][tape][local]") {
  if (!have_bios()) {
    SKIP("no PV-2000 BIOS in tests/data/local/firmware");
  }
  const auto saved = record_program("10 PRINT 456", "SAVE \"(F)A\"");
  const auto text = load_program(saved.csw, "fast.csw", "LOAD \"(F)A\"");
  INFO(text);
  CHECK(text.find("10 PRINT 456") != std::string::npos);
}
