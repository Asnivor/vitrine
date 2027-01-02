// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"
#include "devices/storage/tape/formats/cjr/cjr.h"
#include "devices/storage/tape/formats/dai_tape/dai_tape.h"
#include "devices/storage/tape/formats/jr100_prg/jr100_prg.h"
#include "devices/storage/tape/formats/l3_tape/l3_tape.h"
#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/core.h"
#include "host/session.h"
#include "host/typing/apple2_tapes.h"
#include "host/typing/loading.h"
#include "host/typing/risc_os_desktop.h"
#include "host/typing/typist.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {
namespace {

// A keyboard and nothing else.
class Keyboard final : public emu::Core, public emu::OnScreenKeyboard {
public:
  Keyboard(std::initializer_list<const char*> names) : controls_("keys") {
    for (const auto* name : names) {
      controls_.add_button(name);
    }
  }
  [[nodiscard]] const emu::ControllerDefinition& controller() const override { return controls_; }
  emu::FrameResult run_frame(const emu::InputFrame& /*input*/, emu::RunFlags /*flags*/) override { return {}; }
  [[nodiscard]] emu::VideoView video() const override { return {}; }
  [[nodiscard]] emu::AudioView audio() const override { return {}; }
  [[nodiscard]] Rational refresh_rate() const override { return {50, 1}; }
  [[nodiscard]] emu::FrameCounters counters() const override { return {}; }
  void reset_counters() override {}
  void sync_state(emu::StateArchive& /*archive*/) override {}
  void put_settings(const emu::SettingsValues& /*settings*/) override {}
  void* query_service(emu::ServiceId id) override {
    return id == emu::ServiceId::OnScreenKeyboard ? static_cast<emu::OnScreenKeyboard*>(this) : nullptr;
  }
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override { return rows; }
  void add_axis(const char* name) { controls_.add_axis(name, {-127, 127, 0}); }

  std::vector<emu::KeyboardRow> rows;

private:
  emu::ControllerDefinition controls_;
};

// What is held, each change of it: "2:Shift 4:Shift,2 1:Shift 4:" for a shifted 2.
std::string typed(Keyboard& keys, std::string_view system, std::string_view script) {
  Typist typist(keys, system);
  typist.type(script);
  std::string out, last;
  int frames = 0;
  const auto flush = [&] {
    if (frames > 0) {
      out += (out.empty() ? "" : " ") + std::to_string(frames) + ":" + last;
    }
  };
  while (typist.busy()) {
    std::string now;
    for (const auto i : typist.next_frame()) {
      now += (now.empty() ? "" : ",") + keys.controller().buttons()[i].name;
    }
    for (const auto& axis : typist.moved()) {
      now += "X" + std::to_string(axis.value);
    }
    if (now != last) {
      flush();
      last = now;
      frames = 0;
    }
    ++frames;
  }
  flush();
  return out;
}

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

std::string loading(const char* core, std::string_view name, const std::vector<std::uint8_t>& data,
                    std::vector<std::pair<std::string, std::string>> settings = {}) {
  const auto* factory = cores::find_core(core);
  REQUIRE(factory != nullptr);
  emu::SettingsValues sync(factory->sync_schema());
  for (const auto& [key, value] : settings) {
    sync.set_from_string(key, value);
  }
  return loading_script(*factory, sync, name, data);
}

struct File {
  std::string_view name; // eight letters and three
  std::string_view contents;
  std::uint8_t attributes = 0;
};
// 360 KB: the boot sector's parameters, two tables of two sectors, 112 entries, and a cluster of 1 KB to a file
std::vector<std::uint8_t> fat_disk(const std::vector<File>& files) {
  std::vector<std::uint8_t> d(368640);
  constexpr std::array<std::uint8_t, 19> kParameters{0x00, 0x02, 2, 1, 0, 2, 112, 0, 0xD0, 0x02,
                                                     0xFD, 2,    0, 9, 0, 2, 0,   0, 0};
  std::ranges::copy(kParameters, d.begin() + 11);
  constexpr std::size_t kTable = 512, kFolder = 5 * 512, kData = 12 * 512, kCluster = 1024;
  std::vector<unsigned> entries{0xFFD, 0xFFF};
  for (std::size_t i = 0; i < files.size(); ++i) {
    std::ranges::copy(files[i].name, d.begin() + static_cast<std::ptrdiff_t>(kFolder + i * 32));
    d[kFolder + i * 32 + 26] = static_cast<std::uint8_t>(i + 2);
    d[kFolder + i * 32 + 11] = files[i].attributes;
    d[kFolder + i * 32 + 28] = static_cast<std::uint8_t>(files[i].contents.size());
    d[kFolder + i * 32 + 29] = static_cast<std::uint8_t>(files[i].contents.size() >> 8);
    std::ranges::copy(files[i].contents, d.begin() + static_cast<std::ptrdiff_t>(kData + i * kCluster));
    entries.push_back(0xFFF);
  }
  for (std::size_t i = 0; i < entries.size(); ++i) {
    for (const std::size_t table : {kTable, 3 * kTable}) {
      const std::size_t at = table + i * 3 / 2;
      const unsigned value = i % 2 == 0 ? entries[i] : entries[i] << 4;
      d[at] = static_cast<std::uint8_t>(d[at] | (value & 0xFF));
      d[at + 1] = static_cast<std::uint8_t>(d[at + 1] | value >> 8);
    }
  }
  return d;
}

} // namespace

TEST_CASE("The Octopus's ROM is told where to load from when it has a hard disk", "[typing]") {
  CHECK(loading("octopus", "system.imd", bytes("IMD 1.18")).empty());
  CHECK(loading("tsconf", "card.img", bytes("x")) == "{Left Shift*60}"); // Caps Shift: its boot.$c
  CHECK(loading("octopus", "system.imd", bytes("IMD 1.18"), {{"hard_disk", "10"}}) == "~578F");
  CHECK(loading("octopus", "disk.img", std::vector<std::uint8_t>(3 << 20), {{"hard_disk", "10"}, {"memory", "768"}}) == "~834W");
}

TEST_CASE("The typist presses the machine's own keys", "[typing]") {
  Keyboard keys{"Key A", "Key 2", "Key Left SHIFT", "Key RETURN", "Key Colon", "Play Tape", "Key Quote"};
  CHECK(typed(keys, "", "a") == "4:Key A 4:");
  CHECK(typed(keys, "", "~10\n") == "10: 4:Key RETURN 4:");
  CHECK(typed(keys, "", "\"") == "2:Key Left SHIFT 4:Key Left SHIFT,Key 2 1:Key Left SHIFT 4:");
  CHECK(typed(keys, "oric", "\"") == "2:Key Left SHIFT 4:Key Left SHIFT,Key Quote 1:Key Left SHIFT 4:");
  CHECK(typed(keys, "", "{Play Tape}") == "4:Play Tape 4:");
  CHECK(typed(keys, "", "{A+2+}") == "2:Key A 4:Key A,Key 2 50:Key A 4:");
  CHECK(typed(keys, "", "{Shift*30}") == "30:Key Left SHIFT 4:");
  // what the keyboard hasn't got is left out, and with no tape deck there is nothing to play or wait for
  CHECK(typed(keys, "", "%{F1}") == "");
  CHECK(typed(keys, "", "~10{}2") == "10: 4:Key 2 4:"); // not 102 frames
  CHECK(typed(keys, "", "{Play}{Tape}a") == "4:Key A 4:");
  // an axis has its value for so many frames, and nothing after it
  Keyboard mouse{"Mouse Left"};
  mouse.add_axis("Mouse X");
  CHECK(typed(mouse, "", "{Mouse X=-20*3}{Mouse X=5}{Mouse Left*2}") == "3:X-20 1:X5 2:Mouse Left 4:");
  CHECK(typed(mouse, "", "{Mouse Y=5}{Mouse X=}") == "");
  // a mark that nothing else knows is where the keyboard has it printed
  Keyboard c64{"Key Left Shift", "Key 2", "Key 4"};
  CHECK(typed(c64, "c64", "$").empty());
  c64.rows = {{{{"Key 2", "2", "@"}, {"Key 4", "4", "$"}}}};
  CHECK(typed(c64, "c64", "$") == "2:Key Left Shift 4:Key Left Shift,Key 4 1:Key Left Shift 4:");
  CHECK(typed(c64, "c64", "\"") == "2:Key Left Shift 4:Key Left Shift,Key 2 1:Key Left Shift 4:");
  // a PC's colon is a shifted semicolon, whatever other machines' twos and eights give
  Keyboard pc{"Key Left Shift", "Key ;", "Key 8", "Key \\"};
  CHECK(typed(pc, "ibmpc", ":") == "2:Key Left Shift 4:Key Left Shift,Key ; 1:Key Left Shift 4:");
  CHECK(typed(pc, "ibmpc", "*") == "2:Key Left Shift 4:Key Left Shift,Key 8 1:Key Left Shift 4:");
  CHECK(typed(pc, "ibmpc", "|") == "2:Key Left Shift 4:Key Left Shift,Key \\ 1:Key Left Shift 4:");
  CHECK(typed(pc, "smc777", ":") == typed(pc, "ibmpc", ":"));
  // on a Japanese machine it is the plus, and only there is that typed so
  CHECK(typed(pc, "multi8", "+") == "2:Key Left Shift 4:Key Left Shift,Key ; 1:Key Left Shift 4:");
  CHECK(typed(pc, "", "+").empty());
  // the VideoBrain's SHIFT is a lock, off again at the end
  Keyboard brain{"Key Shift", "Key D", "Key Next"};
  CHECK(typed(brain, "videobrain", "D5\n") ==
        "4:Key D 4: 4:Key Shift 4: 4:Key D 4: 4:Key Next 4: 4:Key Shift 4:");
  // the Astrocade's words are a key each, and its letters two; a word waits until it is printed
  Keyboard pad{"Key =", "Key +", "Key 2", "Key 4", "Key CE", "Key 8"};
  CHECK(typed(pad, "astrocade", "print 0") == "4:Key = 4: 4:Key + 28: 4:Key 2 4:");
  CHECK(typed(pad, "astrocade", "PP") == "4:Key CE 4: 4:Key 8 4: 4:Key CE 4: 4:Key 8 4:");
  // a PET's graphics keyboard has the signs on keys of their own, its business one above the digits
  Keyboard graphics{"Key Left Shift", "Key 2", "Key \""};
  CHECK(typed(graphics, "pet", "\"") == "4:Key \" 4:");
  Keyboard business{"Key Left Shift", "Key 2"};
  CHECK(typed(business, "pet", "\"") == "2:Key Left Shift 4:Key Left Shift,Key 2 1:Key Left Shift 4:");
  // the COMX-35 has its brackets on < and >, the TMC-600 its equals sign on -
  Keyboard rca{"Key Shift", "Key <", "Key 8", "Key -"};
  CHECK(typed(rca, "comx35", "(") == "2:Key Shift 4:Key Shift,Key < 1:Key Shift 4:");
  CHECK(typed(rca, "pecom", "(") == "2:Key Shift 4:Key Shift,Key 8 1:Key Shift 4:");
  CHECK(typed(rca, "tmc600", "=") == "2:Key Shift 4:Key Shift,Key - 1:Key Shift 4:");
}

TEST_CASE("A PC-1500 text file is made into a BASIC typing script", "[typing][pc1500]") {
  CHECK(loading("pc1500", "hello.bas", bytes("10 PRINT \"HELLO\"\r\n20 END\r\n")) ==
        "~250{Key CL}NEW{Key 0}\n10 PRINT \"HELLO\"\n20 END\n{Key MODE}RUN\n");
  CHECK(loading("pc1500", "hello.txt", bytes("10 PRINT 6*7\n20 END")) ==
        "~250{Key CL}NEW{Key 0}\n10 PRINT 6*7\n20 END\n{Key MODE}RUN\n");
  CHECK(loading("pc1500", "hello.bin", bytes("10 END")).empty());
}

TEST_CASE("A tape or disk's kind decides its command", "[typing]") {
  const auto svi = [](std::string_view kind) { return bytes(std::string(16, 'U') + "\x7F" + std::string(kind)); };
  CHECK(loading("svi", "a.cas", svi("\xD3")) == "~200CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("svi", "a.cas", svi("\xD0")) == "~200BLOAD\"CAS:\",R\n{Play}");
  CHECK(loading("svi", "a.cas", svi("\xEA")) == "~200RUN\"CAS:\"\n{Play}");
  CHECK(loading("svi", "a.wav", {}) == "~200CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("c128", "a.d64", {}) == "~200RUN\"*\"\n");
  CHECK(loading("pet", "a.d64", {}) == "~200LOAD\"*\",8\n~300RUN\n");
  CHECK(loading("pet", "a.d64", {}, {{"model", "superpet"}}).empty()); // its menu needs a name it knows
  CHECK(loading("zxspectrum", "a.mdr", {}, {{"machine", "ZXSpectrum48"}}) == "~120R\n");
}

TEST_CASE("An Atom's disk starts its first program in BASIC", "[typing]") {
  std::vector<std::uint8_t> d(40 * 10 * 256); // code, and after it in the catalogue the program that loads it
  std::ranges::copy(std::string_view("\x92jsw    CODE    runme   "), d.begin());
  std::ranges::copy(std::string_view("\0\0\0\0\0\x10\x01\x90", 8), d.begin() + 256);
  std::ranges::copy(std::string_view("\x00\x29\x00\x29\x00\x01\x00\x03", 8), d.begin() + 264);
  std::ranges::copy(std::string_view("\x00\x29\x86\xCE\x00\x01\x00\x02", 8), d.begin() + 272);
  CHECK(loading("atom", "a.dsk", d) == "~150*DOS\n~50*RUN {Shift+R}{Shift+U}{Shift+N}{Shift+M}{Shift+E}\n");
  std::ranges::copy(std::string_view("FIRST   "), d.begin() + 16); // all in code: the first on the disk, last in the catalogue
  d[274] = d[275] = 0;
  CHECK(loading("atom", "a.dsk", d) == "~150*DOS\n~50*RUN FIRST\n");
  CHECK(loading("atom", "a.dsk", {}) == "~150*DOS\n");
}

TEST_CASE("A BBC disk's program is found in its catalogue", "[typing]") {
  // an 80-track DFS disk: names in sector 0; addresses, lengths and the boot option in sector 1
  const auto disk = [](std::string_view file, std::uint16_t run, int option, std::string_view contents) {
    std::vector<std::uint8_t> d(80 * 10 * 256);
    std::fill_n(d.begin(), 8, ' ');
    std::fill_n(d.begin() + 8, 8, ' ');
    std::ranges::copy(file, d.begin() + 8);
    d[15] = '$';
    d[0x105] = 8; // one file
    d[0x106] = static_cast<std::uint8_t>(option << 4 | 3);
    d[0x107] = 0x20;
    d[0x108] = 0x00;
    d[0x109] = 0x19;
    d[0x10A] = static_cast<std::uint8_t>(run);
    d[0x10B] = static_cast<std::uint8_t>(run >> 8);
    d[0x10C] = static_cast<std::uint8_t>(contents.size());
    d[0x10F] = 2; // in sector 2
    std::ranges::copy(contents, d.begin() + 0x200);
    return d;
  };
  const std::string_view code("\xA9\x00\x60\x00\x00", 5), basic("\x0D\x00\x0A\x06\xF1\x20\x0D\xFF", 8);
  CHECK(loading("bbcmicro", "a.ssd", disk("!BOOT", 0, 3, code)) == "~60{Shift+Break+}");
  CHECK(loading("bbcmicro", "a.ssd", disk("!BOOT", 0, 0, code)) == "~100*EXEC !BOOT\n");
  CHECK(loading("bbcmicro", "a.ssd", disk("STOCK", 0x8023, 0, code)) == "~100CHAIN\"STOCK\"\n");
  CHECK(loading("bbcmicro", "a.ssd", disk("STOCK", 0x1900, 0, basic)) == "~100CHAIN\"STOCK\"\n");
  CHECK(loading("bbcmicro", "a.ssd", disk("ALIEN-I", 0x1900, 0, code)) == "~100*RUN ALIEN-I\n");
}

TEST_CASE("An Acorn System's disk starts itself, or its BASIC is run", "[typing]") {
  std::vector<std::uint8_t> disk(100 * 256);
  disk[0x105] = 2 * 8;
  std::ranges::copy(std::string_view("INFO    FPBASIC "), disk.begin() + 8);
  CHECK(loading("acornsys", "a.ssd", disk) == "~100FPBASIC\n");
  disk[0x105] = 8;
  CHECK(loading("acornsys", "a.dsk", disk) == "~100CAT\n");
  disk[0x106] = 3 << 4;
  CHECK(loading("acornsys", "a.ssd", disk) == "~60{Break}");
  CHECK(loading("acornsys", "a.uef", {}) == "~100RUN \"\"\n~30{Play} ");
}

TEST_CASE("A C65 disk runs its first program, unless it starts by itself", "[typing][c65]") {
  const auto disk = [](std::string_view file) {
    auto d = media::make_blank(*media::find_blank("1581"), {"Demo", 65});
    constexpr std::size_t kDirectory = (39 * 40 + 3) * 256;  // track 40, sector 3
    constexpr std::uint8_t kPrg = 0x82, kPadding = 0xA0;
    d[kDirectory + 2] = kPrg;
    d[kDirectory + 3] = 1;
    std::fill_n(d.begin() + kDirectory + 5, 16, kPadding);
    std::ranges::copy(file, d.begin() + kDirectory + 5);
    d[kDirectory + 30] = 1;
    return d;
  };
  CHECK(loading("c65", "a.d81", disk("SLIDESHOW")) == "~400RUN\"SLIDESHOW\"\n");
  CHECK(loading("c65", "a.d81", disk("AUTOBOOT.C65")).empty());
  CHECK(loading("c65", "a.d81", disk("AUTOBOOT.C64DX")).empty());
  CHECK(loading("c65", "a.d81", {}).empty());
  CHECK(loading("c65", "a.prg", {}).empty());  // the core puts it in memory and runs it
  // the MEGA65's Open ROMs can't read the built-in drive; its own ROM can
  CHECK(loading("mega65", "a.d81", disk("SLIDESHOW")).empty());
  CHECK(loading("mega65", "a.d81", disk("SLIDESHOW"), {{"rom", "920413"}}) == "~400RUN\"SLIDESHOW\"\n");
  // the serial drive's are the C64's
  CHECK(loading("c65", "a.d64", {}) == "~400GO64\n~60Y\n~200LOAD\"*\",10,1\n~300RUN\n");
  // ...except for a program at BASIC 10's address
  auto d64 = media::make_blank(*media::find_blank("c64"), {"Demo", 65});
  constexpr std::size_t kDirectory = (17 * 21 + 1) * 256;  // track 18, sector 1
  constexpr std::uint8_t kPrg = 0x82, kPadding = 0xA0;
  d64[kDirectory + 2] = kPrg;
  d64[kDirectory + 3] = 1;  // track 1, sector 0
  std::fill_n(d64.begin() + kDirectory + 5, 16, kPadding);
  d64[kDirectory + 5] = 'A';
  d64[kDirectory + 30] = 1;
  std::ranges::copy(std::string_view("\x00\x09\x01\x20\x00\x00\x00\x00\x00\x00", 10), d64.begin());
  CHECK(loading("c65", "a.d64", d64, {{"drive_unit", "10"}}) == "~400RUN\"*\",U10\n");
}

TEST_CASE("An Apple 1's tapes load by the addresses in their names", "[typing][apple1]") {
  CHECK(loading("apple1", "Life (1976)(Apple)[2000.21FFR, 2000R].wav", {}) ==
        "~60C100R\n~30{}2000.21FFR{Play}~150\n{Tape}~30{}2000R\n");
  CHECK(loading("apple1", "Maze (19xx)(-)[req BASIC][4A.00FFR300.FFFR. E2B3R].wav", {}) ==
        "~60C100R\n~30{}004A.00FFR0300.0FFFR{Play}~150\n{Tape}~30{}E2B3R\n~60RUN\n");
  CHECK(loading("apple1", "Apple 30th (2006)[load at 280.FFFR, enter at 280R].wav", {}) ==
        "~60C100R\n~30{}0280.0FFFR{Play}~150\n{Tape}~30{}0280R\n");
  CHECK(loading("apple1", "x (19xx)(-)[300.A00R, 300].csw", {}) ==
        "~60C100R\n~30{}0300.0A00R{Play}~150\n{Tape}~30{}0300R\n");
  CHECK(loading("apple1", "Blackjack (19xx)(-)[Req BASIC][4A.FFR800.FFFR, E2B3].wav", {}) ==
        "~60C100R\n~30{}004A.00FFR0800.0FFFR{Play}~150\n{Tape}~30{}E2B3R\n~60RUN\n");
  CHECK(loading("apple1", "a recording.wav", {}).empty());
  CHECK(loading("apple1", "a.txt", bytes("0300: A9 00\n310R\n")) == "~60{}310R\n");
  CHECK(loading("apple1", "a.txt", bytes("0280: A9 00\n")) == "~60{}280R\n");
  CHECK(loading("apple1", "a.txt", bytes("004A: 00 08\n0300: 1\n")) == "~60E2B3R\n~60RUN\n");
  Keyboard keys{"Key -", "Key ;", "Key Shift"};
  CHECK(typed(keys, "apple1", "=") == "2:Key Shift 4:Key Shift,Key - 1:Key Shift 4:");
  CHECK(typed(keys, "apple1", "+") == "2:Key Shift 4:Key Shift,Key ; 1:Key Shift 4:");
}

TEST_CASE("A Dragon's disk runs its program, or starts itself", "[typing]") {
  const auto disk = [](std::string_view blank, std::string file, std::vector<std::uint8_t> contents) {
    media::ImageEdit edit(media::open_medium(media::make_blank(*media::find_blank(blank), {}), "a.vdk"));
    (void)edit.add(0, "", {std::move(file), std::move(contents), {}, {}});
    return edit.image();
  };
  CHECK(loading("dragon", "a.vdk", disk("dragon", "GAME.BAS", {1, 2, 3})) == "~150RUN\"GAME\n");
  CHECK(loading("dragon", "a.vdk", disk("dragon", "GAME.BIN", {1, 2, 3})) == "~150RUN\"GAME.BIN\n");
  CHECK(loading("dragon", "a.vdk", disk("dragon", "NOTES.TXT", {1, 2, 3})) == "~150BOOT\n");
  auto starts = disk("dragon", "GAME.BAS", {1, 2, 3});
  starts[12 + 2 * 256] = 'O';
  starts[12 + 2 * 256 + 1] = 'S';
  CHECK(loading("dragon", "a.vdk", starts) == "~150BOOT\n");
  CHECK(loading("dragon", "a.vdk", disk("os9", "game.bas", {1, 2, 3})) == "~150BOOT\n");
  CHECK(loading("dragon", "a.vdk", disk("os9", "game.bas", {1, 2, 3}), {{"model", "CoCo"}}) == "~150DOS\n");
  CHECK(loading("dragon", "a.vdk", disk("os9", "game.bas", {1, 2, 3}), {{"model", "DragonPro"}}) == "~100D~60\n");
}

TEST_CASE("A TR-DOS disk starts from the Pentagon's menu", "[typing]") {
  // 80 tracks, two sides: the catalogue in the first eight sectors, the disk's own data in the ninth
  const auto disk = [](std::string_view file, char type) {
    std::vector<std::uint8_t> d(655360);
    std::ranges::copy(file, d.begin());
    d[8] = static_cast<std::uint8_t>(type);
    d[9] = d[11] = 10; // its length, as BASIC counts it
    d[13] = 1;         // sectors
    d[15] = 1;         // from track 1
    d[0x8E1] = 1;
    d[0x8E2] = 1;
    d[0x8E3] = 0x16;
    d[0x8E4] = 1; // one file
    d[0x8E5] = 0xEF;
    d[0x8E6] = 0x09;
    d[0x8E7] = 0x10;
    return d;
  };
  const std::vector<std::pair<std::string, std::string>> pentagon{{"machine", "Pentagon128"}};
  CHECK(loading("zxspectrum", "a.trd", disk("boot    ", 'B'), pentagon).ends_with("\n~150R\n"));
  CHECK(loading("zxspectrum", "a.trd", disk("Ab.1    ", 'B'), pentagon).ends_with("\n~150R\"{Caps Shift+A}b.1\"\n"));
  CHECK(loading("zxspectrum", "a.trd", disk("screen  ", 'C'), pentagon).empty());
  // an interface's TR-DOS is called from BASIC
  CHECK(loading("zxspectrum", "a.trd", disk("boot    ", 'B'),
                {{"machine", "ZXSpectrum48"}, {"disk_interface", "Beta128"}}) ==
        "~130T{Caps Shift+Symbol Shift}L15616\n~150R\n");
  CHECK(loading("zxspectrum", "a.trd", disk("boot    ", 'B'), {{"machine", "Scorpion256"}}).ends_with("\n~250R\n"));
  CHECK(loading("zxspectrum", "a.trd", disk("boot    ", 'B'), {{"machine", "Hobbit"}}) == "~350R\n");
  CHECK(loading("zxspectrum", "a.trd", disk("game    ", 'B'), {{"machine", "Hobbit"}}) == "~350R\"game\"\n");
  CHECK(loading("zxspectrum", "a.trd", disk("boot    ", 'B'), {{"machine", "AtmTurbo1"}}) ==
        "~250{Down Cursor}~10\n~250R\n");
}

TEST_CASE("A Spectrum's clone gets its own way to load", "[typing]") {
  const std::vector<std::uint8_t> tape(100);
  CHECK(loading("zxspectrum", "a.tap", tape, {{"machine", "ZXSpectrum48"}}) == "~110J\"\"\n{Play}");
  CHECK(loading("zxspectrum", "a.tap", tape, {{"machine", "ZXSpectrum128"}}) == "~160\n{Play}");
  for (const char* model : {"DidaktikGama", "DidaktikM", "DidaktikKompakt", "Elwro800Junior"}) {
    CHECK(loading("zxspectrum", "a.tap", tape, {{"machine", model}}) == "~250J\"\"\n{Play}");
  }
  CHECK(loading("zxspectrum", "a.tap", tape, {{"machine", "Hobbit"}}) == "~350Y\n~50A\n~250J\"\"\n{Play}");
  for (const char* model : {"AtmTurbo1", "AtmTurbo2", "AtmTurbo2Plus"}) {
    const auto script = loading("zxspectrum", "a.tap", tape, {{"machine", model}});
    CHECK(script.starts_with("~250{Down Cursor}~10{Down Cursor}~10{Down Cursor}~10"));
    CHECK(script.ends_with("\n~250J\"\"\n{Play}"));
  }
  for (const char* model : {"DidaktikM", "DidaktikKompakt"}) {
    CHECK(loading("zxspectrum", "a.d80", tape, {{"machine", model}}) == "~250R\n");
  }
}

TEST_CASE("An Elwro 800 Junior starts CP/J, or its BASIC loads a disk's first program", "[typing]") {
  const std::vector<std::pair<std::string, std::string>> elwro{{"machine", "Elwro800Junior"}};
  const std::vector<std::uint8_t> blank(100);
  CHECK(loading("zxspectrum", "a.dsk", blank, elwro) == "~250{Control}~10{Symbol Shift+Dos}~10\n");
}

TEST_CASE("An MTX FDX boot types only for a type 07 disk", "[typing][mtx]") {
  const std::vector<std::pair<std::string, std::string>> fdx{{"disk_system", "FDX"}};
  const std::vector<std::uint8_t> type03(320 * 1024);
  const std::vector<std::uint8_t> type07(640 * 1024);
  CHECK(loading("mtx", "type03.mfloppy", type03, fdx).empty());
  CHECK(loading("mtx", "type07.mfloppy", type07, fdx) == "~2500B007\n");
}

TEST_CASE("The Aleste starts MSX-DOS by itself, and a CPC's media with SHIFT held", "[typing]") {
  const std::vector<std::pair<std::string, std::string>> aleste{{"machine", "Aleste520EX"}};
  const std::vector<std::uint8_t> blank(100);
  CHECK(loading("amstradcpc", "a.cdt", blank, aleste) == "{SHIFT*150}~20|TAPE\nRUN\"\n~30 {Play}");
  CHECK(loading("amstradcpc", "a.dsk", blank, aleste) == "{SHIFT*150}~20|CPM\n");
  // 720 KB of FAT12: the boot sector's parameters, two tables of three sectors, and the folder with one file
  std::vector<std::uint8_t> disk(737280);
  constexpr std::array<std::uint8_t, 24> kStart{0xEB, 0xFE, 0x90, 'M', 'S', 'X', ' ', ' ', ' ', ' ', ' ', 0x00,
                                                0x02, 2,    1,    0,   2,   112, 0,   0xA0, 0x05, 0xF9, 3, 0};
  std::ranges::copy(kStart, disk.begin());
  disk[24] = 9; // sectors a track
  disk[26] = 2; // sides
  for (const std::size_t table : {std::size_t{512}, std::size_t{4 * 512}}) {
    disk[table] = 0xF9;
    disk[table + 1] = disk[table + 2] = disk[table + 3] = 0xFF;
    disk[table + 4] = 0x0F; // the file's one cluster
  }
  constexpr std::string_view kFile = "COMMAND COM";
  constexpr std::size_t kFolder = 7 * 512;
  std::ranges::copy(kFile, disk.begin() + kFolder);
  disk[kFolder + 26] = 2; // its first cluster
  disk[kFolder + 28] = 1; // its length
  CHECK(loading("amstradcpc", "a.dsk", disk, aleste).empty());
}

TEST_CASE("A CPC's disk runs what CAT shows, by the image's name where that tells", "[typing][amstradcpc]") {
  // the data format of 40 tracks: two blocks of entries of 32 bytes; a hidden file has the top bit of its extension's
  // second letter
  const auto disk = [](const std::vector<std::string_view>& names) {
    constexpr std::size_t kHeader = 256, kTrack = kHeader + 9 * 512, kTracks = 40;
    std::vector<std::uint8_t> d(kHeader + kTracks * kTrack, 0xE5);
    std::fill_n(d.begin(), kHeader, std::uint8_t{0});
    std::ranges::copy(std::string_view("MV - CPCEMU Disk-File\r\nDisk-Info\r\n"), d.begin());
    d[48] = kTracks;
    d[49] = 1;
    d[50] = kTrack & 0xFF;
    d[51] = kTrack >> 8;
    for (std::size_t t = 0; t < kTracks; ++t) {
      auto* track = &d[kHeader + t * kTrack];
      std::fill_n(track, kHeader, std::uint8_t{0});
      std::ranges::copy(std::string_view("Track-Info\r\n"), track);
      track[16] = static_cast<std::uint8_t>(t);
      track[20] = 2;
      track[21] = 9;
      for (std::size_t s = 0; s < 9; ++s) {
        track[24 + s * 8] = static_cast<std::uint8_t>(t);
        track[26 + s * 8] = static_cast<std::uint8_t>(0xC1 + s);
        track[27 + s * 8] = 2;
      }
    }
    for (std::size_t i = 0; i < names.size(); ++i) {
      auto* entry = &d[2 * kHeader + i * 32];
      std::fill_n(entry, 32, std::uint8_t{0});
      std::ranges::copy(names[i].substr(0, 11), entry + 1);
      entry[10] |= names[i].size() > 11 ? 0x80 : 0; // marked with a further letter
      entry[15] = 1;
      entry[16] = static_cast<std::uint8_t>(2 + i);
    }
    return d;
  };
  const auto on = [&](const std::vector<std::string_view>& names) {
    return loading("amstradcpc", "Qabbalah.dsk", disk(names));
  };
  CHECK(on({"LOADER  BAS", "QABBALAHBIN"}) == "~150RUN\"LOADER\n");
  CHECK(on({"8       BAS", "QABBALAHBAS"}) == "~150RUN\"QABBALAH\n");
  CHECK(on({"QAB1    BIN", "QABBALAHBIN"}) == "~150RUN\"QABBALAH\n");
  CHECK(on({"ZERO    BINh", "APB        "}) == "~150RUN\"APB\n");
  CHECK(on({"PARTS   BASh", "QAB        "}) == "~150RUN\"QAB\n");
  CHECK(on({"DISC    BAS", "QABBALAHBAS"}) == "~150RUN\"DISC\n");
  CHECK(on({"ONE     BINh"}) == "~150RUN\"ONE\n");
}

TEST_CASE("A PC's disk has DOS on it or needs it, and its program is found by name", "[typing]") {
  const auto disk = fat_disk;
  const File bios{"IBMBIO  COM", "\xFA\x33"};
  const File empty{"IBMBIO  COM", std::string_view("\0\0", 2)};
  const File ended{"IBMBIO  COM", "\xCD\x20"};
  const File command{"COMMAND COM", "\xE9\x2D"};
  const File game{"GAUNTLETEXE", "MZ"};
  const File intro{"GINTRO  EXE", "MZ"};
  const File automatic{"AUTOEXECBAT", "GAUNTLET"};
  const std::vector<std::pair<std::string, std::string>> xt{{"model", "5160"}};
  // from its own DOS, by the image's name or as the only one
  CHECK(loading("ibmpc", "Gauntlet [Mindscape].img", disk({bios, command, intro, game}), xt) ==
        "~3000\n~60\n~60 GAUNTLET\n");
  CHECK(loading("ibmpc", "disk1.img", disk({bios, command, game}), xt) == "~3000\n~60\n~60 GAUNTLET\n");
  CHECK(loading("ibmpc", "disk1.img", disk({bios, command, intro, game}), xt) == "~3000\n~60\n~60 ");
  // what starts by itself, and what can't
  CHECK(loading("ibmpc", "gauntlet.img", disk({bios, command, game, automatic}), xt).empty());
  CHECK(loading("ibmpc", "gauntlet.img", disk({empty, command, game}), xt).empty());
  CHECK(loading("ibmpc", "gauntlet.img", disk({ended, command, game}), xt).empty());
  CHECK(loading("ibmpc", "gauntlet.img", disk({game}), xt).empty());
  CHECK(loading("ibmpc", "gauntlet.img", std::vector<std::uint8_t>(368640), xt).empty());
  // but where DOS is in the machine
  CHECK(loading("ibmpc", "gauntlet.img", disk({empty, game}), {{"model", "1000hx"}}) == "~1700{Esc}~100 GAUNTLET\n");
  // the memory test decides how long it takes
  CHECK(loading("ibmpc", "gauntlet.img", disk({bios, command, game}), {{"model", "at286"}, {"ram_at", "4096"}})
            .starts_with("~2960\n"));
  for (const auto& [model, wait] : {std::pair{"1000tx", "~1200\n"}, std::pair{"1000tl", "~900\n"},
                                    std::pair{"1000sl2", "~900\n"}, std::pair{"pc1640", "~1900\n"},
                                    std::pair{"m24", "~1400\n"}}) {
    CHECK(loading("ibmpc", "gauntlet.img", disk({bios, command, game}), {{"model", model}}).starts_with(wait));
  }
}

// Where the mouse clicks, by the script's own moves: "36,28x2 297,61x1".
std::string clicks(std::string_view script) {
  std::string out;
  int x = 0;
  int y = 0;
  while (!script.empty()) {
    if (script.starts_with("{Mouse X=") || script.starts_with("{Mouse Y=")) {
      int& place = script[7] == 'X' ? x : y;
      int value = 0;
      int frames = 1;
      const auto* end = script.data() + script.find('}');
      const auto r = std::from_chars(script.data() + 9, end, value);
      if (r.ptr != end) {
        std::from_chars(r.ptr + 1, end, frames);
      }
      place = std::max(0, place + value * frames);
    } else if (script.starts_with("{Mouse Left*")) {
      const bool twice = script.find("~1{Mouse Left") == script.find('}') + 1;
      out += (out.empty() ? "" : " ") + std::to_string(x) + "," + std::to_string(y) + (twice ? "x2" : "x1");
      if (twice) {
        script.remove_prefix(script.find('}') + 3); // the first of the two, and the "~1" between them
      }
    }
    script.remove_prefix(script.front() == '{' ? script.find('}') + 1 : 1);
  }
  return out;
}

TEST_CASE("An Atari ST's program that only shows on the desktop is clicked there", "[typing][atarist]") {
  const File demo{"DEMO    PRG", "x"};
  const File other{"ZZZ     PRG", "x"};
  const File text{"README  TXT", "x"};
  const File hidden{"AAA     TXT", "x", 0x02};
  const auto on = [](const std::vector<File>& files, std::vector<std::pair<std::string, std::string>> settings = {}) {
    return clicks(loading("atarist", "disk.st", fat_disk(files), std::move(settings)));
  };
  // drive A, the window's full box, and the first or the second icon in it
  CHECK(on({text, demo}) == "36,28x2 297,61x1 36,51x2");
  CHECK(on({{"A       TXT", "x"}, hidden, demo}) == "36,28x2 297,61x1 108,51x2");
  CHECK(on({demo}, {{"rom", "102"}}) == "36,28x2 289,29x1 36,51x2");
  CHECK(on({demo}, {{"rom", "emutos"}}) == "36,28x2 314,54x1 41,51x2");
  CHECK(on({demo}, {{"model", "megaste"}}) == "36,28x2 297,61x1 41,51x2");
  CHECK(on({demo}, {{"monitor", "mono"}}) == "36,34x2 599,122x1 45,75x2");
  // nothing to choose by, no program, no mouse
  CHECK(on({demo, other}).empty());
  CHECK(on({text}).empty());
  CHECK(on({demo}, {{"port0", "joystick"}}).empty());
  // the one program in a folder: the folder is opened, and the program in the same window, after "." and ".."
  const auto in_folder = [&](const std::vector<File>& files, std::string_view inside) {
    constexpr std::size_t kFirstCluster = 12 * 512, kEntry = 32;
    auto image = fat_disk(files);
    const auto at = [&](std::size_t i) {
      return image.begin() + static_cast<std::ptrdiff_t>(kFirstCluster + i * kEntry);
    };
    std::ranges::copy(std::string_view(".          "), at(0));
    std::ranges::copy(std::string_view("..         "), at(1));
    at(0)[11] = at(1)[11] = 0x10;
    std::ranges::copy(inside, at(2));
    at(2)[26] = 3; // its cluster
    at(2)[28] = 1; // its length
    return clicks(loading("atarist", "disk.st", image));
  };
  const File folder{"GAME       ", "", 0x10};
  CHECK(in_folder({folder, text}, "DEMO    PRG") == "36,28x2 297,61x1 36,51x2 36,51x2");
  CHECK(in_folder({folder, text}, "DEMO    TXT").empty());
  // a boot sector that starts
  auto boots = fat_disk({demo});
  unsigned sum = 0;
  for (std::size_t i = 0; i < 510; i += 2) {
    sum += boots[i] * 256U + boots[i + 1];
  }
  boots[510] = static_cast<std::uint8_t>((0x1234 - sum) >> 8);
  boots[511] = static_cast<std::uint8_t>(0x1234 - sum);
  CHECK(loading("atarist", "disk.st", boots).empty());

  // the disk's own window: what it was made to show, among several programs too
  constexpr std::string_view kSmall = "#E 18 11 \r\n#W 01 00 10 07 0A 09 08 A:\\*.*@\r\n";
  const File small{"DESKTOP INF", kSmall};
  CHECK(on({{"A       TXT", "x"}, demo, small}) == "164,96x2");
  CHECK(on({{"A       TXT", "x"}, demo, other, small}) == "164,96x2");
  CHECK(on({{"A       PRG", "x"}, {"B       TXT", "x"}, other, small}).empty()); // it shows no program
  // one that shows something else is made larger, and TOS 2 and EmuTOS have no use for the file
  CHECK(on({demo, other, small}, {{"rom", "emutos"}}).empty());
  CHECK(on({demo, small}) == "201,61x1 36,51x2");
  CHECK(on({demo, small}, {{"rom", "emutos"}}) == "36,28x2 314,54x1 41,51x2");
  // as text, the largest first; and one that starts a program itself
  const File list{"DESKTOP INF", "#E D8 11 \r\n#W 00 00 04 03 20 11 08 A:\\*.*@\r\n"};
  CHECK(on({{"BIG     TXT", "xxxxxxxx"}, demo, list}) == "72,70x2");
  CHECK(on({demo, {"DESKTOP INF", "#E 18 11 \r\n#Z 01 A:\\DEMO.PRG@\r\n"}}).empty());
}

TEST_CASE("An Aquarius's machine code is loaded into an array and called", "[typing]") {
  auto tape = bytes(std::string(12, '\xFF') + std::string(1, '\0') + "######");
  tape.resize(tape.size() + 400);
  const auto script = loading("aquarius", "a.caq", tape);
  CHECK(script.starts_with("~150\n~60POKE14550,107\nPOKE14551,57\nCLEAR\nX=0\nDIM A(99)\n~90CLOAD*A\n"));
  CHECK(script.ends_with("X=USR(0)\n"));
  tape[13] = 'G';
  CHECK(loading("aquarius", "a.caq", tape) == "~150\n~60CLOAD\n~30\n{Play}{Tape}RUN\n");
}

TEST_CASE("A TRS-80's DOS is told the date, and the program named for its disk", "[typing]") {
  constexpr std::size_t kTrack = 10 * 256;
  constexpr std::size_t kDirectory = 17 * kTrack;
  std::vector<std::uint8_t> disk(35 * kTrack);
  const auto put = [&](std::size_t at, std::string_view text) {
    std::ranges::copy(text, disk.begin() + static_cast<std::ptrdiff_t>(at));
  };
  disk[1] = 0xFE;
  disk[2] = 17;
  std::fill_n(disk.begin() + kDirectory, 256, std::uint8_t{0xFC});
  put(kDirectory + 0xE0, "\r");
  const auto entry = [&](std::size_t sector, unsigned attributes, std::string_view name) {
    const auto at = kDirectory + sector * 256;
    disk[at] = static_cast<std::uint8_t>(attributes);
    put(at + 5, name);
    std::fill_n(disk.begin() + static_cast<std::ptrdiff_t>(at) + 22, 10, std::uint8_t{0xFF});
  };
  entry(2, 0x5D, "BOOT    SYS");
  entry(3, 0x5D, "DIR     SYS");
  disk[kDirectory + 3 * 256 + 20] = 10; // its sectors
  entry(4, 0x18, "HIDDEN  CMD");
  entry(5, 0x10, "LPC     CMD");
  entry(6, 0x10, "ZORK3   CMD");
  const auto script = [&](std::string_view model) {
    return loading("trs80", "Zork III.jv1", disk, {{"model", std::string(model)}});
  };
  CHECK(script("Model4").empty()); // nothing that asks
  put(5 * 256, "Date ?");
  const std::string answers = "~600{}07/01/83\n~60{}12:00:00\n";
  CHECK(script("Model4") == answers + "~200ZORK3\n");
  CHECK(script("LevelII").empty());
  put(kDirectory + 0xE0, "DO START\r"); // AUTO's
  CHECK(script("ModelIII") == answers);
}

TEST_CASE("An Agat starts a 140K disk from its monitor", "[typing]") {
  const std::vector<std::uint8_t> small(143360);
  const std::vector<std::uint8_t> large(860160);
  CHECK(loading("agat", "a.dsk", small, {{"model", "agat7"}}).ends_with("C300G\n"));
  CHECK(loading("agat", "a.dsk", small, {{"model", "agat9"}}).ends_with("C600G\n"));
  CHECK(loading("agat", "a.dsk", small, {{"model", "agat9"}, {"drives", "small"}}).empty());
  CHECK(loading("agat", "a.dsk", large, {{"model", "agat9"}}).empty());
}

TEST_CASE("A Korvet's disk names its one program", "[typing]") {
  // two system tracks, then a directory of 32 bytes to a file
  constexpr std::size_t kDirectory = 2 * 5120;
  std::vector<std::uint8_t> disk(819200, 0xE5);
  const std::vector<std::uint8_t> boot{0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                       40,   0, 4, 15, 0, 0x88, 1, 127, 0, 0xC0, 0, 32, 0, 2, 0, 0};
  std::ranges::copy(boot, disk.begin());
  const auto file = [&](std::size_t index, std::string_view name) {
    const auto at = kDirectory + index * 32;
    std::fill_n(disk.begin() + static_cast<std::ptrdiff_t>(at), 32, std::uint8_t{0});
    std::ranges::copy(name, disk.begin() + static_cast<std::ptrdiff_t>(at) + 1);
    disk[at + 15] = 1;
    disk[at + 16] = static_cast<std::uint8_t>(2 + index);
  };
  CHECK(loading("korvet", "a.wav", disk) == "~500RUN \"CAS:\"\n{Play}");
  CHECK(loading("korvet", "a.kdi", disk).empty());
  file(0, "SABOTEURCOM");
  file(1, "READ    ME ");
  CHECK(loading("korvet", "a.kdi", disk).ends_with("SABOTEUR\n"));
  file(2, "XONIX   COM");
  CHECK(loading("korvet", "a.kdi", disk).empty());
}

TEST_CASE("A Luxor ABC's disk runs its one program, or the one that starts it", "[typing]") {
  std::vector<std::uint8_t> disk(80 * 2 * 16 * 256, 0xE5);
  const auto add = [&](std::size_t index, std::string_view name) {
    // the directory is at sector 16, and each file has a cluster of its own from sector 36 on
    const std::size_t entry = 16 * 256 + 16 * (index + 1);
    const auto number = static_cast<std::uint8_t>(16 * (index + 1));
    const auto place = static_cast<std::uint8_t>(0x20 * (index + 1));
    const std::vector<std::uint8_t> where{1, place, 1, 0};
    const std::vector<std::uint8_t> parts{number, 0, 0, 0xFF, 1, place, 0xFF};
    std::ranges::copy(where, disk.begin() + static_cast<std::ptrdiff_t>(entry));
    std::ranges::copy(name, disk.begin() + static_cast<std::ptrdiff_t>(entry + 4));
    disk[entry + 15] = 0xFF;
    std::ranges::copy(parts, disk.begin() + static_cast<std::ptrdiff_t>((36 + 4 * index) * 256));
  };
  CHECK(loading("abc800", "a.img", disk).empty()); // CP/M's, perhaps
  add(0, "SKOLBAS BAC");
  add(1, "CMDINT  SYS");
  CHECK(loading("abc800", "a.img", disk) == "~300RUN SKOLBAS\n");
  add(2, "LIB     BAC");
  CHECK(loading("abc800", "a.img", disk) == "~300RUN LIB\n");
  add(3, "START   BAC");
  CHECK(loading("abc80", "a.img", disk) == "~200RUN \"START\"\n");
  CHECK(loading("abc80", "a.wav", {}) == "~150RUN CAS:\n{Play}");
}

TEST_CASE("A Jupiter Ace's tape starts at the word that nothing else in it uses", "[typing][jupace]") {
  // two words: one that the other calls, and the other; a word is its name, two lengths, a link, and its code
  const auto tape = [](std::string_view main, std::string_view file = "Game      ") {
    constexpr int kStart = 0x3C51;
    std::vector<std::uint8_t> words;
    int link = 0x3C49;
    const auto add = [&](std::string_view name, std::vector<int> body) {
      words.insert(words.end(), name.begin(), name.end());
      words.back() |= 0x80;
      words.insert(words.end(), {0, 0, static_cast<std::uint8_t>(link), static_cast<std::uint8_t>(link >> 8)});
      link = kStart + static_cast<int>(words.size());
      words.push_back(static_cast<std::uint8_t>(name.size()));
      for (const int word : body) {
        words.push_back(static_cast<std::uint8_t>(word));
        words.push_back(static_cast<std::uint8_t>(word >> 8));
      }
      return link + 1; // its code's address, which a word that uses it has
    };
    const int helper = add("DRAW", {0x0EC3, 0x04B6});
    add(main, {0x0EC3, helper, 0x04B6});
    add("DRAWN", {0x0EC3, 0x04B6});
    std::vector<std::uint8_t> out{26, 0, 0};
    for (const char c : file) {
      out.push_back(static_cast<std::uint8_t>(c));
    }
    for (const int word : {static_cast<int>(words.size()), kStart, link, 0x3C4C, 0x3C4C, 0}) {
      out.push_back(static_cast<std::uint8_t>(word));
      out.push_back(static_cast<std::uint8_t>(word >> 8));
    }
    out.resize(28);
    out.insert(out.end(), {static_cast<std::uint8_t>(words.size() + 1), 0});
    out.insert(out.end(), words.begin(), words.end());
    out.push_back(0); // where its checksum would be
    return out;
  };
  const std::string load = "~120LOAD {Shift+G}ame\n{Play}{Tape}~30{}";
  CHECK(loading("jupace", "a.tap", tape("GAME")) == load + "GAME\n");
  CHECK(loading("jupace", "a.tap", tape("GO")) == load + "GO\n");
  CHECK(loading("jupace", "a.tap", tape("SHOOT")) == load + "DRAWN\n"); // no telling: the last that isn't used
  auto bytes_file = tape("GO");
  bytes_file[2] = 32;
  CHECK(loading("jupace", "a.tap", bytes_file) == "~120{}0 0 BLOAD {Shift+G}ame\n{Play}{Tape}~30{}15441 CALL\n");
  CHECK(loading("jupace", "a.tap", {1, 2, 3}).empty());
  CHECK(loading("galaksija", "a.gtp", {0, 1, 0, 0, 0, 0xA5}) == "~100OLD\n{Play}{Tape}RUN\n");
  const std::vector<std::uint8_t> bitmap{0, 4, 0, 0, 0, 0xA5, 0x2A, 0x6A, 0x2A};
  CHECK(loading("galaksija", "a.gtp", bitmap) == "~100OLD\n{Play}{Tape}RUN\n");
  CHECK(loading("galaksija", "a.gtp", bitmap, {{"model", "Galaksija Plus"}}) ==
        "~100GRAPH\n~30OLD\n{Play}{Tape}RUN\n");
  std::vector<std::uint8_t> fast{0, 6, 0, 0, 0, 0xA5, 0xFF, 0x00, 0x30, 0x01, 0x30, // from 3000h to 3001h
                                 1, 5, 0, 0, 0, 0xA5, 0, 1, 2, 3};
  CHECK(loading("galaksija", "a.gtp", fast) == "~100QLOAD\n{Play}{Tape}");
  fast[12] = 4;
  fast.pop_back();
  CHECK(loading("galaksija", "a.gtp", fast) == "~100QLOAD\n{Play}{Tape}RUN\n");
  // the characters, then the game: the tape is stopped between them
  const auto joined = [](std::vector<std::uint8_t> a, const std::vector<std::uint8_t>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
  };
  CHECK(loading("jupace", "a.tap", joined(tape("GR", "gr        "), tape("GO"))) ==
        "~120LOAD gr\n{Play}{Tape@13}{Stop Tape}~30{}GR\n~100LOAD {Shift+G}ame\n{Play}{Tape}~30{}GO\n");
  // a program that loads the rest itself: its longest word, and the tape goes on
  CHECK(loading("jupace", "a.tap", joined(tape("ISLAND"), bytes_file)) ==
        "~120LOAD {Shift+G}ame\n{Play}{Tape@14}{Stop Tape}~30{}DRAWN\n{Play}");
  // a recording
  constexpr int kRate = 22'050;
  std::vector<std::uint8_t> sound;
  bool high = false;
  const auto half = [&](int microseconds) {
    sound.insert(sound.end(), static_cast<std::size_t>(microseconds * kRate / 1'000'000 + 1), high ? 0xE0 : 0x20);
    high = !high;
  };
  const auto image = tape("GO");
  for (std::size_t at = 0; at + 2 <= image.size();) {
    const std::size_t size = image[at];
    std::vector<std::uint8_t> block{static_cast<std::uint8_t>(at == 0 ? 0 : 0xFF)};
    block.insert(block.end(), image.begin() + static_cast<std::ptrdiff_t>(at) + 2,
                 image.begin() + static_cast<std::ptrdiff_t>(std::min(at + 2 + size, image.size())));
    for (int n = 0; n < 1024; ++n) {
      half(600);
    }
    half(200);
    half(250);
    for (const auto byte : block) {
      for (int bit = 7; bit >= 0; --bit) {
        for (int n = 0; n < 2; ++n) {
          half((byte >> bit & 1) != 0 ? 470 : 220);
        }
      }
    }
    half(5'000);
    half(5'000);
    at += 2 + size;
  }
  std::vector<std::uint8_t> wav{'R', 'I', 'F', 'F', 0,  0, 0, 0, 'W', 'A', 'V', 'E',
                                'f', 'm', 't', ' ', 16, 0, 0, 0, 1,   0,   1,   0};
  const auto number = [&](std::size_t value) {
    for (int n = 0; n < 4; ++n) {
      wav.push_back(static_cast<std::uint8_t>(value >> 8 * n));
    }
  };
  number(kRate);
  number(kRate);
  wav.insert(wav.end(), {1, 0, 8, 0, 'd', 'a', 't', 'a'});
  number(sound.size());
  wav.insert(wav.end(), sound.begin(), sound.end());
  CHECK(loading("jupace", "a.wav", wav) == load + "GO\n");
}

TEST_CASE("A Nascom's tape is BASIC's by its header, and otherwise says where it starts", "[typing][nascom]") {
  const auto block = bytes(std::string_view("\x00\xFF\xFF\xFF\xFF\x00\x0C\x01\x00\x0D\x3E\x3E", 12));
  CHECK(loading("nascom", "a.cas", block) == "~150R\n{Play}{Tape}EC00\n");
  auto told = block;
  told.insert(told.end(), {0, 0, 0, 'E', '1', '0', '0', '0', ' ', '\r'});
  CHECK(loading("nascom", "a.cas", told) == "~150R\n{Play}{Tape}E1000\n");
  auto basic = bytes("\xD3\xD3\xD3S");
  basic.resize(32);
  CHECK(loading("nascom", "a.cas", basic).ends_with("CLOAD\n{Play}{Tape}RUN\n"));
  CHECK(loading("nascom", "a.tap", bytes("")).ends_with("CLOAD\n{Play}{Tape}RUN\n"));
}

TEST_CASE("A name says which BASIC a PC-6001's or C128's tape is for", "[typing]") {
  CHECK(loading("pc6001", "Game [Mode 1, Page 2].cas", {}) == "~150{2}\n~60CLOAD\n{Tape}RUN\n");
  CHECK(loading("pc6001", "Game [Mode 5, Page 3].cas", {}, {{"model", "pc6001mk2"}}) ==
        "~150{5}~150{3}\n~60CLOAD\n{Tape}RUN\n");
  CHECK(loading("c128", "Demo for the C128.t64", {}).find("GO64") == std::string::npos);
  CHECK(loading("c128", "Game.tap", {}).find("GO64") != std::string::npos);
}

TEST_CASE("What loads a tape or a disk is told by what is on it", "[typing]") {
  // a Dragon's machine code and BASIC
  const auto code = bytes(std::string_view("\x55\x3C\x00\x0FGAME    \x02\x00\x00\x00\x00\x00\x00", 19));
  auto basic = code;
  basic[12] = 0;
  CHECK(loading("dragon", "a.cas", code).starts_with("~150CLOADM:EXEC\n"));
  CHECK(loading("dragon", "a.cas", basic).ends_with("{Tape}RUN\n"));
  CHECK(loading("dragon", "a.cas", basic).starts_with("~150CLOAD\n"));
  auto large = basic; // a program that needs the graphics' pages as well
  for (int block = 0; block < 98; ++block) {
    large.insert(large.end(), {0x55, 0x3C, 0x01, 0xFF});
    large.insert(large.end(), 0x100, 0x20);
  }
  CHECK(loading("dragon", "a.cas", large).starts_with("~150PCLEAR1\n"));
  // an MSX's: binary, BASIC, text
  auto msx = bytes("\x1F\xA6\xDE\xBA\xCC\x13\x7D\x74");
  for (const auto& [type, command] :
       std::vector<std::pair<int, std::string>>{{0xD0, "BLOAD\"CAS:\",R"}, {0xD3, "CLOAD\n"}, {0xEA, "RUN\"CAS:\""}}) {
    auto tape = msx;
    tape.resize(32, static_cast<std::uint8_t>(type));
    CHECK(loading("msx", "a.cas", tape).find(command) != std::string::npos);
  }
  // a TRS-80's SYSTEM tape gives its name
  auto system = std::vector<std::uint8_t>(32);
  for (const auto b : bytes("\xA5\x55GALAXY<")) {
    system.push_back(b);
  }
  CHECK(loading("trs80", "a.cas", system).find("SYSTEM\n~20GALAXY\n") != std::string::npos);
  // a PHC-25 is told how many pages the screen has; a picture isn't a program
  std::vector<std::uint8_t> phc(10, 0xA5);
  phc.insert(phc.end(), {'A', 0, 0, 0, 0, 0, 0x9F, ' ', '2', ',', '1', ',', '1', ':', '2'});
  CHECK(loading("phc25", "a.phc", phc) == "~100{1}\n~100CLOAD\n{Play}{Tape}RUN\n");
  phc[phc.size() - 3] = '2';
  CHECK(loading("phc25", "a.phc", phc) == "~100{2}\n~100CLOAD\n{Play}{Tape}RUN\n");
  std::ranges::fill_n(phc.begin(), 10, 0xEA);
  CHECK(loading("phc25", "a.phc", phc).empty());
  // a MULTI 8's monitor its address, and whether there is more after it
  auto machine_code = std::vector<std::uint8_t>{0x3A, 0xC0, 0x00, 0x40, 0x3A, 0x01, 0x05, 0xFA, 0x3A, 0x00, 0x00};
  CHECK(loading("multi8", "a.cmt", machine_code).ends_with("{Tape}GC000\n"));
  machine_code.resize(64, 0x3A);
  CHECK(loading("multi8", "a.cas", machine_code).ends_with("DEFUSR=&HC000:MOTOR:A=USR(0)\n"));
  std::vector<std::uint8_t> saved_basic(10, 0xD3);
  saved_basic.insert(saved_basic.end(), {'A', 'B', 0, 0, 0, 0, 1, 2, 3});
  CHECK(loading("multi8", "a.cas", saved_basic).ends_with("CLOAD\"AB\"\n{Play}{Tape}RUN\n"));
  CHECK(loading("multi8", "a.wav", bytes("RIFF")).empty()); // not a recording
  CHECK(loading("multi8", "a.wav",
                vitrine::devices::write_csw(vitrine::devices::read_pc88_tape(saved_basic, "a.cas", false)))
            .ends_with("CLOAD\"AB\"\n{Play}{Tape}RUN\n"));
  CHECK(loading("trs80", "a.cas", system, {{"model", "LNW80"}}).starts_with("~150\n~200SYSTEM\n"));
  CHECK(loading("trs80", "a.cas", system, {{"model", "CP500"}}).starts_with("~1{Break*150}~150S~90B~60\n~60SYSTEM\n"));
  CHECK(loading("trs80", "a.cas", system, {{"model", "MeritumI"}}).starts_with("~150\n~60SYSTEM\n"));
  // a NewBrain's tape stands still for longer; its expansion has a menu first
  CHECK(loading("newbrain", "a.bas", {}) == "~450LOAD\n{Play}{Tape*400}RUN\n");
  CHECK(loading("newbrain", "a.nbb", {}, {{"expansion", "true"}}).starts_with("~450\n~150LOAD\n"));
  // an alphaTronic PC's as any Microsoft BASIC's; a 380Z's monitor starts its disks at a letter
  CHECK(loading("alphatronic", "a.wav", {}) == "~150CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("alphatronic", "a.td0", {}) == "~450\n");
  CHECK(loading("rm380z", "a.imd", {}) == "~100B");
  CHECK(loading("rm380z", "a.com", {}).empty());
  // a HomeLab's BASIC starts at 4016; machine code is called where the file's name says, or where it begins
  std::vector<std::uint8_t> htp = {0, 0xA5, 'A', 0, 0x16, 0x40, 1, 0, 7, 7, 0};
  CHECK(loading("homelab", "a.htp", htp) == "~200LOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("homelab", "a (1984)[CALL $5000].htp", htp) == "~200LOAD\n{Play}{Tape}CALL $5000\n");
  htp[5] = 0x43;
  CHECK(loading("homelab", "a.htp", htp) == "~200LOAD\n{Play}{Tape}CALL $4316\n");
  // a TK2000's BASIC is run and its machine code called, unless it is loaded low, where it starts itself
  std::vector<std::uint8_t> ct2 = {'C', 'T', 'K', '2', 'D', 'A', 13, 0, 0xD4, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 1, 0, 0x01, 0x08, 0x02,
                                   0x08, 0};
  CHECK(loading("mpf2", "a.ct2", ct2) == "~120LOADT\n{Play}{Tape}RUN\n");
  ct2[17] = 0x60;
  CHECK(loading("mpf2", "a.ct2", ct2) == "~120LOADT\n{Play}{Tape}CALL 24577\n");
  ct2[17] = 0x01;
  CHECK(loading("mpf2", "a.ct2", ct2) == "~120LOADT\n{Play}");
  // an Orao's BASIC is run, and its memory starts itself
  std::vector<std::uint8_t> orao(400, 0);
  orao[0] = 0x68;
  orao[1] = 0x01;
  orao[13] = 'B';
  orao[360] = 0xFF;
  CHECK(loading("orao", "a.tap", orao).ends_with("LOAD\"\"\n{Play}{Tape}RUN\n"));
  orao[13] = 'O';
  CHECK(loading("orao", "a.tap", orao).ends_with("LMEM\"\"\n{Play}"));
  // a JR-100's machine code is called where it begins, and a Basic Master's S-records where they say
  const std::vector<std::uint8_t> prg = {'P', 'R', 'O', 'G', 1, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0x39};
  CHECK(loading("jr100", "a.prg", prg) == "~120MLOAD\n{Play}{Tape}A=USR($0300)\n");
  CHECK(loading("basicmaster", "mazy (2020).s", bytes("S107100001020304DE\r\nS9031002EA\r\n")) ==
        "~250MON\n~60L~20MAZY20\n{Play}{Tape}G1002 ");
  // and so are sound recordings of them, of which only the tones tell
  CHECK(loading("jr100", "a.wav",
                vitrine::devices::write_csw(vitrine::devices::jr100_tape_blocks(
                    vitrine::devices::read_jr100_prg(prg)))) == "~120MLOAD\n{Play}{Tape}A=USR($0300)\n");
  const auto monitor_tape = vitrine::devices::bmjr_tape_of(
      vitrine::devices::read_s_record_program(bytes("S107100001020304DE\r\nS9031002EA\r\n")), "mazy");
  CHECK(loading("basicmaster", "a.wav", vitrine::devices::write_csw(vitrine::devices::read_bmjr_tape(monitor_tape))) ==
        "~250MON\n~60L~20MAZY\n{Play}{Tape}G1000 ");
  // a Level 3's machine code says where it starts
  std::vector<std::uint8_t> level3(90, 0xFF);
  for (const int value : std::initializer_list<int>{1, 0x3C, 0, 0x14, 'M', 'A', 'Z', 'Y', ' ', ' ', ' ', ' ', 2}) {
    level3.push_back(static_cast<std::uint8_t>(value));
  }
  level3.resize(level3.size() + 11);
  level3.push_back(0xD7);
  CHECK(loading("bml3", "a.l3", level3) == "~300LOADM\n{Play}{Tape}EXEC\n");
  CHECK(loading("bml3", "a.csw", vitrine::devices::write_csw(vitrine::devices::read_l3_tape(level3))) ==
        "~300LOADM\n{Play}{Tape}EXEC\n");
  CHECK(loading("bml3", "a.d88", {}).empty());
  CHECK(loading("bml3", "a.l3b", {}) == "~400LOAD\n{Play}{Tape}RUN\n");
  const std::vector<std::uint8_t> cjr = {0x02, 0x2A, 0x01, 0x02, 0x09, 0x00, 0x10, 0x20, 0x68};
  CHECK(loading("jr200", "a.cjr", cjr) == "~120mload\n{Play}{Tape}a=usr($0900)\n");
  // one with a header, which on a tape is at 600 baud and the rest at 2400
  std::vector<std::uint8_t> with_header = {0x02, 0x2A, 0x00, 0x1A, 0xFF, 0xFF, 'M', 'A', 'Z', 'Y'};
  with_header.resize(6 + 26);
  with_header[6 + 16] = 1; // machine code
  with_header.push_back(static_cast<std::uint8_t>(std::accumulate(with_header.begin(), with_header.end(), 0)));
  with_header.insert(with_header.end(), cjr.begin(), cjr.end());
  CHECK(loading("jr200", "a.wav", vitrine::devices::write_csw(vitrine::devices::read_cjr(with_header))) ==
        "~120mload\n~120{Play}{Tape}a=usr($0900)\n");
  const std::vector<std::uint8_t> hooked = {0x02, 0x2A, 0x00, 0x02, 0x01, 0x02, 0x10, 0x20, 0x61};
  CHECK(loading("jr200", "a.cjr", hooked) == "~120mload\n{Play}{Tape}");
  // a BK-0010's monitor starts the disk's ROM, and its programs start themselves
  CHECK(loading("bk", "a.bkd", {}) == "~250S160000\n");
  CHECK(loading("bk", "a.bin", {}).empty());
  CHECK(loading("uknc", "a.dsk", {}) == "~250{1}\n");
  CHECK(loading("uknc", "a.bin", {}) == "~250{2}\n");
  CHECK(loading("uknc", "a.wav", {}) == "~250{5}\n~50{Play}");
  CHECK(loading("bk", "a.img", {}, {{"model", "bk-0011m"}}).empty());
  // a UT-88's monitor loads a tape and runs it from its first address; the first module's keypad only loads
  const std::vector<std::uint8_t> at_3000{0x30, 0x00, 0x30, 0x03, 1, 2, 3, 4};
  CHECK(loading("ut88", "a.rku", at_3000) == "~60I\n{Play}{Tape}G3000\n");
  CHECK(loading("ut88", "a.wav", {}) == "~60I\n{Play}");
  CHECK(loading("radio86rk", "a.rkp", at_3000, {{"model", "Partner 01.01"}}) == "~120I\n{Play}{Tape}G3000\n");
  CHECK(loading("radio86rk", "a.cpm", {}, {{"model", "Partner 01.01"}}) == "~120E2\n");
  CHECK(loading("radio86rk", "a.rk", at_3000) == "~150I\n{Play}{Tape}G3000\n"); // the Radio-86RK's own
  CHECK(loading("ut88", "a.pki", {0xE6, 0xC0, 0x00, 0xC0, 0x01, 1, 2}, {{"model", "ut-88-board"}}) ==
        "~60{A*10}~10{0*10}~10{0*10}~10{0*10}~10{0*10}~10{Play}{Tape}{6*20}");
  std::vector<std::uint8_t> scale(146);
  std::ranges::copy(std::vector<std::uint8_t>{0xE6, 0xC0, 0x00, 0xC0, 0x87}, scale.begin());
  std::ranges::copy(std::vector<std::uint8_t>{0xF7, 0x0E, 0x8B}, scale.begin() + 0x43);
  CHECK(loading("ut88", "a.pki", scale, {{"model", "ut-88-board"}}).find("{7*10}~10{C*10}") != std::string::npos);
  CHECK(loading("ut88", "a.rom", {}, {{"model", "micro-80"}, {"monitor", "rk"}}) == "~200R7E00,7FFF\nG0\n");
  CHECK(loading("ut88", "a.rom", {}, {{"model", "micro-80"}}).empty());
  CHECK(loading("ut88", "a.rk8", at_3000, {{"model", "kristall-2"}, {"monitor", "kristall-2"}}) ==
        "~60{Play}I\n{Tape}J3000\n");
  CHECK(loading("ut88", "a.rk8", at_3000, {{"model", "micro-80"}, {"monitor", "rk"}}) ==
        "~200I\n{Play}{Tape}G3000\n");
  // a Pasopia asks its questions first, the 7 one more
  CHECK(loading("pasopia", "a.wav", {}) == "~300\n~100\n~150CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("pasopia", "a.wav", {}, {{"model", "pasopia"}}) == "~300\n~150CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("pasopia", "a.pac", {}).empty());
  // a Vector's boot ROM reads its disk and waits; a program in memory runs
  CHECK(loading("vector06", "a.fdd", {}) == "~100{Lock+Load}~200{Lock+Reset}");
  CHECK(loading("vector06", "a.rom", {}).empty());
  CHECK(loading("heathkit", "a.h8d", {}) == "~150B\n");
  CHECK(loading("heathkit", "a.h8d", {}, {{"model", "h8"}}) == "~150{Panel 1}");
  CHECK(loading("heathkit", "a.h8d", bytes("HDOS 2.0")) == "~150B\n~400 ~100\n");
  CHECK(loading("heathkit", "a.h8t", {}, {{"model", "h88"}}) == "~150L\n{Play}{Tape}G\n");
  CHECK(loading("heathkit", "a.wav", {}, {{"model", "h8"}}) == "~150{Panel 8}{Play}{Tape}{Panel 4}");
  CHECK(loading("altair", "a.dsk", {}).empty()); // its boot loader starts the disk
  CHECK(loading("sol20", "a.svt", {}) == "~100XE\n{Play}");
  CHECK(loading("sol20", "a.ent", {}).empty());
  // an IQ 151's machine code is the monitor's, its texts are BASIC's
  CHECK(loading("juku", "a.juk", {}) == "~100T~20D~20D");
  CHECK(loading("a5105", "a.bas", {}) == "~340CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("a5105", "a.bas", {}, {{"disk_unit", "false"}}) == "~200CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("ondra", "a.tap", {}) == "~100{Play}\n");
  CHECK(loading("ondra", "a.wav", {}, {{"rom", "tesla"}}) == "~100L\n~50\n~20{Play}");
  CHECK(loading("ondra", "a.tap", {}, {{"rom", "plus"}}) == "~100{Key Down}~20\n{Play}");
  CHECK(loading("iq151", "a.hex", {}) == "~150BYE\n~20L\n{Play}");
  CHECK(loading("iq151", "a.bas", {}) == "~150MLOAD\n{Play}{Tape}RUN\n");
  // a DAI's file says whether BASIC or the utility loads it
  const auto dai = [](char type, std::uint16_t address, std::uint16_t text) {
    const auto low = [](std::uint16_t value) { return static_cast<std::uint8_t>(value & 0xFF); };
    const auto high = [](std::uint16_t value) { return static_cast<std::uint8_t>(value >> 8); };
    std::vector<std::uint8_t> file{static_cast<std::uint8_t>(type), 0, 1, 0, 'A', 0, 0, 2, 0, low(address),
                                   high(address), 0, 0, 7, 0, 0, 0, 0, 0, low(text), high(text), 0, 0};
    file[3] = vitrine::devices::dai_tape_check(std::span(file).subspan(1, 2));
    file[5] = vitrine::devices::dai_tape_check(std::span(file).subspan(4, 1));
    file[8] = vitrine::devices::dai_tape_check(std::span(file).subspan(6, 2));
    file[11] = vitrine::devices::dai_tape_check(std::span(file).subspan(9, 2));
    file[14] = vitrine::devices::dai_tape_check(std::span(file).subspan(12, 2));
    file[22] = vitrine::devices::dai_tape_check(std::span(file).subspan(15, 7));
    return file;
  };
  CHECK(loading("dai", "a.dai", dai('0', 0, 0)) == "~150\nLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("dai", "a.dai", dai('1', 0x029B, 0x029E)) ==
        "~150\nUT\n~50Z3\n~50R\n{Play}{Tape}~50B\n~50RUN\n"); // a BASIC program
  CHECK(loading("dai", "a.dai", dai('1', 0x029B, 0x3D84)) == "~150\nUT\n~50Z3\n~50R\n{Play}");
  CHECK(loading("dai", "a.dai", dai('1', 0x8800, 0)) == "~150\nUT\n~50Z3\n~50R\n{Play}");
  CHECK(loading("cortex", "a.dsk", {}) == "~150BOOT\n");
  CHECK(loading("poly1", "a.dsk", {}) == "~600A\n~200\n");
  CHECK(loading("poly1", "a.dsk", {}, {{"model", "poly2"}}) == "~600A");
  CHECK(loading("apf", "a.wav", {}) == "~60{P1 Enter}~60CLOAD\n~90\n{Play}{Tape}RUN\n");
  CHECK(loading("compucolor", "a.ccvf", {}) == "~120\n~90{Auto}");
  CHECK(loading("hector", "a.cin", {}, {{"model", "interact"}}) == "~150{L}{Play}");
  CHECK(loading("hector", "a.k7", {}, {{"model", "hec2hrp"}}) == "~150{1}{Play}");
  CHECK(loading("astrocade", "a.wav", {}) == "~120:INPUT\n~20{Play}");
  CHECK(loading("astrocade", "a.prg", bytes("10 t1\r:p;j\r")) == "~120:INPUT\n~20{Play}");
  CHECK(loading("astrocade", "a.prg", bytes("10 t1\r:p\r")) == "~120:INPUT\n~20{Play}{Tape}RUN\n");
  // the first Lisa's boot ROM asks which drive to start from; the others start by themselves
  std::vector<std::uint8_t> twiggy(891932);
  std::ranges::copy(std::vector<std::uint8_t>{0x00, 0x0D, 0x4C, 0x00, 0x00, 0x00, 0x4F, 0xC8}, twiggy.begin() + 0x40);
  twiggy[0x52] = 0x01;
  CHECK(loading("lisa", "a.dc42", twiggy, {{"model", "1"}}) == "~1600{Key Command+Key 1}");
  CHECK(loading("lisa", "a.image", {}, {{"model", "2-10"}}).empty());
  CHECK(loading("cortex", "a.wav", {}) == "~150LOAD\n~50Y{Play}{Tape}RUN\n");

  // a PMD 85's tape gives its number, and its type says whether BASIC or the monitor loads it
  const auto pmd85 = [](char type) {
    std::vector<std::uint8_t> d{63, 0};
    d.insert(d.end(), 16, 0xFF);
    d.insert(d.end(), 16, 0x00);
    d.insert(d.end(), 16, 0x55);
    const std::array<std::uint8_t, 6> fields{0x03, static_cast<std::uint8_t>(type), 0x00, 0x01, 0x03, 0x00};
    d.insert(d.end(), fields.begin(), fields.end());
    std::ranges::copy(std::string_view("GAME    "), std::back_inserter(d));
    d.push_back(static_cast<std::uint8_t>(std::accumulate(d.begin() + 50, d.end(), 0)));
    d.insert(d.end(), {5, 0, 1, 2, 3, 4, 10});
    return d;
  };
  const std::vector<std::pair<std::string, std::string>> monitor{{"basic_module", "false"}};
  CHECK(loading("pmd85", "a.ptp", pmd85('?'), monitor) == "~150MGLD 03\n{Play}");
  CHECK(loading("pmd85", "a.ptp", pmd85('?'), {{"model", "pmd85-1"}}) == "~150MGLD 03\n{Play}");
  CHECK(loading("pmd85", "a.ptp", pmd85('?'), {{"model", "didaktik-alfa"}}) == "~300MGLD 03\n{Play}");
  CHECK(loading("pmd85", "a.ptp", pmd85('?')).empty());
  CHECK(loading("pmd85", "a.ptp", pmd85('>')).starts_with("~150LOAD 03\n{Play}~"));
  CHECK(loading("pmd85", "a.ptp", pmd85('>')).ends_with("RUN\n"));
  // a Lynx's its name and type
  CHECK(loading("lynx", "a.tap", bytes("\"PENGO\"M..")).find("MLOAD\"PENGO\"") != std::string::npos);
  // a CDP1802 machine's program file is in memory by itself, and a tape has to end before RUN
  CHECK(loading("comx35", "a.comx", {}) == "~230\n~120RUN\n");
  CHECK(loading("kim1", "a.hex", {}) == "~60{GO}");
  CHECK(loading("kim1", "a.kim", {'K', 'I', 'M', '1', 0xA0, 0x02, 1, 0, 1, 0xEA}).ends_with("{Play}{Tape}{AD}{0}{2}{A}{0}{GO}"));
  CHECK(loading("mk14", "a.bin", {}) == "~60{GO}{TERM}");
  CHECK(loading("instructor50", "a.pgm", {}) == "~60{RUN}");
  CHECK(loading("tvgc", "a.tvc", {}) == "~60{Start}~30{PC}~15{Plus}");
  CHECK(loading("pecom", "a.wav", {}) == "~100PLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("tmc600", "a.tmc600", {}) == "~110C~120RUN\n");
  // a Z 9001's BASIC, which has no name of its own in an SSS, and a program for the operating system
  CHECK(loading("kc87", "a.sss", bytes("\x10\x04")).find("CLOAD\"A\"\n") != std::string::npos);
  auto program = bytes(std::string_view("GO\0\0\0\0\0\0COM", 11));
  program.resize(256);
  CHECK(loading("kc87", "a.kcc", program) == "~120GO\n~20{Play}\n");
  CHECK(loading("kc87", "a.rom", program).empty());
  CHECK(loading("z1013", "a.rom", program) == "~150J C000\n");
  // a Sorcerer's monitor: load and go, in capitals
  CHECK(loading("sorcerer", "a.tape", {}) == "~150{Shift+L}{Shift+O}{Shift+G}\n{Play}");
  // these have their BASIC cartridge put in as well
  CHECK(loading("m5", "a.cas", {}) == "~200CHAIN\n{Play}");
  CHECK(loading("ti99", "a.dsk", {}) == "~200 ~100{2}");
  CHECK(loading("ti99", "a.wav", {}).starts_with("~200 ~100{1}~120\nOLD {Shift+C}{Shift+S}1\n"));
  CHECK(loading("ti99", "a.dsk", {}, {{"model", "TI994"}}) == "~200 ~100{3}");
  CHECK(loading("ti99", "a.wav", {}, {{"model", "TI994"}}).starts_with("~200 ~100{1}~120\nOLD CS1\n"));
  CHECK(loading("geneve", "a.dsk", {}).empty());
  CHECK(loading("ti992", "a.csw", {}).starts_with("~60 ~40{1}~60 OLD CS1\n"));
  CHECK(loading("ti998", "a.dsk", {}) == "~250 ~100{A}");
  CHECK(loading("ti998", "a.g", {}) == "~250 ~100{D}");
  CHECK(loading("ti998", "a.csw", {}).starts_with("~250 ~100{A}~450OLD CS1\n"));
  CHECK(loading("exl100", "a.k7", {}).find("LOAD{SHIFT}{3}1{SHIFT}{3}\n") != std::string::npos);
  // where the file says where or how it starts
  CHECK(loading("radio86rk", "a.rkr", {0x73, 0x00, 0x75, 0xA5}) == "~150I\n{Play}{Tape}G7300\n");
  CHECK(loading("radio86rk", "a.rkr", {0xE6, 0x01, 0x00, 0x02, 0x00}) == "~150I\n{Play}{Tape}G0100\n");
  const std::string lviv_code = "LVOV/2.0/\xD0"
                                "PART  ...",
                    lviv_basic = "LVOV/2.0/\xD3"
                                 "GAME  ...";
  CHECK(loading("lviv", "a.lvt", bytes(lviv_code)) == "~400BLOAD\"\",R\n{Play}");
  CHECK(loading("lviv", "a.lvt", bytes(lviv_basic)) == "~400CLOAD\"\"\n{Play}{Tape}RUN\n");
  CHECK(loading("lviv", "a.lvt", bytes(lviv_code + lviv_code)) ==
        "~400BLOAD\"\",R\n{Play}{Tape@10}{Stop Tape}~2500{Key Enter}~60{Play}");
  CHECK(loading("lviv", "a.lvt", bytes(lviv_code + "HE ByKl`~AjTE" + lviv_code)) == "~400BLOAD\"\",R\n{Play}");
  CHECK(loading("lviv", "a.lvt", bytes(lviv_basic + lviv_code)) == "~400CLOAD\"\"\n{Play}{Tape@10}RUN\n");
  CHECK(loading("lviv", "a.lvr",
                bytes("LVOV/2.0/\xD0"
                      "ras{ir..." +
                      lviv_basic)) == "~400BLOAD\"\",R\n{Play}{Tape@10}CLOAD\"\"\n{Tape}RUN\n");
  const auto cas = [](char type, const std::string& name) {
    return bytes("\x1F\xA6\xDE\xBA\xCC\x13\x7D\x74" + std::string(10, type) + name);
  };
  CHECK(loading("pk8000", "a.cas", cas('\xD3', "KLAD2 ")) ==
        "~150CLOAD\"{Shift+K}{Shift+L}{Shift+A}{Shift+D}2\"\n{Play}{Tape}RUN\n");
  CHECK(loading("pk8000", "a.cas", cas('\xD0', "\xF0\xC9    ")) == "~150BLOAD\"{Alf+Shift+P}{Alf+I}\",R\n{Play}");
  CHECK(loading("pk8000", "a.cas", cas('\xEA', "a     ")) == "~150LOAD\"a\"\n{Play}{Tape*300}RUN\n");
  CHECK(loading("pk8000", "a.wav", {}).empty()); // its name isn't known
  CHECK(loading("nascom", "a.nas", bytes("1000 21 00")) == "~150E1000\n");
  CHECK(loading("nascom", "a.nas", bytes("D000 21 00")).empty()); // BASIC's place
  // a NAS-DOS disk, whose first sector may be a program; and any other, which is CP/M's
  std::vector<std::uint8_t> nas_dos(327'680, 0xFF);
  std::ranges::copy(bytes("GAMES   "), nas_dos.begin() + 0x100);
  std::ranges::copy(bytes("RUN ME  \x03\x10\x01\x10\x01\x01\x04\x01"), nas_dos.begin() + 0x200);
  CHECK(loading("nascom", "a.dsk", nas_dos) == "~150ED000\n~100]E:RUN ME\n");
  nas_dos[0x200] = 'G';
  CHECK(loading("nascom", "a.dsk", nas_dos) == "~150ED000\n~100]D\n");
  nas_dos[0] = 0x21;
  CHECK(loading("nascom", "a.dsk", nas_dos) == "~150ED000\n~100]U\n");
  CHECK(loading("nascom", "a.dsk", std::vector<std::uint8_t>(394'240)).empty());
  CHECK(loading("pc6001", "a [Mode 1, Page 2].cas", {}) == "~150{2}\n~60CLOAD\n{Tape}RUN\n");
  CHECK(loading("aquarius", "a.caq", {}) == "~150\n~60CLOAD\n~30\n{Play}{Tape}RUN\n");
  CHECK(loading("specialist", "a.rks", {}) == "~100R\n{Play}");
  // a Laser's disk: its first BASIC program, from the directory
  auto vz = bytes("\xC3\x18\xE7\xFE" "B:PICT    ");
  vz.resize(4 + 16);
  const auto entry = bytes("T:SPDM 01 ");
  vz.insert(vz.end(), entry.begin(), entry.end());
  CHECK(loading("vtech", "a.dsk", vz) == "~250DIR\n"); // cut short
  vz.resize(154);
  CHECK(loading("vtech", "a.dsk", vz) == "~250RUN\"SPDM 01\"\n");
  CHECK(loading("vtech", "a.cvz", {}) == "~120CRUN\n{Play}");
  CHECK(loading("ql", "a.mdv", {}) == "~500{F1}");
  CHECK(loading("sorcerer", "a.dsk", std::vector<std::uint8_t>(332'640)).starts_with("~150{Shift+G}{Shift+O} "));
  CHECK(loading("sorcerer", "a.dsk", {}).empty());
  // a Model 100's listing by the serial port, its machine code from tape
  CHECK(loading("m100", "a.ba", {}) == "~120\n~60RUN\"COM:98N1E\"\n");
  CHECK(loading("m100", "a.co", {0x50, 0xC3, 1, 0, 0x52, 0xC3, 0xC9}) ==
        "~120\n~60CLEAR 256,50000\n~30RUNM\"CAS:\"\n{Play}");
  CHECK(loading("m100", "a.co", {0x50, 0xC3, 1, 0, 0, 0, 0xC9}) ==
        "~120\n~60CLEAR 256,50000\n~30CLOADM\n{Play}{Tape}~30CALL 50000\n");
  // an NC100's card with a program that says so
  std::vector<std::uint8_t> nc_card(0x400, 0);
  constexpr std::string_view kMark = "NC100PRG";
  std::copy(kMark.begin(), kMark.end(), nc_card.begin() + 0x200);
  CHECK(loading("nc100", "a.rom", nc_card) == "~300{Function+X}");
  nc_card[0x200] = 0;
  CHECK(loading("nc100", "a.rom", nc_card).empty());
  // a PX-8's capsule is in the menu, and its disk is a drive to change to
  CHECK(loading("px8", "a.rom", {}) == "~1400\n");
  CHECK(loading("px8", "a.d88", {}) == "~1400{Esc}~100D:\n~200DIR\n");
  CHECK(loading("m100", "a.ba", {}, {{"model", "M10"}}) == "~120\n~60RUN\"COM:98N1E\"\n");
  // a PC-8201's: N82-BASIC's words, and an option ROM that starts itself or doesn't
  CHECK(loading("m100", "a.ba", {}, {{"model", "PC8201A"}}) == "~120\n~60RUN\"COM:9N81XN\"\n");
  CHECK(loading("m100", "a.wav", {}, {{"model", "PC8201"}}) == "~120\n~60CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("m100", "a.co", {0x50, 0xC3, 1, 0, 0, 0, 0xC9}, {{"model", "PC8201A"}}) ==
        "~120\n~60CLEAR 256,50000\n~30BLOAD\"CAS:\"\n{Play}{Tape}EXEC 50000\n");
  std::vector<std::uint8_t> option(0x100, 0);
  CHECK(loading("m100", "a.rom", option, {{"model", "PC8201A"}}) == "~120\n~60POKE 63911,1:EXEC 62394\n");
  option[0x40] = 'A';
  option[0x41] = 'B';
  CHECK(loading("m100", "a.rom", option, {{"model", "PC8201A"}}).empty());
  CHECK(loading("m100", "a.rom", option).empty());
  // a Z88's card: the letter of its first application, after a Z if a built-in one has it
  std::vector<std::uint8_t> card(2 * 0x4000, 0xFF);
  card[0x7FFE] = 'O';
  card[0x7FFF] = 'Z';
  const std::vector<std::uint8_t> son = {0x00, 0x01, 0x3E};
  std::copy(son.begin(), son.end(), card.begin() + 0x7FC6);
  card[0x0109] = 0x83;
  card[0x010B] = '@';
  card[0x010F] = 'J';
  CHECK(loading("z88", "a.epr", card) == "~300{Square}J");
  card[0x010F] = 'B';
  CHECK(loading("z88", "a.epr", card) == "~300{Square}ZB");
  card[0x7FFE] = 'o'; // files, not programs
  CHECK(loading("z88", "a.epr", card).empty());
  // an SPC-1000's BASIC program alone, one with machine code after it, and one that loads its code itself
  const auto spc1000 = [](std::uint8_t type, std::uint16_t load, std::vector<std::uint8_t> data) {
    std::vector<std::uint8_t> image(128);
    image[0] = type;
    image[1] = 'A';
    image[0x12] = static_cast<std::uint8_t>(data.size());
    image[0x14] = static_cast<std::uint8_t>(load & 0xFF);
    image[0x15] = static_cast<std::uint8_t>(load >> 8);
    image.insert(image.end(), data.begin(), data.end());
    std::vector<std::uint8_t> text;
    for (const auto bit : vitrine::devices::spc1000_tape_bits(image)) {
      text.push_back(static_cast<std::uint8_t>('0' + bit));
    }
    return text;
  };
  const auto together = [](std::vector<std::uint8_t> first, const std::vector<std::uint8_t>& second) {
    first.insert(first.end(), second.begin(), second.end());
    return first;
  };
  const auto plain = spc1000(2, 0x7C9D, {6, 0, 10, 0, 0x81, 0, 0, 0});
  const auto loader = spc1000(2, 0x7C9D, {8, 0, 10, 0, 0x81, ':', 0xAB, 0, 0, 0});
  const auto caller = spc1000(2, 0x7C9D, {14, 0, 10, 0, 0xB9, 0x11, 0x27, 0, ':', 0xB9, 0x11, 0x2A, 0, 0, 0, 0});
  const auto own_code = spc1000(1, 0xC000, {0xC9});
  CHECK(loading("spc1000", "a.tap", plain) == "~60B~150LOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("spc1000", "a.tap", together(plain, own_code)) == "~60B~150LOAD\n{Play}{Tape}LOAD\n{Tape}RUN\n");
  CHECK(loading("spc1000", "a.tap", together(own_code, plain)) == "~60B~150LOAD\n{Play}{Tape}LOAD\n{Tape}RUN\n");
  CHECK(loading("spc1000", "a.tap", together(loader, own_code)) == "~60B~150LOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("spc1000", "a.tap", together(caller, own_code)) == "~60B~150LOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("spc1000", "a.tap", together(plain, plain)) == "~60B~150LOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("spc1000", "a.tap", together(spc1000(1, 0x1462, {0xC3, 0, 0xA0}), own_code)) == "~60B~150LOAD\n{Play}");
  CHECK(loading("spc1000", "a.wav", {}) == "~60B~150LOAD\n{Play}{Tape}RUN\n");
  // the model decides on a Spectrum
  CHECK(loading("zxspectrum", "a.tzx", {}, {{"machine", "ZXSpectrum48"}}).find("J\"\"\n") != std::string::npos);
  CHECK(loading("zxspectrum", "a.tzx", {}, {{"machine", "ZXSpectrum128"}}) == "~160\n{Play}");
  CHECK(loading("zxspectrum", "a.tzx", {}, {{"machine", "DidaktikGama"}}) == "~250J\"\"\n{Play}");
  // a CPC with a drive is sent to its tape first
  CHECK(loading("amstradcpc", "a.cdt", {}, {{"machine", "CPC6128"}}).starts_with("~150|TAPE\nRUN\"\n"));
  CHECK(loading("amstradcpc", "a.cdt", {}, {{"machine", "CPC464"}}).starts_with("~150RUN\"\n"));
  // and those that start by themselves are left alone
  CHECK(loading("amiga", "a.adf", {}).empty());
  CHECK(loading("c64", "a.d64", {}).empty());
  CHECK(loading("atari030", "a.st", {}).empty()); // its AUTO folder, or the desktop
  CHECK(loading("falcon030", "a.prg", {}).empty());
  for (const char* model : {"plus", "se30", "ii", "lc", "portable", "pb100", "q700"}) { // a startup disk starts, and its programs are clicked
    CHECK(loading("mac", "a.img", {}, {{"model", model}}).empty());
  }
}

TEST_CASE("A RISC OS disk starts the application that is its game's", "[typing][archimedes]") {
  const auto start = [](std::string_view image, const std::vector<std::string>& folders,
                        RiscOs system = RiscOs::Later) {
    std::vector<media::FileEntry> files;
    for (const auto& folder : folders) {
      files.push_back({.name = folder, .folder = true});
    }
    return risc_os_script(files, image, system);
  };
  const std::string open = "~900{F12}~30Filer_OpenDir ADFS::0.$\n";
  CHECK(start("Elite (1991).adf", {"!Help", "!Other", "!Elite"}) == open + "Filer_Run ADFS::0.$.!Elite\n~30\n");
  CHECK(start("Chuck Rock.adf", {"!System", "!Game"}) == open + "Filer_Run ADFS::0.$.!Game\n~30\n");
  CHECK(start("Elite.adf", {"!System", "!\xC3\xA9lite"}) == open + "Filer_Run ADFS::0.$.!#lite\n~30\n");
  CHECK(start("A.adf", {"!{9D}x~"}) == open + "Filer_Run ADFS::0.$.!#x#\n~30\n");
  CHECK(start("Asylum.adf", {"!Asylum"}) == "~900{F12}~30Run ADFS::0.$.!Asylum\n");
  CHECK(start("Gods.adf", {"!Gods"}, RiscOs::Early) == "~900{F12}~30Run ADFS::0.$.!Gods\n");
  CHECK(start("Data.adf", {"Levels"}) == "~900{F12}~30Filer_OpenDir ADFS::0.$\n~30\n");
  CHECK(loading("riscpc", "a.adf", {}) == "~1150{F12}~30Filer_OpenDir ADFS::0.$\n~30\n"); // one that can't be read
}

TEST_CASE("A TI-74's cartridge is started by the name of its list, or of Learn Pascal", "[typing][ti74]") {
  const auto start = [](std::string_view inside) {
    std::vector<std::uint8_t> data{0xA5, 0x5A, 0, 0};
    data.insert(data.end(), inside.begin(), inside.end());
    return loading("ti74", "a.bin", data);
  };
  CHECK(start("LACSAP") == "~120{Clr}~30RUN \"PASCAL\"\n");
  CHECK(start("RID\x03") == "~120{Clr}~30RUN \"DIR\"\n");
  CHECK(start("OTHER").empty());
  CHECK(loading("ti74", "a.bin", {0x02, 0x1B, 0x6A}).empty()); // a TI-95's
  CHECK(loading("ti74", "a.bin", {0x02, 0x1B, 0x6A}, {{"model", "ti95"}}) == "~120{Key RUN}~60{F3}");
}

TEST_CASE("An Amstrad CPC's program outside a disc is run by the name in its header", "[typing][amstradcpc]") {
  std::vector<std::uint8_t> file(200);
  std::ranges::copy(std::string_view("GAME    BAS"), file.begin() + 1);
  CHECK(loading("amstradcpc", "a.bas", file).empty()); // the header's sum is wrong
  constexpr std::size_t kSummed = 67;
  const int sum = std::accumulate(file.begin(), file.begin() + kSummed, 0);
  file[kSummed] = static_cast<std::uint8_t>(sum);
  file[kSummed + 1] = static_cast<std::uint8_t>(sum >> 8);
  CHECK(loading("amstradcpc", "a.bas", file).starts_with("~150RUN\"GAME"));
}

TEST_CASE("An Apple II's tape is loaded by the kind of its records", "[typing][apple2_tape]") {
  using Record = vitrine::devices::Apple2TapeRecord;
  constexpr std::int64_t kSecond = 3'500'000;
  const auto record = [](std::vector<std::uint8_t> data, std::int64_t seconds) {
    return Record{std::move(data), true, seconds * kSecond, (seconds + 1) * kSecond};
  };
  const std::vector<std::uint8_t> program(256, 0x20);
  // Applesoft's length has a third byte, and its top bit means that the program runs by itself.
  CHECK(apple2_tape_script(std::vector{record({0x00, 0x01, 0x55}, 12), record(program, 30)}, false) ==
        "~100{Ctrl+Reset}~60LOAD{Play}~330\n{Tape@33}RUN\n");
  CHECK(apple2_tape_script(std::vector{record({0x00, 0x01, 0xD5}, 12), record(program, 30)}, false) ==
        "~100{Ctrl+Reset}~60LOAD{Play}~330\n");
  // A spoilt first copy is passed over.
  std::vector copies{record({0x00, 0x01, 0x55}, 12), record(program, 30), record({0x00, 0x01, 0x55}, 62),
                     record(program, 80)};
  copies[1].good = false;
  CHECK(apple2_tape_script(copies, false) == "~100{Ctrl+Reset}~60LOAD{Play}~3330\n{Tape@83}RUN\n");
  // Integer BASIC is the first Apple II's.
  const std::vector integer{record({0x00, 0x01}, 12), record(program, 30)};
  CHECK(apple2_tape_script(integer, true) == "~100{Reset}~60E000G\n~30LOAD{Play}~330\n{Tape@33}RUN\n");
  CHECK(apple2_tape_script(integer, false).empty());
  CHECK(wants_first_apple2(integer));
  // Parts of the memory: what was typed, the monitor's own cells, and a jump into itself.
  CHECK(apple2_tape_script(std::vector{record({0xC8, 0xCC, 0xD4, 0xBA, 0xD3}, 20)}, true) ==
        "~100{Reset}~60{}200.204R{Play}~810\n");
  CHECK(apple2_tape_script(std::vector{record({0x00, 0x01, 0xFF, 0xAA, 0x00}, 20)}, true) ==
        "~100{Reset}~60{}30.34R{Play}~810\n");
  CHECK(apple2_tape_script(std::vector{record({0x4C, 0x03, 0x08, 0x60}, 20)}, false) ==
        "~100{Ctrl+Reset}~60CALL -151\n~30{}800.803R 800G{Play}~810\n");
  CHECK(apple2_tape_script(std::vector{record({0x12, 0x34, 0x56, 0x78}, 20)}, true).empty()); // nobody knows where
  // Bridge Challenger, whose first part starts itself and loads the BASIC program behind it
  CHECK(apple2_tape_script(std::vector{record({0x20, 0x00, 0xFF, 0xAA}, 12), record({0x31, 0x32}, 26), record(program, 30)},
                           true) == "~100{Reset}~60{}30.3FFFR{Play}~330\n");
  // Tank War, which asks for a key when it is in
  CHECK(apple2_tape_script(std::vector{record({0xFF, 0xFF, 0xFF, 0xFF}, 20)}, true) ==
        "~100{Reset}~60{}3F0.2000R{Play}~810\n{Tape@23}{Ctrl+Y}~5\n");
  // the first copy has lost its first bit, and the program after it isn't one to type a line for
  auto spoilt = record({0x41, 0x09, 0xFC, 0x40}, 9);
  spoilt.good = false;
  CHECK(apple2_tape_script(
            std::vector{spoilt, record({0xB6, 0x96, 0xB1, 0x91}, 33), record({0x20, 0x84, 0xFE, 0x20}, 90)}, true) ==
        "~100{Reset}~60{}2000.2200R 2000G{Play}~5010\n");
  CHECK(apple2_tape_script({}, true).empty());
}

TEST_CASE("An Apple 1's tape says itself where it belongs", "[typing]") {
  const auto record = [](std::size_t size, std::initializer_list<std::uint8_t> start) {
    devices::Apple2TapeRecord out;
    out.data.assign(size - 1, 0); // the last byte is taken for a sum
    std::ranges::copy(start, out.data.begin());
    return out;
  };
  auto page = record(182, {0x00, 0x03, 0x00, 0x30});
  page.data[0x80] = 0x5C; // the program starts at 075C
  page.data[0x81] = 0x07;
  const auto trek = host::apple1_tape(std::vector{page, record(0x2D00, {0x82})});
  CHECK(trek.ranges == "004A.00FFR0300.2FFFR");
  CHECK(trek.start == "E2B3R");
  const auto basic = host::apple1_tape(std::vector{record(0x1000, {0x4C, 0xB0, 0xE2, 0xAD})});
  CHECK(basic.ranges == "E000.EFFFR");
  CHECK(basic.start == "E000R");
  CHECK(host::apple1_tape(std::vector{record(0x100, {0x4C, 0xB0, 0xE2, 0xAD})}).ranges.empty());
  CHECK(host::apple1_tape(std::vector{record(182, {0x00, 0x03, 0x00, 0x02}), record(0x2D00, {})}).ranges.empty());
  CHECK(host::apple1_tape(std::vector{page}).ranges.empty());
  CHECK(host::apple1_tape(std::vector{page, record(0x1000, {})}).ranges.empty()); // only the end of its program
  auto life = record(0x681, {});                                                  // with a click after it
  std::ranges::copy(std::array<std::uint8_t, 4>{0x8D, 0xFC, 0x02, 0x8E}, life.data.begin() + 0x20);
  CHECK(host::apple1_tape(std::vector{life}).start == "0400R");
  CHECK(host::apple1_tape({}).ranges.empty());
}

TEST_CASE("Loading: an HP Series 80 disk's one program is run, and more are listed", "[starts]") {
  // a LIF volume: its label, a directory of 32 bytes to a file at sector 2, and the files after it
  const auto disk = [](const std::vector<std::pair<std::string, std::uint16_t>>& files) {
    std::vector<std::uint8_t> d(270336, 0xFF);
    std::fill_n(d.begin(), 512, std::uint8_t{0});
    d[0] = 0x80;
    std::fill_n(d.begin() + 2, 6, std::uint8_t{' '});
    d[11] = 2; // the directory's first sector
    d[12] = 0x10;
    d[19] = 14; // its length
    for (std::size_t i = 0; i < files.size(); ++i) {
      std::uint8_t* at = d.data() + 512 + i * 32;
      const auto& [name, type] = files[i];
      std::fill_n(at, 10, std::uint8_t{' '});
      std::copy(name.begin(), name.end(), at);
      at[10] = static_cast<std::uint8_t>(type >> 8);
      at[11] = static_cast<std::uint8_t>(type);
      std::fill_n(at + 12, 8, std::uint8_t{0});
      at[15] = static_cast<std::uint8_t>(16 + i);
      at[19] = 1;
      std::fill_n(at + 20, 6, std::uint8_t{0x99}); // no date
      at[26] = 0x80;
      at[27] = 0x01;
    }
    return d;
  };
  constexpr std::uint16_t kBasic = 0xE020;
  const std::vector<std::pair<std::string, std::string>> disks{{"hpib", "82937"}};
  const std::vector<std::pair<std::string, std::string>> hp86{{"model", "hp86b"}};
  const std::string storage = "~300MASS STORAGE IS \":D700\"\n~200";
  CHECK(loading("hp85", "a.lif", disk({{"NIM", kBasic}}), disks) == storage + "LOAD \"NIM\"\n~600RUN\n");
  CHECK(loading("hp85", "a.lif", disk({{"NIM", kBasic}, {"KING", kBasic}}), disks) == storage + "CAT\n");
  CHECK(loading("hp85", "a.lif", disk({{"NIM", kBasic}}), hp86) == "~1000LOAD \"NIM\"\n~600RUN\n");
  CHECK(loading("hp85", "a.lif", disk({{"Autost", kBasic}, {"NIM", kBasic}}), hp86).empty()); // starts itself
  CHECK(loading("hp85", "a.lif", disk({{"NIM", kBasic}})).empty());                           // no disk drive
}

TEST_CASE("An ExelDOS disk starts the one program it has", "[typing]") {
  const auto disk = [](const std::vector<std::string>& names, std::string_view init = {}) {
    std::vector<std::uint8_t> d(327'680);
    const auto put = [&](std::size_t at, std::string_view text) {
      std::transform(text.begin(), text.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                     [](char c) { return static_cast<std::uint8_t>(c); });
    };
    put(0, std::string_view("\xA5\x5A\x55\xAA\x00\xFF", 6));
    put(512, "\xD0\x0D");
    for (std::size_t i = 0; i < names.size(); ++i) {
      put(514 + i * 18, names[i]);
      d[514 + i * 18 + 17] = 2;
    }
    put(1024, std::string_view("\xFD\x00\x00\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x03\x01", 16));
    put(1536, init);
    return d;
  };
  const std::string guppy = "GUPPY        BIN", pong = "PONG         BIN", exec = "EXEC         OBJ",
                    slide = "SLIDE        BAS", init = "INIT         SYS";
  CHECK(loading("exl100", "a.fd", disk({exec, guppy})) == "~900EXEC GUPPY\n");
  CHECK(loading("exl100", "a.fd", disk({guppy})) == "~900DIR\n"); // nothing to run it with
  CHECK(loading("exl100", "a.fd", disk({exec, guppy, pong})) == "~900DIR\n");
  CHECK(loading("exl100", "a.fd", disk({slide, init}, "SVC=INIBAS")) ==
        "~900ROM 4\n~200\nLOAD {SHIFT}{3}100.SLIDE.BAS{SHIFT}{3}\n~900\nRUN\n");
  CHECK(loading("exl100", "a.fd", disk({slide, init}, "RUN=LOADRUN SLIDE")).empty());
  // the Exeltel's DOS finds BASIC only when BASIC has started it, and has the cartridge on page 6
  const std::vector<std::pair<std::string, std::string>> exeltel{{"model", "Exeltel"}};
  const std::string by_hand = "~1500ROM 6\n~200\nLOAD {SHIFT}{3}100.SLIDE.BAS{SHIFT}{3}\n~900\nRUN\n";
  CHECK(loading("exl100", "a.fd", disk({slide, init}, "SVC=INIBAS"), exeltel) == by_hand);
  CHECK(loading("exl100", "a.fd", disk({slide, init}, "RUN=LOADRUN SLIDE.BAS\r\n"), exeltel) == by_hand);
  CHECK(loading("exl100", "a.fd", disk({slide, init}, "RUN=EXEC GUPPY"), exeltel).empty());
}

TEST_CASE("A Colour Genie disk of another shape sets the DOS's drive type first", "[typing]") {
  const auto disk = [](int tracks, int sides) {
    std::vector<std::uint8_t> data(80 + 1024 + static_cast<std::size_t>(tracks * sides) * 18 * 256);
    data[0] = static_cast<std::uint8_t>(tracks);
    data[4] = static_cast<std::uint8_t>(sides);
    data[8] = 18;
    data[13] = 1; // 256
    return loading("cgenie", "a.cgd", data);
  };
  CHECK(disk(40, 1).find("CMD\"<") == std::string::npos);
  CHECK(disk(40, 2).find("CMD\"<0=D\"") != std::string::npos);
  CHECK(disk(80, 1).find("CMD\"<0=K\"") != std::string::npos);
  CHECK(disk(81, 2).find("CMD\"<0=L\"") != std::string::npos);
}

} // namespace vitrine::host
