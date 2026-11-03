// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "common/hash.h"
#include "cores/registry.h"
#include "cores/zxspectrum/hardware/disk_controllers.h"
#include "cores/zxspectrum/hardware/keyboards.h"
#include "host/firmware/firmware_manager.h"
#include "host/movie/movie.h"
#include "host/runner.h"
#include "host/session.h"
#include "host/state/savestate_file.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

host::SessionOptions options() {
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  return o;
}

std::unique_ptr<host::Session> boot(const std::string& model) {
  const auto& f = zx();
  emu::SettingsValues sync(f.sync_schema());
  sync.set("machine", model);
  return std::make_unique<host::Session>(f, sync, emu::SettingsValues(f.settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* input = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(input != nullptr ? *input : idle);
  }
}

// The colour at a pixel of the displayed frame.
std::uint32_t pixel(host::Session& s, int x, int y) {
  const auto v = s.core().video();
  return v.row(y)[static_cast<std::size_t>(x)];
}

} // namespace

// The Z80 setting: OUT (C),0 sends 0 on an NMOS Z80 and &FF on a CMOS one, which the border shows
// (black or white).
TEST_CASE("The Z80 setting: OUT (C),0 sends &FF on a CMOS Z80", "[zx][cpu]") {
  for (const char* type : {"NMOS", "CMOS"}) {
    INFO(type);
    const auto& f = zx();
    emu::SettingsValues sync(f.sync_schema());
    sync.set("machine", std::string("ZXSpectrum48"));
    sync.set("cpu", std::string(type));
    host::Session s(f, sync, emu::SettingsValues(f.settings_schema()), options());
    run(s, 150);
    const auto white = pixel(s, 2, 2);  // the ROM leaves the border white
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    const std::uint8_t code[] = {0xF3, 0x01, 0xFE, 0x00, 0xED, 0x71, 0x18, 0xFE};  // DI : LD BC,&FE : OUT (C),0 : JR $
    for (std::size_t i = 0; i < sizeof code; ++i) {
      bus->poke(0x8000 + i, code[i]);
    }
    // to &8000 at an instruction boundary (set between frames, PC could be undone mid-instruction)
    auto* hooks = s.core().service<emu::ExecHooks>();
    auto* debug = s.core().service<emu::Debuggable>();
    bool sent = false;
    hooks->set_exec_hook([&](std::uint64_t pc) {
      if (!sent && (pc < 0x38 || pc > 0x52)) {
        debug->set_register("SP", 0x7F00);
        debug->set_register("PC", 0x8000);
        sent = true;
      }
    });
    run(s, 3);
    hooks->set_exec_hook({});
    REQUIRE(sent);
    const auto border = pixel(s, 2, 2);
    if (std::string(type) == "CMOS") {
      CHECK(border == white);  // &FF: border 7
    } else {
      CHECK((border & 0xFFFFFF) == 0u);  // 0: black
    }
  }
}

TEST_CASE("Every Sinclair model boots to its ROM's screen", "[zx]") {
  struct Boot {
    const char* model;
    int frames;
  };
  for (const auto& b : {Boot{"ZXSpectrum16", 150}, Boot{"ZXSpectrum48", 150}, Boot{"ZXSpectrum128", 150},
                        Boot{"ZXSpectrum128Plus2", 150}, Boot{"ZXSpectrum128Plus2a", 200}, Boot{"ZXSpectrum128Plus3", 200}}) {
    INFO(b.model);
    auto s = boot(b.model);
    run(*s, b.frames);
    const auto v = s->core().video();
    REQUIRE(v.width == 352);
    REQUIRE(v.height == 288);
    // White paper and border (&D7D7D7) with the copyright line drawn in black near the bottom.
    CHECK(pixel(*s, 5, 5) == 0xFFD7D7D7u);
    int black = 0;
    for (int x = 48; x < 304; ++x) {
      black += pixel(*s, x, 48 + 186) == 0xFF000000u ? 1 : 0;
    }
    CHECK(black > 20);
    // The machine's audio is exactly its clock's worth of 48 kHz samples.
    CHECK(s->core().audio().frames() >= 950);
  }
}

TEST_CASE("Spectrum boot screens match their goldens", "[zx][golden]") {
  // Video only: integer rendering, identical on every platform.
  auto s48 = boot("ZXSpectrum48");
  run(*s48, 150);
  const auto d48 = s48->digest();
  auto s128 = boot("ZXSpectrum128");
  run(*s128, 150);
  const auto d128 = s128->digest();
  INFO("48K " << to_hex(d48.video) << "  128K " << to_hex(d128.video));
  CHECK(to_hex(d48.video) == "35cc658fb6f98c14");
  CHECK(to_hex(d128.video) == "54d5079376df3008");
}

TEST_CASE("Spectrum models are deterministic across savestates", "[zx][determinism]") {
  for (const char* model : {"ZXSpectrum48", "ZXSpectrum128", "ZXSpectrum128Plus3"}) {
    INFO(model);
    emu::SettingsValues sync(zx().sync_schema());
    sync.set("machine", std::string(model));
    const auto report = host::verify_determinism(zx(), sync, 200, 7, options());
    INFO(report.check << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("A savestate in the middle of a tape load continues identically", "[zx][local]") {
  const auto tape = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/tapes/Starbike (1984)(Edge, The).tzx";
  std::error_code ec;
  if (!std::filesystem::exists(tape, ec)) {
    SKIP("Starbike tape not in tests/data/local/tapes");
  }
  const auto bytes = host::read_file(tape);
  std::vector<std::uint8_t> image(bytes.size());
  std::memcpy(image.data(), bytes.data(), bytes.size());

  auto a = boot("ZXSpectrum48");
  a->insert_media(0, image, "starbike.tzx");
  run(*a, 150);
  // LOAD "": J, symbol shift + P twice, ENTER
  const auto& def = a->controller();
  auto press = [&](std::initializer_list<const char*> names) {
    auto in = a->make_input();
    for (const auto* n : names) {
      for (std::size_t i = 0; i < def.buttons().size(); ++i) {
        if (def.buttons()[i].name == n) {
          in.set_pressed(i, true);
        }
      }
    }
    run(*a, 4, &in);
    run(*a, 6);
  };
  press({"Key J"});
  press({"Key Symbol Shift", "Key P"});
  press({"Key Symbol Shift", "Key P"});
  press({"Key Return"});
  run(*a, 700);  // into the load (the header has gone by)

  const auto state = a->save_state();
  run(*a, 800);
  const auto expected = a->digest();

  auto b = boot("ZXSpectrum48");
  b->insert_media(0, image, "starbike.tzx");
  b->load_state(state);
  run(*b, 800);
  CHECK(b->digest().video == expected.video);
  CHECK(b->digest().audio == expected.audio);

  // and the state refuses a session without that tape
  auto c = boot("ZXSpectrum48");
  CHECK_THROWS(c->load_state(state));
}

TEST_CASE("A Spectrum movie plays back to the same machine", "[zx][movie]") {
  auto rec = boot("ZXSpectrum128");
  rec->start_recording("test");
  const auto& def = rec->controller();
  auto in = rec->make_input();
  // Enter the 128 BASIC from the menu (cursor down, ENTER) and type a little.
  const std::vector<std::pair<int, const char*>> script = {{120, "Key Down Cursor"}, {140, "Key Return"},
                                                           {220, "Key P"},           {240, "Key R"},
                                                           {260, "Key I"},           {280, "Key Return"}};
  for (int f = 0; f < 340; ++f) {
    in.clear();
    for (const auto& [at, name] : script) {
      if (f >= at && f < at + 4) {
        for (std::size_t i = 0; i < def.buttons().size(); ++i) {
          if (def.buttons()[i].name == name) {
            in.set_pressed(i, true);
          }
        }
      }
    }
    rec->run_frame(in);
  }
  const auto expected = rec->digest();
  auto movie = rec->movie()->movie();
  REQUIRE(movie.frames.size() == 340);

  auto play = boot("ZXSpectrum128");
  play->start_playback(std::move(movie), [](const host::MediaEvent&) { return std::nullopt; });
  run(*play, 340);
  CHECK(play->digest().video == expected.video);
  CHECK(play->digest().audio == expected.audio);
}

namespace {

// A program at &8000 that fills the bitmap with &AA, sets the border red and loops:
//   LD HL,&4000 / LD DE,&4001 / LD BC,&17FF / LD (HL),&AA / LDIR / LD A,2 / OUT (&FE),A / JR $
const std::vector<std::uint8_t> kProgram = {0x21, 0x00, 0x40, 0x11, 0x01, 0x40, 0x01, 0xFF, 0x17, 0x36, 0xAA, 0xED,
                                            0xB0, 0x3E, 0x02, 0xD3, 0xFE, 0x18, 0xFE};

// The 48K RAM (&4000-&FFFF) with the program at &8000.
std::vector<std::uint8_t> ram48() {
  std::vector<std::uint8_t> ram(0xC000, 0);
  std::fill(ram.begin() + 0x1800, ram.begin() + 0x1B00, 0x38);  // attributes: black ink on white paper
  std::copy(kProgram.begin(), kProgram.end(), ram.begin() + 0x4000);
  return ram;
}

std::vector<std::uint8_t> make_sna48() {
  auto ram = ram48();
  // PC on the stack at &FF00
  ram[0xFF00 - 0x4000] = 0x00;
  ram[0xFF01 - 0x4000] = 0x80;
  std::vector<std::uint8_t> sna(27, 0);
  sna[19] = 0x00;  // interrupts off
  sna[23] = 0x00;  // SP = &FF00
  sna[24] = 0xFF;
  sna[25] = 1;     // IM 1
  sna[26] = 7;
  sna.insert(sna.end(), ram.begin(), ram.end());
  return sna;
}

// .z80 v1, compressed.
std::vector<std::uint8_t> make_z80_v1() {
  std::vector<std::uint8_t> z(30, 0);
  z[6] = 0x00;  // PC = &8000
  z[7] = 0x80;
  z[8] = 0x00;  // SP = &FF00
  z[9] = 0xFF;
  z[12] = 0x20 | (7 << 1);  // compressed, border white
  z[29] = 1;
  const auto ram = ram48();
  for (std::size_t i = 0; i < ram.size();) {
    std::size_t run = 1;
    while (i + run < ram.size() && ram[i + run] == ram[i] && run < 255) {
      ++run;
    }
    if (run >= 5 || ram[i] == 0xED) {
      z.insert(z.end(), {0xED, 0xED, static_cast<std::uint8_t>(run), ram[i]});
    } else {
      z.insert(z.end(), ram.begin() + static_cast<std::ptrdiff_t>(i), ram.begin() + static_cast<std::ptrdiff_t>(i + run));
    }
    i += run;
  }
  z.insert(z.end(), {0x00, 0xED, 0xED, 0x00});  // the v1 end marker
  return z;
}

// .z80 v3 for a 128: the program in bank 3, paged in at &C000; &8000 jumps there.
// .szx (zx-state): a 48K with its RAM as three pages (one zlib-compressed), or a 128 whose program
// is in bank 3 paged at &C000.
std::vector<std::uint8_t> make_szx(bool is128) {
  std::vector<std::uint8_t> f{'Z', 'X', 'S', 'T', 1, 4, static_cast<std::uint8_t>(is128 ? 2 : 1), 0};
  const auto block = [&](const char* id, const std::vector<std::uint8_t>& body) {
    f.insert(f.end(), id, id + 4);
    for (int i = 0; i < 4; ++i) {
      f.push_back(static_cast<std::uint8_t>(body.size() >> (8 * i)));
    }
    f.insert(f.end(), body.begin(), body.end());
  };
  std::vector<std::uint8_t> regs(37, 0);
  const std::uint16_t pc = is128 ? 0xC000 : 0x8000;
  regs[20] = 0x00;  // SP = &FF00
  regs[21] = 0xFF;
  regs[22] = static_cast<std::uint8_t>(pc);
  regs[23] = static_cast<std::uint8_t>(pc >> 8);
  regs[28] = 1;  // IM 1
  block("Z80R", regs);
  block("SPCR", {7, static_cast<std::uint8_t>(is128 ? 0x03 : 0x00), 0, 0, 0, 0, 0, 0});
  const auto page = [&](int number, const std::vector<std::uint8_t>& data, bool compress) {
    std::vector<std::uint8_t> body{static_cast<std::uint8_t>(compress ? 1 : 0), 0, static_cast<std::uint8_t>(number)};
    if (compress) {
      const auto packed = zlib_deflate(data);
      REQUIRE(packed);
      body.insert(body.end(), packed->begin(), packed->end());
    } else {
      body.insert(body.end(), data.begin(), data.end());
    }
    block("RAMP", body);
  };
  if (!is128) {
    const auto ram = ram48();
    const auto part = [&](int k) { return std::vector<std::uint8_t>(ram.begin() + k * 0x4000, ram.begin() + (k + 1) * 0x4000); };
    page(5, part(0), true);
    page(2, part(1), false);
    page(0, part(2), false);
  } else {
    for (int bank = 0; bank < 8; ++bank) {
      std::vector<std::uint8_t> data(0x4000, 0);
      if (bank == 5) {
        std::fill(data.begin() + 0x1800, data.begin() + 0x1B00, 0x38);
      }
      if (bank == 3) {
        std::copy(kProgram.begin(), kProgram.end(), data.begin());
        data[kProgram.size() - 1] = 0xFE;
      }
      page(bank, data, bank % 2 == 0);
    }
  }
  return f;
}

std::vector<std::uint8_t> make_z80_v3_128() {
  std::vector<std::uint8_t> z(30 + 2 + 54, 0);
  z[8] = 0x00;
  z[9] = 0xFF;
  z[12] = 7 << 1;
  z[29] = 1;
  z[30] = 54;   // v3 header length
  z[32] = 0x00;  // PC = &C000
  z[33] = 0xC0;
  z[34] = 4;    // 128K
  z[35] = 0x03; // 7FFD: bank 3 at &C000
  auto page = [&](int number, const std::vector<std::uint8_t>& data) {
    z.push_back(0xFF);  // length &FFFF: uncompressed
    z.push_back(0xFF);
    z.push_back(static_cast<std::uint8_t>(number));
    z.insert(z.end(), data.begin(), data.end());
  };
  for (int bank = 0; bank < 8; ++bank) {
    std::vector<std::uint8_t> data(0x4000, 0);
    if (bank == 5) {
      std::fill(data.begin() + 0x1800, data.begin() + 0x1B00, 0x38);
    }
    if (bank == 3) {
      std::copy(kProgram.begin(), kProgram.end(), data.begin());
      data[kProgram.size() - 1] = 0xFE;  // JR $ still loops on itself
    }
    page(bank + 3, data);
  }
  return z;
}

bool screen_filled(host::Session& s) {
  // a pixel of the bitmap's second row of characters and the red border
  return pixel(s, 48 + 1, 48 + 9) != pixel(s, 48 + 0, 48 + 9) && pixel(s, 2, 2) == 0xFFD70000u;
}

} // namespace

TEST_CASE("Snapshots load and run", "[zx][snapshot]") {
  auto insert = [](host::Session& s, const std::vector<std::uint8_t>& image, const char* name) {
    const auto* bay = s.core().service<emu::MediaBay>();
    REQUIRE(bay != nullptr);
    for (std::size_t i = 0; i < bay->slots().size(); ++i) {
      if (bay->slots()[i].id == "snapshot") {
        s.insert_media(i, image, name);
        return;
      }
    }
    FAIL("no snapshot slot");
  };
  SECTION("48K .sna") {
    auto s = boot("ZXSpectrum48");
    insert(*s, make_sna48(), "test.sna");
    run(*s, 6);  // a few frames: gigascreen blending averages with the frame before
    CHECK(screen_filled(*s));
  }
  SECTION("48K .z80 v1 (compressed), on a 128") {
    auto s = boot("ZXSpectrum128");
    insert(*s, make_z80_v1(), "test.z80");
    run(*s, 6);  // a few frames: gigascreen blending averages with the frame before
    CHECK(screen_filled(*s));
  }
  SECTION("128K .z80 v3 with paging, on a +2A") {
    auto s = boot("ZXSpectrum128Plus2a");
    insert(*s, make_z80_v3_128(), "test.z80");
    run(*s, 6);  // a few frames: gigascreen blending averages with the frame before
    CHECK(screen_filled(*s));
  }
  SECTION("48K .szx with a compressed page") {
    auto s = boot("ZXSpectrum48");
    insert(*s, make_szx(false), "test.szx");
    run(*s, 6);
    CHECK(screen_filled(*s));
  }
  SECTION("128K .szx with paging, on a +3") {
    auto s = boot("ZXSpectrum128Plus3");
    insert(*s, make_szx(true), "test.szx");
    run(*s, 6);
    CHECK(screen_filled(*s));
  }
  SECTION("a 128K snapshot is refused by a 48K") {
    auto s = boot("ZXSpectrum48");
    CHECK_THROWS(insert(*s, make_z80_v3_128(), "test.z80"));
  }
}

TEST_CASE("The CPU trace follows the ROM and does not change emulation", "[zx][trace]") {
  auto plain = boot("ZXSpectrum48");
  run(*plain, 150);

  auto traced = boot("ZXSpectrum48");
  auto* tracer = traced->core().service<emu::Tracer>();
  REQUIRE(tracer != nullptr);
  std::vector<emu::TraceLine> lines;
  std::size_t interrupts = 0;
  tracer->set_trace_sink([&](const emu::TraceLine& line) {
    if (line.registers.empty()) {
      CHECK(line.disassembly == "====IRQ====");
      ++interrupts;
    } else if (lines.size() < 4) {
      lines.push_back(line);
    }
  });
  run(*traced, 150);
  tracer->set_trace_sink({});

  REQUIRE(lines.size() == 4);
  CHECK(lines[0].disassembly.starts_with("0000: F3           DI"));
  CHECK(lines[1].disassembly.starts_with("0001: AF           XOR A"));
  CHECK(lines[2].registers.starts_with("AF:0044 "));  // after XOR A: Z and P set
  CHECK(interrupts > 0);                             // the ROM enables interrupts after its RAM test
  CHECK(traced->digest() == plain->digest());

  const auto* dis = traced->core().service<emu::Disassembler>();
  REQUIRE(dis != nullptr);
  CHECK(dis->disassemble(0x0002).text == "LD DE, FFFFh");
  CHECK(dis->disassemble(0x0002).length == 3);
}

TEST_CASE("The exec hook sees each instruction and does not change emulation", "[zx][trace]") {
  auto plain = boot("ZXSpectrum48");
  run(*plain, 20);

  auto hooked = boot("ZXSpectrum48");
  auto* hooks = hooked->core().service<emu::ExecHooks>();
  REQUIRE(hooks != nullptr);
  std::vector<std::uint64_t> first;
  bool reached_start = false;  // START at 0000, then JP 11CB (START/NEW)
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (first.size() < 4) {
      first.push_back(pc);
    }
    reached_start = reached_start || pc == 0x11CB;
  });
  // the tracer and the hook share the CPU's callback: removing one leaves the other
  hooked->core().service<emu::Tracer>()->set_trace_sink([](const emu::TraceLine&) {});
  hooked->core().service<emu::Tracer>()->set_trace_sink({});
  run(*hooked, 20);
  hooks->set_exec_hook({});

  CHECK(first == std::vector<std::uint64_t>{0x0000, 0x0001, 0x0002, 0x0005});
  CHECK(reached_start);
  CHECK(hooked->digest() == plain->digest());
}

TEST_CASE("Every on-screen key presses one of the machine's controls", "[zx][keyboard]") {
  for (const char* model : {"ZXSpectrum48", "ZXSpectrum128", "ZXSpectrum128Plus3"}) {
    INFO(model);
    auto s = boot(model);
    const auto* osk = s->core().service<emu::OnScreenKeyboard>();
    REQUIRE(osk != nullptr);
    const auto buttons = s->controller().buttons();
    std::size_t keys = 0;
    for (const auto& row : osk->keyboard_layout()) {
      for (const auto& key : row.keys) {
        INFO(key.control);
        CHECK(std::ranges::any_of(buttons, [&](const auto& b) { return b.name == key.control; }));
        ++keys;
      }
    }
    CHECK(keys == (std::string(model) == "ZXSpectrum48" ? 40u : 59u));  // 58 keys, ENTER drawn on two rows
  }
}

TEST_CASE("Every keyboard's keys press the machine's controls, with the legends as printed", "[zx][keyboard]") {
  auto s = boot("ZXSpectrum48");  // one controller serves every model: any keyboard fits any model
  const auto buttons = s->controller().buttons();
  using cores::zx::KeyboardModel;
  for (const auto model : {KeyboardModel::Rubber48, KeyboardModel::Plus, KeyboardModel::Plus2, KeyboardModel::Plus3}) {
    INFO(cores::zx::keyboard_shape(model));
    std::size_t keys = 0;
    for (const auto& row : cores::zx::keyboard_rows(model)) {
      for (const auto& key : row.keys) {
        INFO(key.control);
        CHECK(std::ranges::any_of(buttons, [&](const auto& b) { return b.name == key.control; }));
        CHECK(std::ranges::count_if(key.legends, [](const emu::KeyLegend& l) {
                return l.place == emu::KeyLegend::Place::Main;
              }) == 1);
        ++keys;
      }
    }
    CHECK(keys == (model == KeyboardModel::Rubber48 ? 40u : 59u));
  }
  // the 48K's Q key, as printed: SIN above, <= and PLOT on it, ASN below
  const auto q = cores::zx::keyboard_rows(KeyboardModel::Rubber48)[1].keys[0];
  REQUIRE(q.legends.size() == 5u);
  CHECK(q.legends[0].text == "SIN");
  CHECK(q.legends[1].text == "Q");
  CHECK(q.legends[2].text == "<=");
  CHECK(q.legends[3].text == "PLOT");
  CHECK(q.legends[4].text == "ASN");
}

TEST_CASE("Reset and Power keep the media in", "[zx]") {
  auto s = boot("ZXSpectrum48");
  // a one-block .tap: length 3, then flag FF, one byte, checksum
  s->insert_media(0, {0x03, 0x00, 0xFF, 0xAA, 0x55}, "tiny.tap");
  run(*s, 150);
  const auto& def = s->controller();
  for (const char* button : {"Reset", "Power"}) {
    INFO(button);
    auto input = s->make_input();
    const auto buttons = def.buttons();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
      if (buttons[i].name == button) {
        input.set_pressed(i, true);
      }
    }
    s->run_frame(input);
    run(*s, 150);
    CHECK(s->media().size() == 1);
    const auto* deck = s->core().service<emu::TapeDeckStatus>();
    REQUIRE(deck != nullptr);
    CHECK(deck->loaded());
    CHECK(pixel(*s, 5, 5) == 0xFFD7D7D7u);  // booted again to the copyright screen
  }
}

TEST_CASE("Media queues: Insert Next/Previous move through them, and savestates keep them", "[zx][media]") {
  auto s = boot("ZXSpectrum48");
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(s->add_media(0, {0x03, 0x00, 0xFF, 0x01, 0xFE}, "one.tap") == 0);
  CHECK(s->add_media(0, {0x03, 0x00, 0xFF, 0x02, 0xFD}, "two.tap") == 1);
  CHECK(bay->queue(0) == std::vector<std::string>{"one.tap", "two.tap"});
  CHECK(bay->current(0) == 0u);  // the first added went in

  const auto press = [&](const char* button) {
    auto input = s->make_input();
    const auto buttons = s->controller().buttons();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
      if (buttons[i].name == button) {
        input.set_pressed(i, true);
      }
    }
    s->run_frame(input);
    s->run_frame(s->make_input());  // released
  };
  press("Insert Next Tape");
  CHECK(bay->current(0) == 1u);
  const auto state = s->save_state();
  press("Insert Next Tape");  // wraps round
  CHECK(bay->current(0) == 0u);
  press("Insert Previous Tape");
  CHECK(bay->current(0) == 1u);

  s->select_media(0, 0);
  s->load_state(state);
  CHECK(bay->current(0) == 1u);  // the state's choice

  s->eject_media(0);
  CHECK_FALSE(bay->current(0).has_value());
  CHECK(bay->queue(0).size() == 2);  // ejecting keeps the queue
  s->remove_media(0, 0);
  CHECK(bay->queue(0) == std::vector<std::string>{"two.tap"});
}

TEST_CASE("A double-sided disk is two entries on the +3", "[zx][media]") {
  // a standard DSK with two sides of one track each
  std::vector<std::uint8_t> dsk(0x100);
  const std::string sig = "MV - CPCEMU Disk-File\r\nDisk-Info\r\n";
  std::copy(sig.begin(), sig.end(), dsk.begin());
  dsk[0x30] = 1;  // tracks
  dsk[0x31] = 2;  // sides
  dsk[0x32] = 0x00;
  dsk[0x33] = 0x13;  // track size &1300: header + 9 x 512
  for (int side = 0; side < 2; ++side) {
    std::vector<std::uint8_t> track(0x1300);
    const std::string tsig = "Track-Info\r\n";
    std::copy(tsig.begin(), tsig.end(), track.begin());
    track[0x10] = 0;
    track[0x11] = static_cast<std::uint8_t>(side);
    track[0x14] = 2;
    track[0x15] = 9;
    track[0x16] = 0x52;
    track[0x17] = 0xE5;
    for (int r = 0; r < 9; ++r) {
      track[0x18 + r * 8] = 0;
      track[0x19 + r * 8] = static_cast<std::uint8_t>(side);
      track[0x1A + r * 8] = static_cast<std::uint8_t>(r + 1);
      track[0x1B + r * 8] = 2;
    }
    dsk.insert(dsk.end(), track.begin(), track.end());
  }
  auto s = boot("ZXSpectrum128Plus3");
  CHECK(s->add_media(1, dsk, "game.dsk") == 0);
  auto* bay = s->core().service<emu::MediaBay>();
  CHECK(bay->queue(1) == std::vector<std::string>{"game.dsk (side A)", "game.dsk (side B)"});
  CHECK(bay->current(1) == 0u);
}

TEST_CASE("A movie records queue changes and replays them", "[zx][media]") {
  auto rec = boot("ZXSpectrum48");
  const std::vector<std::uint8_t> one{0x03, 0x00, 0xFF, 0x01, 0xFE};
  const std::vector<std::uint8_t> two{0x03, 0x00, 0xFF, 0x02, 0xFD};
  rec->add_media(0, one, "one.tap", "one.tap");
  rec->add_media(0, two, "two.tap", "two.tap");
  rec->start_recording("tester");
  run(*rec, 10);
  rec->select_media(0, 1);
  run(*rec, 10);
  const auto movie = host::Movie::from_bytes(rec->movie()->movie().to_bytes());
  REQUIRE(movie.media.size() == 3);  // add, add (frame 0), select (frame 10)
  CHECK(movie.media[2].action == host::MediaEvent::Action::Select);
  CHECK(movie.media[2].index == 1);
  CHECK(movie.media[2].frame == 10);

  auto pb = boot("ZXSpectrum48");
  const host::MediaResolver files = [&](const host::MediaEvent& e) -> std::optional<std::vector<std::uint8_t>> {
    return e.name == "one.tap" ? one : two;
  };
  pb->start_playback(movie, files);
  run(*pb, 20);
  auto* bay = pb->core().service<emu::MediaBay>();
  CHECK(bay->queue(0).size() == 2);
  CHECK(bay->current(0) == 1u);
  CHECK(pb->digest() == rec->digest());
}

TEST_CASE("The +3 reports its drive for drive sounds", "[zx][drive-sounds]") {
  auto s = boot("ZXSpectrum128Plus3");
  const auto* activity = s->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  const auto drives = activity->drives();
  REQUIRE(drives.size() == 1);
  CHECK(drives[0].kind == "3inch");
  CHECK_FALSE(drives[0].disk);
  CHECK(boot("ZXSpectrum48")->core().service<emu::DriveActivity>()->drives().empty());
}

TEST_CASE("A real +3 disk load spins the motor and steps the head (local)", "[zx][drive-sounds][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks/flux/Midnight Resistance (1990)(Ocean)(48K-128K).ipf";
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    SKIP("Midnight Resistance IPF not in tests/data/local/disks/flux");
  }
  const auto bytes = host::read_file(path);
  std::vector<std::uint8_t> image(bytes.size());
  std::memcpy(image.data(), bytes.data(), bytes.size());
  auto s = boot("ZXSpectrum128Plus3");
  s->insert_media(1, image, "mr.ipf");
  run(*s, 200);
  auto enter = s->make_input();
  const auto buttons = s->controller().buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == "Key Return") {
      enter.set_pressed(i, true);
    }
  }
  for (int i = 0; i < 4; ++i) {
    s->run_frame(enter);
  }
  const auto* activity = s->core().service<emu::DriveActivity>();
  bool motor = false;
  for (int i = 0; i < 400; ++i) {
    run(*s, 1);
    motor = motor || activity->drives()[0].motor;
  }
  CHECK(motor);
  CHECK(activity->drives()[0].disk);
  CHECK(activity->drives()[0].steps > 0);
}

// Robocop leaves the Z80 halted with interrupts on in IM 2. ZXHawk's reset only set the registers, so
// the Z80 stayed halted (or was taken away by its interrupts) and the screen stayed black.
TEST_CASE("Reset and power off and on after a +3 game come back to the menu (local)", "[zx][reset][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks/Robocop.dsk";
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    SKIP("Robocop.dsk not in tests/data/local/disks");
  }
  const auto bytes = host::read_file(path);
  std::vector<std::uint8_t> image(bytes.size());
  std::memcpy(image.data(), bytes.data(), bytes.size());
  auto s = boot("ZXSpectrum128Plus3");
  s->insert_media(1, image, "Robocop.dsk");

  const auto press = [&](const char* button) {
    auto input = s->make_input();
    const auto buttons = s->controller().buttons();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
      if (buttons[i].name == button) {
        input.set_pressed(i, true);
      }
    }
    for (int i = 0; i < 3; ++i) {
      s->run_frame(input);
    }
    s->run_frame(s->make_input());  // released
  };
  // the share of the picture that is not black: the +3 menu is mostly grey, Robocop mostly black
  const auto lit = [&] {
    const auto v = s->core().video();
    int count = 0;
    for (int y = 0; y < v.height; ++y) {
      for (const auto px : v.row(y)) {
        count += (px & 0xFFFFFF) != 0 ? 1 : 0;
      }
    }
    return static_cast<double>(count) / (v.width * v.height);
  };

  run(*s, 150);
  press("Key Return");  // Loader
  run(*s, 1500);
  REQUIRE(lit() < 0.5);  // the game's title screen

  for (const char* button : {"Reset", "Power"}) {
    INFO(button);
    press(button);
    run(*s, 400);
    CHECK(lit() > 0.5);  // the menu
    press("Key Return");
    run(*s, 1500);
    CHECK(lit() < 0.5);  // and the game loads again
  }
}

// The +3 wires only US0 to the drives: unit 2 answers as drive A, units 1 and 3 as the absent drive B
// (BizHawk's ZXDiskWriteTests.Plus3_Unit2_IsDriveA). Ocean's Batman: The Movie reads its game data as
// unit 2 and fell back to the +3 menu when that answered "not ready".
TEST_CASE("The +3's drive answers on units 0 and 2", "[zx][disk]") {
  std::int64_t cycles = 0;
  cores::zx::Plus3Disk disk([&] { return cycles; }, 3'546'900);
  const auto sense = [&](int unit) {  // Sense Drive Status, then ST3
    cycles += 1000;
    disk.write_port(0x3FFD, 0x04);
    cycles += 1000;
    disk.write_port(0x3FFD, static_cast<std::uint8_t>(unit));
    cycles += 1000;
    int st3 = 0;
    disk.read_port(0x3FFD, st3);
    return st3;
  };
  CHECK((sense(0) & 0x90) == 0x10);  // present, at track 0
  CHECK((sense(2) & 0x90) == 0x10);  // the same drive
  CHECK((sense(1) & 0x80) == 0x80);  // no drive B
  CHECK((sense(3) & 0x80) == 0x80);
}

TEST_CASE("Batman: The Movie loads on the +3 (local)", "[zx][disk][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks/Batman - The Movie.dsk";
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    SKIP("Batman - The Movie.dsk not in tests/data/local/disks");
  }
  const auto bytes = host::read_file(path);
  std::vector<std::uint8_t> image(bytes.size());
  std::memcpy(image.data(), bytes.data(), bytes.size());
  auto s = boot("ZXSpectrum128Plus3");
  s->insert_media(1, image, "Batman - The Movie.dsk");
  run(*s, 150);
  auto enter = s->make_input();
  const auto buttons = s->controller().buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == "Key Return") {
      enter.set_pressed(i, true);
    }
  }
  for (int i = 0; i < 3; ++i) {
    s->run_frame(enter);
  }
  run(*s, 3000);
  // the game's own (mostly black) screens, not the +3's grey menu
  const auto v = s->core().video();
  int lit = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto px : v.row(y)) {
      lit += (px & 0xFFFFFF) != 0 ? 1 : 0;
    }
  }
  CHECK(static_cast<double>(lit) / (v.width * v.height) < 0.5);
}

namespace {

// A .tap of two programs: ONE (a header and its BASIC), a loading screen (a Bytes header for 6912
// bytes at 16384 and the screen), and TWO (a header and its BASIC).
std::vector<std::uint8_t> two_program_tap() {
  std::vector<std::uint8_t> tap;
  const auto block = [&](std::vector<std::uint8_t> body) {
    std::uint8_t x = 0;
    for (const auto b : body) {
      x ^= b;
    }
    body.push_back(x);
    tap.push_back(static_cast<std::uint8_t>(body.size() & 0xFF));
    tap.push_back(static_cast<std::uint8_t>(body.size() >> 8));
    tap.insert(tap.end(), body.begin(), body.end());
  };
  const auto header = [&](int type, const char* name, int length, int p1) {
    std::vector<std::uint8_t> h{0x00, static_cast<std::uint8_t>(type)};
    std::string n(name);
    n.resize(10, ' ');
    h.insert(h.end(), n.begin(), n.end());
    for (const int v : {length, p1, 0}) {
      h.push_back(static_cast<std::uint8_t>(v & 0xFF));
      h.push_back(static_cast<std::uint8_t>(v >> 8));
    }
    block(h);
  };
  const auto data = [&](std::size_t n) {
    std::vector<std::uint8_t> d{0xFF};
    d.resize(n + 1, 0x55);
    block(d);
  };
  header(0, "ONE", 20, 10);
  data(20);
  header(3, "SCREEN", 6912, 16384);
  data(6912);
  header(0, "TWO", 30, 10);
  data(30);
  return tap;
}

} // namespace

TEST_CASE("The tape reads as programs and blocks, with its loading screen", "[zx][tape]") {
  auto s = boot("ZXSpectrum48");
  s->insert_media(0, two_program_tap(), "two.tap");
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blocks = deck->block_details();
  CHECK(deck->loader() == "Standard ROM loader");  // (a tape of ROM blocks alone)
  REQUIRE(blocks.size() >= 6u);
  // ONE's header, its data, the screen's header and the screen; then TWO's header and data
  CHECK(blocks[0].starts_program);
  CHECK(blocks[0].program_name == "ONE");
  CHECK(blocks[0].title == "Program: ONE");
  CHECK(blocks[3].program == 0);
  CHECK(blocks[3].screen);
  CHECK_FALSE(blocks[1].screen);
  CHECK(blocks[4].starts_program);
  CHECK(blocks[4].program == 1);
  CHECK(blocks[5].program_name == "TWO");
  for (std::size_t i = 0; i < 6; ++i) {
    CHECK(blocks[i].checksum_ok == true);
    CHECK(blocks[i].length_seconds > 0.0);
  }
  CHECK(blocks[1].start_seconds > blocks[0].start_seconds);
}

TEST_CASE("Winding the tape to a block is logged by a movie and replays the same", "[zx][tape][movie]") {
  const auto image = two_program_tap();
  auto rec = boot("ZXSpectrum48");
  rec->insert_media(0, image, "two.tap", "C:/tapes/two.tap");
  rec->start_recording("tester");
  run(*rec, 10);
  rec->seek_media(0, 4);  // to the start of TWO
  const auto* deck = rec->core().service<emu::TapeDeckStatus>();
  CHECK(deck->current_block() == 4);
  run(*rec, 10);
  const auto movie = host::Movie::from_bytes(rec->movie()->movie().to_bytes());
  REQUIRE(movie.media.size() == 2u);
  CHECK(movie.media[1].action == host::MediaEvent::Action::Seek);
  CHECK(movie.media[1].frame == 10);
  CHECK(movie.media[1].index == 4);
  CHECK(rec->media_history().size() == 1u);  // the seek is input, not part of the queues

  auto pb = boot("ZXSpectrum48");
  pb->start_playback(movie, [&](const host::MediaEvent&) { return std::optional(image); });
  run(*pb, 10);
  CHECK(pb->core().service<emu::TapeDeckStatus>()->current_block() == 0);
  run(*pb, 10);
  CHECK(pb->core().service<emu::TapeDeckStatus>()->current_block() == 4);
  CHECK(pb->dump_state_text() == rec->dump_state_text());
}

TEST_CASE("The disk panel's report: layout, catalogue, head (blank +3 disk)", "[zx][disk][diskinfo]") {
  auto s = boot("ZXSpectrum128Plus3");
  const auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 1);
  CHECK_FALSE(info->disk_report(0).has_value());  // no disk in
  // a headerless image is taken as the +3's own 40 x 9 x 512 format: a freshly formatted disk
  std::vector<std::uint8_t> raw(40 * 9 * 512, 0xE5);
  s->insert_media(1, raw, "blank.dsk");
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->name == "blank.dsk");
  CHECK(report->cylinders == 40);
  CHECK(report->layout == "9 sectors of 512 bytes");
  CHECK(report->protection.empty());
  CHECK(report->files.empty());
  CHECK(report->tracks.size() == 40u);
  CHECK(info->disk_live(0).cylinder == 0);
  CHECK(boot("ZXSpectrum48")->core().service<emu::DiskInfo>() == nullptr);  // no drive, no panel
}

TEST_CASE("The disk panel's report for Batman: The Movie (local)", "[zx][disk][diskinfo][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks/Batman - The Movie.dsk";
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    SKIP("Batman - The Movie.dsk not in tests/data/local/disks");
  }
  const auto bytes = host::read_file(path);
  std::vector<std::uint8_t> image(bytes.size());
  std::memcpy(image.data(), bytes.data(), bytes.size());
  auto s = boot("ZXSpectrum128Plus3");
  s->insert_media(1, image, "Batman - The Movie.dsk");
  const auto report = s->core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->protection == "Paul Owens");
  CHECK(report->boot_sector);
  CHECK(std::ranges::count_if(report->tracks, [](const emu::DiskInfo::Track& t) { return t.unusual; }) > 5);
}

namespace {

// Presses a control for a few frames.
void press_control(host::Session& s, const char* name, int frames = 3) {
  auto in = s.make_input();
  const auto b = s.controller().find_button(name);
  REQUIRE(b.has_value());
  in.set_pressed(*b, true);
  run(s, frames, &in);
  run(s, 2);
}

// Runs a ROM routine with these registers: it returns to &8100, where JR $ waits.
void call_rom(host::Session& s, std::uint16_t routine, std::uint16_t ix, std::uint16_t de, std::uint16_t af) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  bus->poke(0x8100, 0x18);  // JR $
  bus->poke(0x8101, 0xFE);
  bus->poke(0x7F00, 0x00);  // the return address on the stack
  bus->poke(0x7F01, 0x81);
  auto* hooks = s.core().service<emu::ExecHooks>();
  auto* debug = s.core().service<emu::Debuggable>();
  bool sent = false;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (!sent && (pc < 0x38 || pc > 0x52)) {
      debug->set_register("SP", 0x7F00);
      debug->set_register("IX", ix);
      debug->set_register("DE", de);
      debug->set_register("AF", af);
      debug->set_register("PC", routine);
      sent = true;
    }
  });
  run(s, 2);
  hooks->set_exec_hook({});
  REQUIRE(sent);
}

} // namespace

TEST_CASE("Tape recording onto a blank tape: the deck's blank CSW goes in, and what the ROM SAVEs is written",
          "[zx][tape]") {
  std::vector<std::uint8_t> data(64);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>(i * 5 + 1);
  }
  auto s = boot("ZXSpectrum48");
  run(*s, 150);
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  CHECK(blank->extension == "csw");
  s->insert_media(deck->media_slot(), blank->image, "Blank tape.csw", "C:/somewhere/Blank tape.csw");
  CHECK(deck->loaded());  // a tape is in, with nothing on it yet
  press_control(*s, "Record Tape");
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < data.size(); ++i) {
    bus->poke(0x8000 + i, data[i]);
  }
  call_rom(*s, 0x04C2, 0x8000, static_cast<std::uint16_t>(data.size()), 0xFF00);  // SA-BYTES
  run(*s, 200);
  press_control(*s, "Stop Tape");
  CHECK(deck->loaded());
  const auto written = s->written_media();
  REQUIRE(written.size() == 1);

  // a fresh machine LOADs it back
  auto t = boot("ZXSpectrum48");
  run(*t, 150);
  t->insert_media(0, written[0].image, "recorded.csw");
  press_control(*t, "Play Tape");
  call_rom(*t, 0x0556, 0x9000, static_cast<std::uint16_t>(data.size()), 0xFF01);  // LD-BYTES
  run(*t, 400);
  auto* bus2 = t->core().service<emu::MemoryDomains>()->find("System Bus");
  std::vector<std::uint8_t> loaded(data.size());
  for (std::size_t i = 0; i < data.size(); ++i) {
    loaded[i] = bus2->peek(0x9000 + i);
  }
  CHECK(loaded == data);
}

TEST_CASE("Tape recording: what the ROM SAVEs is recorded, and LOADs back from the written CSW (decision 20)",
          "[zx][tape]") {
  std::vector<std::uint8_t> data(100);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>(i * 7 + 3);
  }
  // a tape to record onto: one small block, so the tape has a file
  const std::vector<std::uint8_t> tap = {3, 0, 0xFF, 0x55, 0xAA};
  auto s = boot("ZXSpectrum48");
  run(*s, 150);
  s->insert_media(0, tap, "blank.tap", "C:/somewhere/blank.tap");
  press_control(*s, "Record Tape");
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < data.size(); ++i) {
    bus->poke(0x8000 + i, data[i]);
  }
  call_rom(*s, 0x04C2, 0x8000, static_cast<std::uint16_t>(data.size()), 0xFF00);  // SA-BYTES: A = &FF (data)
  run(*s, 250);
  press_control(*s, "Stop Tape");
  const auto written = s->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].extension == "csw");

  // a fresh machine LOADs it with the ROM's LD-BYTES
  auto t = boot("ZXSpectrum48");
  run(*t, 150);
  t->insert_media(0, written[0].image, "blank.csw");
  press_control(*t, "Play Tape");
  call_rom(*t, 0x0556, 0x9000, static_cast<std::uint16_t>(data.size()), 0xFF01);  // LD-BYTES: carry set, load
  run(*t, 400);
  auto* bus2 = t->core().service<emu::MemoryDomains>()->find("System Bus");
  std::vector<std::uint8_t> loaded(data.size());
  for (std::size_t i = 0; i < data.size(); ++i) {
    loaded[i] = bus2->peek(0x9000 + i);
  }
  CHECK(loaded == data);
}

// The Kempston mouse: a program reads its three ports (&FBDF X, &FFDF Y, &FADF the buttons) into memory over and
// over. The mouse moved 10 right and 4 down a frame for 5 frames with the left button held: X counts up 50, Y down
// 20 (it counts up as the mouse moves up), and the buttons read with bit 1 clear. Without the setting the ports are
// the floating bus, not the mouse.
TEST_CASE("ZX Spectrum: the Kempston mouse's ports", "[zx]") {
  const auto& f = zx();
  emu::SettingsValues sync(f.sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("kempston_mouse", true);
  host::Session s(f, sync, emu::SettingsValues(f.settings_schema()), options());
  run(s, 150);
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  const std::uint8_t code[] = {
      0xF3,                    // DI
      0x01, 0xDF, 0xFB,        // loop: LD BC,&FBDF
      0xED, 0x78,              // IN A,(C)
      0x32, 0x00, 0x90,        // LD (&9000),A
      0x06, 0xFF, 0xED, 0x78,  // LD B,&FF : IN A,(C)
      0x32, 0x01, 0x90,        // LD (&9001),A
      0x06, 0xFA, 0xED, 0x78,  // LD B,&FA : IN A,(C)
      0x32, 0x02, 0x90,        // LD (&9002),A
      0x18, 0xE8,              // JR loop
  };
  for (std::size_t i = 0; i < sizeof code; ++i) {
    bus->poke(0x8000 + i, code[i]);
  }
  auto* hooks = s.core().service<emu::ExecHooks>();
  auto* debug = s.core().service<emu::Debuggable>();
  bool sent = false;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (!sent && (pc < 0x38 || pc > 0x52)) {
      debug->set_register("SP", 0x7F00);
      debug->set_register("PC", 0x8000);
      sent = true;
    }
  });
  run(s, 2);
  hooks->set_exec_hook({});
  REQUIRE(sent);
  const auto x0 = bus->peek(0x9000), y0 = bus->peek(0x9001);
  CHECK(bus->peek(0x9002) == 0xFF);  // no button
  auto in = s.make_input();
  in.set_axis(*s.controller().find_axis("Mouse X"), 10);
  in.set_axis(*s.controller().find_axis("Mouse Y"), 4);
  in.set_pressed(*s.controller().find_button("Mouse Left"), true);
  run(s, 5, &in);
  CHECK(static_cast<std::uint8_t>(bus->peek(0x9000) - x0) == 50);
  CHECK(static_cast<std::uint8_t>(y0 - bus->peek(0x9001)) == 20);
  CHECK(bus->peek(0x9002) == 0xFD);  // the left button: bit 1
  // and a state keeps them
  const auto state = s.save_state();
  run(s, 3, &in);
  s.load_state(state);
  run(s, 1);
  CHECK(static_cast<std::uint8_t>(bus->peek(0x9000) - x0) == 50);
}

// The Fuller Box's joystick (Joystick 1 set to Fuller): a program reads port &7F into memory over and over. Nothing
// held reads &FF; P1 Up and the button clear bits 0 and 7. With the Kempston on P1 instead, &7F is not a joystick.
TEST_CASE("ZX Spectrum: the Fuller joystick's port", "[zx]") {
  const auto read_7f = [](const char* type, std::initializer_list<const char*> held) {
    const auto& f = zx();
    emu::SettingsValues sync(f.sync_schema());
    sync.set("machine", std::string("ZXSpectrum48"));
    sync.set("joystick1", std::string(type));
    host::Session s(f, sync, emu::SettingsValues(f.settings_schema()), options());
    run(s, 150);
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    const std::uint8_t code[] = {
        0xF3,              // DI
        0xDB, 0x7F,        // loop: IN A,(&7F)  (A, zeroed below, is the port's high byte)
        0x32, 0x00, 0x90,  // LD (&9000),A
        0xAF,              // XOR A
        0x18, 0xF8,        // JR loop
    };
    for (std::size_t i = 0; i < sizeof code; ++i) {
      bus->poke(0x8000 + i, code[i]);
    }
    auto* hooks = s.core().service<emu::ExecHooks>();
    auto* debug = s.core().service<emu::Debuggable>();
    bool sent = false;
    hooks->set_exec_hook([&](std::uint64_t pc) {
      if (!sent && (pc < 0x38 || pc > 0x52)) {
        debug->set_register("SP", 0x7F00);
        debug->set_register("PC", 0x8000);
        sent = true;
      }
    });
    run(s, 2);
    hooks->set_exec_hook({});
    REQUIRE(sent);
    auto in = s.make_input();
    for (const auto* b : held) {
      in.set_pressed(*s.controller().find_button(b), true);
    }
    run(s, 2, &in);
    return bus->peek(0x9000);
  };
  CHECK(read_7f("Fuller", {}) == 0xFF);
  CHECK(read_7f("Fuller", {"P1 Up", "P1 Button"}) == 0x7E);
  CHECK(read_7f("Fuller", {"P1 Left"}) == 0xFB);
  CHECK(read_7f("Fuller", {"P1 Right", "P1 Down"}) == 0xF5);
  // the Kempston on P1: &7F is the floating bus, the same whatever is held
  CHECK(read_7f("Kempston", {"P1 Up", "P1 Button"}) == read_7f("Kempston", {}));
}

// An AY on a 48K: a program sets channel A to a tone at full volume through the interface's ports (the Melodik's
// &FFFD/&BFFD, the Fuller Box's &3F/&5F) and waits. With the interface it sounds; without one the ports are nothing.
TEST_CASE("ZX Spectrum: the 48K's AY interfaces play a tone", "[zx]") {
  const auto energy = [](const char* iface) {
    const auto& f = zx();
    emu::SettingsValues sync(f.sync_schema());
    sync.set("machine", std::string("ZXSpectrum48"));
    sync.set("ay_interface", std::string(iface));
    host::Session s(f, sync, emu::SettingsValues(f.settings_schema()), options());
    run(s, 150);
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    const bool fuller = std::string(iface) == "Fuller";
    std::vector<std::uint8_t> code = {0xF3};  // DI
    const auto put = [&](int reg, int value) {
      if (fuller) {
        // LD A,reg : OUT (&3F),A : LD A,value : OUT (&5F),A
        for (const int b : {0x3E, reg, 0xD3, 0x3F, 0x3E, value, 0xD3, 0x5F}) {
          code.push_back(static_cast<std::uint8_t>(b));
        }
      } else {
        // LD BC,&FFFD : LD A,reg : OUT (C),A : LD B,&BF : LD A,value : OUT (C),A
        for (const int b : {0x01, 0xFD, 0xFF, 0x3E, reg, 0xED, 0x79, 0x06, 0xBF, 0x3E, value, 0xED, 0x79}) {
          code.push_back(static_cast<std::uint8_t>(b));
        }
      }
    };
    put(0, 0x00);
    put(1, 0x01);  // channel A's period: 256 (about 430 Hz)
    put(7, 0x3E);  // the mixer: tone A only
    put(8, 0x0F);  // channel A at full volume
    code.insert(code.end(), {0x18, 0xFE});  // JR $
    for (std::size_t i = 0; i < code.size(); ++i) {
      bus->poke(0x8000 + i, code[i]);
    }
    auto* hooks = s.core().service<emu::ExecHooks>();
    auto* debug = s.core().service<emu::Debuggable>();
    bool sent = false;
    hooks->set_exec_hook([&](std::uint64_t pc) {
      if (!sent && (pc < 0x38 || pc > 0x52)) {
        debug->set_register("SP", 0x7F00);
        debug->set_register("PC", 0x8000);
        sent = true;
      }
    });
    run(s, 5);
    hooks->set_exec_hook({});
    long total = 0;
    const auto idle = s.make_input();
    for (int i = 0; i < 25; ++i) {
      s.run_frame(idle);
      for (const auto v : s.core().audio().samples) {
        total += std::abs(v);
      }
    }
    return total;
  };
  const auto melodik = energy("Melodik"), fuller = energy("Fuller"), none = energy("None");
  INFO("Melodik " << melodik << ", Fuller " << fuller << ", none " << none);
  CHECK(melodik > 1'000'000);
  CHECK(fuller > 1'000'000);
  CHECK(none * 20 < melodik);
}

// An Interface 2 cartridge: its ROM takes the place of the Spectrum's (on the 128 of both its ROMs) and the machine
// starts from it. A cartridge built here sets the border red; out again, the machine starts from its own ROM (the
// border white); a savestate keeps which is in.
TEST_CASE("ZX Spectrum: an Interface 2 cartridge starts the machine", "[zx]") {
  for (const char* model : {"ZXSpectrum48", "ZXSpectrum128"}) {
    auto s = boot(model);
    run(*s, 150);
    const auto white = pixel(*s, 2, 2);
    const auto slots = s->core().service<emu::MediaBay>()->slots();
    std::size_t cart = 0;
    while (cart < slots.size() && slots[cart].id != "cartridge") {
      ++cart;
    }
    REQUIRE(cart < slots.size());
    std::vector<std::uint8_t> rom(0x4000, 0xFF);
    const std::uint8_t code[] = {0xF3, 0x3E, 0x02, 0xD3, 0xFE, 0x18, 0xFE};  // DI : LD A,2 : OUT (&FE),A : JR $
    std::copy(std::begin(code), std::end(code), rom.begin());
    s->insert_media(cart, rom, "red.rom");
    run(*s, 5);
    const auto red = pixel(*s, 2, 2);
    INFO(model);
    CHECK(red != white);
    CHECK(((red >> 16) & 0xFF) > 100);
    CHECK((red & 0xFF) < 60);
    const auto state = s->save_state();
    s->select_media(cart, std::nullopt);  // out: the machine's own ROM again
    run(*s, 150);
    CHECK(pixel(*s, 2, 2) == white);
    s->load_state(state);  // the cartridge back in, as it was
    run(*s, 2);
    CHECK(pixel(*s, 2, 2) == red);
  }
}

// The SpecDrum: a program writes a square wave of samples to port &DF. With it fitted (a cosmetic setting) it sounds;
// without, the port is nothing.
TEST_CASE("ZX Spectrum: the SpecDrum plays samples", "[zx]") {
  const auto energy = [](bool fitted) {
    const auto& f = zx();
    emu::SettingsValues sync(f.sync_schema());
    sync.set("machine", std::string("ZXSpectrum48"));
    emu::SettingsValues settings(f.settings_schema());
    settings.set("specdrum", fitted);
    settings.set("ear_volume", std::int64_t{0});
    host::Session s(f, sync, settings, options());
    run(s, 150);
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    const std::uint8_t code[] = {
        0xF3,                          // DI
        0x3E, 0xFF, 0xD3, 0xDF,        // loop: LD A,&FF : OUT (&DF),A
        0x06, 0x00, 0x10, 0xFE,        // a wait
        0x3E, 0x00, 0xD3, 0xDF,        // LD A,0 : OUT (&DF),A
        0x06, 0x00, 0x10, 0xFE,        // a wait
        0x18, 0xEE,                    // JR loop
    };
    for (std::size_t i = 0; i < sizeof code; ++i) {
      bus->poke(0x8000 + i, code[i]);
    }
    auto* hooks = s.core().service<emu::ExecHooks>();
    auto* debug = s.core().service<emu::Debuggable>();
    bool sent = false;
    hooks->set_exec_hook([&](std::uint64_t pc) {
      if (!sent && (pc < 0x38 || pc > 0x52)) {
        debug->set_register("SP", 0x7F00);
        debug->set_register("PC", 0x8000);
        sent = true;
      }
    });
    run(s, 5);
    hooks->set_exec_hook({});
    long total = 0;
    const auto idle = s.make_input();
    for (int i = 0; i < 25; ++i) {
      s.run_frame(idle);
      for (const auto v : s.core().audio().samples) {
        total += std::abs(v);
      }
    }
    return total;
  };
  const auto with = energy(true), without = energy(false);
  INFO("SpecDrum " << with << ", none " << without);
  CHECK(with > 1'000'000);
  CHECK(without * 20 < with);
}

// TurboSound: a program chooses the second chip (&FE to &FFFD), sets a tone on its channel A, chooses the first (&FF)
// and silences that chip's channel A. With TurboSound the second chip plays on; with one AY every write reached it, the
// last one silencing it. A savestate and the determinism check carry both chips.
TEST_CASE("ZX Spectrum: TurboSound's second AY", "[zx]") {
  const auto energy = [](bool turbosound) {
    const auto& f = zx();
    emu::SettingsValues sync(f.sync_schema());
    sync.set("machine", std::string("ZXSpectrum128"));
    sync.set("turbosound", turbosound);
    host::Session s(f, sync, emu::SettingsValues(f.settings_schema()), options());
    run(s, 150);
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    std::vector<std::uint8_t> code = {0xF3};  // DI
    const auto select = [&](int value) {     // LD BC,&FFFD : LD A,value : OUT (C),A
      for (const int b : {0x01, 0xFD, 0xFF, 0x3E, value, 0xED, 0x79}) {
        code.push_back(static_cast<std::uint8_t>(b));
      }
    };
    const auto put = [&](int reg, int value) {  // select the register, then LD B,&BF : LD A,value : OUT (C),A
      select(reg);
      for (const int b : {0x06, 0xBF, 0x3E, value, 0xED, 0x79}) {
        code.push_back(static_cast<std::uint8_t>(b));
      }
    };
    select(0xFE);  // the second chip
    put(0, 0x00);
    put(1, 0x01);
    put(7, 0x3E);
    put(8, 0x0F);
    select(0xFF);  // the first
    put(8, 0x00);
    code.insert(code.end(), {0x18, 0xFE});  // JR $
    for (std::size_t i = 0; i < code.size(); ++i) {
      bus->poke(0x8000 + i, code[i]);
    }
    auto* hooks = s.core().service<emu::ExecHooks>();
    auto* debug = s.core().service<emu::Debuggable>();
    bool sent = false;
    hooks->set_exec_hook([&](std::uint64_t pc) {
      if (!sent && (pc < 0x38 || pc > 0x52)) {
        debug->set_register("SP", 0x7F00);
        debug->set_register("PC", 0x8000);
        sent = true;
      }
    });
    run(s, 5);
    hooks->set_exec_hook({});
    long total = 0;
    const auto idle = s.make_input();
    for (int i = 0; i < 25; ++i) {
      s.run_frame(idle);
      for (const auto v : s.core().audio().samples) {
        total += std::abs(v);
      }
    }
    return total;
  };
  const auto two = energy(true), one = energy(false);
  INFO("TurboSound " << two << ", one AY " << one);
  CHECK(two > 1'000'000);
  CHECK(one * 20 < two);
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum128"));
  sync.set("turbosound", true);
  const auto report = host::verify_determinism(zx(), sync, 200, 1, options());
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// The Covox and the Soundrive (the Pentagon's, on any model): a square wave written to #FB with the Covox sounds on both sides; to
// #0F with the Soundrive, on the left alone.
TEST_CASE("ZX Spectrum: the Covox and the Soundrive", "[zx]") {
  const auto energy = [](const char* covox, int port) {
    const auto& f = zx();
    emu::SettingsValues sync(f.sync_schema());
    sync.set("machine", std::string("ZXSpectrum128"));  // (the Pentagon's ROM is local only; the DACs are any model's)
    emu::SettingsValues settings(f.settings_schema());
    settings.set("covox", std::string(covox));
    settings.set("ear_volume", std::int64_t{0});
    host::Session s(f, sync, settings, options());
    run(s, 150);
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    const auto p = static_cast<std::uint8_t>(port);
    const std::uint8_t code[] = {
        0xF3,                       // DI
        0x3E, 0xFF, 0xD3, p,        // loop: LD A,&FF : OUT (port),A
        0x06, 0x00, 0x10, 0xFE,     // a wait
        0x3E, 0x00, 0xD3, p,        // LD A,0 : OUT (port),A
        0x06, 0x00, 0x10, 0xFE,     // a wait
        0x18, 0xEE,                 // JR loop
    };
    for (std::size_t i = 0; i < sizeof code; ++i) {
      bus->poke(0x8000 + i, code[i]);
    }
    auto* hooks = s.core().service<emu::ExecHooks>();
    auto* debug = s.core().service<emu::Debuggable>();
    bool sent = false;
    hooks->set_exec_hook([&](std::uint64_t pc) {
      if (!sent && (pc < 0x38 || pc > 0x52)) {
        debug->set_register("SP", 0x7F00);
        debug->set_register("PC", 0x8000);
        sent = true;
      }
    });
    run(s, 5);
    hooks->set_exec_hook({});
    long l = 0, r = 0;
    const auto idle = s.make_input();
    for (int i = 0; i < 25; ++i) {
      s.run_frame(idle);
      const auto a = s.core().audio().samples;
      for (std::size_t k = 0; k + 1 < a.size(); k += 2) {
        l += std::abs(a[k]);
        r += std::abs(a[k + 1]);
      }
    }
    return std::pair{l, r};
  };
  const auto [cl, cr] = energy("Covox", 0xFB);
  INFO("Covox " << cl << "/" << cr);
  CHECK(cl > 1'000'000);
  CHECK(cl == cr);
  const auto [sl, sr] = energy("Soundrive", 0x0F);
  INFO("Soundrive " << sl << "/" << sr);
  CHECK(sl > 1'000'000);
  CHECK(sr * 20 < sl);
  const auto [nl, nr] = energy("None", 0xFB);
  CHECK(nl * 20 < cl);
}

// Interface 2 cartridges (ROM dumps from fruitcake.plus.com, local only): Sinclair's ten, the unreleased prototypes,
// the test cartridges, the third-party ROMs and the game conversions, every 8K or 16K .bin or .rom under the folder.
// Each starts the machine and draws its own screen (none is the ROM's start-up screen, nor a blank one), the 8K ones
// mirrored to 16K. The RS232 ROM is a patched Spectrum ROM, so its screen is the ROM's own.
TEST_CASE("ZX Spectrum: Interface 2 cartridges start (local)", "[zx][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/zx/if2";
  if (!std::filesystem::exists(dir)) {
    SKIP("the cartridges are local only (tests/data/local/zx/if2)");
  }
  const auto frame_hash = [](host::Session& s) {
    const auto v = s.core().video();
    std::uint64_t h = 1469598103934665603ULL;
    std::set<std::uint32_t> colours;
    for (int y = 0; y < v.height; ++y) {
      for (int x = 0; x < v.width; ++x) {
        const auto c = v.row(y)[x];
        colours.insert(c);
        h = (h ^ c) * 1099511628211ULL;
      }
    }
    return std::pair{h, colours.size()};
  };
  auto plain = boot("ZXSpectrum48");
  run(*plain, 300);
  const auto rom_screen = frame_hash(*plain).first;
  std::vector<std::filesystem::path> roms;
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    const auto ext = e.path().extension();
    if (e.path().parent_path().filename() == "zxc") {
      continue;  // (Paul Farrow's ZXC images: their own test, on a 128)
    }
    if (e.is_regular_file() && (ext == ".bin" || ext == ".rom") &&
        (e.file_size() == 8192 || e.file_size() == 16384)) {
      roms.push_back(e.path());
    }
  }
  std::sort(roms.begin(), roms.end());
  int official = 0;
  for (const auto& path : roms) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> rom((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto name = path.filename().string();
    official += name.starts_with('G') && name.ends_with("R_ROM.bin");
    auto s = boot("ZXSpectrum48");
    run(*s, 10);
    const auto slots = s->core().service<emu::MediaBay>()->slots();
    std::size_t cart = 0;
    while (cart < slots.size() && slots[cart].id != "cartridge") {
      ++cart;
    }
    REQUIRE(cart < slots.size());
    s->insert_media(cart, rom, name);
    run(*s, 300);
    const auto [hash, colours] = frame_hash(*s);
    INFO(name);
    if (!name.starts_with("RS232")) {
      CHECK(hash != rom_screen);
    }
    CHECK(colours >= 2);
  }
  CHECK(official == 10);
}

// A write to 7FFD that selects the shadow screen and locks the paging in one go (&2F) leaves the shadow screen
// showing: the lock only stops later writes. A program fills bank 7's attributes with red paper, then writes &2F.
TEST_CASE("ZX Spectrum: locking 7FFD keeps the shadow screen it selects", "[zx]") {
  auto s = boot("ZXSpectrum128");
  run(*s, 150);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  const std::uint8_t code[] = {
      0xF3,                    // DI
      0x01, 0xFD, 0x7F,        // LD BC,&7FFD
      0x3E, 0x07, 0xED, 0x79,  // LD A,7 : OUT (C),A (bank 7 at &C000, the normal screen)
      0x21, 0x00, 0xD8,        // LD HL,&D800 (bank 7's screen's attributes)
      0x11, 0x01, 0xD8,        // LD DE,&D801
      0x36, 0x10,              // LD (HL),&10 (red paper)
      0x01, 0xFF, 0x02,        // LD BC,&02FF
      0xED, 0xB0,              // LDIR
      0x01, 0xFD, 0x7F,        // LD BC,&7FFD
      0x3E, 0x2F, 0xED, 0x79,  // LD A,&2F : OUT (C),A (bank 7, the shadow screen, locked)
      0x18, 0xFE,              // JR $
  };
  for (std::size_t i = 0; i < sizeof code; ++i) {
    bus->poke(0x8000 + i, code[i]);
  }
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* debug = s->core().service<emu::Debuggable>();
  bool sent = false;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (!sent && (pc < 0x38 || pc > 0x52)) {
      debug->set_register("PC", 0x8000);
      sent = true;
    }
  });
  run(*s, 5);
  hooks->set_exec_hook({});
  const auto v = s->core().video();
  const auto middle = v.row(v.height / 2)[v.width / 2];
  INFO(std::hex << middle);
  CHECK(((middle >> 16) & 0xFF) > 0xA0);  // red
  CHECK(((middle >> 8) & 0xFF) < 0x40);
  CHECK((middle & 0xFF) < 0x40);
}

// Paul Farrow's ZX80, ZX81 and TS1500 emulator cartridges (fruitcake.plus.com, local only): 16K ROMs for a
// Spectrum 128's Interface 2 that run the machine's own ROM on the 128, drawing through the shadow screen (selected
// and locked in one write). Each reaches its menu: the cyan bar, white, black and the 128's stripes.
TEST_CASE("ZX Spectrum: the ZX80 and ZX81 emulator cartridges reach their menus on a 128 (local)", "[zx][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/zx/if2/zxc";
  if (!std::filesystem::exists(dir)) {
    SKIP("the cartridges are local only (tests/data/local/zx/if2/zxc)");
  }
  int n = 0;
  for (const auto& e : std::filesystem::directory_iterator(dir)) {
    const auto name = e.path().filename().string();
    if (!name.starts_with("S128_") || e.file_size() != 16384) {
      continue;
    }
    ++n;
    std::ifstream in(e.path(), std::ios::binary);
    const std::vector<std::uint8_t> rom((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto s = boot("ZXSpectrum128");
    run(*s, 10);
    const auto slots = s->core().service<emu::MediaBay>()->slots();
    std::size_t cart = 0;
    while (cart < slots.size() && slots[cart].id != "cartridge") {
      ++cart;
    }
    REQUIRE(cart < slots.size());
    s->insert_media(cart, rom, name);
    run(*s, 300);
    const auto v = s->core().video();
    std::set<std::uint32_t> colours;
    for (int y = 0; y < v.height; ++y) {
      for (int x = 0; x < v.width; ++x) {
        colours.insert(v.row(y)[x]);
      }
    }
    INFO(name);
    CHECK(colours.size() >= 5);  // (a blank screen of the normal bank shows two)
  }
  CHECK(n == 7);
}

// The Pentagon starts in TR-DOS (its /RESET sets the DOS flip-flop), goes on to the 128 menu, and its TR-DOS item
// still works (local: the Pentagon's ROMs and a TRD): RUN at TR-DOS's prompt runs Babylon 5's boot file and the game
// draws its screen.
TEST_CASE("ZX Spectrum: the Pentagon boots a TR-DOS disk from its menu (local)", "[zx][local]") {
  const auto local = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
  const auto disk_path = local / "disks" / "Babylon 5 (1999)(Trolls)(128K)(RU).trd";
  if (!std::filesystem::exists(local / "firmware" / "zxspectrum" / "ZX_pentagon.rom") ||
      !std::filesystem::exists(disk_path)) {
    SKIP("the Pentagon's ROMs and the disk are local only");
  }
  static host::FirmwareManager fw(local / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(zx().firmware());
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("Pentagon128"));
  host::Session s(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
  std::ifstream in(disk_path, std::ios::binary);
  const std::vector<std::uint8_t> disk((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  s.insert_media(1, disk, disk_path.filename().string());
  const auto& def = s.controller();
  const auto press = [&](std::initializer_list<const char*> names) {
    auto input = s.make_input();
    for (const auto* n : names) {
      for (std::size_t i = 0; i < def.buttons().size(); ++i) {
        if (def.buttons()[i].name == n) {
          input.set_pressed(i, true);
        }
      }
    }
    run(s, 5, &input);
    run(s, 8);
  };
  run(s, 350);  // the menu (TR-DOS's start first)
  for (int i = 0; i < 4; ++i) {
    press({"Key Caps Shift", "Key 6"});  // down to TR-DOS
  }
  press({"Key Return"});
  run(s, 100);
  press({"Key R"});  // RUN: TR-DOS runs the disk's boot file
  press({"Key Return"});
  run(s, 1200);
  const auto v = s.core().video();
  std::set<std::uint32_t> colours;
  for (int y = 0; y < v.height; ++y) {
    for (int x = 0; x < v.width; ++x) {
      colours.insert(v.row(y)[x]);
    }
  }
  CHECK(colours.size() >= 8);  // the game's screen (TR-DOS's prompt has a handful)
}
