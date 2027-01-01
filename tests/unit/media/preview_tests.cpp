// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Files as what they are: each machine's BASIC listed, pictures drawn, text in the machine's characters, sounds read.
// The programs and pictures are made here, byte by byte as the machines keep them.

#include "media/preview/basic_listing.h"
#include "media/preview/picture.h"
#include "media/sound/sample.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;

void add(Bytes& to, std::string_view text) { to.insert(to.end(), text.begin(), text.end()); }
void add(Bytes& to, const Bytes& more) { to.insert(to.end(), more.begin(), more.end()); }
int apple_line_for_test(int y) { return (y & 7) << 10 | (y & 0x38) << 4 | (y >> 6) * 40; }

// Lines linked by address, as Microsoft's BASICs keep them.
Bytes linked(int address, const std::vector<std::pair<int, Bytes>>& lines, bool big = false) {
  Bytes out;
  const auto word = [&](int v) {
    out.push_back(static_cast<std::uint8_t>(big ? v >> 8 : v));
    out.push_back(static_cast<std::uint8_t>(big ? v : v >> 8));
  };
  for (const auto& [number, text] : lines) {
    word(address + static_cast<int>(out.size() + 4 + text.size() + 1));
    word(number);
    add(out, text);
    out.push_back(0);
  }
  word(0);
  return out;
}

std::vector<std::string> listed(const Bytes& file, const FileAbout& about) {
  const auto l = list_basic(file, about);
  return l ? l->lines : std::vector<std::string>{};
}

using Lines = std::vector<std::string>;

} // namespace

TEST_CASE("Preview: Commodore BASIC, by its address", "[media][preview]") {
  const FileAbout disk{"GAME", "PRG", "Commodore DOS (1541)", "c64"};
  // 10 PRINT"HI";:GOTO 10, with a colour in the string
  auto program = linked(0x0801, {{10, {0x99, '"', 0x05, 'H', 'I', '"', ';', ':', 0x89, ' ', '1', '0'}},
                                 {20, {0x8F, ' ', 0x99}}}); // after REM a word's byte isn't one
  Bytes file = {0x01, 0x08};
  add(file, program);
  CHECK(listed(file, disk) == Lines{"10 PRINT\"{05}hi\";:GOTO 10", "20 REM {99}"});
  CHECK(list_basic(file, disk)->language == "Commodore BASIC");
  // the C128's has words of two bytes
  file = {0x01, 0x1C};
  add(file, linked(0x1C01, {{10, {0xFE, 0x02, '1', '5', ':', 0xDE, '1'}}}));
  CHECK(listed(file, disk) == Lines{"10 BANK15:GRAPHIC1"});
  file = {0x01, 0x04};
  add(file, linked(0x0401, {{10, {0xD5, '"', 'A', '"'}}}));
  CHECK(listed(file, disk) == Lines{"10 DSAVE\"a\""});
  // the C65's has more of them, and words of its own among BASIC 7's
  file = {0x01, 0x20};
  add(file, linked(0x2001, {{10, {0xFE, 0x2E, '0', ':', 0xE5, '1', ':', 0xDE, '1'}},
                            {20, {'A', 0xB2, 0xCE, 0x0B, ':', 0xEE, 0xFE, 0x29, ':', 0xEE}}}));
  CHECK(listed(file, disk) == Lines{"10 SCREEN0:LINE1:GRAPHIC1", "20 a=MOD:DIRECTORY:DIR"});
  CHECK(list_basic(file, disk)->language == "Commodore BASIC 10");
  // machine code isn't one
  CHECK_FALSE(list_basic(Bytes{0x00, 0xC0, 0xA9, 0x00, 0x8D, 0x20, 0xD0, 0x60}, disk));
}

TEST_CASE("Preview: Sinclair's BASICs hide their binary numbers", "[media][preview]") {
  const FileAbout about{"prog", "BASIC", "TR-DOS", "zxspectrum"};
  const auto line = [](int number, const Bytes& text) {
    Bytes out = {static_cast<std::uint8_t>(number >> 8), static_cast<std::uint8_t>(number),
                 static_cast<std::uint8_t>(text.size() + 1), 0};
    add(out, text);
    out.push_back(0x0D);
    return out;
  };
  Bytes file = line(10, {0xF1, 'a', '=', '1', 0x0E, 0, 0, 1, 0, 0, ':', 0xF5, 0x11, 0x02, 0xA7});
  add(file, line(20, {0xEC, '1', '0', 0x0E, 0, 0, 10, 0, 0}));
  add(file, {0x61, 0, 0, 5, 0, 0}); // a variable
  CHECK(listed(file, about) == Lines{"10 LET a=1: PRINT PI", "20 GO TO 10"});
  // cut anywhere, it lists what there is and says so
  for (std::size_t n = 0; n < file.size(); ++n) {
    (void)list_basic(std::span(file).first(n), about);
  }
  const auto cut = list_basic(std::span(file).first(25), about);
  REQUIRE(cut);
  CHECK(cut->lines.size() == 1);
  CHECK(cut->problem == "it is damaged after line 10");
  Bytes sam = line(10, {0xBD, '"', 'x', '"', 0x0E, 0, 0, 1, 0, 0, 0xFF, 0x3B});
  sam.push_back(0xFF);
  CHECK(listed(sam, {"auto", "SAM BASIC", "SAM DOS", "samcoupe"}).at(0).ends_with("PI"));
}

TEST_CASE("Preview: the BBC's line numbers and the CPC's names", "[media][preview]") {
  // 10 IF A%>1 THEN 20 : the 20 is kept as 8D 54 54 40
  Bytes bbc = {0x0D, 0, 10, 0, 0xE7, 'A', '%', '>', '1', ' ', 0x8C, 0x8D, 0x54, 0x54, 0x40};
  bbc[3] = static_cast<std::uint8_t>(bbc.size());
  add(bbc, {0x0D, 0, 20, 6, 0xC8, 0x95, 0x0D, 0xFF});
  CHECK(listed(bbc, {"PROG", "load &1900, run &8023", "Acorn DFS", "bbcmicro"}) ==
        Lines{"10 IFA%>1 THEN20", "20 WHILE"});
  // 10 a%=&FF:PRINT 1.5, abs(b):' x
  Bytes text = {0x02, 0,    0,   0xE1, 0xEF, 0x1C, 0xFF, 0x00, 0x01, 0xBF, ' ', 0x1F, 0,    0,   0,
                0x40, 0x81, ',', 0xFF, 0x00, '(',  0x0D, 0,    0,    0xE2, ')', 0x01, 0xC0, ' ', 'x'};
  Bytes cpc = {static_cast<std::uint8_t>(text.size() + 5), 0, 10, 0};
  add(cpc, text);
  add(cpc, {0, 0, 0});
  CHECK(listed(cpc, {"PROG.BAS", "AMSDOS BASIC", "CP/M", ""}) == Lines{"10 a%=&FF:PRINT 1.5,ABS(b)' x"});
}

TEST_CASE("Preview: the MSX's and the PC's numbers", "[media][preview]") {
  // 10 A=12345.67:IF A THEN 100 ELSE PRINT &HFF 'x
  const auto msx = linked(
      0x8001, {{10, {'A', 0xEF, 0x1F, 0x45, 0x12, 0x34, 0x56, 0x70, 0,   0,    0,    ':', 0x8B, ' ',  'A',  ' ', 0xDA,
                     ' ', 0x0E, 100,  0,    ':',  0xA1, ' ',  0x91, ' ', 0x0C, 0xFF, 0,   ':',  0x8F, 0xE6, 'x'}}});
  Bytes file = {0xFF};
  add(file, msx);
  CHECK(listed(file, {"A.BAS", "", "FAT12", "msx"}) == Lines{"10 A=12345.67:IF A THEN 100ELSE PRINT &HFF'x"});
  // 10 WHILE X<1.5:Y#=.25#:SOUND 440,7
  file = {0xFF};
  add(file,
      linked(0x121E, {{10, {0xB1, 0xE9, ' ', 'X', 0xE8, 0x1D, 0,    0,   0x40, 0x81, ':',  'Y',  '#', 0xE7, 0x1F, 0,
                            0,    0,    0,   0,   0,    0,    0x7F, ':', 0xC4, ' ',  0x1C, 0xB8, 1,   ',',  0x18}}}));
  const auto pc = list_basic(file, {"A.BAS", "", "FAT12", ""});
  REQUIRE(pc);
  CHECK(pc->language == "GW-BASIC");
  CHECK(pc->lines == Lines{"10 WHILE X<1.5:Y#=.25#:SOUND 440,7"});
}

TEST_CASE("Preview: KC 85 and KC 87 BASIC", "[media][preview]") {
  // 10 PRINT "HI":COLOR 7: the byte of COLOR is PSET's on a KC 87
  const Bytes lines = linked(0x0401, {{10, {0x9E, ' ', '"', 'H', 'I', '"', ':', 0xE2, ' ', '7'}}});
  Bytes program = {static_cast<std::uint8_t>(lines.size()), 0};
  add(program, lines);
  CHECK(listed(program, {"A.SSS", "", "", "kc85"}) == Lines{"10 PRINT \"HI\":COLOR 7"});
  CHECK(listed(program, {"A.SSS", "", "", "kc87"}) == Lines{"10 PRINT \"HI\":PSET 7"});
  Bytes named = {0xD3, 0xD3, 0xD3, 'A', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
  add(named, program);
  CHECK(listed(named, {"A.SSS", "", "", "kc85"}) == Lines{"10 PRINT \"HI\":COLOR 7"});
}

TEST_CASE("Preview: a KC 85 BASIC program from a tape (local)", "[media][preview][local]") {
  const auto file = std::filesystem::path(VITRINE_SOURCE_DIR) /
                    "tests/data/local/kc85/tosec/Robotron/HC900, KC85 2, KC85 3 & KC85 4/Various/"
                    "Autolabyrint (1986)(D. Bachmann)/Autolabyrint (1986)(D. Bachmann).sss";
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    SKIP("Autolabyrint isn't in tests/data/local/kc85");
  }
  const Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto listing = list_basic(data, {"A.SSS", "", "", "kc85"});
  REQUIRE(listing);
  CHECK(listing->problem.empty());
  CHECK(listing->lines.size() > 20);
  std::string all;
  for (const auto& line : listing->lines) {
    all += line + "\n";
  }
  UNSCOPED_INFO(all);
  CHECK(all.find("GOSUB") != std::string::npos);
  CHECK(all.find('{') == std::string::npos);
}

TEST_CASE("Preview: Apple's, the Dragon's and the Oric's BASIC", "[media][preview]") {
  CHECK(listed(linked(0x0801, {{10, {0xBA, '"', 'H', 'I', '"', ':', 0xAB, '1', '0'}}}),
               {"HELLO", "Applesoft BASIC", "Apple DOS 3.3", "apple2"}) == Lines{"10 PRINT \"HI\": GOTO 10"});
  // 10 PRINT "A": GOTO 100, in Integer BASIC
  const Bytes integer = {14, 10, 0, 0x61, 0x28, 0xC1, 0x29, 0x03, 0x5F, 0xB1, 100, 0, 0x01, 0};
  auto whole = integer;
  whole[0] = 13;
  CHECK(listed(whole, {"X", "Integer BASIC", "Apple DOS 3.3", "apple2"}) == Lines{"10 PRINT \"A\": GOTO 100"});
  CHECK(listed(linked(0x1E01, {{10, {0x87, ' ', 0xFF, 0x80, '(', '1', ')'}}}, true),
               {"A.BAS", "BASIC", "", "dragon"}) == Lines{"10 PRINT SGN(1)"});
  CHECK(listed(linked(0x0501, {{10, {0xA2, ':', 0xBA, '"', 'x', '"'}}}), {"A", "BASIC", "", "oric"}) ==
        Lines{"10 HIRES:PRINT\"x\""});
}

TEST_CASE("Preview: Atari BASIC, with its names kept apart", "[media][preview]") {
  // the seven words, then the names (A, B$), two variables' values, then the lines
  Bytes file;
  const auto word = [&](int v) {
    file.push_back(static_cast<std::uint8_t>(v));
    file.push_back(static_cast<std::uint8_t>(v >> 8));
  };
  const int names = 0x100, values = names + 4, lines = values + 16;
  for (const int v : {0, names, names + 3, values, lines, lines, lines}) {
    word(v);
  }
  add(file, {'A' | 0x80, 'B', '$' | 0x80, 0});
  add(file, Bytes(16, 0));
  // 10 A=12.5:PRINT "HI";B$
  Bytes line = {10, 0, 0, 0, 0x36, 0x80, 0x2D, 0x0E, 0x40, 0x12, 0x50, 0, 0, 0, 0x14};
  line[3] = static_cast<std::uint8_t>(line.size());
  const auto start = line.size();
  add(line, {0, 0x20, 0x0F, 2, 'H', 'I', 0x15, 0x81, 0x16});
  line[start] = line[2] = static_cast<std::uint8_t>(line.size());
  add(file, line);
  add(file, {0, 0x80, 5, 5, 0x16});
  CHECK(listed(file, {"PROG.BAS", "", "Atari DOS 2", "atari800"}) == Lines{"10 A=12.5:PRINT \"HI\";B$"});
}

TEST_CASE("Preview: no bytes upset the lister or the pictures", "[media][preview]") {
  std::mt19937 random(7);
  const std::vector<FileAbout> abouts = {{"A.BAS", "BASIC", "", ""},
                                         {"A", "PRG", "Commodore DOS (1541)", "c64"},
                                         {"A", "Integer BASIC", "Apple DOS 3.3", "apple2"},
                                         {"A", "Applesoft BASIC", "Apple DOS 3.3", "apple2"},
                                         {"A", "SAM BASIC", "SAM DOS", "samcoupe"},
                                         {"A.BAS", "AMSDOS BASIC", "CP/M", ""},
                                         {"A", "", "Acorn DFS", "bbcmicro"},
                                         {"A", "", "Atari DOS 2", "atari800"},
                                         {"A.P", "", "", "zx81"},
                                         {"A.BAS", "BASIC", "Color Computer Disk BASIC", "coco"}};
  const std::vector<Bytes> starts = {
      {0xFF},
      {0x01, 0x08, 0x10, 0x08},
      {0x0D, 0},
      {'G', 'I', 'F', '8', '9', 'a'},
      {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 9, 0, 0, 0, 9},
      {'F', 'O', 'R', 'M', 0, 0, 1, 0, 'I', 'L', 'B', 'M', 'B', 'M', 'H', 'D', 0, 0, 0, 20},
      {10, 5, 1, 8}};
  for (int round = 0; round < 400; ++round) {
    Bytes file = starts[static_cast<std::size_t>(round) % starts.size()];
    const auto size = random() % 9000;
    while (file.size() < size) {
      file.push_back(static_cast<std::uint8_t>(random() % (round % 3 == 0 ? 256 : 24)));
    }
    for (const auto& about : abouts) {
      (void)list_basic(file, about, 100);
      for (const auto& way : pictures(file, about)) {
        if (way.sure && &about != &abouts.front()) {
          continue; // the same picture again, and it may say that it is a large one
        }
        try {
          (void)way.draw();
        } catch (const std::runtime_error&) { // said to be damaged
        }
      }
    }
    (void)read_sample(file);
  }
  SUCCEED();
}

TEST_CASE("Preview: a PNG that is written is read back", "[media][preview]") {
  Picture p{3, 2, 1, {0xFF0000FF, 0xFF00FF00, 0xFFFF0000, 0x80112233, 0xFFFFFFFF, 0xFF000000}};
  const auto file = png_file(p);
  const auto found = pictures(file, {"A.PNG", "", "", ""});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  const auto back = found[0].draw();
  CHECK(back.width == 3);
  CHECK(back.rgba == p.rgba);
}

TEST_CASE("Preview: C64 Advanced Art Studio picture", "[media][preview]") {
  Bytes file(10018, 0);
  file[0] = 0x00;
  file[1] = 0x20;
  file[2] = 0x1B;
  file[8002] = 0x25;
  file[9003] = 0x01;
  file[9018] = 0x07;
  const auto found = pictures(file, {"PIC AAS", "", "Commodore DOS (1541)", "c64"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  const auto p = found[0].draw();
  CHECK(p.width == 160);
  CHECK(p.rgba[0] == 0xFFFFFFFF);
  CHECK(p.rgba[1] == 0xFF2B3768);
  CHECK(p.rgba[2] == 0xFF438D58);
  CHECK(p.rgba[3] == 0xFF6FC7B8);
}

TEST_CASE("Preview: C64 Drazpaint picture", "[media][preview]") {
  Bytes file(10051, 0);
  file[0] = 0x00;
  file[1] = 0x58;
  file[2] = 0x06;
  file[1026] = 0x25;
  file[2050] = 0xE4;
  file[10050] = 0x04;
  const auto found = pictures(file, {"PIC DRAZ", "", "Commodore DOS (1541)", "c64"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  const auto p = found[0].draw();
  CHECK(p.width == 160);
  CHECK(p.rgba[0] == 0xFF792835);
  CHECK(p.rgba[1] == 0xFF438D58);
  CHECK(p.rgba[2] == 0xFF2B3768);
  CHECK(p.rgba[3] == 0xFF863D6F);
}

TEST_CASE("Preview: C64 Hi-Eddi hires picture", "[media][preview]") {
  Bytes file(9218, 0);
  file[0] = 0x00;
  file[1] = 0x20;
  file[2] = 0xC0;
  file[8194] = 0x25;
  const auto found = pictures(file, {"PIC HIEDDI", "", "Commodore DOS (1541)", "c64"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  const auto p = found[0].draw();
  CHECK(p.width == 320);
  CHECK(p.rgba[0] == 0xFF2B3768);
  CHECK(p.rgba[1] == 0xFF2B3768);
  CHECK(p.rgba[2] == 0xFF438D58);
  CHECK(p.rgba[7] == 0xFF438D58);
}

TEST_CASE("Preview: Atari 8-bit picture extensions", "[media][preview]") {
  Bytes gr8(7680, 0);
  gr8[0] = 0x80;
  gr8[4000] = 0x40;
  gr8[7679] = 0x01;
  auto found = pictures(gr8, {"PIC.GR8", "", "Atari DOS 2", "atari800"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  auto p = found[0].draw();
  CHECK(p.width == 320);
  CHECK(p.rgba[0] == 0xFFFFFFFF);
  CHECK(p.rgba[32000 + 1] == 0xFFFFFFFF);

  Bytes mic(7684, 0);
  mic[0] = 0xE4;
  mic[7680] = 0x28;
  mic[7681] = 0xCA;
  mic[7682] = 0x94;
  mic[7683] = 0x00;
  found = pictures(mic, {"PIC.MIC", "", "Atari DOS 2", "atari800"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  p = found[0].draw();
  CHECK(p.width == 160);
  CHECK(p.rgba.size() == 160 * 192);
  CHECK(p.rgba[0] != p.rgba[1]);
  CHECK(p.rgba[2] != p.rgba[0]);

  Bytes gr9(7680, 0);
  gr9[0] = 0xF1;
  gr9[39] = 0x88;
  found = pictures(gr9, {"PIC.GR9", "", "Atari DOS 2", "atari800"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  p = found[0].draw();
  CHECK(p.width == 80);
  CHECK(p.rgba[0] == 0xFFFFFFFF);
  CHECK(p.rgba[1] == 0xFF111111);
  CHECK(p.rgba[79] == 0xFF888888);
}

TEST_CASE("Preview: Atari ST Tiny picture", "[media][preview]") {
  Bytes file;
  file.push_back(0);
  for (int i = 0; i < 16; ++i) {
    const int word = i == 15 ? 0x0F00 : 0; // all planes set: red
    file.push_back(static_cast<std::uint8_t>(word >> 8));
    file.push_back(static_cast<std::uint8_t>(word));
  }
  file.push_back(0);
  file.push_back(3);
  file.push_back(0);
  file.push_back(1);
  file.push_back(0);
  file.push_back(0x3E);
  file.push_back(0x80);
  file.push_back(0x80);
  file.push_back(0x01);
  file.resize(128);
  const auto found = pictures(file, {"PIC.TNY", "", "", "atarist"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  const auto p = found[0].draw();
  CHECK(p.width == 320);
  CHECK(p.height == 200);
  CHECK(p.rgba[0] != 0xFF000000); // every word is 8001
  CHECK(p.rgba[1] == 0xFF000000);
  CHECK(p.rgba[199 * 320 + 319] != 0xFF000000);
}

TEST_CASE("Preview: Apple double hi-res picture", "[media][preview]") {
  Bytes file(16384, 0);
  file[apple_line_for_test(0) + 0] = 0x01;
  file[8192 + apple_line_for_test(0) + 0] = 0x02;
  file[apple_line_for_test(191) + 39] = 0x7F;
  file[8192 + apple_line_for_test(191) + 39] = 0x7F;
  auto found = pictures(file, {"PIC.DHGR", "", "", "apple2"});
  REQUIRE(found.size() == 1);
  CHECK(found[0].sure);
  const auto p = found[0].draw();
  CHECK(p.width == 560);
  CHECK(p.height == 192);
  CHECK(p.rgba.size() == 560 * 192);
  CHECK(p.rgba[0] == p.rgba[1]);
  CHECK(p.rgba[4] != p.rgba[0]);
  CHECK(p.rgba[559 + 191 * 560] != 0xFF000000);
}

TEST_CASE("Preview: an Amiga picture, packed, with an old palette", "[media][preview]") {
  Bytes file;
  add(file, "FORM");
  add(file, {0, 0, 0, 80});
  add(file, "ILBMBMHD");
  add(file, {0, 0, 0, 20, 0, 16, 0, 1, 0, 0, 0, 0, 2, 0, 1, 0, 0, 0, 10, 11, 0, 16, 0, 1});
  add(file, "CMAP");
  add(file, {0, 0, 0, 12, 0, 0, 0, 0xF0, 0, 0, 0, 0xF0, 0, 0xF0, 0xF0, 0xF0});
  add(file, "BODY");
  add(file, {0, 0, 0, 5, 0xFF, 0xF0, 1, 0xFF, 0x00}); // F0 F0 / FF 00
  const auto found = pictures(file, {"pic.iff", "", "AmigaDOS", "amiga"});
  REQUIRE(found.size() == 1);
  const auto p = found[0].draw();
  REQUIRE(p.width == 16);
  CHECK(p.rgba[0] == 0xFFFFFFFF); // both planes
  CHECK(p.rgba[4] == 0xFF00FF00); // the second alone: green, and all of it
  CHECK(p.rgba[8] == 0xFF0000FF); // the first alone: red
  CHECK(p.rgba[12] == 0xFF000000);
}

TEST_CASE("Preview: the machines' screens", "[media][preview]") {
  Bytes screen(6912, 0);
  screen[0] = 0x80;
  screen[6144] = 0x42; // bright red on black
  auto found = pictures(screen, {"pic", "CODE 16384,6912", "", "zxspectrum"});
  REQUIRE(!found.empty());
  CHECK(found[0].sure);
  CHECK(found[0].draw().rgba[0] == 0xFF0000FF);
  Bytes snapshot(131073, 0); // a +D's of a 128K: the paging, then the banks
  snapshot[0] = 8;           // the second screen, in bank 7
  std::ranges::copy(screen, snapshot.begin() + 1 + 7 * 16384);
  found = pictures(snapshot, {"game", "128K snapshot", "+D or DISCiPLE", ""});
  REQUIRE(found.size() == 1);
  CHECK(found[0].draw().rgba[0] == 0xFF0000FF);
  Bytes koala(10003, 0);
  koala[1] = 0x60;
  koala[2] = 0x1B;     // the four colours in turn
  koala[8002] = 0x25;  // red and green
  koala[9002] = 0x07;  // yellow
  koala[10002] = 0x01; // white behind
  found = pictures(koala, {"PIC A", "PRG", "Commodore DOS (1541)", "c64"});
  REQUIRE(found.size() == 1);
  const auto p = found[0].draw();
  CHECK(p.width == 160);
  CHECK(p.rgba[0] == 0xFFFFFFFF);
  CHECK((p.rgba[1] & 0xFF) > (p.rgba[1] >> 8 & 0xFF)); // red
  CHECK((p.rgba[2] & 0xFF) < (p.rgba[2] >> 8 & 0xFF)); // green
  CHECK(pictures(Bytes(16384, 0), {"A.SCR", "AMSDOS binary &C000,&4000,&0000", "CP/M (CPC data)", ""}).size() == 3);
}

TEST_CASE("Preview: text in the machine's own characters", "[media][preview]") {
  const Bytes petscii = {0xC8, 'E', 'L', 'L', 'O', 0x0D, 0x5C};
  CHECK(is_text(petscii, Characters::Petscii));
  CHECK(text_lines(petscii, Characters::Petscii, 10) == Lines{"Hello", "£"});
  const Bytes atari = {'H', 'i', 0x9B, 'y', 'o'};
  CHECK(text_lines(atari, Characters::Atascii, 10) == Lines{"Hi", "yo"});
  const Bytes apple = {0xC8, 0xC9, 0x8D, 0xA0, 0xC1};
  CHECK(text_lines(apple, Characters::Apple, 10) == Lines{"HI", " A"});
  CHECK(text_lines(Bytes{'a', 0x82, '\r', '\n', 'b', 0x1A}, Characters::Pc, 10) == Lines{"aé", "b"});
  CHECK_FALSE(is_text(Bytes{0x00, 0x01, 0xC3, 0x00, 0x05, 0x02}, Characters::Pc));
}

TEST_CASE("Preview: sounds kept as samples", "[media][preview]") {
  const std::vector<std::int16_t> wave = {0, 1000, -1000, 32767};
  const auto wav = read_sample(wav_file(wave, 8000));
  REQUIRE(wav);
  CHECK(wav->rate == 8000);
  CHECK(wav->samples.size() == 4);
  Bytes amiga;
  add(amiga, "FORM");
  add(amiga, {0, 0, 0, 44});
  add(amiga, "8SVXVHDR");
  add(amiga, {0, 0, 0, 20, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0x20, 0xAB, 1, 0, 0, 1, 0, 0});
  add(amiga, "BODY");
  add(amiga, {0, 0, 0, 4, 0x7F, 0x80, 0, 1});
  const auto sound = read_sample(amiga);
  REQUIRE(sound);
  CHECK(sound->rate == 0x20AB);
  CHECK(sound->samples == std::vector<std::int16_t>{127 * 256, -32768, 0, 256});
}
