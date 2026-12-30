// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MSX core: C-BIOS (shipped) starts; each model's own BIOS (local firmware) boots to MSX BASIC's "Ok" and BASIC
// runs what is typed through the keys the host binds; a run is deterministic and a savestate halfway carries on to
// the same frames; cartridges' mappers are guessed and run; tapes load through the BIOS, in real time, accelerated
// and flash-loaded, to the same memory.

#include "cores/msx/cartridge.h"
#include "cores/registry.h"
#include "devices/cpu/z80/z80_disassembler.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";

bool have_bios(const char* id) {
  const auto* f = cores::find_core("msx");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.id == id) {
      return fw.resolve(r).found();
    }
  }
  return false;
}

std::unique_ptr<host::Session> boot(const std::string& model = "Europe",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("msx");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  // the MSX2 makers' ROMs are local only: a test of one of those machines skips without them
  const bool local_only = model.starts_with("HB") || model.starts_with("FS") || model == "NMS8245";
  auto provider = fw.provider(f->firmware());
  o.firmware = [provider, local_only](std::string_view id) {
    auto data = provider(id);
    if (local_only && !data) {
      SKIP("The local MSX2 firmware " << id << " is absent");
    }
    return data;
  };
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

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

// The screen's text as the VDP shows it: its name table (register 2) as characters, 24 rows of 40 in the text mode or
// of 32 in the others (Japanese machines start BASIC in SCREEN 1), each row padded to 40.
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

// Types text on the international keyboard (capitals, digits, space and a few symbols; \n is RETURN).
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      press(s, {"Key Return"});
      break;
    case ' ':
      press(s, {"Key Space"});
      break;
    case '"':
      press(s, {"Key Shift", "Key Quote"});
      break;
    case '*':
      press(s, {"Key Shift", "Key 8"});
      break;
    case ':':
      press(s, {"Key Shift", "Key Semicolon"});
      break;
    case ',':
      press(s, {"Key Comma"});
      break;
    default:
      press(s, {std::string("Key ") + c});
      break;
    }
  }
}

// The frame from which BASIC waits for keys (it reads the keyboard every frame), or -1. With the disk drive fitted
// the disk ROM asks for the date first (no clock chip on an MSX1): RETURN takes the one it suggests.
int frames_to_ready(host::Session& s, int limit) {
  const auto idle = s.make_input();
  bool dated = false;
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    const auto text = screen_text(s);
    if (!dated && text.find("Enter date") != std::string::npos) {
      dated = true;
      press(s, {"Key Return"}, 3);
    }
    if (text.find("Ok") != std::string::npos) {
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

[[maybe_unused]] void save_ppm(host::Session& s, const char* path) {
  const auto v = s.core().video();
  std::FILE* f = std::fopen(path, "wb");
  if (f == nullptr) {
    return;
  }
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

const std::filesystem::path kTosec = kLocal / "msx/tosec";

} // namespace

TEST_CASE("MSX: C-BIOS (shipped) starts and shows its screen", "[msx]") {
  for (const char* model : {"Europe", "USA", "Japan"}) {
    INFO(model);
    auto s = boot(model, {{"bios", "CBIOS"}});
    run(*s, 300);
    CHECK(non_backdrop(*s) > 100);
  }
}

TEST_CASE("MSX: the frame rate follows the video chip", "[msx]") {
  auto pal = boot("Europe", {{"bios", "CBIOS"}});
  auto ntsc = boot("Japan", {{"bios", "CBIOS"}});
  const auto p = pal->core().refresh_rate(), n = ntsc->core().refresh_rate();
  CHECK(static_cast<double>(p.num) / static_cast<double>(p.den) > 50.0);
  CHECK(static_cast<double>(p.num) / static_cast<double>(p.den) < 50.3);
  CHECK(static_cast<double>(n.num) / static_cast<double>(n.den) > 59.9);
  CHECK(static_cast<double>(n.num) / static_cast<double>(n.den) < 60.0);
}

TEST_CASE("MSX: every model boots to MSX BASIC (local)", "[msx][local]") {
  for (const auto& [model, id] :
       {std::pair{"Europe", "msx.bios_eu"}, std::pair{"USA", "msx.bios_us"}, std::pair{"Japan", "msx.bios_jp"}}) {
    INFO(model);
    if (!have_bios(id)) {
      WARN("no local BIOS for " << model);
      continue;
    }
    auto s = boot(model, {{"bios", "Original"}});
    const int frame = frames_to_ready(*s, 600);
    CHECK(frame > 0);
    CHECK(screen_text(*s).find("MSX") != std::string::npos);
  }
}

TEST_CASE("MSX: BASIC runs what is typed (local)", "[msx][local]") {
  if (!have_bios("msx.bios_eu")) {
    SKIP("no European MSX BIOS in tests/data/local/firmware");
  }
  auto s = boot();
  REQUIRE(frames_to_ready(*s, 600) > 0);
  type(*s, "PRINT 6*7\n");
  run(*s, 10);
  CHECK(screen_text(*s).find(" 42 ") != std::string::npos);
}

// The recording loads back and runs. It came back as 10 PRINT 84 (one byte with its bits a place out) while CSW files
// played 0.46% fast (the reader's whole 79 T-states a sample): fixed 2026-12-21, backlog 34.
TEST_CASE("MSX: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[msx][local]") {
  if (!have_bios("msx.bios_eu")) {
    SKIP("no European MSX BIOS in tests/data/local/firmware");
  }
  auto source = boot("Europe", {{"bios", "Original"}, {"auto_tape", "false"}});
  REQUIRE(frames_to_ready(*source, 600) > 0);
  type(*source, "10 PRINT 42\n");
  run(*source, 20);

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

  auto fresh = boot("Europe", {{"bios", "Original"}, {"auto_tape", "false"}});
  REQUIRE(frames_to_ready(*fresh, 600) > 0);
  fresh->insert_media(deck->media_slot(), recorded->image, "saved.csw");
  const auto oks = [&] {
    const auto text = screen_text(*fresh);
    int n = 0;
    for (auto at = text.find("Ok"); at != std::string::npos; at = text.find("Ok", at + 1)) {
      ++n;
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
  INFO(screen_text(*fresh));
  REQUIRE(loaded);
  type(*fresh, "RUN\n");
  run(*fresh, 100);
  type(*fresh, "LIST\n");
  run(*fresh, 100);
  const auto screen = screen_text(*fresh);
  INFO(screen);
  CHECK(screen.find("42") != std::string::npos);
}

TEST_CASE("MSX: a run is deterministic and a savestate halfway replays it", "[msx]") {
  auto a = boot("Europe", {{"bios", "CBIOS"}});
  run(*a, 150);
  const auto state = a->save_state();
  run(*a, 150);
  const auto expected = a->digest();

  auto b = boot("Europe", {{"bios", "CBIOS"}});
  run(*b, 300);
  CHECK(b->digest() == expected);

  auto c = boot("Europe", {{"bios", "CBIOS"}});
  c->load_state(state);
  run(*c, 150);
  CHECK(c->digest() == expected);
}

TEST_CASE("MSX: mapper guesses", "[msx]") {
  using cores::msx::guess_mapper;
  using cores::msx::Mapper;
  std::vector<std::uint8_t> rom(0x20000, 0);
  // a Konami SCC game writes its banks at &5000, &7000, &9000, &B000
  for (std::size_t i = 0; i < 40; i += 4) {
    rom[0x100 + i * 3] = 0x32;
    rom[0x101 + i * 3] = 0x00;
    rom[0x102 + i * 3] = static_cast<std::uint8_t>(i % 8 == 0 ? 0x90 : 0xB0);
  }
  CHECK(guess_mapper(rom) == Mapper::KonamiScc);
  std::fill(rom.begin(), rom.end(), 0);
  for (std::size_t i = 0; i < 10; ++i) {
    rom[0x100 + i * 3] = 0x32;
    rom[0x101 + i * 3] = 0x00;
    rom[0x102 + i * 3] = static_cast<std::uint8_t>(i % 2 == 0 ? 0x68 : 0x78);
  }
  CHECK(guess_mapper(rom) == Mapper::Ascii8);
  std::fill(rom.begin(), rom.end(), 0);
  for (std::size_t i = 0; i < 10; ++i) {
    rom[0x100 + i * 3] = 0x32;
    rom[0x101 + i * 3] = 0xFF;
    rom[0x102 + i * 3] = 0x77;
  }
  CHECK(guess_mapper(rom) == Mapper::Ascii16);
  CHECK(guess_mapper(std::vector<std::uint8_t>(0x8000, 0)) == Mapper::Plain);
}

TEST_CASE("MSX: a Konami SCC cartridge's banks and SCC", "[msx]") {
  cores::msx::Cartridge c;
  std::vector<std::uint8_t> rom(0x20000);
  for (std::size_t i = 0; i < rom.size(); ++i) {
    rom[i] = static_cast<std::uint8_t>(i / 0x2000); // each 8K bank filled with its number
  }
  c.load(rom, cores::msx::Mapper::KonamiScc, "test");
  devices::StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  CHECK(c.read(0x4000) == 0);
  CHECK(c.read(0x6000) == 1);
  CHECK(c.read(0x8000) == 2);
  CHECK(c.read(0xA000) == 3);
  c.write(0x7000, 9, synth, 0);
  CHECK(c.read(0x6000) == 9);
  c.write(0x9000, 0x3F, synth, 0); // the SCC in
  CHECK(c.scc_enabled());
  c.write(0x9800, 0x55, synth, 0);
  CHECK(c.read(0x9800) == 0x55);
  CHECK(c.read(0x9880) == 0xFF);
  c.write(0x9000, 4, synth, 0);
  CHECK(!c.scc_enabled());
  CHECK(c.read(0x9800) == 4);
}

TEST_CASE("MSX: Konami Sound Cartridge banks RAM and switches to SCC+", "[msx]") {
  cores::msx::Cartridge c;
  c.load({}, cores::msx::Mapper::KonamiSoundSnatcher, "Sound Cartridge");
  devices::StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);

  c.write(0x5000, 2, synth, 0); // bank 0 selects RAM bank 2
  c.write(0x4001, 0x42, synth, 0);
  CHECK(c.read(0x4001) != 0x42); // writes are ignored until the mode enables bank 0
  c.write(0xBFFF, 0x01, synth, 0); // bit 0 makes bank 0 writable
  c.write(0x4001, 0x42, synth, 0);
  CHECK(c.read(0x4001) == 0x42);

  c.write(0xBFFF, 0x04, synth, 0); // bit 2 alone does not make bank 2 writable
  c.write(0x9000, 3, synth, 0);
  c.write(0x8001, 0x33, synth, 0);
  CHECK(c.read(0x8001) != 0x33);
  c.write(0xBFFF, 0x24, synth, 0); // bits 2 and 5 enable bank 2
  c.write(0x8001, 0x33, synth, 0);
  CHECK(c.read(0x8001) == 0x33);

  c.write(0xBFFF, 0x10, synth, 0); // bit 4 makes all four banks writable
  c.write(0x6001, 0x24, synth, 0);
  CHECK(c.read(0x6001) == 0x24);
  c.write(0xA001, 0x25, synth, 0);
  CHECK(c.read(0xA001) == 0x25); // bank 3 is writable through bit 4 too
}

TEST_CASE("MSX: Konami Sound Cartridge rejects out-of-range banks and switches SCC windows", "[msx]") {
  cores::msx::Cartridge c;
  c.load({}, cores::msx::Mapper::KonamiSoundSnatcher, "Sound Cartridge");
  devices::StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);

  c.write(0x5000, 8, synth, 0);
  CHECK(c.read(0x4000) == 0xFF);
  c.write(0xBFFF, 0x10, synth, 0);
  c.write(0x4001, 0x42, synth, 0);
  CHECK(c.read(0x4001) == 0xFF);

  c.write(0xBFFF, 0x00, synth, 0);
  c.write(0x9000, 0x3F, synth, 0);
  CHECK(c.scc_enabled());
  c.write(0x9800, 0x55, synth, 0);
  CHECK(c.read(0x9800) == 0x55);
  c.write(0x9000, 2, synth, 0);
  CHECK(!c.scc_enabled());

  c.write(0xBFFF, 0x20, synth, 0);
  c.write(0xB000, 0x80, synth, 0);
  CHECK(c.scc_enabled());
  c.write(0xB880, 0x66, synth, 0);
  CHECK(c.read(0xB880) == 0x66);
  c.write(0xB000, 2, synth, 0);
  CHECK(!c.scc_enabled());

  cores::msx::Cartridge sd;
  sd.load({}, cores::msx::Mapper::KonamiSoundSdSnatcher, "SD Snatcher Sound Cartridge");
  sd.write(0x5000, 7, synth, 0);
  CHECK(sd.read(0x4000) == 0xFF);
  sd.write(0x5000, 8, synth, 0);
  CHECK(sd.read(0x4000) != 0xFF);
}

TEST_CASE("MSX: Konami Sound Cartridge savestate round trip", "[msx]") {
  cores::msx::Cartridge c;
  c.load({}, cores::msx::Mapper::KonamiSoundSnatcher, "Sound Cartridge");
  devices::StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  c.write(0x5000, 2, synth, 0);
  c.write(0xBFFF, 0x31, synth, 0); // bank 0 writable, bank 2 writable in SCC+ mode
  c.write(0x4001, 0x42, synth, 0);

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  c.sync_state(writer);

  cores::msx::Cartridge restored;
  restored.load({}, cores::msx::Mapper::KonamiSoundSnatcher, "Sound Cartridge");
  auto reader = emu::StateArchive::reader(state);
  restored.sync_state(reader);
  reader.finish();
  CHECK(restored.sound_control() == 0x31);
  CHECK(restored.scc().scc_plus());
  CHECK(restored.read(0x4001) == 0x42);

  c.write(0xBFFF, 0x00, synth, 0); // SCC mode: the SCC at &9800 while bank 2 holds &3F
  c.write(0x9000, 0x3F, synth, 0);
  CHECK(c.scc_enabled());
  c.write(0x9800, 0x55, synth, 0);
  CHECK(c.read(0x9800) == 0x55);

  c.write(0xBFFF, 0x20, synth, 0); // SCC+ mode: the SCC+ at &B800 while bank 3 has bit 7 set
  c.write(0xB000, 0x80, synth, 0);
  CHECK(c.scc().scc_plus());
  CHECK(c.scc_enabled());
  c.write(0xB880, 0x7F, synth, 0);
  CHECK(c.read(0xB880) == 0x7F);
}

TEST_CASE("MSX: ASCII16 with SRAM maps its RAM past the ROM's banks", "[msx]") {
  cores::msx::Cartridge c;
  std::vector<std::uint8_t> rom(0x20000, 0xAA); // 8 banks of 16K: the RAM answers to number 8 and those above
  c.load(rom, cores::msx::Mapper::Ascii16Sram, "test");
  devices::StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  c.write(0x7000, 0x10, synth, 0); // the RAM at &8000
  c.write(0x8001, 0x42, synth, 0);
  CHECK(c.read(0x8001) == 0x42);
  CHECK(c.read(0x8801) == 0x42); // (2K, mirrored)
  CHECK(c.sram()[1] == 0x42);
  c.write(0x7000, 0x01, synth, 0);
  CHECK(c.read(0x8001) == 0xAA);
}

TEST_CASE("MSX: Koei's cartridges have four banks of SRAM", "[msx]") {
  cores::msx::Cartridge c;
  c.load(std::vector<std::uint8_t>(0x80000, 0xAA), cores::msx::Mapper::Ascii8Sram32, "test"); // 64 banks of 8K
  devices::StereoSynth synth;
  synth.set_rates(3'579'545.0, 48000.0);
  for (const std::uint8_t bank : {0, 1, 2, 3}) {
    c.write(0x7000, static_cast<std::uint8_t>(0x40 + bank), synth, 0);
    c.write(0x8001, static_cast<std::uint8_t>(0x50 + bank), synth, 0);
  }
  c.write(0x6000, 0x42, synth, 0);
  CHECK(c.read(0x4001) == 0x52);
  c.write(0x4001, 0x99, synth, 0);
  c.write(0x7800, 0x42, synth, 0);
  CHECK(c.read(0xA001) == 0x99);
  c.write(0x7800, 0x3F, synth, 0);
  CHECK(c.read(0xA001) == 0xAA);
  CHECK(c.sram().size() == 0x8000);
  CHECK(c.sram()[0x6001] == 0x53);
}

namespace {
// A cartridge whose program plays a note on the YM2413, by ports &7C and &7D or by an FM-PAC's own two addresses.
std::vector<std::uint8_t> fm_program(bool by_ports, std::size_t size) {
  std::vector<std::uint8_t> code = {'A', 'B', 0x20, 0x40}; // INIT at &4020
  code.resize(0x20);
  const auto put = [&](std::uint8_t port) {
    if (by_ports) {
      code.insert(code.end(), {0xD3, static_cast<std::uint8_t>(0x7C + port), 0x00}); // OUT (&7C),A
    } else {
      code.insert(code.end(), {0x32, static_cast<std::uint8_t>(0xF4 + port), 0x7F}); // LD (&7FF4),A
    }
  };
  code.insert(code.end(), {0xF3, 0x21, 0x40, 0x40, 0x7E, 0x23, 0xFE, 0xFF, 0x28, 0x0E}); // to HALT at &FF
  put(0);
  code.insert(code.end(), {0x7E, 0x23});
  put(1);
  code.insert(code.end(), {0x06, 30, 0x10, 0xFE, 0x18, 0xEC, 0x76}); // a pause of 30 DJNZ; the next pair
  code.resize(0x40);
  // the violin at its loudest, a note in the fourth octave, key on
  code.insert(code.end(), {0x30, 0x10, 0x10, 0xAC, 0x20, 0x18, 0xFF});
  code.resize(size, 0xFF);
  return code;
}

std::vector<std::uint8_t> fm_pac_rom() {
  auto rom = fm_program(false, 0x10000);
  constexpr std::string_view kMark = "PAC2OPLL";
  std::copy(kMark.begin(), kMark.end(), rom.begin() + 0x18);
  for (std::size_t bank = 0; bank < 4; ++bank) {
    rom[bank * 0x4000 + 0x1000] = rom[bank * 0x4000 + 0x3000] = static_cast<std::uint8_t>(0x50 + bank);
  }
  return rom;
}

int peak_of(host::Session& s, int frames) {
  const auto idle = s.make_input();
  int most = 0;
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
    for (const auto sample : s.core().audio().samples) {
      most = std::max(most, std::abs(static_cast<int>(sample)));
    }
  }
  return most;
}
} // namespace

TEST_CASE("MSX: an FM-PAC's banks, registers and battery memory", "[msx][fmpac]") {
  using cores::msx::Mapper;
  const auto rom = fm_pac_rom();
  CHECK(cores::msx::guess_mapper(rom) == Mapper::FmPac);
  devices::StereoSynth synth;
  cores::msx::Cartridge c;
  c.load(rom, Mapper::FmPac, "FM-PAC");
  CHECK(c.has_fm());
  CHECK_FALSE(c.fm_ports());
  CHECK(c.read(0x4018) == 'P');
  CHECK(c.read(0x8000) == 0xFF);
  c.write(0x7FF7, 0xFE, synth, 0);
  CHECK(c.read(0x5000) == 0x52);
  CHECK(c.read(0x7000) == 0x52);
  CHECK(c.read(0x7FF7) == 2);
  c.write(0x7FF6, 0xFF, synth, 0);
  CHECK(c.read(0x7FF6) == 0x11);
  CHECK(c.fm_ports());
  // the RAM needs both of its marks
  c.write(0x5FFE, 0x4D, synth, 0);
  CHECK(c.read(0x5000) == 0x52);
  c.write(0x5FFF, 0x69, synth, 0);
  c.write(0x5000, 0x12, synth, 0);
  CHECK(c.read(0x5000) == 0x12);
  CHECK(c.read(0x7000) == 0xFF);
  CHECK(c.sram()[0x1000] == 0x12);
  c.write(0x5FFF, 0, synth, 0);
  c.write(0x5000, 0x34, synth, 0);
  CHECK(c.read(0x5000) == 0x52);
  CHECK(c.sram()[0x1000] == 0x12);
  c.reset();
  CHECK_FALSE(c.fm_ports());
  CHECK(c.read(0x5000) == 0x50);
}

TEST_CASE("MSX: FM music from an MSX2+ and an FM-PAC, and none without", "[msx][msx2][fmpac]") {
  const auto listen = [](const char* model, const std::vector<std::uint8_t>& rom) {
    auto s = boot(model);
    s->insert_media(0, rom, "fm.rom");
    run(*s, 200);
    return peak_of(*s, 20);
  };
  CHECK(listen("CBIOS2P", fm_program(true, 0x4000)) > 1000);
  CHECK(listen("CBIOS2EU", fm_program(true, 0x4000)) < 50);
  CHECK(listen("CBIOS2EU", fm_pac_rom()) > 1000);
  CHECK(listen("CBIOS2EU", fm_program(false, 0x4000)) < 50);
}

TEST_CASE("MSX: an FM-PAC's music goes on from a savestate", "[msx][msx2][fmpac]") {
  auto s = boot("CBIOS2EU");
  s->insert_media(1, fm_pac_rom(), "fmpac.rom");
  run(*s, 220);
  const auto state = s->save_state();
  const auto idle = s->make_input();
  std::vector<std::int16_t> first, second;
  for (auto* to : {&first, &second}) {
    if (to == &second) {
      s->load_state(state);
    }
    for (int i = 0; i < 10; ++i) {
      s->run_frame(idle);
      const auto samples = s->core().audio().samples;
      to->insert(to->end(), samples.begin(), samples.end());
    }
  }
  CHECK(first == second);
}

// The setting's FM-PAC is in slot 2, gives way to a cartridge and comes back.
TEST_CASE("MSX: the FM-PAC setting (local)", "[msx][fmpac][local]") {
  if (!have_bios("msx.fmpac")) {
    SKIP("The FM-PAC's ROM is absent");
  }
  auto s = boot("CBIOS2EU", {{"fm_pac", "Slot2"}});
  auto* bay = s->core().service<emu::MediaBay>();
  CHECK(bay->queue(1) == std::vector<std::string>{"FM-PAC"});
  s->insert_media(1, fm_program(true, 0x4000), "other.rom");
  CHECK(bay->queue(1).front() != "FM-PAC");
  s->select_media(1, std::nullopt);
  CHECK(bay->queue(1) == std::vector<std::string>{"FM-PAC"});
}

// A survey (hidden; local): every ROM in VITRINE_MSX_DIR (default tests/data/local/msx/tosec/games_rom) in slot 1 of a
// European MSX, run for VITRINE_MSX_FRAMES frames (default 900); a line per ROM (its mapper, whether BASIC came up
// instead, how much of the picture is drawn) to stderr, and its picture as a PPM in VITRINE_MSX_OUT if set.
// VITRINE_MSX_ONLY picks names containing it; VITRINE_MSX_SHARD=i/n takes every n-th from the i-th (to run several).
TEST_CASE("MSX: survey the cartridges (local)", "[.msxroms]") {
  const char* out = std::getenv("VITRINE_MSX_OUT");
  const char* frames_env = std::getenv("VITRINE_MSX_FRAMES");
  const char* only = std::getenv("VITRINE_MSX_ONLY");
  const char* shard = std::getenv("VITRINE_MSX_SHARD");
  const char* dir_env = std::getenv("VITRINE_MSX_DIR");
  const char* bios = std::getenv("VITRINE_MSX_BIOS");
  const int frames = frames_env != nullptr ? std::atoi(frames_env) : 1500;
  const auto dir = dir_env != nullptr ? std::filesystem::path(dir_env) : kTosec / "games_rom";
  int shard_i = 0, shard_n = 1;
  if (shard != nullptr) {
    std::sscanf(shard, "%d/%d", &shard_i, &shard_n);
  }
  if (!std::filesystem::exists(dir)) {
    SKIP("no ROMs to survey");
  }
  std::vector<std::filesystem::path> roms;
  for (const auto& e : std::filesystem::directory_iterator(dir)) {
    if (only == nullptr || e.path().filename().string().find(only) != std::string::npos) {
      roms.push_back(e.path());
    }
  }
  std::sort(roms.begin(), roms.end());
  for (std::size_t i = 0; i < roms.size(); ++i) {
    if (static_cast<int>(i % static_cast<std::size_t>(shard_n)) != shard_i) {
      continue;
    }
    const auto& p = roms[i];
    const char* vdp = std::getenv("VITRINE_MSX_VDP"); // Real or Ideal
    const char* model = std::getenv("VITRINE_MSX_MODEL");
    const char* mapper = std::getenv("VITRINE_MSX_MAPPER");
    auto s =
        boot(model != nullptr ? model : "Europe",
             {{"cart1_mapper", mapper != nullptr ? mapper : "Automatic"},
              {"bios", bios != nullptr ? bios : "Automatic"},
              {"vdp_timing", vdp != nullptr ? vdp : "Real"},
              {"video", std::getenv("VITRINE_MSX_VIDEO") != nullptr ? std::getenv("VITRINE_MSX_VIDEO") : "Automatic"}});
    std::string error;
    try {
      const char* slot = std::getenv("VITRINE_MSX_SLOT"); // 0 (cartridge 1, the default) or 3 (drive A)
      s->insert_media(slot != nullptr ? static_cast<std::size_t>(std::atoi(slot)) : 0, read_file(p),
                      p.filename().string());
    } catch (const std::exception& e) {
      error = e.what();
    }
    // the most it drew at any of the samples (a game's screens have blank moments between them)
    int drawn = 0;
    bool dated = false;
    for (int f = 0; f < frames; f += 60) {
      run(*s, std::min(60, frames - f));
      if (!dated && screen_text(*s).find("Enter date") != std::string::npos) {
        dated = true;
        press(*s, {"Key Return"}, 3);
      }
      if (f >= 240) {
        drawn = std::max(drawn, non_backdrop(*s));
      }
    }
    if (const char* text = std::getenv("VITRINE_MSX_TYPE")) { // typed once run ('/' for RETURN), then run again
      std::string t = text;
      for (auto& c : t) {
        c = c == '/' ? '\n' : c;
      }
      type(*s, t);
      run(*s, frames);
    }
    if (std::getenv("VITRINE_MSX_SCREEN") != nullptr) {
      auto* regs = domain(*s, "VDP Registers");
      std::fprintf(stderr, "  VDP:");
      for (std::uint64_t r = 0; r < 9; ++r) {
        std::fprintf(stderr, " %02X", regs->peek(r));
      }
      std::fprintf(stderr, "\n");
      const auto screen = screen_text(*s);
      for (std::size_t r = 0; r < 24; ++r) {
        std::fprintf(stderr, "  |%s|\n", screen.substr(r * 40, 40).c_str());
      }
    }
    const auto* info = s->core().service<emu::CartridgeInfo>();
    const auto report = info != nullptr ? info->cartridge_report() : std::nullopt;
    const auto final_text = screen_text(*s);
    const bool basic = final_text.find("Ok") != std::string::npos;
    const bool reset = final_text.find("Microsoft") != std::string::npos; // (back at the BIOS's banner: it crashed)
    std::fprintf(stderr, "%-90s | %-22s | %s | %6d %s\n", p.filename().string().c_str(),
                 report ? report->type.c_str() : "-",
                 basic        ? "BASIC"
                 : reset      ? "RESET"
                 : drawn < 50 ? "BLANK"
                              : "ok   ",
                 drawn, error.c_str());
    if (out != nullptr) {
      const auto name = std::filesystem::path(out) / (p.stem().string() + ".ppm");
      save_ppm(*s, name.string().c_str());
    }
  }
}

namespace {

const std::filesystem::path kLazerBykes = kTosec / "games_cas/Lazer Bykes (1985)(PSS)(GB)[BLOAD'CAS-',R].cas";

struct Loaded {
  int frames = -1;                 // until BASIC said "Ok" again
  std::vector<std::uint8_t> bytes; // what the BLOAD put in memory
};

// BLOAD "CAS:" (without running it): the frames it takes, and the bytes it loaded (where the file's own header says).
Loaded bload(std::initializer_list<std::pair<const char*, const char*>> settings, int limit) {
  auto s = boot("Europe", settings);
  REQUIRE(frames_to_ready(*s, 600) > 0);
  const auto image = read_file(kLazerBykes);
  s->insert_media(2, image, kLazerBykes.filename().string());
  type(*s, "CLS\n");
  run(*s, 10);
  type(*s, "BLOAD\"CAS:\"\n");
  Loaded out;
  for (int frame = 0; frame < limit; ++frame) {
    run(*s, 1);
    const auto text = screen_text(*s);
    const auto typed = text.find("bload");
    if (typed != std::string::npos && text.find("Ok", typed) != std::string::npos) {
      out.frames = frame;
      break;
    }
  }
  if (out.frames < 0) {
    const auto text = screen_text(*s);
    for (std::size_t r = 0; r < 24; ++r) {
      WARN(text.substr(r * 40, 40));
    }
  }
  // the data block (after the second marker): start, end, run address, then the bytes
  const std::size_t data = 8 + 16 + 8; // (the header block: ten &D0, six of name; then the marker)
  const int start = image[data] | (image[data + 1] << 8), end = image[data + 2] | (image[data + 3] << 8);
  auto* bus = domain(*s, "System Bus");
  for (int a = start; a <= end; ++a) {
    out.bytes.push_back(bus->peek(static_cast<std::uint64_t>(a)));
  }
  return out;
}

} // namespace

// The BIOS reads a CAS file's blocks from the signal: in real time, accelerated (its timing loops' passes before each
// edge made at once) and flash-loaded (TAPION and TAPIN answered from the file), to the same bytes.
TEST_CASE("MSX: a CAS tape loads in real time, accelerated and flash-loaded, to the same memory (local)",
          "[msx][tape][local]") {
  if (!have_bios("msx.bios_eu") || !std::filesystem::exists(kLazerBykes)) {
    SKIP("needs the European BIOS and Lazer Bykes in tests/data/local");
  }
  const auto real = bload({{"accelerate_loaders", "false"}}, 4000);
  const auto fast = bload({}, 4000);
  const auto flash = bload({{"flash_load", "true"}, {"accelerate_loaders", "false"}}, 4000);
  INFO("real " << real.frames << ", accelerated " << fast.frames << ", flash " << flash.frames);
  REQUIRE(real.frames > 0);
  CHECK(real.frames > 1500);
  CHECK(fast.frames > 0);
  CHECK(fast.frames < real.frames * 3 / 4);
  CHECK(flash.frames > 0);
  CHECK(flash.frames < 100);
  CHECK(real.bytes.size() > 1000);
  const bool fast_same = fast.bytes == real.bytes, flash_same = flash.bytes == real.bytes;
  CHECK(fast_same);
  CHECK(flash_same);
}

// A tool (hidden): disassembles VITRINE_DIS_FILE as if at VITRINE_DIS_BASE (hex), from VITRINE_DIS_FROM to
// VITRINE_DIS_TO (hex), to stdout: for reading a ROM's code.
TEST_CASE("MSX: disassemble a file (tool)", "[.msxdis]") {
  const char* file = std::getenv("VITRINE_DIS_FILE");
  if (file == nullptr) {
    SKIP("set VITRINE_DIS_FILE");
  }
  const auto bytes = read_file(file);
  const auto hex = [](const char* name, unsigned def) {
    const char* v = std::getenv(name);
    return v != nullptr ? static_cast<unsigned>(std::strtoul(v, nullptr, 16)) : def;
  };
  const unsigned base = hex("VITRINE_DIS_BASE", 0x4000), from = hex("VITRINE_DIS_FROM", base),
                 to = hex("VITRINE_DIS_TO", from + 0x40);
  const auto peek = [&](std::uint16_t a) -> std::uint8_t {
    const auto i = static_cast<std::size_t>(static_cast<std::uint16_t>(a - base));
    return i < bytes.size() ? bytes[i] : 0xFF;
  };
  for (unsigned a = from; a < to;) {
    const auto d = devices::disassemble_z80(static_cast<std::uint16_t>(a), peek);
    std::printf("%04X  %s\n", a, d.text.c_str());
    a += static_cast<unsigned>(std::max(1, d.length));
  }
}

namespace {

const std::filesystem::path kBinaryLand = kTosec / "games_dsk/Binary Land (1984)(Kuma Computers)(GB).dsk";

bool have_disk() { return have_bios("msx.bios_eu") && have_bios("msx.disk") && std::filesystem::exists(kBinaryLand); }

} // namespace

// The disk ROM (in slot 3-3) boots a disk's AUTOEXEC.BAS, which loads and runs the game: Binary Land leaves BASIC's
// text screen for its own picture, and its loader's POKE -1,&HAA (all pages on 3-2, where the RAM is) keeps it running.
TEST_CASE("MSX: a disk boots its game through Disk BASIC (local)", "[msx][disk][local]") {
  if (!have_disk()) {
    SKIP("needs the European BIOS, a disk ROM and Binary Land in tests/data/local");
  }
  auto s = boot();
  s->insert_media(3, read_file(kBinaryLand), kBinaryLand.filename().string());
  int drawn = 0; // (the most drawn: the game has blank moments between its screens)
  for (int f = 0; f < 2000; f += 100) {
    run(*s, 100);
    drawn = std::max(drawn, f >= 500 ? non_backdrop(*s) : 0);
  }
  const auto text = screen_text(*s);
  CHECK(text.find("Ok") == std::string::npos);
  CHECK(text.find("Microsoft") == std::string::npos); // (not back at the BIOS's banner)
  INFO("drawn " << drawn);
  CHECK(drawn > 150);
  const auto* drives = s->core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  CHECK(drives->drives().size() == 1);
}

// With the interface in cartridge slot 2 the RAM has slot 3 to itself: Hype's loader switches it in with the main slot
// register alone.
TEST_CASE("MSX: a disk interface in cartridge slot 2 (local)", "[msx][disk][local]") {
  const auto hype = kTosec / "games_dsk/Hype (1987)(Methodic Solutions)(NL)[h MSX Files].dsk";
  if (!have_disk() || !std::filesystem::exists(hype)) {
    SKIP("needs the European BIOS, a disk ROM and Hype in tests/data/local");
  }
  auto s = boot("Europe", {{"disk_interface", "Slot2"}});
  s->insert_media(3, read_file(hype), hype.filename().string());
  run(*s, 1200);
  CHECK(screen_text(*s).find("Disk offline") == std::string::npos);
  CHECK(non_backdrop(*s) > 150);
}

// SAVE onto the disk goes through the WD2793 into the image: FILES lists it, and the disk is offered back written.
TEST_CASE("MSX: BASIC saves a program to disk (local)", "[msx][disk][local]") {
  if (!have_disk()) {
    SKIP("needs the European BIOS, a disk ROM and Binary Land in tests/data/local");
  }
  auto s = boot();
  REQUIRE(frames_to_ready(*s, 900) > 0);
  s->insert_media(3, read_file(kBinaryLand), kBinaryLand.filename().string());
  type(*s, "10 PRINT 42\n");
  type(*s, "SAVE\"TEST\"\n");
  run(*s, 300);
  type(*s, "FILES\n");
  run(*s, 200);
  const auto text = screen_text(*s);
  const bool listed = text.find("TEST") != std::string::npos && text.find("BINARYL") != std::string::npos;
  if (!listed) {
    for (std::size_t r = 0; r < 24; ++r) {
      WARN("|" << text.substr(r * 40, 40) << "|");
    }
  }
  CHECK(listed);
  CHECK(s->core().service<emu::MediaBay>()->written(3, 0).has_value());
}

// A tool (hidden): runs VITRINE_MSX_FILE in slot VITRINE_MSX_SLOT (default 3, drive A) and, once past
// VITRINE_MSX_FROM frames (default 600), stops when the CPU reaches &0000 (a crash into the reset vector), printing
// the last 3000 instructions traced.
TEST_CASE("MSX: find a crash to &0000 (tool)", "[.msxcrash]") {
  const char* file = std::getenv("VITRINE_MSX_FILE");
  if (file == nullptr) {
    SKIP("set VITRINE_MSX_FILE");
  }
  const char* slot = std::getenv("VITRINE_MSX_SLOT");
  const char* from = std::getenv("VITRINE_MSX_FROM");
  auto s = boot();
  s->insert_media(slot != nullptr ? static_cast<std::size_t>(std::atoi(slot)) : 3, read_file(file), "media");
  run(*s, from != nullptr ? std::atoi(from) : 600);
  std::vector<std::string> ring(3000);
  std::size_t at = 0;
  bool hit = false;
  auto* tracer = s->core().service<emu::Tracer>();
  tracer->set_trace_sink([&](const emu::TraceLine& l) {
    if (hit) {
      return;
    }
    if (const char* skip = std::getenv("VITRINE_MSX_SKIP"); skip != nullptr && l.disassembly.rfind(skip, 0) == 0) {
      return; // (an idle loop's line, left out)
    }
    ring[at++ % ring.size()] = l.disassembly + " " + l.registers;
    if (l.disassembly.rfind("0000:", 0) == 0) {
      hit = true;
    }
  });
  for (int f = 0; f < 3000 && !hit; ++f) {
    run(*s, 1);
  }
  tracer->set_trace_sink({});
  std::printf("hit %d at frame %llu\n", hit ? 1 : 0, static_cast<unsigned long long>(s->core().counters().frame));
  for (std::size_t i = 0; i < ring.size(); ++i) {
    std::printf("%s\n", ring[(at + i) % ring.size()].c_str());
  }
}

// ---- the MSX2 and MSX2+ ----

// Each C-BIOS model draws its logo, and a state saved after it replays to the same picture.
TEST_CASE("MSX2 C-BIOS screens and replay", "[msx][msx2]") {
  for (const char* model : {"CBIOS2EU", "CBIOS2JP", "CBIOS2P"}) {
    CAPTURE(model);
    auto s = boot(model);
    run(*s, 240);
    CHECK(non_backdrop(*s) > 100);
    const auto state = s->save_state();
    run(*s, 20);
    const auto expected = s->digest();
    s->load_state(state);
    run(*s, 20);
    CHECK(expected == s->digest());
  }
}

// Each maker's machine reaches BASIC's Ok and answers PRINT 6*7 typed on its keyboard (the * from the keypad).
TEST_CASE("MSX2 BASIC keyboard (local)", "[msx][msx2][local]") {
  for (const char* model : {"NMS8245", "HBF1XD", "FSA1", "FSA1WX", "HBF1XV"}) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      const int frame = frames_to_ready(*s, 950); // (the HB-F1XD looks for its disk drive for a while)
      INFO(screen_text(*s));
      REQUIRE(frame > 0);
      type(*s, "PRINT 6");
      press(*s, {"Key Pad *"});
      type(*s, "7\n");
      run(*s, 15);
      INFO(screen_text(*s));
      CHECK(screen_text(*s).find(" 42 ") != std::string::npos);
    }
  }
}

namespace {

const auto kMsx2Tosec = kLocal / "msx2/tosec-msx2/MSX MSX2 [TOSEC]";
const auto kMsx2Games = kMsx2Tosec / "MSX MSX2 - Games - [ROM] (TOSEC-v2012-04-15_CM)";
const auto kMsx2GameDisks = kMsx2Tosec / "MSX MSX2 - Games - [DSK] (TOSEC-v2012-04-15_CM)";
const auto kMsx2Applications = kMsx2Tosec / "MSX MSX2 - Applications - [DSK] (TOSEC-v2012-04-15_CM)";
constexpr const char* kAleste = "Aleste (1988)(Compile)(JP).zip";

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

} // namespace

// Aleste's cartridge (a Konami-style megaROM) on the FS-A1: the intro in Graphic 7, then after Space the game in
// Graphic 4 (R0 = 22: Graphic 4 with the line interrupt) scrolling with raster interrupts.
TEST_CASE("MSX2 Aleste passes the title and starts scrolling (local)", "[msx][msx2][local]") {
  const auto rom = read_tosec(kMsx2Games / kAleste);
  auto s = boot("FSA1");
  s->insert_media(0, rom, "aleste.rom");
  auto* regs = domain(*s, "VDP Registers");
  run(*s, 600);
  REQUIRE(regs->peek(0) == 14);
  for (int n = 0; n < 4; ++n) {
    press(*s, {"Key Space"});
    run(*s, 100);
  }
  run(*s, 200);
  CHECK(regs->peek(0) == 22);
  CHECK(regs->peek(2) == 63);
  CHECK(non_backdrop(*s) > 10000);
}

// Aleste's disk version boots on the NMS 8245 (its WD2793) to the Graphic 7 title.
TEST_CASE("MSX2 Aleste DSK boot (local)", "[msx][msx2][local][disk]") {
  const auto image = read_tosec(kMsx2GameDisks / kAleste);
  auto s = boot("NMS8245");
  s->insert_media(3, image, "aleste.dsk");
  run(*s, 2200);
  CHECK(domain(*s, "VDP Registers")->peek(0) == 14);
  CHECK(non_backdrop(*s) > 20000);
}

// MSX-DOS 1 on every machine with a drive (both controllers), and MSX-DOS 2 from its kernel cartridge.
TEST_CASE("MSX2 DOS boots (local)", "[msx][msx2][local][disk]") {
  for (const char* model : {"NMS8245", "FSA1WX", "HBF1XV", "HBF1XD"}) {
    DYNAMIC_SECTION("MSX-DOS 1 " << model) {
      const auto disk = read_tosec(kMsx2Applications / "Driver Loader v1.00 (1994)(Erix Maas).zip");
      auto s = boot(model);
      s->insert_media(3, disk, "driver.dsk");
      run(*s, 1100);
      INFO(screen_text(*s));
      CHECK(screen_text(*s).find("A>") != std::string::npos);
    }
  }
  SECTION("MSX-DOS 2") {
    const auto kernel =
        read_tosec(kMsx2Tosec / "MSX MSX2 - Firmware (TOSEC-v2012-04-15_CM)/MSX-DOS Kernel v2.20 + Disk BASIC "
                                "v2.01 (1989)(ASCII)(JP)[MSXDOS22.ROM].zip");
    const auto disk = read_tosec(kMsx2Applications / "MSX-DOS v2.20 (1988)(Microsoft)(US)[needs MegaRAM 128k].zip");
    auto s = boot("NMS8245");
    s->insert_media(0, kernel, "kernel.rom");
    s->insert_media(3, disk, "dos2.dsk");
    run(*s, 1600);
    CHECK(screen_text(*s).find("MSX-DOS version 2.20") != std::string::npos);
    CHECK(screen_text(*s).find("A:\\>") != std::string::npos);
  }
}

// A cartridge writes the memory mapper's readback into the clock's battery RAM: with 256K (16 segments) the
// page register reads back with its unused top bits set. The battery RAM comes out as save RAM (with the
// cartridges' SRAM, under hash 0) and goes back in.
TEST_CASE("MSX: a mouse in a joystick port", "[msx][mouse]") {
  // A cartridge that adds up the mouse's counts at &C000 (X) and &C001 (Y), with port 1's pins at &C002.
  std::vector<std::uint8_t> code = {
      'A',  'B',  0x10, 0x40, 0,    0,    0,    0,    0,    0,    0,    0,    0, 0, 0, 0, // INIT at &4010
      0xF3,                                                                               // DI
      0x21, 0x00, 0xC0,                                                                   // &4011: LD HL,&C000
      0xCD, 0x22, 0x40, 0x23, 0xCD, 0x22, 0x40,                                           // X; INC HL; Y
      0x7A, 0x32, 0x02, 0xC0,                                                             // the pins as last read
      0x18, 0xF0, 0x00,                                                                   // again
      0x1E, 0x1F, 0xCD, 0x39, 0x40, 0x07, 0x07, 0x07, 0x07, 0xE6, 0xF0, 0x47, // &4022: pin 8 up, the upper half to B
      0x1E, 0x0F, 0xCD, 0x39, 0x40, 0xB0, 0x4F,                               // pin 8 down, the lower half
      0x7E, 0x91, 0x77, 0xC9,                                                 // the count subtracted
      0x3E, 0x0F, 0xD3, 0xA0, 0x7B, 0xD3, 0xA1,                               // &4039: E to register 15
      0x3E, 0x0E, 0xD3, 0xA0, 0xDB, 0xA2, 0x57, 0xE6, 0x0F, 0xC9};            // register 14
  code.resize(16384);
  const auto start = [&code] {
    auto session = boot("Europe", {{"bios", "CBIOS"}, {"disk_drives", "None"}, {"mouse", "Port1"}});
    session->insert_media(0, code, "mouse.rom");
    run(*session, 240);
    return session;
  };
  const auto seen = [](host::Session& session) { // (C-BIOS leaves &F0 at &C000)
    const auto* ram = domain(session, "RAM");
    return std::array<int, 3>{static_cast<std::int8_t>(ram->peek(0xC000) - 0xF0),
                              static_cast<std::int8_t>(ram->peek(0xC001)), ram->peek(0xC002) & 0x30};
  };
  const auto move = [](host::Session& session) {
    auto input = session.make_input();
    input.set_axis(*session.controller().find_axis("Mouse X"), 3);
    input.set_axis(*session.controller().find_axis("Mouse Y"), -2);
    input.set_pressed(*session.controller().find_button("Mouse Left"), true);
    for (int frame = 0; frame < 5; ++frame) {
      session.run_frame(input);
    }
  };
  auto s = start();
  CHECK_FALSE(s->controller().find_button("P1 Up"));
  CHECK(s->controller().find_button("P2 Up"));
  CHECK(seen(*s) == std::array{0, 0, 0x30});
  move(*s);
  CHECK(seen(*s) == std::array{15, -10, 0x20});

  const auto state = s->save_state();
  move(*s);
  CHECK(seen(*s) == std::array{30, -20, 0x20});
  const auto expected = s->digest();
  auto other = start();
  other->load_state(state);
  move(*other);
  CHECK(other->digest() == expected);
}

TEST_CASE("MSX2 mapper readback and RTC battery through cartridge I/O", "[msx][msx2]") {
  auto s = boot("CBIOS2EU", {{"mapper_ram", "256"}});
  REQUIRE(domain(*s, "RAM")->size() == 262144);
  std::vector<std::uint8_t> code = {
      'A',  'B',  0x10, 0x40, 0,    0,    0,    0,    0, 0, 0, 0, 0, 0, 0, 0, // the header: INIT at &4010
      0xF3,                                                                   // DI
      0x3E, 13,   0xD3, 0xB4, 0x3E, 10,   0xD3, 0xB5, // the clock's mode: block 2 (RAM), the timer on
      0xAF, 0xD3, 0xB4,                               // register 0
      0x3E, 0x0D, 0xD3, 0xFE,                         // the mapper's page 2: segment 13
      0xDB, 0xFE, 0xD3, 0xB5,                         // its readback's low nibble into register 0
      0x3E, 1,    0xD3, 0xB4,                         // register 1
      0xDB, 0xFE, 0x0F, 0x0F, 0x0F, 0x0F, 0xD3, 0xB5, // the readback's high nibble
      0x76};                                          // HALT
  code.resize(16384);
  s->insert_media(0, code, "rtc.rom");
  run(*s, 240);
  auto* service = s->core().service<emu::SaveRam>();
  const auto battery = service->save_ram();
  REQUIRE(battery.size() == 38); // a 12-byte record header, then the 26 nibbles
  CHECK(battery[12] == 13);
  CHECK(battery[13] == 15);
  auto other = boot("CBIOS2EU");
  auto* restored = other->core().service<emu::SaveRam>();
  restored->load_save_ram(battery);
  CHECK(restored->save_ram() == battery);
  restored->load_save_ram({});
  CHECK(restored->save_ram()[12] == 0);
}

// Twinkle Star (an MSX2+ disk game) on the HB-F1XV reaches its title, in Graphic 4. (Its complaint about too many
// drives is in Graphic 6: it found four of them while the disk ROM showed twice.)
TEST_CASE("MSX2+ Twinkle Star (local)", "[msx][msx2][local][disk]") {
  const auto disk = read_tosec(kLocal / "msx2/tosec-msx2plus/MSX MSX2+ [TOSEC]/MSX MSX2+ - Games "
                                        "(TOSEC-v2012-04-15_CM)/Twinkle Star (1990)(MSX Magazine)(JP).zip");
  auto s = boot("HBF1XV");
  s->insert_media(3, disk, "twinkle.dsk");
  auto* regs = domain(*s, "VDP Registers");
  run(*s, 3400);
  CHECK(regs->peek(0) == 6);
  CHECK(non_backdrop(*s) > 5000);
}

namespace {

// The same for a Japanese (JIS) keyboard, with the symbols BASIC's CALL statements want.
void type_jis(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case '(':
      press(s, {"Key Shift", "Key 8"});
      break;
    case ')':
      press(s, {"Key Shift", "Key 9"});
      break;
    case '"':
      press(s, {"Key Shift", "Key 2"});
      break;
    case '#':
      press(s, {"Key Shift", "Key 3"});
      break;
    case '@':
      press(s, {"Key Left Bracket"});
      break;
    case '*':
      press(s, {"Key Shift", "Key Quote"});
      break;
    case ':':
      press(s, {"Key Quote"});
      break;
    default:
      type(s, std::string(1, c));
      break;
    }
  }
}

int loudest(host::Session& s, int frames) {
  const auto idle = s.make_input();
  int peak = 0;
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
    for (const auto sample : s.core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
  return peak;
}

} // namespace

// The MSX turbo R: its own BIOS starts the R800, whose BASIC answers; the FM chip and the PCM converter are heard; the
// state replays.
TEST_CASE("MSX turbo R BASIC, processors and sound (local)", "[msx][turbor][local]") {
  for (const char* model : {"FSA1ST", "FSA1GT"}) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      REQUIRE(domain(*s, "RAM")->size() == (std::string(model) == "FSA1GT" ? 0x80000 : 0x40000));
      const int frame = frames_to_ready(*s, 1500);
      INFO(screen_text(*s));
      REQUIRE(frame > 0);
      // &F347: the drives the disk ROM made room for: the one there is and the second it pretends to have
      CHECK(domain(*s, "System Bus")->peek(0xF347) == 2);
      // &002D: the generation, 3 for the turbo R
      type_jis(*s, "CLS\nPRINT 6*7\nPRINT PEEK(45)\n");
      run(*s, 15);
      INFO(screen_text(*s));
      CHECK(screen_text(*s).find(" 42 ") != std::string::npos);
      CHECK(screen_text(*s).find(" 3 ") != std::string::npos);

      const auto state = s->save_state();
      run(*s, 120);
      const auto expected = s->digest();
      s->load_state(state);
      run(*s, 120);
      CHECK(expected == s->digest());

      type_jis(*s, "SCREEN0:CALL MUSIC\n");
      run(*s, 60);
      CHECK(loudest(*s, 10) < 50);
      type_jis(*s, "PLAY#2,\"CDEFG\"\n");
      INFO(screen_text(*s));
      CHECK(loudest(*s, 60) > 500);
      run(*s, 300);
      CHECK(loudest(*s, 10) < 50);
      type_jis(*s, "CALL PCMPLAY(@0,20000,0)\n");
      CHECK(loudest(*s, 40) > 2000);
      INFO(screen_text(*s));
    }
  }
}

// &FC9E: the BIOS's clock, which its interrupt counts. It stands still while PAUSE is down.
TEST_CASE("MSX turbo R: PAUSE, and 1 held for the Z80 (local)", "[msx][turbor][local]") {
  for (const bool z80 : {false, true}) {
    DYNAMIC_SECTION((z80 ? "Z80" : "R800")) {
      auto s = boot("FSA1ST");
      auto input = s->make_input();
      if (z80) {
        input.set_pressed(s->controller().find_button("Key 1").value(), true);
      }
      for (int frame = 0; frame < 700; ++frame) {
        s->run_frame(input);
      }
      run(*s, 10);
      press(*s, {"Key Return"});
      // register 6 of the S1990: bit 5 set while the Z80 runs
      type_jis(*s, "CLS\nOUT 228,6\nPRINT (INP(229)AND 32)*3\n");
      run(*s, 15);
      INFO(screen_text(*s));
      CHECK((screen_text(*s).find(" 96 ") != std::string::npos) == z80);

      auto* bus = domain(*s, "System Bus");
      const auto passed = [&] {
        const int before = bus->peek(0xFC9E);
        run(*s, 60);
        return (bus->peek(0xFC9E) - before) & 0xFF;
      };
      CHECK(passed() == 60);
      press(*s, {"Key Pause"});
      run(*s, 5);
      CHECK(passed() == 0);
      press(*s, {"Key Pause"});
      run(*s, 5);
      CHECK(passed() == 60);
    }
  }
}

// The turbo R's own drive: MSX-DOS 1 from a disk without MSX-DOS 2, which it runs on the Z80.
TEST_CASE("MSX turbo R boots MSX-DOS 1 (local)", "[msx][turbor][local][disk]") {
  const auto disk = read_tosec(kMsx2Applications / "Driver Loader v1.00 (1994)(Erix Maas).zip");
  auto s = boot("FSA1ST");
  s->insert_media(2, disk, "driver.dsk");
  run(*s, 1100);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("A>") != std::string::npos);
}

TEST_CASE("MSX: the CAPS lamp follows PPI port C", "[msx]") {
  auto s = boot("Europe");
  auto* keyboard = s->core().service<emu::OnScreenKeyboard>();
  auto* debug = s->core().service<emu::Debuggable>();
  REQUIRE(keyboard != nullptr);
  REQUIRE(debug != nullptr);

  REQUIRE(debug->set_register("PPI C", 0xBF)); // bit 6 clear: active-low CAPS lamp lit
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key Caps"});

  REQUIRE(debug->set_register("PPI C", 0xFF)); // bit 6 set: lamp off
  CHECK(keyboard->lit_keys().empty());
}
