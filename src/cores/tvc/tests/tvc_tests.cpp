// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Videoton TV-Computer core: each model boots, leaves its boot wait with a key, answers a typed
// BASIC line, and a run is deterministic and replays from a savestate.

#include "cores/registry.h"
#include "cores/tvc/hbf.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/shelf/start_game.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";

const char* ids_for(const std::string& model) {
  if (model == "tvc64p") {
    return "tvc64p";
  }
  if (model == "tvc64p21") {
    return "tvc64p21";
  }
  if (model == "tvc64pru") {
    return "tvc64pru";
  }
  return "tvc64";
}

bool have_firmware(const std::string& model) {
  const auto* f = cores::find_core("tvc");
  host::FirmwareManager fw(kLocal / "firmware", kShipped);
  const std::string prefix = std::string(ids_for(model)) + ".";
  for (const auto& r : f->firmware()) {
    if (r.id.rfind(prefix, 0) == 0 && !fw.resolve(r).found()) {
      return false;
    }
  }
  return true;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(const std::string& model = "tvc64",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("tvc");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  o.firmware = [provider = fw.provider(f->firmware())](std::string_view id) { return provider(id); };
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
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

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 3) {
  auto in = s.make_input();
  for (const auto& n : names) {
    if (n == "Key Shift") {
      in.set_pressed(*s.controller().find_button(n), true);
    }
  }
  s.run_frame(in);
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Return"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '*') {
      if (s.controller().find_button("Key Asterisk")) {
        press(s, {"Key Asterisk"});
      } else {
        press(s, {"Key Shift", "Key Colon"}); // the Russian keyboard's
      }
    } else if (c >= 'a' && c <= 'z') {
      press(s, {std::string("Key ") + static_cast<char>(c - 'a' + 'A')});
    } else if (c >= '0' && c <= '9') {
      press(s, {std::string("Key ") + c});
    } else if (c == '.') {
      press(s, {"Key Period"});
    } else if (c == ',') {
      press(s, {"Key Comma"});
    } else if (c == '-') {
      press(s, {"Key Minus"});
    } else if (c == '"') {
      press(s, {"Key Shift", "Key 2"});
    }
  }
}

// The glyphs the firmware draws, from the main ROM's font table (space = 10 zero bytes, then '!'),
// and the screen's 32 x 24 text grid read from video RAM: each cell is two bytes a scanline, the
// high nibbles are the glyph's eight pixels.
struct Font {
  std::vector<std::uint8_t> rom;
  int base = 0;
  int size = 10; // bytes per glyph: 10 in BASIC 1.2, 9 in BASIC 2.x
};

Font read_font(host::Session& s) {
  Font f;
  auto* rom = domain(s, "ROM");
  REQUIRE(rom != nullptr);
  f.rom.resize(static_cast<std::size_t>(rom->size()));
  for (std::size_t i = 0; i < f.rom.size(); ++i) {
    f.rom[i] = rom->peek(i);
  }
  const std::array<std::uint8_t, 8> bang{0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x18, 0x00};
  for (const int size : {10, 9}) {
    for (std::size_t i = 0; i + 18 <= f.rom.size(); ++i) {
      bool zeros = true;
      for (int k = 0; k < size; ++k) {
        zeros = zeros && f.rom[i + static_cast<std::size_t>(k)] == 0;
      }
      if (!zeros) {
        continue;
      }
      if (!std::equal(bang.begin(), bang.end(), f.rom.begin() + static_cast<std::ptrdiff_t>(i + size))) {
        continue;
      }
      const int base = static_cast<int>(i) - 0x20 * size;
      if (base < 0 || base + 0x7E * size + size > static_cast<int>(f.rom.size())) {
        continue;
      }
      // 'A' and 'T' confirm the table and its glyph size.
      const auto* a = f.rom.data() + base + 0x41 * size;
      const auto* t = f.rom.data() + base + 0x54 * size;
      if (a[0] == 0x1C && a[1] == 0x3E && t[0] == 0x7E && t[1] == 0x5A) {
        f.base = base;
        f.size = size;
        return f;
      }
    }
  }
  REQUIRE(f.base > 0);
  return f;
}

std::vector<std::string> screen_text(host::Session& s, const Font& font) {
  auto* vram = domain(s, "Video RAM");
  REQUIRE(vram != nullptr);
  auto* bus = domain(s, "System Bus");
  (void)bus;
  std::vector<std::uint8_t> bytes(0x4000);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = vram->peek(i);
  }
  std::vector<std::string> lines;
  for (int row = 0; row < 24; ++row) {
    std::string line;
    for (int col = 0; col < 32; ++col) {
      std::array<std::uint8_t, 10> glyph{};
      for (int gy = 0; gy < font.size; ++gy) {
        const int y = row * 10 + 1 + gy;
        if (y >= 240) {
          break;
        }
        const auto b0 = bytes[static_cast<std::size_t>(y) * 64 + static_cast<std::size_t>(col) * 2];
        const auto b1 = bytes[static_cast<std::size_t>(y) * 64 + static_cast<std::size_t>(col) * 2 + 1];
        glyph[static_cast<std::size_t>(gy)] = static_cast<std::uint8_t>((b0 & 0xF0) | ((b1 & 0xF0) >> 4));
      }
      char matched = '?';
      bool blank = true;
      for (const auto b : glyph) {
        blank = blank && b == 0;
      }
      if (blank) {
        line += ' ';
        continue;
      }
      for (int c = 0x20; c < 0x7F; ++c) {
        bool same = true;
        for (int gy = 0; gy < font.size; ++gy) {
          same = same && glyph[static_cast<std::size_t>(gy)] ==
                             font.rom[static_cast<std::size_t>(font.base + c * font.size + gy)];
        }
        if (same) {
          matched = static_cast<char>(c);
          break;
        }
      }
      line += matched;
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    lines.push_back(line);
  }
  return lines;
}

bool screen_has(const std::vector<std::string>& lines, std::string_view needle) {
  for (const auto& l : lines) {
    if (l.find(needle) != std::string::npos) {
      return true;
    }
  }
  return false;
}

} // namespace

TEST_CASE("TVC: every model boots, waits for a key and shows its prompt (local)", "[tvc][local]") {
  for (const char* model : {"tvc64", "tvc64p", "tvc64p21", "tvc64pru"}) {
    INFO(model);
    if (!have_firmware(model)) {
      SKIP("The local TVC firmware is absent");
    }
    auto s = boot(model);
    run(*s, 320);
    press(*s, {"Key Space"});
    run(*s, 80);
    const auto font = read_font(*s);
    const auto text = screen_text(*s, font);
    INFO("screen:\n"
         << [&] {
              std::string all;
              for (const auto& l : text) {
                all += l + "\n";
              }
              return all;
            }());
    CHECK(screen_has(text, "VIDEOTON"));
    CHECK(screen_has(text, "bytes free"));
  }
}

TEST_CASE("TVC: BASIC answers PRINT 6*7 on every model (local)", "[tvc][local]") {
  for (const char* model : {"tvc64", "tvc64p", "tvc64pru"}) {
    INFO(model);
    if (!have_firmware(model)) {
      SKIP("The local TVC firmware is absent");
    }
    auto s = boot(model);
    run(*s, 320);
    press(*s, {"Key Space"});
    run(*s, 80);
    type(*s, "print 6*7\n");
    run(*s, 40);
    const auto font = read_font(*s);
    const auto text = screen_text(*s, font);
    INFO("screen:\n"
         << [&] {
              std::string all;
              for (const auto& l : text) {
                all += l + "\n";
              }
              return all;
            }());
    CHECK(screen_has(text, "42"));
  }
}

TEST_CASE("TVC: LPRINT goes to the printer on every model (local)", "[tvc][local]") {
  for (const char* model : {"tvc64", "tvc64p", "tvc64pru"}) {
    INFO(model);
    if (!have_firmware(model)) {
      SKIP("The local TVC firmware is absent");
    }
    auto s = boot(model);
    run(*s, 320);
    press(*s, {"Key Space"});
    run(*s, 80);
    auto* printer = s->core().service<emu::Printer>();
    REQUIRE(printer != nullptr);
    type(*s, "lprint 6*7");
    auto input = s->make_input();
    input.set_pressed(*s->controller().find_button("Key Return"), true);
    std::string printed;
    for (int frame = 0; frame < 60; ++frame) {
      s->run_frame(frame < 4 ? input : s->make_input());
      printed.append(printer->printed().begin(), printer->printed().end());
    }
    CHECK(printed.find("42") != std::string::npos);
  }
}

TEST_CASE("TVC: a run is deterministic and a savestate halfway replays it (local)", "[tvc][local]") {
  if (!have_firmware("tvc64")) {
    SKIP("The local TVC firmware is absent");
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

TEST_CASE("TVC: the state round-trips (local)", "[tvc][local]") {
  if (!have_firmware("tvc64")) {
    SKIP("The local TVC firmware is absent");
  }
  auto s = boot();
  run(*s, 200);
  const auto state = s->save_state();
  run(*s, 10);
  const auto expected = s->digest();
  auto t = boot();
  t->load_state(state);
  CHECK(t->save_state() == state);
  run(*t, 10);
  CHECK(t->digest() == expected);
}

TEST_CASE("TVC: the frame rate is the PAL field rate and audio lasts 12 s in 600 frames (local)", "[tvc][local]") {
  if (!have_firmware("tvc64")) {
    SKIP("The local TVC firmware is absent");
  }
  auto s = boot();
  const auto r = s->core().refresh_rate();
  const double hz = static_cast<double>(r.num) / static_cast<double>(r.den);
  CHECK(hz > 49.0);
  CHECK(hz < 50.5);
  std::size_t samples = 0;
  const auto idle = s->make_input();
  for (int i = 0; i < 600; ++i) {
    s->run_frame(idle);
    samples += s->core().audio().frames();
  }
  const double seconds = static_cast<double>(samples) / 48000.0;
  CHECK(seconds > 11.8);
  CHECK(seconds < 12.3);
}

namespace {

std::uint32_t pixel(const emu::VideoView& v, int x, int y) { return v.row(y)[static_cast<std::size_t>(x)] & 0xFFFFFFu; }

} // namespace

TEST_CASE("TVC: the 2-, 4- and 16-colour modes draw with the border set from BASIC (local)", "[tvc][local]") {
  if (!have_firmware("tvc64")) {
    SKIP("The local TVC firmware is absent");
  }
  auto s = boot();
  run(*s, 320);
  press(*s, {"Key Space"});
  run(*s, 80);
  struct Mode {
    const char* command;
    const char* border;
    std::uint32_t colour;
  };
  const Mode modes[] = {
      {"graphics 2\n", "poke 2895,40\n", 0x7F7F00u},  // the register's bits 3 and 5: red and green
      {"graphics 4\n", "poke 2895,138\n", 0xFF00FFu}, // 7, 3 and 1: bright red and blue
      {"graphics 16\n", "poke 2895,34\n", 0x007F7Fu}, // 5 and 1: green and blue
  };
  for (const auto& m : modes) {
    INFO(m.command);
    type(*s, m.command);
    run(*s, 20);
    type(*s, m.border);
    run(*s, 10);
    type(*s, "plot 20,20\n");
    run(*s, 10);
    const auto v = s->core().video();
    REQUIRE(v.pixels != nullptr);
    CHECK(pixel(v, 0, 0) == m.colour);
    CHECK(pixel(v, v.width - 1, v.height - 1) == m.colour);
    // The active picture (512 x 240 at 64, 24) has the prompt and the plotted dot: more than one
    // colour, none of it the border colour.
    std::uint32_t first = pixel(v, 64, 24);
    bool varied = false;
    bool border_inside = false;
    for (int y = 24; y < 264; y += 4) {
      for (int x = 64; x < 576; x += 4) {
        const auto p = pixel(v, x, y);
        varied = varied || p != first;
        border_inside = border_inside || p == m.colour;
      }
    }
    CHECK(varied);
    CHECK_FALSE(border_inside);
  }
}

TEST_CASE("TVC: a cartridge is visible at the cartridge page (local)", "[tvc][local]") {
  if (!have_firmware("tvc64")) {
    SKIP("The local TVC firmware is absent");
  }
  auto s = boot();
  std::vector<std::uint8_t> cart(0x2000);
  for (std::size_t i = 0; i < cart.size(); ++i) {
    cart[i] = static_cast<std::uint8_t>((i * 7 + 3) & 0xFF);
  }
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->insert(1, cart, "test.bin");
  run(*s, 320);
  press(*s, {"Key Space"});
  run(*s, 80);
  type(*s, "out 2,0\n");
  run(*s, 20);
  auto* bus = domain(*s, "System Bus");
  REQUIRE(bus != nullptr);
  CHECK(bus->peek(0xC000) == cart[0]);
  CHECK(bus->peek(0xC001) == cart[1]);
  CHECK(bus->peek(0xDFFF) == cart[0x1FFF]);
  CHECK(bus->peek(0xE000) == cart[0]); // an 8K cartridge is mirrored through the 16K page
}

TEST_CASE("TVC: SAVE records a tape image that can be written back (local)", "[tvc][local]") {
  if (!have_firmware("tvc64")) {
    SKIP("The local TVC firmware is absent");
  }
  auto s = boot();
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  bay->insert(0, blank->image, "blank." + blank->extension);
  run(*s, 320);
  press(*s, {"Key Space"});
  run(*s, 80);
  press(*s, {"Record Tape"});
  run(*s, 5);
  CHECK(deck->tape_recording());
  type(*s, "10 print 123\n");
  type(*s, "save \"t\"\n");
  run(*s, 520);
  press(*s, {"Stop Tape"});
  run(*s, 5);
  CHECK_FALSE(deck->tape_recording());
  const auto written = bay->written(0, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");
  REQUIRE(written->image.size() > 32);
  const std::string signature(reinterpret_cast<const char*>(written->image.data()), 22);
  CHECK(signature == "Compressed Square Wave");

  // The recording loads on a fresh machine.
  auto fresh = boot();
  fresh->core().service<emu::MediaBay>()->insert(0, written->image, "t.csw");
  press(*fresh, {"Stop Tape"});
  press(*fresh, {"Rewind Tape"});
  run(*fresh, 320);
  press(*fresh, {"Key Space"});
  run(*fresh, 80);
  type(*fresh, "load\n");
  press(*fresh, {"Play Tape"});
  run(*fresh, 900);
  type(*fresh, "list\n");
  run(*fresh, 40);
  const auto text = screen_text(*fresh, read_font(*fresh));
  std::string all;
  for (const auto& l : text) {
    all += l + "\n";
  }
  INFO(all);
  CHECK(all.find("PRINT 123") != std::string::npos);
}

TEST_CASE("TVC: a tape loads faster with accelerated loaders, and the same (local)", "[tvc][local]") {
  const auto tape = kLocal / "tvc/tosec/Videoton/TV-Computer/Applications/Fordits (198x)(-)(hu)/Fordits (198x)(-)(hu).cas";
  for (const char* model : {"tvc64", "tvc64p", "tvc64pru"}) {
    INFO(model);
    if (!have_firmware(model) || !std::filesystem::exists(tape)) {
      SKIP("The local TVC firmware or tape is absent");
    }
    std::vector<std::uint8_t> loaded[2];
    int frames[2] = {};
    for (const bool accelerate : {false, true}) {
      auto s = boot(model, {{"accelerate_loaders", accelerate ? "true" : "false"}});
      auto* deck = s->core().service<emu::TapeDeckStatus>();
      s->core().service<emu::MediaBay>()->insert(0, read_file(tape), "f.cas");
      run(*s, 320);
      press(*s, {"Key Space"});
      run(*s, 80);
      type(*s, "load\n");
      press(*s, {"Play Tape"});
      while (deck->playing() && frames[accelerate] < 9000) {
        run(*s, 1);
        ++frames[accelerate];
      }
      run(*s, 50);
      auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
      for (std::uint64_t a = 0x19EF; a < 0x4000; ++a) { // a BASIC program's place
        loaded[accelerate].push_back(bus->peek(a));
      }
    }
    INFO(frames[0] << " frames in real time, " << frames[1] << " accelerated");
    const bool same = loaded[0] == loaded[1];
    CHECK(same);
    CHECK(frames[0] < 9000);
    CHECK(frames[1] * 3 < frames[0] * 2);
  }
}

TEST_CASE("TVC: the stick moves the cursor, up, down, left and right (local)", "[tvc][local]") {
  for (const char* model : {"tvc64", "tvc64p", "tvc64pru"}) {
    INFO(model);
    if (!have_firmware(model)) {
      SKIP("The local TVC firmware is absent");
    }
    auto s = boot(model);
    run(*s, 320);
    press(*s, {"Key Space"});
    run(*s, 80);
    // Z, back over it, two Xs, Y below them and W where the line above goes on.
    type(*s, "z");
    press(*s, {"P1 Left"});
    type(*s, "xx");
    press(*s, {"P1 Down"});
    type(*s, "y");
    press(*s, {"P1 Up"});
    press(*s, {"P1 Right"});
    type(*s, "w");
    run(*s, 10);
    const auto text = screen_text(*s, read_font(*s));
    std::string all;
    for (const auto& l : text) {
      all += l + "\n";
    }
    INFO(all);
    CHECK(all.find("xx  w") != std::string::npos);
    CHECK(all.find("  y\n") != std::string::npos);
  }
}

TEST_CASE("TVC: the HBF card banks its ROM and formats a disk image (local)", "[tvc][local]") {
  cores::tvc::Hbf hbf(3125000);
  std::vector<std::uint8_t> rom(0x4000);
  for (std::size_t i = 0; i < rom.size(); ++i) {
    rom[i] = static_cast<std::uint8_t>((i * 13 + 5) & 0xFF);
  }
  hbf.set_rom(rom);
  CHECK(hbf.read(0x0000) == rom[0]);
  hbf.io_write(0x18, 0x10, 0); // bank 1
  CHECK(hbf.read(0x0000) == rom[0x1000]);
  hbf.write(0x1234, 0x5A);
  CHECK(hbf.read(0x1234) == 0x5A);

  std::vector<std::uint8_t> image(80 * 9 * 512);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>((i * 31 + 7) & 0xFF);
  }
  auto disk = cores::tvc::Hbf::load_disk(image, "test.dsk");
  REQUIRE(disk != nullptr);
  const auto back = cores::tvc::Hbf::write_disk(*disk);
  REQUIRE(back.has_value());
  REQUIRE(back->size() == image.size());
  CHECK(*back == image);
  const std::vector<std::uint8_t> double_sided(80 * 2 * 9 * 512, 0);
  CHECK(cores::tvc::Hbf::load_disk(double_sided, "test720.dsk") != nullptr);
}

TEST_CASE("TVC: the tone generator sounds through the stereo synth (local)", "[tvc][local]") {
  if (!have_firmware("tvc64")) {
    SKIP("The local TVC firmware is absent");
  }
  auto s = boot();
  run(*s, 320);
  press(*s, {"Key Space"});
  run(*s, 80);
  // Port 4 low pitch, port 5 bit 4 enables the tone (pitch 0x100), port 6 sets the volume.
  type(*s, "out 4,0\nout 5,17\nout 6,60\n");
  run(*s, 20);
  std::int64_t peak = 0;
  const auto idle = s->make_input();
  for (int i = 0; i < 30; ++i) {
    s->run_frame(idle);
    for (const auto v : s->core().audio().samples) {
      peak = std::max<std::int64_t>(peak, v < 0 ? -static_cast<std::int64_t>(v) : v);
    }
  }
  CHECK(peak > 0);
}

TEST_CASE("TVC: the HBF card fits two drives to the machine (local)", "[tvc][local]") {
  if (!have_firmware("tvc64") || !std::filesystem::exists(kLocal / "firmware/tvc/tvc_hbf_hbf.rom")) {
    SKIP("The local TVC or HBF firmware is absent");
  }
  auto s = boot("tvc64", {{"hbf", "true"}});
  REQUIRE(s->core().service<emu::MediaBay>()->slots().size() == 4); // two more disk slots
  run(*s, 120);
  CHECK(s->save_state().size() > 0);
  auto* deck = s->core().service<emu::DriveActivity>();
  REQUIRE(deck != nullptr);
  CHECK(deck->drives().size() == 2);
}

TEST_CASE("TVC: a disk gets the disk interface, and its program loads and runs or its files are listed (local)",
          "[tvc][local]") {
  struct Disk {
    const char* file;
    const char* typed;
    const char* shown; // on the screen, or nothing where the program draws its own letters
  };
  const Disk disks[] = {
      {"alien8/alien8.dsk", "LOAD \"ALIEN8\"\n", ""},
      {"hang/hang.dsk", "LOAD \"HANG\"\n~400RUN\n", ""},
      {"kisertet/kisertetkastelyv1.dsk", "LOAD \"KASTELY\"\n", ""},
      {"mbas/mbas.dsk", "EXT 2\n~150DIR\n", "Directory of A:"},
  };
  const auto* f = cores::find_core("tvc");
  REQUIRE(f != nullptr);
  host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions options;
  options.firmware = [provider = fw.provider(f->firmware())](std::string_view id) { return provider(id); };
  const emu::SettingsValues sync(f->sync_schema());
  for (const auto& disk : disks) {
    INFO(disk.file);
    const std::vector<std::filesystem::path> files{kLocal / "tvc/mame-sl/tvc_flop" / disk.file};
    if (!have_firmware("tvc64") || !std::filesystem::exists(files.front())) {
      SKIP("The local TVC firmware or the disk is absent");
    }
    const auto fitted = host::fit_game(*f, sync, options, files);
    REQUIRE(fitted.has_value());
    CHECK(fitted->sync.get_bool("hbf"));
    host::Session s(*f, fitted->sync, emu::SettingsValues(f->settings_schema()), options);
    host::insert_game(s, files);
    const auto script = host::game_loading(s, files);
    CHECK(script == std::string("~500 ~300") + disk.typed);
    host::Typist typist(s.core(), "tvc");
    typist.type(script);
    constexpr int kLoaded = 2200;
    for (int i = 0; i < kLoaded; ++i) {
      auto input = s.make_input();
      typist.fill(input);
      s.run_frame(input);
    }
    std::string all;
    for (const auto& line : screen_text(s, read_font(s))) {
      all += line + "\n";
    }
    INFO(all);
    CHECK(all.find("error") == std::string::npos);
    CHECK(all.find("bytes free") ==
          (std::string_view(disk.shown).empty() ? std::string::npos : all.find("bytes free")));
    CHECK(all.find(disk.shown) != std::string::npos);
  }
}
