// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SVI core: each model's SV extended BASIC (local firmware) boots to its prompt and answers a typed line;
// a run is deterministic and a savestate halfway replays it; the CAS tapes load through the BIOS's own reader, in
// real time and accelerated, to the same memory; the TOSEC cartridges run.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/state/codec.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kTosec = kLocal / "svi/tosec/Spectravideo SVI-318 and SVI-328 [TOSEC]";

bool have_bios() {
  const auto* f = cores::find_core("svi");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.id == "svi.bios111" && fw.resolve(r).found()) {
      return true;
    }
  }
  return false;
}

std::unique_ptr<host::Session> boot(const std::string& model = "328",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("svi");
  REQUIRE(f != nullptr);
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  static host::FirmwareManager fw(kLocal / "firmware", {});
  host::SessionOptions o;
  auto provider = fw.provider(f->firmware());
  o.firmware = [provider](std::string_view id) { return provider(id); };
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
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

TEST_CASE("SVI: the CAPS lamp follows PSG register 15", "[svi]") {
  auto s = boot();
  auto* keyboard = s->core().service<emu::OnScreenKeyboard>();
  auto* debug = s->core().service<emu::Debuggable>();
  REQUIRE(keyboard != nullptr);
  REQUIRE(debug != nullptr);

  REQUIRE(debug->set_register("Banks", 0xDF)); // bit 5 clear: the active-low CAPS lamp is lit
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key Caps"});

  REQUIRE(debug->set_register("Banks", 0xFF)); // bit 5 set: the lamp is off
  CHECK(keyboard->lit_keys().empty());
}

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

// The screen's text as the VDP shows it: its name table (register 2) as characters, 24 rows of 40 in the text mode or
// of 32 in the others.
std::string screen_text(host::Session& s) {
  auto* vram = domain(s, "VRAM");
  auto* regs = domain(s, "VDP Registers");
  REQUIRE(vram != nullptr);
  REQUIRE(regs != nullptr);
  const bool text_mode = (regs->peek(1) & 0x10) != 0;
  const std::uint64_t base = static_cast<std::uint64_t>(regs->peek(2) & 0x0F) << 10;
  const std::uint64_t width = text_mode ? 40 : 32;
  std::string out;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t col = 0; col < 40; ++col) {
      const auto c = col < width ? vram->peek((base + row * width + col) & 0x3FFF) : ' ';
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '.';
    }
  }
  return out;
}

// Presses keys together for a few frames (a shift goes down a frame before the rest, as a typist's does).
void press(host::Session& s, std::initializer_list<std::string> names, int frames = 3) {
  auto in = s.make_input();
  for (const auto& n : names) {
    if (n == "Key Shift") {
      in.set_pressed(*s.controller().find_button(n), true);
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

// Types text on the keyboard (capitals, digits, space and a few symbols; \n is RETURN).
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      press(s, {"Key Return"});
      break;
    case ' ':
      press(s, {"Key Space"});
      break;
    case '*':
      press(s, {"Key Shift", "Key 8"});
      break;
    case '"':
      press(s, {"Key Shift", "Key Quote"});
      break;
    case ':':
      press(s, {"Key Colon"});
      break;
    case '.':
      press(s, {"Key Period"});
      break;
    default: {
      const char key = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
      press(s, {std::string("Key ") + key});
      break;
    }
    }
  }
}

// The name table as the VDP holds it: the codes, not the glyphs. SV BASIC's character codes are not ASCII: the
// prompt "Ok" is &2F &4B, a space is &00, the digits are &10-&19 and '.' is &0E (read off the boot screen).
std::vector<std::uint8_t> screen_codes(host::Session& s) {
  auto* vram = domain(s, "VRAM");
  auto* regs = domain(s, "VDP Registers");
  REQUIRE(vram != nullptr);
  REQUIRE(regs != nullptr);
  const std::uint64_t base = static_cast<std::uint64_t>(regs->peek(2) & 0x0F) << 10;
  const int width = (regs->peek(1) & 0x10) != 0 ? 40 : 32;
  std::vector<std::uint8_t> out;
  for (int i = 0; i < 24 * width; ++i) {
    out.push_back(vram->peek((base + static_cast<std::uint64_t>(i)) & 0x3FFF));
  }
  return out;
}

bool has_codes(const std::vector<std::uint8_t>& codes, std::initializer_list<int> want) {
  if (codes.size() < want.size()) {
    return false;
  }
  for (std::size_t i = 0; i + want.size() <= codes.size(); ++i) {
    bool same = true;
    std::size_t k = 0;
    for (const int c : want) {
      same = same && codes[i + k] == static_cast<std::uint8_t>(c);
      ++k;
    }
    if (same) {
      return true;
    }
  }
  return false;
}

// The VDP's name-table code for ASCII: the SVI's font is ASCII with &20 subtracted (the "Ok" prompt's
// O and k are &2F and &4B).
std::vector<std::uint8_t> svi_codes(std::string_view text) {
  std::vector<std::uint8_t> out;
  for (const char letter : text) {
    const auto c = static_cast<std::uint8_t>(letter);
    out.push_back(c >= 0x20 && c < 0x80 ? static_cast<std::uint8_t>(c - 0x20) : std::uint8_t{0});
  }
  return out;
}

int count_codes(const std::vector<std::uint8_t>& codes, std::string_view text) {
  const auto want = svi_codes(text);
  if (want.empty()) {
    return 0;
  }
  int n = 0;
  for (std::size_t i = 0; i + want.size() <= codes.size(); ++i) {
    if (std::equal(want.begin(), want.end(), codes.begin() + static_cast<std::ptrdiff_t>(i))) {
      ++n;
    }
  }
  return n;
}

bool screen_has(host::Session& s, std::string_view text) { return count_codes(screen_codes(s), text) > 0; }

const std::filesystem::path kFloppyDir = kLocal / "svi/mame-sl/svi318_flop/svi318_flop";

std::vector<std::uint8_t> disk_image(const std::string& zip, const std::string& entry) {
  const auto bytes = read_file(kFloppyDir / zip);
  if (bytes.empty()) {
    return {};
  }
  host::ZipReader archive(std::as_bytes(std::span(bytes)));
  const auto file = archive.read(entry);
  if (!file) {
    return {};
  }
  std::vector<std::uint8_t> out(file->size());
  if (!out.empty()) {
    std::memcpy(out.data(), file->data(), out.size());
  }
  return out;
}

// The frame from which BASIC is ready (its "Ok" prompt, &2F &4B), or -1.
int frames_to_ready(host::Session& s, int limit) {
  const auto idle = s.make_input();
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    if (has_codes(screen_codes(s), {0x2F, 0x4B})) {
      return frame;
    }
  }
  return -1;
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

// The first file in a TOSEC zip; the test skips if the zip is absent.
std::vector<std::uint8_t> read_tosec(const std::filesystem::path& path) {
  if (!std::filesystem::exists(path)) {
    SKIP("The local TOSEC file " << path.string() << " is absent");
  }
  auto bytes = read_file(path);
  mz_zip_archive archive{};
  REQUIRE(mz_zip_reader_init_mem(&archive, bytes.data(), bytes.size(), 0));
  mz_zip_archive_file_stat stat{};
  REQUIRE(mz_zip_reader_file_stat(&archive, 0, &stat));
  REQUIRE(stat.m_uncomp_size <= 4 * 1024 * 1024);
  std::vector<std::uint8_t> data(static_cast<std::size_t>(stat.m_uncomp_size));
  const bool extracted = mz_zip_reader_extract_to_mem(&archive, 0, data.data(), data.size(), 0) != 0;
  mz_zip_reader_end(&archive);
  REQUIRE(extracted);
  return data;
}

const auto kCasDir = kTosec / "Spectravideo SVI-318 & SVI-328 - Various - [CAS] (TOSEC-v2009-09-05_CM)";
const auto kBinDir = kTosec / "Spectravideo SVI-318 & SVI-328 - Various - [BIN] (TOSEC-v2009-09-05_CM)";

} // namespace

TEST_CASE("SVI: the frame rate follows the video chip (local)", "[svi][local]") {
  auto pal = boot("328", {{"bios", "Automatic"}});
  auto ntsc = boot("328N", {{"bios", "Automatic"}});
  const auto p = pal->core().refresh_rate(), n = ntsc->core().refresh_rate();
  CHECK(static_cast<double>(p.num) / static_cast<double>(p.den) > 50.0);
  CHECK(static_cast<double>(p.num) / static_cast<double>(p.den) < 50.3);
  CHECK(static_cast<double>(n.num) / static_cast<double>(n.den) > 59.9);
  CHECK(static_cast<double>(n.num) / static_cast<double>(n.den) < 60.0);
}

TEST_CASE("SVI: every model boots to SV extended BASIC (local)", "[svi][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  for (const char* model : {"318", "318N", "328", "328N"}) {
    INFO(model);
    auto s = boot(model);
    const int frame = frames_to_ready(*s, 450);
    INFO(screen_text(*s));
    CHECK(frame > 0);
    // the banner's "EXTENDED" and "BASIC" in the machine's own codes, then "Bytes free"
    CHECK(has_codes(screen_codes(*s), {0x45, 0x58, 0x54, 0x45, 0x4E, 0x44, 0x45, 0x44}));
    CHECK(has_codes(screen_codes(*s), {0x22, 0x21, 0x33, 0x29, 0x23}));
  }
}

TEST_CASE("SVI: BASIC runs what is typed (local)", "[svi][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  auto s = boot();
  REQUIRE(frames_to_ready(*s, 450) > 0);
  type(*s, "PRINT 6");
  press(*s, {"Key Pad *"});
  type(*s, "7\n");
  run(*s, 20);
  INFO(screen_text(*s));
  // the result line: a space then "42"
  CHECK(has_codes(screen_codes(*s), {0x00, 0x00, 0x14, 0x12}));
}

// The SVI-318's rubber keyboard has no keypad (and so no *): its keys type too, through Shift+Equals for +.
TEST_CASE("SVI: the SVI-318's keyboard types (local)", "[svi][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  auto s = boot("318");
  REQUIRE(frames_to_ready(*s, 450) > 0);
  type(*s, "PRINT 6");
  press(*s, {"Key Shift", "Key Equals"}); // '+'
  type(*s, "7\n");
  run(*s, 20);
  INFO(screen_text(*s));
  CHECK(has_codes(screen_codes(*s), {0x00, 0x00, 0x11, 0x13})); // " 13"
}

TEST_CASE("Spectravideo: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[svi][tape][local]") {
  auto source = boot("318", {{"auto_tape", "false"}, {"disk_drives", "None"}});
  REQUIRE(frames_to_ready(*source, 450) > 0);
  type(*source, "10 PRINT 42\n");
  run(*source, 30);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.csw");
  press(*source, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type(*source, "CSAVE\"T\"\n");

  for (int frame = 0; frame < 6000; ++frame) {
    run(*source, 1);
  }
  INFO(screen_text(*source));
  press(*source, {"Stop Tape"});
  REQUIRE_FALSE(deck->tape_recording());
  const auto recorded = bay->written(deck->media_slot(), bay->current(deck->media_slot()).value_or(0));
  REQUIRE(recorded.has_value());

  auto fresh = boot("318", {{"auto_tape", "false"}, {"disk_drives", "None"}});
  REQUIRE(frames_to_ready(*fresh, 450) > 0);
  fresh->insert_media(deck->media_slot(), recorded->image, "saved.csw");
  const auto oks = [&] { // the screen's "Ok"s
    const auto codes = screen_codes(*fresh);
    int n = 0;
    for (std::size_t i = 0; i + 1 < codes.size(); ++i) {
      n += codes[i] == 0x2F && codes[i + 1] == 0x4B ? 1 : 0;
    }
    return n;
  };
  const int before = oks(); // (the start-up screen's own Ok)
  type(*fresh, "CLOAD\"T\"\n");
  press(*fresh, {"Play Tape"});

  bool loaded = false;
  for (int frame = 0; frame < 6000 && !loaded; frame += 10) {
    run(*fresh, 10);
    loaded = oks() > before; // CLOAD's own Ok, once the program is in
  }
  REQUIRE(loaded);
  type(*fresh, "RUN\n");
  run(*fresh, 100);
  const auto screen = screen_text(*fresh);
  INFO(screen);
  CHECK(has_codes(screen_codes(*fresh), {0x00, 0x00, 0x14, 0x12}));
}

TEST_CASE("SVI: a run is deterministic and a savestate halfway replays it (local)", "[svi][local]") {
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

TEST_CASE("SVI: dump the screen (tool, local)", "[.svidump]") {
  auto s = boot();
  run(*s, 450);
  auto* vram = domain(*s, "VRAM");
  auto* regs = domain(*s, "VDP Registers");
  std::fprintf(stderr, "regs:");
  for (int r = 0; r < 9; ++r) {
    std::fprintf(stderr, " %02X", regs->peek(static_cast<std::uint64_t>(r)));
  }
  std::fprintf(stderr, "\n");
  const std::uint64_t base = static_cast<std::uint64_t>(regs->peek(2) & 0x0F) << 10;
  const int width = (regs->peek(1) & 0x10) != 0 ? 40 : 32;
  for (int row = 0; row < 24; ++row) {
    std::fprintf(stderr, "%2d:", row);
    for (int col = 0; col < width; ++col) {
      std::fprintf(stderr, " %02X", vram->peek((base + static_cast<std::uint64_t>(row * width + col)) & 0x3FFF));
    }
    std::fprintf(stderr, "\n");
  }
}

namespace {

// A tiny Z80 assembler for the disk test's cartridge: absolute and relative jumps by label.
struct Asm {
  std::vector<std::uint8_t> code;
  std::map<std::string, int> labels;
  std::vector<std::pair<int, std::string>> absolute, relative;

  void label(const std::string& name) { labels[name] = static_cast<int>(code.size()); }
  void bytes(std::initializer_list<int> values) {
    for (const int v : values) {
      code.push_back(static_cast<std::uint8_t>(v));
    }
  }
  void address(int op, const std::string& where) {
    bytes({op});
    absolute.emplace_back(static_cast<int>(code.size()), where);
    bytes({0, 0});
  }
  void jump(int op, const std::string& where) {
    bytes({op});
    relative.emplace_back(static_cast<int>(code.size()), where);
    bytes({0});
  }
  void out(int port) { bytes({0xD3, port}); }
  void build() {
    for (const auto& [at, where] : absolute) {
      const int target = labels.at(where);
      code[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(target & 0xFF);
      code[static_cast<std::size_t>(at + 1)] = static_cast<std::uint8_t>(target >> 8);
    }
    for (const auto& [at, where] : relative) {
      const int delta = labels.at(where) - (at + 1);
      code[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(delta & 0xFF);
    }
    code.resize(0x8000, 0xFF);
  }
};

std::vector<std::uint8_t> disk_probe() {
  Asm a;
  a.bytes({0xF3});                 // di
  a.bytes({0x31, 0x00, 0xFF});     // ld sp,&FF00
  a.bytes({0x3E, 0x01});           // ld a,1
  a.out(0x38);                     // density: single, as track 0 is; side 0
  a.bytes({0x3E, 0x05});           // ld a,5
  a.out(0x34);                     // drive 0, its motor on
  a.bytes({0xAF});
  a.out(0x30);                     // restore
  a.address(0xCD, "wait_int");     // call wait_int
  a.bytes({0xDB, 0x30});           // in a,(&30): status
  a.bytes({0x3E, 0x01});           // ld a,1
  a.out(0x32);                     // sector register
  a.bytes({0xAF});
  a.out(0x31);                     // track register
  a.bytes({0x3E, 0x80});           // read sector
  a.out(0x30);
  a.bytes({0x21, 0x00, 0x90});     // ld hl,&9000
  a.bytes({0x06, 0x80});           // ld b,128
  a.label("read_byte");
  a.address(0xCD, "wait_drq");
  a.bytes({0xDB, 0x33});           // in a,(&33)
  a.bytes({0x77});                 // ld (hl),a
  a.bytes({0x23, 0x05});           // inc hl; dec b
  a.jump(0x20, "read_byte");       // jr nz,read_byte
  a.address(0xCD, "wait_int");
  a.bytes({0xDB, 0x30});           // status
  a.bytes({0x32, 0x00, 0x93});     // ld (&9300),a (the read's status)
  a.bytes({0x21, 0x00, 0x90});     // ld hl,&9000
  a.bytes({0x11, 0x00, 0x91});     // ld de,&9100
  a.bytes({0x01, 0x80, 0x00});     // ld bc,128
  a.bytes({0xED, 0xB0});           // ldir (sector 1's bytes into the write buffer)
  a.bytes({0x3E, 0x02});
  a.out(0x32);                     // sector 2
  a.bytes({0x3E, 0xA0});           // write sector
  a.out(0x30);
  a.bytes({0x21, 0x00, 0x91});     // ld hl,&9100
  a.bytes({0x06, 0x80});
  a.label("write_byte");
  a.address(0xCD, "wait_drq");
  a.bytes({0x7E});                 // ld a,(hl)
  a.out(0x33);                     // out (&33),a
  a.bytes({0x23, 0x05});           // inc hl; dec b
  a.jump(0x20, "write_byte");
  a.address(0xCD, "wait_int");
  a.bytes({0xDB, 0x30});           // status
  a.bytes({0x32, 0x01, 0x93});     // ld (&9301),a (the write's status)
  a.bytes({0x3E, 0x42});
  a.bytes({0x32, 0x00, 0x92});     // ld (&9200),a
  a.bytes({0x76});                 // halt
  a.label("wait_drq");
  a.bytes({0xDB, 0x34});           // in a,(&34)
  a.bytes({0xE6, 0x40});           // and &40
  a.jump(0x28, "wait_drq");        // jr z,wait_drq
  a.bytes({0xC9});
  a.label("wait_int");
  a.bytes({0xDB, 0x34});
  a.bytes({0xE6, 0x80});           // and &80
  a.jump(0x28, "wait_int");
  a.bytes({0xC9});
  a.build();
  return a.code;
}

} // namespace

TEST_CASE("SVI: BASIC prints through the SV-802 (local)", "[svi][printer][local]") {
  const auto without = boot("328", {{"printer", "None"}});
  CHECK(without->core().service<emu::Printer>() == nullptr);
  auto session = boot("328", {{"printer", "SV-802"}});
  auto* printer = session->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  run(*session, 200);
  type(*session, "LPRINT 6*7");
  std::string text;
  auto input = session->make_input();
  for (int frame = 0; frame < 60; ++frame) {
    input.clear();
    if (frame < 4) {
      input.set_pressed(*session->controller().find_button("Key Return"), true);
    }
    session->run_frame(input);
    for (const std::uint8_t byte : printer->printed()) {
      text += static_cast<char>(byte);
    }
  }
  CHECK(text == " 42 \r\n");
}

TEST_CASE("SVI: the SV-801 reads a sector and writes one back (local)", "[svi][disk][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  auto s = boot("328", {{"disk_drives", "1"}});
  REQUIRE(s->core().service<emu::DriveActivity>() != nullptr);
  std::vector<std::uint8_t> image(172032, 0);
  for (int i = 0; i < 128; ++i) {
    image[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(0xA0 + i);
  }
  s->insert_media(2, image, "blank.dsk");
  const auto rom = disk_probe();
  s->insert_media(0, rom, "probe.bin");
  run(*s, 300);
  auto* bus = domain(*s, "System Bus");
  // the sector read: the pattern the image's track 0 sector 1 held
  bool read_ok = true;
  for (int i = 0; i < 128; ++i) {
    read_ok = read_ok && bus->peek(static_cast<std::uint64_t>(0x9000 + i)) == static_cast<std::uint8_t>(0xA0 + i);
  }
  CHECK(read_ok);
  INFO("statuses " << std::hex << static_cast<int>(bus->peek(0x9300)) << " "
                   << static_cast<int>(bus->peek(0x9301)) << " first " << static_cast<int>(bus->peek(0x9000)) << " "
                   << static_cast<int>(bus->peek(0x9001)) << " cyl " << std::dec
                   << s->core().service<emu::DiskInfo>()->disk_live(0).cylinder);
  CHECK(bus->peek(0x9200) == 0x42);
  const auto written = s->core().service<emu::MediaBay>()->written(2, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "dsk");
  REQUIRE(written->image.size() == 172032);
  // the pattern survived in sector 1, and the probe's copy of it went into sector 2
  bool kept = true, written_ok = true;
  for (int i = 0; i < 128; ++i) {
    kept = kept && written->image[static_cast<std::size_t>(i)] == static_cast<std::uint8_t>(0xA0 + i);
    written_ok = written_ok &&
                 written->image[static_cast<std::size_t>(128 + i)] == static_cast<std::uint8_t>(0xA0 + i);
  }
  CHECK(kept);
  CHECK(written_ok);
  const auto& drives = s->core().service<emu::DriveActivity>()->drives();
  REQUIRE(drives.size() == 1);
  CHECK(drives[0].kind == "5.25inch");
}

// A survey (hidden, local): every TOSEC cartridge, 900 frames each, printing what each drew.
TEST_CASE("SVI: survey the cartridges (local)", "[.sviroms]") {
  if (!std::filesystem::exists(kBinDir)) {
    SKIP("no cartridges to survey");
  }
  for (const auto& entry : std::filesystem::directory_iterator(kBinDir)) {
    if (entry.path().extension() != ".zip") {
      continue;
    }
    auto s = boot();
    std::string error;
    try {
      s->insert_media(0, read_tosec(entry.path()), entry.path().filename().string());
    } catch (const std::exception& e) {
      error = e.what();
    }
    int drawn = 0;
    for (int f = 0; f < 900; f += 100) {
      run(*s, 100);
      drawn = std::max(drawn, f >= 100 ? non_backdrop(*s) : 0);
    }
    std::fprintf(stderr, "%-55s %6d %s\n", entry.path().filename().string().c_str(), drawn, error.c_str());
  }
}

TEST_CASE("SVI: a cartridge runs (local)", "[svi][local]") {
  const auto rom = read_tosec(kBinDir / "Flipper Slipper (1983)(Spectravideo).zip");
  auto s = boot();
  s->insert_media(0, rom, "Flipper Slipper.bin");
  int drawn = 0;
  for (int f = 0; f < 600; f += 100) {
    run(*s, 100);
    drawn = std::max(drawn, f >= 100 ? non_backdrop(*s) : 0);
  }
  INFO(screen_text(*s));
  CHECK(drawn > 100);
  CHECK(s->core().service<emu::CartridgeInfo>()->cartridge_report().has_value());
}

namespace {

struct Loaded {
  int frames = -1;                    // until the tape stopped
  std::vector<std::uint8_t> listing;  // the screen after LIST: the program the load put in
};

// Types a CLOAD line and waits for BASIC's prompt; the data block's bytes are read from the machine.
Loaded cload(const std::filesystem::path& zip, std::initializer_list<std::pair<const char*, const char*>> settings,
             int limit) {
  auto s = boot("328", settings);
  REQUIRE(frames_to_ready(*s, 450) > 0);
  const auto image = read_tosec(zip);
  s->insert_media(1, image, zip.filename().string());
  type(*s, "CLOAD\n");
  Loaded out;
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  bool played = false;
  for (int frame = 0; frame < limit; ++frame) {
    run(*s, 1);
    // the BIOS turns the cassette's motor on for the load and off when its last block has gone by
    if (deck->playing()) {
      played = true;
    } else if (played) {
      out.frames = frame;
      break;
    }
  }
  run(*s, 20);
  type(*s, "LIST\n");
  run(*s, 40);
  out.listing = screen_codes(*s);
  return out;
}

} // namespace

// The BIOS's own reader takes a CAS's blocks from the signal: in real time and accelerated, to the same memory.
TEST_CASE("SVI: a CAS tape loads in real time and accelerated (local)", "[svi][tape][local]") {
  const auto zip = kCasDir / "Armoured Assault (1983)(Spectravideo)[CLOAD + RUN].zip";
  if (!have_bios() || !std::filesystem::exists(zip)) {
    SKIP("needs the SVI BIOS and a CAS tape in tests/data/local");
  }
  const auto real = cload(zip, {{"accelerate_loaders", "false"}}, 24000);
  const auto fast = cload(zip, {}, 24000);
  INFO("real " << real.frames << ", accelerated " << fast.frames);
  REQUIRE(real.frames > 0);
  REQUIRE(fast.frames > 0);
  CHECK(fast.frames < real.frames * 3 / 4);
  CHECK(fast.listing == real.listing);
}

// ---- the SV-801 with real software (local media) ----

// The drive reads at its own speed, so what a program does with a disk takes as long as it takes: runs until `text` is
// on the screen, or for a minute, and on to the prompt after it.
bool shows(host::Session& s, const std::string& text) {
  for (int i = 0; i < 60 && !screen_has(s, text); ++i) {
    run(s, 50);
  }
  run(s, 150);
  return screen_has(s, text);
}

TEST_CASE("SVI: Disk BASIC boots, lists files, runs DEMO1 and saves a file (local)", "[svi][disk][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  if (!std::filesystem::exists(kFloppyDir / "diskbas.zip")) {
    SKIP("no SVI disk images in tests/data/local/svi");
  }
  const auto image = disk_image("diskbas.zip", "diskbasic10.dsk");
  REQUIRE(image.size() == 346112);
  auto s = boot("328", {{"disk_drives", "1"}});
  s->insert_media(2, image, "diskbasic10.dsk");
  CHECK(shows(*s, "Disk version 1.0"));
  INFO(screen_text(*s));

  type(*s, "files\n");
  CHECK(shows(*s, "sysgen.bas"));
  INFO(screen_text(*s));

  type(*s, "save \"1:test\"\n");
  run(*s, 2000);
  type(*s, "files\n");
  run(*s, 200);
  INFO(screen_text(*s));
  CHECK(count_codes(screen_codes(*s), "test") >= 2);  // the SAVE line and the directory entry

  const auto saved = s->written_media();
  REQUIRE_FALSE(saved.empty());
  CHECK(saved.front().extension == "dsk");
  CHECK(saved.front().image.size() == 346112);
  CHECK(saved.front().image != image);

  // Reset: the machine boots Disk BASIC from the disk again and the file is still there.
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Reset"), true);
  for (int i = 0; i < 4; ++i) {
    s->run_frame(in);
  }
  run(*s, 4);
  run(*s, 400);
  type(*s, "files\n");
  CHECK(shows(*s, "test"));
  INFO(screen_text(*s));
  CHECK(screen_has(*s, "sysgen.bas"));

  // A program loads and runs: DEMO1 switches the VDP out of the text mode and draws its picture.
  type(*s, "load \"1:demo1\"\n");
  run(*s, 2000);
  type(*s, "run\n");
  run(*s, 300);
  auto* regs = domain(*s, "VDP Registers");
  REQUIRE(regs != nullptr);
  CHECK((regs->peek(1) & 0x10) == 0);
  CHECK(non_backdrop(*s) > 20000);
}

TEST_CASE("SVI: Disk BASIC formats a disk, saves a program and loads it back (local)", "[svi][disk][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  if (!std::filesystem::exists(kFloppyDir / "diskbas.zip")) {
    SKIP("no SVI disk images in tests/data/local/svi");
  }
  const auto image = disk_image("diskbas.zip", "diskbasic10.dsk");
  REQUIRE(image.size() == 346112);
  auto source = boot("328", {{"disk_drives", "1"}});
  source->insert_media(2, image, "diskbasic10.dsk");
  REQUIRE(shows(*source, "Disk version 1.0"));

  type(*source, "dskfmt\n");
  run(*source, 1000);
  type(*source, "10 print 42\n");
  run(*source, 100);
  type(*source, "save \"1:test\"\n");
  run(*source, 2000);

  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(2, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "dsk");
  CHECK(written->image != image);

  auto destination = boot("328", {{"disk_drives", "1"}});
  destination->insert_media(2, written->image, "formatted.dsk");
  REQUIRE(shows(*destination, "Disk version 1.0"));
  type(*destination, "load \"1:test\"\n");
  run(*destination, 2000);
  type(*destination, "run\n");
  CHECK(shows(*destination, "42"));
  INFO(screen_text(*destination));
}

TEST_CASE("SVI: CP/M boots, runs STAT, saves a file and reads it back (local)", "[svi][disk][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  if (!std::filesystem::exists(kFloppyDir / "cpm222ss.zip")) {
    SKIP("no SVI disk images in tests/data/local/svi");
  }
  const auto image = disk_image("cpm222ss.zip", "cpmss.dsk");
  REQUIRE(image.size() == 172032);
  auto s = boot("328", {{"disk_drives", "1"}});
  s->insert_media(2, image, "cpmss.dsk");
  CHECK(shows(*s, "CP/M-80"));
  INFO(screen_text(*s));

  type(*s, "dir\n");
  CHECK(shows(*s, "ASM"));
  INFO(screen_text(*s));

  type(*s, "stat\n");
  CHECK(shows(*s, "R/W"));
  INFO(screen_text(*s));

  type(*s, "save 1 test.com\n");
  run(*s, 2000);
  type(*s, "dir\n");
  CHECK(shows(*s, "TEST"));
  INFO(screen_text(*s));

  const auto saved = s->written_media();
  REQUIRE_FALSE(saved.empty());
  CHECK(saved.front().extension == "dsk");
  CHECK(saved.front().image.size() == 172032);
  CHECK(saved.front().image != image);

  // The changed image comes out through written() and boots with the file in it.
  auto t = boot("328", {{"disk_drives", "1"}});
  t->insert_media(2, saved.front().image, "cpmss.dsk");
  CHECK(shows(*t, "CP/M-80"));
  type(*t, "dir\n");
  CHECK(shows(*t, "TEST"));
  INFO(screen_text(*t));
}

TEST_CASE("SVI: ZCPR3 and CP/M use the 80-column card (local)", "[svi][disk][local]") {
  if (!have_bios() || !std::filesystem::exists(kLocal / "firmware/svi/sv806.ic27")) {
    SKIP("no SVI BIOS or SV-806 character ROM in tests/data/local/firmware");
  }
  if (!std::filesystem::exists(kFloppyDir / "zcpr3.zip") || !std::filesystem::exists(kFloppyDir / "cpm222ss.zip")) {
    SKIP("no SVI disk images in tests/data/local/svi");
  }
  for (const auto& [zip, entry, greeting] :
       {std::tuple{"zcpr3.zip", "zcpr3.dsk", "Z-CPR3"}, std::tuple{"cpm222ss.zip", "cpmss.dsk", "Revision 2.22"}}) {
    INFO(zip);
    auto s = boot("328", {{"disk_drives", "1"}, {"text_card", "English"}});
    s->insert_media(2, disk_image(zip, entry), entry);
    run(*s, 700);
    auto* memory = s->core().service<emu::MemoryDomains>()->find("80-column RAM");
    REQUIRE(memory != nullptr);
    std::string text;
    for (std::uint64_t a = 0; a < memory->size(); ++a) {
      text += static_cast<char>((memory->peek(a) & 0x7F) + 0x20); // the card's codes begin with the space
    }
    CHECK(text.find(greeting) != std::string::npos);
    CHECK(s->core().video().width == 704);
  }
}

TEST_CASE("SVI: CP/M 2.24 boots from the double-sided .dsk and the .imd image (local)", "[svi][disk][local]") {
  if (!have_bios()) {
    SKIP("no SVI BIOS in tests/data/local/firmware");
  }
  if (!std::filesystem::exists(kFloppyDir / "cpm224ds.zip") || !std::filesystem::exists(kFloppyDir / "cpm224dd.zip")) {
    SKIP("no SVI disk images in tests/data/local/svi");
  }
  for (const auto& [zip, entry, size] :
       {std::tuple{"cpm224ds.zip", "cpmds.dsk", std::size_t{346112}},
        std::tuple{"cpm224dd.zip", "cpm224dd.imd", std::size_t{197368}}}) {
    INFO(zip);
    const auto image = disk_image(zip, entry);
    REQUIRE(image.size() == size);
    auto s = boot("328", {{"disk_drives", "1"}});
    s->insert_media(2, image, entry);
    CHECK(shows(*s, "2.24"));
    INFO(screen_text(*s));
    type(*s, "dir\n");
    CHECK(shows(*s, "ASM"));
  }
}
