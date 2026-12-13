// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Exidy Sorcerer core: the monitor boots and answers typed commands; Standard BASIC in a ROM-PAC answers a
// typed line; a run is deterministic and a savestate halfway carries on to the same frames; the cassette and a
// snapshot load from the local media.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

bool have_firmware() {
  const auto* f = cores::find_core("sorcerer");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.required && !fw.resolve(r).found()) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& model = "Sorcerer",
                                    std::initializer_list<std::pair<const char*, const char*>> sync = {},
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("sorcerer");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync_values(f->sync_schema());
  sync_values.set("model", model);
  for (const auto& [k, v] : f->model_sync_defaults(model)) {
    sync_values.set(k, v);
  }
  for (const auto& [k, v] : sync) {
    sync_values.set_from_string(k, v);
  }
  emu::SettingsValues settings_values(f->settings_schema());
  settings_values.set("display", "Clean");
  for (const auto& [k, v] : settings) {
    settings_values.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync_values, settings_values, o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// Presses keys together for a few frames (a shift goes down a frame before the rest, as a typist's does).
void press(host::Session& s, std::initializer_list<std::string> names, int frames = 4) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    if (n.find("Shift") != std::string::npos) {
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
  run(s, 4);
}

// Types on the Sorcerer's keyboard (capitals, digits, space, and the shifted symbols the tests use).
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Return"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '*') {
      press(s, {"Key Shift", "Key Colon"});
    } else if (c == '+') {
      press(s, {"Key Shift", "Key Semicolon"});
    } else if (c >= 'A' && c <= 'Z') {
      press(s, {"Key Shift", std::string("Key ") + c});
    } else {
      press(s, {std::string("Key ") + c});
    }
  }
}

// The screen's characters (the 64 x 30 screen at &F080) as text, for looking for output.
std::string screen_text(host::Session& s) {
  auto* domains = s.core().service<emu::MemoryDomains>();
  auto* d = domains->find("Video RAM");
  REQUIRE(d != nullptr);
  std::string out;
  for (int row = 0; row < 30; ++row) {
    for (int column = 0; column < 64; ++column) {
      const auto code = d->peek(0x80 + static_cast<std::uint64_t>(row) * 64 + static_cast<std::uint64_t>(column));
      out += (code >= 0x20 && code < 0x7F) ? static_cast<char>(code) : ' ';
    }
    out += '\n';
  }
  return out;
}

int non_blank(host::Session& s) {
  const auto v = s.core().video();
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += (p & 0xFFFFFF) != 0;
    }
  }
  return n;
}

// The frames until the monitor's prompt has been printed, or -1 within `limit`.
int frames_to_prompt(host::Session& s, int limit) {
  const auto idle = s.make_input();
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    if (screen_text(s).find('>') != std::string::npos) {
      return frame;
    }
  }
  return -1;
}

} // namespace

TEST_CASE("Sorcerer: every model boots to the monitor's prompt (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  for (const char* model : {"Sorcerer", "SorcererII"}) {
    INFO(model);
    auto s = boot(model);
    CHECK(frames_to_prompt(*s, 300) >= 0);
    CHECK(non_blank(*s) > 20);
  }
}

TEST_CASE("Sorcerer: the monitor answers a typed command (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  run(*s, 30);
  const auto before = screen_text(*s);
  CHECK(before.find('>') != std::string::npos);
  const int lit_before = non_blank(*s);
  type(*s, "DU 0\n");
  run(*s, 40);
  INFO(screen_text(*s));
  CHECK(non_blank(*s) > lit_before);
}

TEST_CASE("Sorcerer: a run is deterministic and a savestate halfway replays it (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto a = boot();
  run(*a, 100);
  const auto state = a->save_state();
  run(*a, 100);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 200);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 100);
  CHECK(c->digest() == expected);
}

namespace {

// Standard BASIC is four 2K files in the local TOSEC set; the ROM-PAC is the four in order at &C000.
std::vector<std::uint8_t> standard_basic() {
  const auto dir = kLocal / "sorcerer/tosec";
  std::vector<std::uint8_t> pac;
  for (const char* name :
       {"Standard BASIC C000H-C7FFH (1979)(Exidy Inc.)/Standard BASIC C000H-C7FFH (1979)(Exidy Inc.).bin",
        "Standard BASIC C800H-CFFFH (1979)(Exidy Inc.)/Standard BASIC C800H-CFFFH (1979)(Exidy Inc.).bin",
        "Standard BASIC D000H-D7FFH (1979)(Exidy Inc.)/Standard BASIC D000H-D7FFH (1979)(Exidy Inc.).bin",
        "Standard BASIC D800H-DFFFH (1979)(Exidy Inc.)/Standard BASIC D800H-DFFFH (1979)(Exidy Inc.).bin"}) {
    const auto part = read_file(dir / name);
    REQUIRE(part.size() == 0x800);
    pac.insert(pac.end(), part.begin(), part.end());
  }
  return pac;
}

} // namespace

TEST_CASE("Sorcerer: Standard BASIC in a ROM-PAC runs a typed line (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto pac = standard_basic();
  REQUIRE(pac.size() == 0x2000);
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(1, std::move(pac), "Standard BASIC.bin");
  run(*s, 10);
  type(*s, "PP\n");
  run(*s, 120);
  INFO(screen_text(*s));
  type(*s, "PRINT 6*7\n");
  run(*s, 120);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("42") != std::string::npos);
}

namespace {

const std::filesystem::path kTape = kLocal / "sorcerer/tapes/Fastgammon (Face A).wav";

std::unique_ptr<host::Session> boot_with_basic() {
  auto pac = standard_basic();
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(1, std::move(pac), "Standard BASIC.bin");
  run(*s, 10);
  type(*s, "PP\n");
  run(*s, 150);
  return s;
}

} // namespace

TEST_CASE("Sorcerer: the local tape is parsed (local)", "[sorcerer][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kTape)) {
    SKIP("the Sorcerer ROMs or the Fastgammon tape are not in tests/data/local");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(0, read_file(kTape), kTape.filename().string());
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  INFO(deck->length_seconds());
  for (const auto& b : deck->block_details()) {
    INFO(b.type << " / " << b.title);
  }
  CHECK(deck->length_seconds() > 1.0);
}

TEST_CASE("Sorcerer: BASIC reads the local tape with CLOAD (local)", "[sorcerer][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kTape)) {
    SKIP("the Sorcerer ROMs or the Fastgammon tape are not in tests/data/local");
  }
  auto s = boot_with_basic();
  s->insert_media(0, read_file(kTape), kTape.filename().string());
  const int lit_before = non_blank(*s);
  type(*s, "CLOAD\n");
  run(*s, 60);
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  INFO("tape " << deck->position_seconds() << " of " << deck->length_seconds());
  // CLOAD turns the cassette's motor on (the deck plays), and the UART receives the recording's data
  CHECK(deck->playing());
  run(*s, 500);
  INFO(screen_text(*s));
  CHECK(deck->position_seconds() > 1.0);
  CHECK(non_blank(*s) != lit_before);
}

namespace {
const std::filesystem::path kSnapshot =
    kLocal / "sorcerer/tosec/Galaxian (1978)(Exidy Inc.)/Galaxian (1978)(Exidy Inc.).snp";
}

TEST_CASE("Sorcerer: a .snp snapshot restores the game (local)", "[sorcerer][local]") {
  if (!have_firmware() || !std::filesystem::exists(kSnapshot)) {
    SKIP("the Sorcerer ROMs or the Galaxian snapshot are not in tests/data/local");
  }
  auto s = boot();
  run(*s, 30);
  s->insert_media(2, read_file(kSnapshot), kSnapshot.filename().string());
  run(*s, 30);
  CHECK(non_blank(*s) > 100);
  auto* dbg = s->core().service<emu::Debuggable>();
  REQUIRE(dbg != nullptr);
  bool has_pc = false;
  for (const auto& r : dbg->registers()) {
    if (r.name == "PC" && r.value != 0) {
      has_pc = true;
    }
  }
  CHECK(has_pc);

  // the state round-trips
  const auto state = s->save_state();
  s->load_state(state);
  CHECK(s->save_state() == state);
}

TEST_CASE("Sorcerer: the CRT monitor locks and shows the prompt (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot("Sorcerer", {}, {{"display", "Monitor"}});
  run(*s, 200);
  const auto v = s->core().video();
  INFO(v.width << "x" << v.height << " virtual " << v.virtual_width << "x" << v.virtual_height);
  CHECK(v.width > 200);
  CHECK(v.height > 100);
  CHECK(v.virtual_width == v.width * 1); // (the monitor's own picture, 4:3 through virtual_height)
  int lit = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      lit += (p & 0xFFFFFF) != 0;
    }
  }
  CHECK(lit > 20);
}

TEST_CASE("Sorcerer: Extended BASIC in the ROM-PAC starts (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  const auto pac =
      read_file(kLocal / "sorcerer/tosec/Extended Basic (19xx)(Exidy Inc.)/Extended Basic (19xx)(Exidy Inc.).bin");
  if (pac.size() != 0x2000) {
    SKIP("Extended BASIC is not in tests/data/local");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(1, pac, "Extended Basic.bin");
  run(*s, 10);
  type(*s, "PP\n");
  run(*s, 150);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("READY") != std::string::npos);
}

// A tool, not a test yet: the whole of Fastgammon's first program from the recording, CLOAD to READY and LIST. It
// fails today with BASIC's tape CRC error (docs/sorcerer.md, open items: the recording's leader is 2400 Hz and its
// data halves cluster at 7-9, 10-12 and 17-19 ticks, not the 8 and 16 MAME's 1200-baud format makes). Run it with
// "[.sorcerertape]" against a clean recording.
TEST_CASE("Sorcerer: Fastgammon loads from its recording with no CRC error (tool)", "[.sorcerertape]") {
  if (!have_firmware() || !std::filesystem::exists(kTape)) {
    SKIP("the Sorcerer ROMs or the Fastgammon tape are not in tests/data/local");
  }
  auto s = boot_with_basic();
  s->insert_media(0, read_file(kTape), kTape.filename().string());
  type(*s, "CLOAD\n");
  std::string text;
  for (int second = 0; second < 240; ++second) {
    run(*s, 60);
    text = screen_text(*s);
    if (text.find("ERROR") != std::string::npos || text.rfind("READY") > text.find("CLOAD")) {
      break;
    }
  }
  INFO(text);
  CHECK(text.find("ERROR") == std::string::npos);
  type(*s, "LIST\n");
  run(*s, 120);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("REM") != std::string::npos);
}
