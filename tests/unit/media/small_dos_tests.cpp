// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

// Disks of the Opus Discovery, the Didaktik, SpartaDOS, TRSDOS, the SF-7000, the Korvet, the Lynx, the Agat, the
// PDP-11, the Dragon, the TI-99, the Oric, the Adam, FLEX, the p-System, North Star and HP, built by hand.

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;
using std::string_view_literals::operator""sv;

void put(Bytes& d, std::size_t at, std::initializer_list<unsigned> bytes) {
  for (const auto b : bytes) {
    d.at(at++) = static_cast<std::uint8_t>(b);
  }
}
void put(Bytes& d, std::size_t at, std::string_view text) {
  std::ranges::copy(text, d.begin() + static_cast<std::ptrdiff_t>(at));
}
Bytes numbers(std::size_t n) {
  Bytes out(n);
  for (std::size_t i = 0; i < n; ++i) {
    out[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
  }
  return out;
}
void put(Bytes& d, std::size_t at, const Bytes& bytes) {
  std::ranges::copy(bytes, d.begin() + static_cast<std::ptrdiff_t>(at));
}
void word(Bytes& d, std::size_t at, unsigned value) {
  d[at] = static_cast<std::uint8_t>(value);
  d[at + 1] = static_cast<std::uint8_t>(value >> 8);
}
void word32(Bytes& d, std::size_t at, std::uint32_t value) {
  word(d, at, value & 0xFFFF);
  word(d, at + 2, value >> 16);
}

} // namespace

TEST_CASE("Media: a TI-99 DOS disk gives files and sector clusters", "[media]") {
  constexpr std::size_t kSector = 256, kTracks = 40, kTrackSectors = 9, kSides = 2,
                        kSectors = kTracks * kTrackSectors * kSides;
  Bytes d(kSectors * kSector, 0xE5);
  put(d, 0, "VITRINE   ");
  put(d, 10, {kSectors >> 8, kSectors & 0xFF});
  d[12] = kTrackSectors;
  put(d, 13, "DSK");
  d[16] = ' ';
  d[17] = kTracks;
  d[18] = kSides;
  d[19] = 2;
  put(d, 56, Bytes(200, 0));
  put(d, kSector, {0, 10, 0, 11, 0, 0});
  put(d, 10 * kSector, "HELLO     ");
  put(d, 10 * kSector + 12, {1});
  d[10 * kSector + 13] = 1;
  put(d, 10 * kSector + 14, {0, 2});
  d[10 * kSector + 16] = 44;
  d[10 * kSector + 17] = 80;
  put(d, 10 * kSector + 28, {100, 0x10, 0, 0, 0, 0});
  put(d, 11 * kSector, "NOTES     ");
  put(d, 11 * kSector + 12, {0x82});
  d[11 * kSector + 13] = 1;
  put(d, 11 * kSector + 14, {0, 1});
  d[11 * kSector + 16] = 0;
  d[11 * kSector + 17] = 254;
  put(d, 11 * kSector + 28, {200, 0, 0, 0, 0, 0});
  for (const std::size_t sector : {0, 1, 10, 11, 100, 101, 200}) {
    d[56 + sector / 8] |= static_cast<std::uint8_t>(1u << (sector & 7));
  }
  const auto all = numbers(300);
  put(d, 100 * kSector, Bytes(all.begin(), all.begin() + 256));
  put(d, 101 * kSector, Bytes(all.begin() + 256, all.end()));
  put(d, 200 * kSector, "HELLO NOTES");
  const auto m = media::open_medium(d, "a.dsk");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "TI-99 DOS");
  CHECK(files.label() == "VITRINE");
  CHECK(files.free_bytes() == (kSectors - 7) * kSector);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "HELLO");
  CHECK(list[0].kind == "PROGRAM");
  CHECK(list[0].size == 300);
  CHECK(files.read(list[0]).bytes == all);
  CHECK(list[1].name == "NOTES");
  CHECK(list[1].kind == "INT/VAR 254");
  Bytes notes(256, 0xE5);
  put(notes, 0, "HELLO NOTES");
  CHECK(files.read(list[1]).bytes == notes);

  d[10 * kSector + 28] = kSectors & 0xFF;
  d[10 * kSector + 29] = kSectors >> 8;
  const auto damaged = media::open_medium(d, "a.dsk");
  CHECK((damaged.volumes.empty() || !damaged.volumes[0].files));
}

TEST_CASE("Media: a FLEX disk gives files through track and sector chains", "[media]") {
  constexpr std::size_t kSector = 256, kTracks = 39, kTrackSectors = 39;
  Bytes d(kTracks * kTrackSectors * kSector, 0);
  const auto sector = [](std::size_t track, std::size_t number) {
    return (track * kTrackSectors + number - 1) * kSector;
  };
  put(d, sector(0, 3) + 16, "FLEXDISK");
  d[sector(0, 3) + 27] = 1;
  d[sector(0, 3) + 28] = 7;
  put(d, sector(0, 3) + 29, {0, 5, 38, 39});
  d[sector(0, 3) + 33] = 0;
  d[sector(0, 3) + 34] = 10;
  d[sector(0, 3) + 38] = kTracks - 1;
  d[sector(0, 3) + 39] = kTrackSectors;

  const auto directory = sector(0, 5);
  put(d, directory + 16, "GAME");
  put(d, directory + 24, "TXT");
  d[directory + 27] = 0; // attributes
  d[directory + 29] = 2;
  d[directory + 30] = 5;
  d[directory + 31] = 2;
  d[directory + 32] = 6;
  put(d, directory + 33, {0, 2});
  d[directory + 40] = 1;
  put(d, directory + 40, "NOTES");
  put(d, directory + 48, "DAT");
  d[directory + 53] = 2;
  d[directory + 54] = 5;
  d[directory + 55] = 2;
  d[directory + 56] = 5;
  put(d, directory + 57, {0, 1});

  const auto all = numbers(504);
  put(d, sector(2, 5), {2, 6, 0, 1});
  put(d, sector(2, 5) + 4, Bytes(all.begin(), all.begin() + 252));
  put(d, sector(2, 6), {0, 0, 0, 2});
  put(d, sector(2, 6) + 4, Bytes(all.begin() + 252, all.end()));
  put(d, sector(3, 5), {0, 0, 0, 1});
  put(d, sector(3, 5) + 4, "HELLO FLEX");

  const auto m = media::open_medium(d, "a.dsk");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "FLEX");
  CHECK(files.label() == "FLEXDISK");
  CHECK(files.free_bytes() == 10 * kSector);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAME.TXT");
  CHECK(list[0].size == 504);
  CHECK(files.read(list[0]).bytes == all);
  CHECK(list[1].name == "NOTES.DAT");
  CHECK(list[1].size == 252);

  d[sector(2, 5)] = 2;
  d[sector(2, 5) + 1] = 5;
  const auto damaged = media::open_medium(d, "a.dsk");
  REQUIRE(damaged.volumes.size() == 1);
  REQUIRE(damaged.volumes[0].files);
  const auto damaged_files = damaged.volumes[0].files->list();
  REQUIRE(damaged_files.size() == 2);
  const auto read = damaged.volumes[0].files->read(damaged_files[0]);
  CHECK_FALSE(read.whole());
  CHECK(read.problem == "the chain of blocks loops");
}

TEST_CASE("Media: a UCSD p-System disk lists its ordered files", "[media]") {
  Bytes d(120 * 512, 0);
  const std::size_t directory = 2 * 512;
  word(d, directory, 0);
  word(d, directory + 2, 6);
  word(d, directory + 4, 0);
  d[directory + 6] = 5;
  put(d, directory + 7, "VOLUM");
  word(d, directory + 14, 100);
  word(d, directory + 16, 2);

  const std::size_t text_entry = directory + 26;
  word(d, text_entry, 6);
  word(d, text_entry + 2, 9);
  word(d, text_entry + 4, 3);
  d[text_entry + 6] = 4;
  put(d, text_entry + 7, "TEXT");
  word(d, text_entry + 22, 100);

  const std::size_t code_entry = directory + 52;
  word(d, code_entry, 9);
  word(d, code_entry + 2, 11);
  word(d, code_entry + 4, 2);
  d[code_entry + 6] = 4;
  put(d, code_entry + 7, "CODE");
  word(d, code_entry + 22, 20);
  word(d, code_entry + 24, (26 << 9) | (28 << 4) | 12);

  const auto text = numbers(1124);
  put(d, 6 * 512, text);
  const auto code = numbers(532);
  put(d, 9 * 512, code);

  const auto m = media::open_medium(d, "a.pascal");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "UCSD p-System");
  CHECK(files.label() == "VOLUM");
  CHECK(files.free_bytes() == 89 * 512);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "TEXT");
  CHECK(list[0].kind == "text");
  CHECK(list[0].size == 1124);
  CHECK(files.read(list[0]).bytes == text);
  CHECK(list[1].name == "CODE");
  CHECK(list[1].kind == "code");
  CHECK(list[1].date == "2026-12-28");
  CHECK(files.read(list[1]).bytes == code);

  word(d, text_entry + 2, 121);
  const auto damaged = media::open_medium(d, "a.pascal");
  CHECK((damaged.volumes.empty() || !damaged.volumes[0].files));
}

TEST_CASE("Media: an Adam EOS disk lists files and its last free-entry block count", "[media]") {
  Bytes d(200 * 1024, 0);
  const std::size_t directory = 1024;
  put(d, directory, "ADAM");
  d[directory + 4] = 0x03;
  d[directory + 12] = 1;
  d[directory + 13] = 0x55;
  d[directory + 14] = 0xAA;
  d[directory + 15] = 0;
  d[directory + 16] = 0xFF;
  word(d, directory + 17, 200);

  const std::size_t free_entry = directory + 104;
  put(d, directory + 26, "BOOT\x03");
  put(d, directory + 38, {0x88, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0});
  put(d, free_entry, "BLOCKS LEFT");
  d[free_entry + 11] = 0x03;
  d[free_entry + 12] = 1;
  word(d, free_entry + 17, 50);

  const std::size_t game_entry = directory + 52; // after the boot block's
  put(d, game_entry, "GAMEA");
  d[game_entry + 5] = 0x03;
  d[game_entry + 12] = 0x40;
  word32(d, game_entry + 13, 20);
  word(d, game_entry + 17, 4);
  word(d, game_entry + 19, 3);
  word(d, game_entry + 21, 123);
  d[game_entry + 23] = 26;
  d[game_entry + 24] = 12;
  d[game_entry + 25] = 28;

  const std::size_t note_entry = directory + 78;
  put(d, note_entry, "NOTEH");
  d[note_entry + 5] = 0x03;
  word32(d, note_entry + 13, 23);
  word(d, note_entry + 17, 1);
  word(d, note_entry + 19, 1);
  word(d, note_entry + 21, 5);

  put(d, 20 * 1024, numbers(2171));
  put(d, 23 * 1024, "HELLO");

  const auto m = media::open_medium(d, "a.ddp");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "Adam EOS");
  CHECK(files.label() == "ADAM");
  CHECK(files.free_bytes() == 50 * 1024);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAME");
  CHECK(list[0].kind == "BASIC");
  CHECK(list[0].size == 2171);
  CHECK(list[0].attributes == "write-protected");
  CHECK(list[0].date == "2026-12-28");
  CHECK(files.read(list[0]).bytes == numbers(2171));
  CHECK(list[1].name == "NOTE");
  CHECK(list[1].kind == "binary");
  CHECK(files.read(list[1]).bytes == Bytes{'H', 'E', 'L', 'L', 'O'});

  word32(d, game_entry + 13, 500);
  const auto damaged = media::open_medium(d, "a.ddp");
  CHECK((damaged.volumes.empty() || !damaged.volumes[0].files));
}

TEST_CASE("Media: North Star DOS disks list and read their files", "[media]") {
  Bytes d(350 * 256, ' ');
  put(d, 0, "MY DISK \0\0\4\0\0"sv);
  put(d, 16, "DOS     ");
  put(d, 24, {4, 0, 2, 0, 1, 0, 0x34, 0x12});
  put(d, 32, "NOTES   ");
  put(d, 40, {6, 0, 1, 0, 2, 0, 0, 0});
  put(d, 4 * 256, Bytes(512, 0x31));
  put(d, 6 * 256, Bytes(256, 0x32));

  const auto m = media::open_medium(d, "a.nst");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "North Star DOS");
  CHECK(files.label() == "MY DISK");
  CHECK(files.free_bytes() == 350 * 256 - 4 * 256 - 3 * 256);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "DOS");
  CHECK(list[0].kind == "machine code 3400");
  CHECK(files.read(list[0]).bytes == Bytes(512, 0x31));
  CHECK(list[1].name == "NOTES");
  CHECK(list[1].kind == "BASIC");
  CHECK(files.read(list[1]).bytes == Bytes(256, 0x32));

  put(d, 40, {2, 0, 1, 0, 0, 0, 0, 0}); // in the directory
  const auto damaged = media::open_medium(d, "a.nst");
  CHECK((damaged.volumes.empty() || !damaged.volumes[0].files));

  Bytes dd(350 * 512, ' ');
  put(dd, 0, "DOS     ");
  put(dd, 8, {8, 0, 2, 0, 0x81, 0, 0, 0});
  put(dd, 8 * 512, Bytes(1024, 0x33));
  const auto double_density = media::open_medium(dd, "a.nsd");
  REQUIRE(double_density.volumes.size() == 1);
  REQUIRE(double_density.volumes[0].files);
  const auto double_list = double_density.volumes[0].files->list();
  REQUIRE(double_list.size() == 1);
  CHECK(double_list[0].size == 1024);
  CHECK(double_density.volumes[0].files->read(double_list[0]).bytes == Bytes(1024, 0x33));
}

TEST_CASE("Media: HP LIF disks list names, kinds, dates and free sectors", "[media]") {
  Bytes d(100 * 256, 0xE5);
  put(d, 0, {0x80, 0});
  put(d, 2, "VITRI ");
  put(d, 8, {0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 1});
  put(d, 12, {0x10, 0, 0, 0});
  put(d, 16, {0, 0, 0, 1});
  put(d, 2 * 256, "GAME      ");
  put(d, 2 * 256 + 10, {0, 1});
  put(d, 2 * 256 + 12, {0, 0, 0, 10});
  put(d, 2 * 256 + 16, {0, 0, 0, 2});
  put(d, 2 * 256 + 20, {0x26, 0x12, 0x23, 0x12, 0x34, 0x56});
  put(d, 2 * 256 + 26, {0x80, 1});
  put(d, 2 * 256 + 32, "DATA      ");
  put(d, 2 * 256 + 42, {0xE0, 0x10});
  put(d, 2 * 256 + 44, {0, 0, 0, 12});
  put(d, 2 * 256 + 48, {0, 0, 0, 1});
  put(d, 2 * 256 + 52, {0, 0, 0, 0, 0, 0});
  put(d, 2 * 256 + 58, {0x80, 1});
  put(d, 2 * 256 + 60, {0, 1, 0, 1}); // 256 bytes, in records of 256
  put(d, 2 * 256 + 74, {0xFF, 0xFF});
  put(d, 10 * 256, Bytes(512, 0x41));
  put(d, 12 * 256, Bytes(256, 0x42));

  const auto m = media::open_medium(d, "a.lif");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "HP LIF");
  CHECK(files.label() == "VITRI");
  CHECK(files.free_bytes() == 94 * 256);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAME");
  CHECK(list[0].kind == "text (LIF 1)");
  CHECK(list[0].date == "2026-12-23 12:34:56");
  CHECK(files.read(list[0]).bytes == Bytes(512, 0x41));
  CHECK(list[1].name == "DATA");
  CHECK(list[1].kind == "HP-80 data, records of 256");
  CHECK(files.read(list[1]).bytes == Bytes(256, 0x42));

  put(d, 2 * 256 + 26, {0, 0});
  const auto damaged = media::open_medium(d, "a.lif");
  CHECK((damaged.volumes.empty() || !damaged.volumes[0].files));
}

TEST_CASE("Media: a Sedoric disk lists and reads its chained files", "[media]") {
  constexpr std::size_t kSector = 256, kTrack = 17 * kSector;
  Bytes d(41 * kTrack, 0xE5);
  const auto sector = [&](std::size_t track, std::size_t number) { return track * kTrack + (number - 1) * kSector; };

  put(d, sector(20, 1) + 9, "SEDORIC TEST         ");
  put(d, sector(20, 1) + 30, "RUN\"GAME\"                                                   ");
  put(d, sector(20, 2), {0xFF, 0, 2, 0, 2, 0, 41, 17, 1, 0x29});

  put(d, sector(20, 4), Bytes(256, 0));
  put(d, sector(20, 4) + 16, "HELLO    BAS");
  put(d, sector(20, 4) + 28, {21, 1, 123, 0x40});
  put(d, sector(20, 4) + 32, "BYTES    BIN");
  put(d, sector(20, 4) + 44, {21, 4, 4, 0x40});

  put(d, sector(21, 1), {21, 2, 0xFF, 0x80, 0, 0, 0x2B, 0x01, 0, 0, 123, 0});
  for (unsigned n = 0; n < 122; ++n) {
    const unsigned track = 22 + n / 17;
    const unsigned number = 1 + n % 17;
    put(d, sector(21, 1) + 12 + n * 2, {track, number});
  }
  put(d, sector(21, 2), {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 123, 0});
  put(d, sector(21, 2) + 2, {21, 3});

  put(d, sector(21, 4), {0, 0, 0xFF, 0x40, 0, 0x10, 3, 0x10, 0, 0, 1, 0});
  put(d, sector(21, 4) + 12, {30, 2});
  put(d, sector(30, 2), Bytes(256, 0x5A));

  put(d, sector(21, 3), Bytes(256, 0x33));
  for (unsigned n = 0; n < 122; ++n) {
    const unsigned track = 22 + n / 17;
    const unsigned number = 1 + n % 17;
    put(d, sector(track, number), Bytes(256, static_cast<std::uint8_t>(n)));
  }

  const auto m = media::open_medium(d, "a.dsk");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "Sedoric");
  CHECK(files.label() == "SEDORIC TEST");
  CHECK(files.startup_command() == "RUN\"GAME\"");
  CHECK(files.free_bytes() == 2 * kSector);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "HELLO.BAS");
  CHECK(list[0].kind == "BASIC");
  CHECK(list[0].size == 300);
  const auto first = files.read(list[0]);
  CHECK(first.whole());
  REQUIRE(first.bytes.size() == 300);
  CHECK(first.bytes[0] == 0);
  CHECK(first.bytes[255] == 0);
  CHECK(first.bytes[299] == 1);

  CHECK(list[1].name == "BYTES.BIN");
  CHECK(list[1].kind == "machine code 1000");
  CHECK(list[1].size == 4);
  CHECK(files.read(list[1]).bytes == Bytes{'Z', 'Z', 'Z', 'Z'});

  put(d, sector(21, 4) + 12, {30, 2, 30, 2});
  put(d, sector(21, 4) + 10, {2, 0});
  put(d, sector(21, 5), {21, 5, 0xFF, 0x40, 0, 0x10, 3, 0x10, 0, 0, 2, 0});
  put(d, sector(21, 5) + 12, {30, 2});
  const auto looped = media::open_medium(d, "a.dsk");
  REQUIRE(looped.volumes.size() == 1);
  REQUIRE(looped.volumes[0].files);
  const auto loop_files = looped.volumes[0].files->list();
  REQUIRE(loop_files.size() == 2);
  const auto damaged = looped.volumes[0].files->read(loop_files[1]);
  CHECK(damaged.problem.find("loops") != std::string::npos);
  CHECK(damaged.bytes.size() <= loop_files[1].size);
}

TEST_CASE("Media: an Opus Discovery disk lists its files", "[media]") {
  Bytes d(40 * 18 * 256, 0xE5);
  put(d, 256, {0xFF, 0, 0, 0, 6, 0});
  put(d, 262, "TESTDISK  ");
  put(d, 272, {(293 + 7 - 1) & 0xFF, 0, 7, 0, 8, 0}); // CODE 32768,293 with its header, in two blocks
  put(d, 278, "screen    ");
  put(d, 288, {9, 0, 10, 0, 10, 0}); // ten bytes of a program's own, after a gap of one block
  put(d, 294, "notes     ");
  put(d, 304, {0xFF, 0, 0xCF, 2, 0xFF, 0xFF});
  put(d, 310, "TESTDISK  ");
  put(d, 8 * 256, {3, 293 & 0xFF, 293 >> 8, 0, 0x80, 0, 0});
  put(d, 8 * 256 + 7, numbers(293));
  put(d, 11 * 256, "0123456789");
  const auto m = media::open_medium(d, "a.opd");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "Opus Discovery");
  CHECK(files.label() == "TESTDISK");
  CHECK(files.free_bytes() == (719 - 10) * 256);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "screen");
  CHECK(list[0].kind == "CODE 32768,293");
  CHECK(files.read(list[0]).bytes == numbers(293));
  CHECK(list[1].size == 10);
  CHECK(files.read(list[1]).bytes == Bytes{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9'});
}

TEST_CASE("Media: an Opus Discovery disk says which programs start by themselves", "[media]") {
  Bytes d(40 * 18 * 256, 0xE5);
  put(d, 256, {0xFF, 0, 0, 0, 6, 0});
  put(d, 262, "TESTDISK  ");
  put(d, 272, {15, 0, 7, 0, 7, 0}); // as the machine saved 10 REM hi
  put(d, 278, "plain     ");
  put(d, 288, {15, 0, 8, 0, 8, 0}); // and with LINE 10
  put(d, 294, "starts    ");
  put(d, 304, {0xFF, 0, 0xCF, 2, 0xFF, 0xFF});
  put(d, 310, "TESTDISK  ");
  put(d, 8 * 256, {0, 9, 0, 0, 0x80, 9, 0, 0, 10, 5, 0, 0xEA, 0x20, 0x68, 0x69, 0x0D});
  put(d, 9 * 256, {0, 9, 0, 10, 0, 9, 0, 0, 10, 5, 0, 0xEA, 0x20, 0x68, 0x69, 0x0D});
  const auto m = media::open_medium(d, "a.opd");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].kind == "BASIC");
  CHECK(list[0].size == 9);
  CHECK(list[1].kind == "BASIC LINE 10");
}

TEST_CASE("Media: a TRSDOS disk gives its files, in as many parts as they have", "[media]") {
  constexpr std::size_t kTrack = 10 * 256, kDirectory = 17 * kTrack;
  Bytes d(35 * kTrack, 0xE5);
  put(d, 0, {0, 0xFE, 17});
  for (std::size_t i = kDirectory; i < kDirectory + kTrack; ++i) {
    d[i] = 0;
  }
  for (std::size_t c = 0; c < 256; ++c) {
    d[kDirectory + c] = c < 35 ? 0xFC : 0xFF;
  }
  d[kDirectory + 3] = 0xFF; // both of a track's granules in use
  put(d, kDirectory + 0xD0, "VITRINE 12/23/26\r");
  const auto entry = [&](std::size_t sector, std::size_t n, unsigned attributes, std::string_view name,
                         std::initializer_list<unsigned> parts, unsigned used = 0, unsigned sectors = 0) {
    const auto at = kDirectory + sector * 256 + n * 32;
    put(d, at, {attributes, 0, 0, used, 0});
    put(d, at + 5, name);
    put(d, at + 20, {sectors, 0});
    put(d, at + 22, parts);
  };
  entry(3, 0, 0x5D, "DIR     SYS", {17, 1, 0xFF, 0xFF}, 0, 10);
  // twenty-two sectors in five parts of a granule, the last in the entry that it goes on in
  entry(4, 1, 0x10, "PROGRAM CMD", {3, 0x00, 5, 0x20, 7, 0x00, 9, 0x20, 0xFE, 0x43}, 20, 22);
  entry(5, 2, 0x90, "           ", {20, 0x00, 0xFF, 0xFF});
  entry(6, 0, 0x18, "HIDDEN     ", {8, 0x00, 0xFF, 0xFF}, 100, 1);
  const auto all = numbers(21 * 256 + 20);
  std::size_t done = 0;
  for (const std::size_t sector : {30, 55, 70, 95, 200}) {
    const auto count = std::min<std::size_t>(5 * 256, all.size() - done);
    std::copy_n(all.begin() + static_cast<std::ptrdiff_t>(done), count,
                d.begin() + static_cast<std::ptrdiff_t>(sector * 256));
    done += count;
  }
  const auto m = media::open_medium(d, "a.jv1");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "TRSDOS");
  CHECK(files.label() == "VITRINE");
  CHECK(files.free_bytes() == 34 * 2 * 5 * 256);
  const auto list = files.list();
  REQUIRE(list.size() == 3);
  CHECK(list[0].name == "DIR/SYS");
  CHECK(list[1].name == "PROGRAM/CMD");
  CHECK(list[1].size == all.size());
  const auto read = files.read(list[1]);
  CHECK(read.whole());
  CHECK(read.bytes == all);
  CHECK(list[2].name == "HIDDEN");
  CHECK(list[2].attributes == "invisible");
  CHECK(list[2].size == 100);
}

TEST_CASE("Media: a Colour Genie CGD disk gives its TRSDOS-family files", "[media]") {
  constexpr std::size_t kSector = 256, kHeader = 80, kReserved = 4 * kSector;
  constexpr std::size_t kBase = kHeader + kReserved, kTracks = 40, kSides = 1, kTrackSectors = 18;
  Bytes d(kBase + kTracks * kSides * kTrackSectors * kSector, 0xE5);
  word32(d, 0, static_cast<std::uint32_t>(kTracks));       // header offset 0: tracks
  word32(d, 4, static_cast<std::uint32_t>(kSides));        // header offset 4: sides
  word32(d, 8, static_cast<std::uint32_t>(kTrackSectors)); // header offset 8: sectors per track
  word32(d, 12, static_cast<std::uint32_t>(kSector));      // header offset 12: bytes per sector
  put(d, kBase, {0, 0, 21});                               // boot sector: cylinder 21 has the TRSDOS directory
  const std::size_t directory = kBase + 21 * kTrackSectors * kSector;
  for (std::size_t c = 0; c < kTracks; ++c) {
    d[directory + c] = c < 35 ? 0xFC : 0xFF;
  }
  put(d, directory + 0xD0, "VITRINE");
  const std::size_t dir_entry = directory + 3 * kSector;
  put(d, dir_entry, {0x5D, 0, 0, 0, 0}); // DIR/SYS entry
  put(d, dir_entry + 5, "DIR     SYS");  // entry offset 5: 8-letter name, 3-letter extension
  put(d, dir_entry + 20, {10, 0});       // entry offset 20: directory length in sectors
  const std::size_t file_entry = directory + 4 * kSector;
  put(d, file_entry, {0x10, 0, 0, 44, 0});     // in use: 44 used bytes in the last sector
  put(d, file_entry + 5, "HELLO   ");          // entry offset 5: file name
  put(d, file_entry + 13, "BAS");              // entry offset 13: file extension
  put(d, file_entry + 20, {2, 0});             // entry offset 20: 2 sectors in this file
  put(d, file_entry + 22, {2, 1, 0xFF, 0xFF}); // entry offset 22: cylinder 2, 2 granules at granule 0
  const auto all = numbers(300);
  put(d, kBase + 2 * kTrackSectors * kSector, all);

  const auto m = media::open_medium(d, "a.cgd");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "TRSDOS");
  CHECK(files.label() == "VITRINE");
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "DIR/SYS");
  CHECK(list[1].name == "HELLO/BAS");
  CHECK(list[1].size == 300);
  const auto read = files.read(list[1]);
  CHECK(read.whole());
  CHECK(read.bytes == all);
}

TEST_CASE("Media: an SF-7000 disk gives its files by their chains of blocks", "[media]") {
  Bytes d(160 * 1024, 0);
  constexpr std::size_t kDirectory = 80 * 1024, kTable = kDirectory + 0xC00;
  for (std::size_t i = 0; i < 160; ++i) {
    d[kTable + i] = i >= 80 && i < 84 ? 0xFE : 0xFF;
  }
  put(d, kDirectory, "GAME    .BAS");
  put(d, kDirectory + 12, {5});
  put(d, kDirectory + 16, {0xFF});
  put(d, kTable + 5, {9});
  put(d, kTable + 9, {0xC3});
  const auto all = numbers(7 * 256);
  std::copy_n(all.begin(), 1024, d.begin() + 5 * 1024);
  std::copy(all.begin() + 1024, all.end(), d.begin() + 9 * 1024);
  const auto m = media::open_medium(d, "a.sf7");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "GAME.BAS");
  CHECK(m.volumes[0].files->read(list[0]).bytes == all);
  CHECK(m.volumes[0].files->free_bytes() == 154 * 1024);
  d[kTable + 9] = 5; // a loop
  const auto looped = media::open_medium(d, "a.sf7");
  CHECK((looped.volumes.empty() || !looped.volumes[0].files));
}

TEST_CASE("Media: a Korvet disk's CP/M is found by its boot sector", "[media]") {
  constexpr std::size_t kDirectory = 2 * 5120; // after the system's two tracks
  constexpr std::size_t kBlock = 2048;
  Bytes d(819'200, 0xE5);
  put(d, 0, Bytes(1024, 0));
  put(d, 0, {0x80});
  put(d, 16, {40, 0, 4, 15, 0, 0x88, 1, 127, 0, 0xC0, 0, 32, 0, 2, 0});
  put(d, kDirectory, Bytes(32, 0));
  put(d, kDirectory + 1, "GAME    COM");
  put(d, kDirectory + 15, {24});         // records of 128 bytes
  put(d, kDirectory + 16, {5, 0, 3, 0}); // blocks numbered in words, as there are more than 256
  const auto all = numbers(24 * 128);
  std::copy_n(all.begin(), kBlock, d.begin() + kDirectory + 5 * kBlock);
  std::copy(all.begin() + kBlock, all.end(), d.begin() + kDirectory + 3 * kBlock);
  const auto m = media::open_medium(d, "a.kdi");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  CHECK(m.format()->id == "kdi");
  CHECK(m.volumes[0].files->name() == "CP/M (Korvet)");
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "GAME.COM");
  CHECK(m.volumes[0].files->read(list[0]).bytes == all);
}

TEST_CASE("Media: a Robotron A 5105's disk is CP/M by its directory", "[media]") {
  constexpr std::size_t kDirectory = 4 * 5120; // after two cylinders
  constexpr std::size_t kBlock = 2048;
  Bytes d(819'200, 0xE5);
  put(d, kDirectory, Bytes(32, 0));
  put(d, kDirectory + 1, "GAME    BAS");
  put(d, kDirectory + 15, {24});
  put(d, kDirectory + 16, {5, 0, 3, 0});
  const auto all = numbers(24 * 128);
  std::copy_n(all.begin(), kBlock, d.begin() + kDirectory + 5 * kBlock);
  std::copy(all.begin() + kBlock, all.end(), d.begin() + kDirectory + 3 * kBlock);
  // an AnaDisk dump: each sector after eight bytes that say which it is
  Bytes dump;
  for (std::size_t sector = 0; sector < d.size() / 1024; ++sector) {
    const auto cylinder = static_cast<std::uint8_t>(sector / 10);
    const auto side = static_cast<std::uint8_t>(sector / 5 % 2);
    const auto number = static_cast<std::uint8_t>(sector % 5 + 1);
    dump.insert(dump.end(), {cylinder, side, cylinder, side, number, 3, 0, 4});
    dump.insert(dump.end(), d.begin() + static_cast<std::ptrdiff_t>(sector * 1024),
                d.begin() + static_cast<std::ptrdiff_t>((sector + 1) * 1024));
  }
  const auto m = media::open_medium(dump, "a.dump");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  CHECK(m.format()->id == "anadisk");
  CHECK(m.volumes[0].files->name() == "CP/M (Robotron, 800K)");
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "GAME.BAS");
  CHECK(m.volumes[0].files->read(list[0]).bytes == all);
}

TEST_CASE("Media: an Agat's 840K disk gives its files, with their Russian names", "[media]") {
  constexpr std::size_t kSector = 256, kTrack = 21 * kSector, kTracks = 160;
  Bytes d(kTracks * kTrack, 0);
  const auto sector = [&](std::size_t track, std::size_t number) { return track * kTrack + number * kSector; };
  put(d, sector(17, 0), {4, 17, 20, 3, 0, 0, 0xFE});
  put(d, sector(17, 0) + 0x27, {122});
  put(d, sector(17, 0) + 0x34, {kTracks, 21, 0, 1});
  put(d, sector(17, 20) + 11, {150, 19, 4}); // a binary file; the Russian letters are where small ones would be
  put(d, sector(17, 20) + 14, Bytes(30, ' ' | 0x80));
  put(d, sector(17, 20) + 14, {'I' | 0x80, 'g' | 0x80, 'r' | 0x80, 'a' | 0x80});
  put(d, sector(17, 20) + 44, {3, 0});
  put(d, sector(150, 19) + 12, {150, 20, 3, 18});
  const auto all = numbers(300);
  put(d, sector(150, 20), {0, 0x20, 300 & 0xFF, 300 >> 8});
  std::copy_n(all.begin(), 252, d.begin() + static_cast<std::ptrdiff_t>(sector(150, 20) + 4));
  std::copy(all.begin() + 252, all.end(), d.begin() + static_cast<std::ptrdiff_t>(sector(3, 18)));

  // The same as a .nib: each sector in 282 bytes, with its address and its mark.
  Bytes nib(kTracks * 21 * 282, 0xAA);
  for (std::size_t n = 0; n < kTracks * 21; ++n) {
    put(nib, n * 282 + 13, {0x95, 0x6A, 0xFE, static_cast<unsigned>(n / 21), static_cast<unsigned>(n % 21), 0x5A});
    std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(n * kSector), kSector,
                nib.begin() + static_cast<std::ptrdiff_t>(n * 282 + 24));
  }
  for (const auto& [image, name] : {std::pair{d, "a.dsk"}, std::pair{nib, "a.nib"}}) {
    INFO(name);
    const auto m = media::open_medium(image, name);
    CHECK(m.problem.empty());
    CHECK(m.format()->id == "agat");
    REQUIRE(m.volumes.size() == 1);
    REQUIRE(m.volumes[0].files);
    const auto& files = *m.volumes[0].files;
    CHECK(files.name() == "Agat DOS");
    CHECK_FALSE(files.can_change());
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "IГРА");
    CHECK(list[0].kind == "binary A$2000");
    CHECK(files.read(list[0]).bytes == all);
  }
}

TEST_CASE("Media: a Luxor ABC disk gives its files, whatever the image is called", "[media]") {
  Bytes d(80 * 2 * 16 * 256, 0xE5);
  // the directory at sector 16; the file's list of parts and its first sectors in the cluster at 36, the rest at 72
  put(d, 16 * 256 + 0x10, {1, 0x20, 6, 0});
  put(d, 16 * 256 + 0x14, "R[KNA   BAC\xFF");
  put(d, 36 * 256, {0x10, 0, 0, 0xFF, 1, 0x20, 2, 0x40, 0xFF, 0xFF});
  for (unsigned n = 1; n <= 5; ++n) {
    const std::size_t sector = n < 4 ? 36 + n : 72 + n - 4;
    put(d, sector * 256, {0x10, n, 0});
    put(d, sector * 256 + 3, Bytes(253, static_cast<std::uint8_t>(n)));
  }
  // an entry whose first sector is another file's is none of the disk's
  put(d, 16 * 256 + 0x20, {1, 0x20, 6, 0});
  put(d, 16 * 256 + 0x24, "OLD     BAC\xFF");
  for (const auto* name : {"a.img", "a.xyz"}) {
    INFO(name);
    const auto m = media::open_medium(d, name);
    REQUIRE(m.volumes.size() == 1);
    REQUIRE(m.volumes[0].files);
    const auto& files = *m.volumes[0].files;
    CHECK(files.name() == "Luxor ABC-DOS");
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "RÄKNA.BAC");
    CHECK(list[0].size == 5 * 253);
    const auto data = files.read(list[0]);
    CHECK(data.whole());
    REQUIRE(data.bytes.size() == 5 * 253);
    CHECK(data.bytes[0] == 1);
    CHECK(data.bytes[4 * 253] == 5);
  }
  put(d, 73 * 256, {0x20}); // its last sector is no longer its own
  const auto m = media::open_medium(d, "a.img");
  REQUIRE(m.volumes[0].files);
  const auto data = m.volumes[0].files->read(m.volumes[0].files->list().at(0));
  CHECK_FALSE(data.whole());
  CHECK(data.bytes.size() == 4 * 253);
}

TEST_CASE("Media: an RT-11 disk gives its files, from each part of its directory", "[media]") {
  constexpr std::size_t kBlock = 512, kDirectory = 6 * kBlock;
  Bytes d(800 * kBlock, 0);
  put(d, kBlock + 0724, {6});
  put(d, kBlock + 0730, "VITRINE     ");
  const auto word = [&](std::size_t at, unsigned value) { put(d, at, {value & 0xFF, value >> 8}); };
  const auto entry = [&](std::size_t at, std::initializer_list<unsigned> words) {
    for (const auto w : words) {
      word(at, w);
      at += 2;
    }
  };
  constexpr unsigned kDate = 12u << 10 | 23u << 5 | 22 | 1u << 14; // 23 December 2026
  const auto radix = [](unsigned a, unsigned b, unsigned c) { return (a * 40 + b) * 40 + c; };
  const unsigned game = radix(7, 1, 13), e = radix(5, 0, 0), sav = radix(19, 1, 22);
  // two parts of four in use, the first with a file and a gap, the second with a protected file and the free rest
  entry(kDirectory, {4, 2, 2, 0, 14});
  entry(kDirectory + 10, {02000, game, e, sav, 3, 0, kDate});
  entry(kDirectory + 24, {01000, 0, 0, 0, 5, 0, 0});
  word(kDirectory + 38, 04000);
  entry(kDirectory + 2 * kBlock, {4, 0, 2, 0, 22});
  entry(kDirectory + 2 * kBlock + 10, {0102000, radix(1, 31, 0), 0, 0, 1, 0, 0});
  entry(kDirectory + 2 * kBlock + 24, {01000, 0, 0, 0, 777, 0, 0});
  word(kDirectory + 2 * kBlock + 38, 04000);
  const auto all = numbers(3 * kBlock);
  put(d, 14 * kBlock, all);
  put(d, 22 * kBlock, Bytes(kBlock, 0x41));

  const auto m = media::open_medium(d, "a.dsk");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "RT-11");
  CHECK(files.label() == "VITRINE");
  CHECK(files.free_bytes() == 782 * kBlock);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAME.SAV");
  CHECK(list[0].date == "2026-12-23");
  CHECK(files.read(list[0]).bytes == all);
  CHECK(list[1].name == "A1");
  CHECK(list[1].attributes == "protected");
  CHECK(files.read(list[1]).bytes == Bytes(kBlock, 0x41));

  // the same on an RX01's disk, whose image has the sectors as they lie: the first track is left out, every second
  // sector is used, and each track starts six later
  constexpr std::size_t kTrack = 26, kSector = 128;
  Bytes rx01(77 * kTrack * kSector, 0);
  for (std::size_t sector = 0; sector < 100; ++sector) {
    const std::size_t track = sector / kTrack, index = sector % kTrack;
    const std::size_t place = (index < 13 ? 2 * index : 2 * index - 25) + 6 * track;
    const auto from = d.begin() + static_cast<std::ptrdiff_t>(sector * kSector);
    std::copy_n(from, kSector,
                rx01.begin() + static_cast<std::ptrdiff_t>(((track + 1) * kTrack + place % kTrack) * kSector));
  }
  const auto small = media::open_medium(rx01, "a.dsk");
  REQUIRE(small.volumes.size() == 1);
  REQUIRE(small.volumes[0].files);
  REQUIRE(small.volumes[0].files->list().size() == 2);
  CHECK(small.volumes[0].files->read(small.volumes[0].files->list()[0]).bytes == all);

  word(kDirectory + 2 * kBlock + 2, 1); // the parts loop
  const auto looped = media::open_medium(d, "a.dsk");
  CHECK((looped.volumes.empty() || !looped.volumes[0].files));
}

TEST_CASE("Media: a Lynx disk gives its files, large ones through their lists of blocks", "[media]") {
  Bytes d(200 * 1024, 0);
  put(d, 0, {1, 0, 0, 0, 0, 0x81, 0, 0x1B, 4, 0, 0, 0, 0x20, 3, 0, 0});
  put(d, 20, "Lynx disks, Copyright Intelligent Software");
  const auto record = [&](std::size_t n, unsigned kind, unsigned indexed, unsigned size,
                          std::initializer_list<unsigned> blocks) {
    const auto at = 1024 + n * 32;
    put(d, at, {kind, indexed, 0, 0, 0, 0, 0, 0, size & 255, size >> 8});
    put(d, at + 16, Bytes(16, 0xFF));
    std::size_t p = at + 16;
    for (const auto b : blocks) {
      put(d, p, {b, 0, 0, 0});
      p += 4;
    }
  };
  record(3, 0xFF, 0, 1024, {4, 5, 6, 7});
  record(4, 0xFF, 0x80, 256, {8});
  record(6, 0, 1, 1000, {16});
  record(7, 0, 0, 300, {21, 22});
  put(d, 2048, ".                           ");
  put(d, 2048 + 30, {4});
  put(d, 2080,
      "\xC7"
      "AME                        ");
  put(d, 2080 + 30, {6});
  put(d, 2112, "NOTES                       ");
  put(d, 2112 + 30, {7});
  put(d, 16 * 256, {17, 0, 0, 0, 18, 0, 0, 0, 20, 0, 0, 0, 19, 0, 0, 0});
  const auto all = numbers(1024);
  std::copy_n(all.begin(), 512, d.begin() + 17 * 256);
  std::copy_n(all.begin() + 512, 256, d.begin() + 20 * 256);
  std::copy_n(all.begin() + 768, 256, d.begin() + 19 * 256);
  put(d, 21 * 256, Bytes(300, 0x41));
  const auto m = media::open_medium(d, "a.ldf");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "Lynx disk");
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAME");
  CHECK(files.read(list[0]).bytes == Bytes(all.begin(), all.begin() + 1000));
  CHECK(list[1].name == "NOTES");
  CHECK(files.read(list[1]).bytes == Bytes(300, 0x41));
  CHECK(m.format()->id == "ldf");
  // CP/M on the same disk: blocks of 1 KB after two tracks
  Bytes c(200 * 1024, 0xE5);
  put(c, 0, Bytes(64, 0));
  put(c, 20, "Lynx disks, Copyright Intelligent Software");
  constexpr std::size_t kStart = 2 * 10 * 512;
  put(c, kStart, {0});
  put(c, kStart + 1, "NOTES   TXT");
  put(c, kStart + 12, Bytes(20, 0));
  put(c, kStart + 15, {10, 5, 3});
  std::copy_n(all.begin(), 1024, c.begin() + kStart + 5 * 1024);
  put(c, kStart + 3 * 1024, Bytes(256, 0x42));
  const auto cpm = media::open_medium(c, "b.ldf");
  REQUIRE(cpm.volumes.size() == 1);
  REQUIRE(cpm.volumes[0].files);
  CHECK(cpm.volumes[0].files->name() == "CP/M (Lynx)");
  const auto notes = cpm.volumes[0].files->list();
  REQUIRE(notes.size() == 1);
  CHECK(notes[0].name == "NOTES.TXT");
  auto text = Bytes(all.begin(), all.begin() + 1024);
  text.insert(text.end(), 256, 0x42);
  CHECK(cpm.volumes[0].files->read(notes[0]).bytes == text);
}

TEST_CASE("Media: a Tatung Einstein's disk gives its files", "[media]") {
  // 40 tracks of ten sectors numbered from 0; the directory after two of them, blocks of 2 KB with two bytes a number
  constexpr std::size_t kTrack = 10 * 512, kStart = 2 * kTrack;
  Bytes d(40 * kTrack, 0xE5);
  put(d, kStart, {0});
  put(d, kStart + 1, "GAME    COM");
  put(d, kStart + 12, Bytes(20, 0));
  put(d, kStart + 15, {17, 3, 0, 2, 0}); // 17 records: 2,176 bytes, in blocks 3 and 2
  put(d, kStart + 3 * 2048, Bytes(2048, 0x11));
  put(d, kStart + 2 * 2048, Bytes(128, 0x22));
  Bytes dsk(256);
  put(dsk, 0, "MV - CPCEMU Disk-File\r\nDisk-Info\r\n");
  dsk[0x30] = 40;
  dsk[0x31] = 1;
  dsk[0x33] = (256 + kTrack) / 256;
  for (unsigned track = 0; track < 40; ++track) {
    Bytes head(256);
    put(head, 0, "Track-Info\r\n");
    put(head, 0x10, {track, 0, 0, 0, 2, 10, 0x4E, 0xE5});
    for (unsigned n = 0; n < 10; ++n) {
      put(head, 0x18 + n * 8, {track, 0, n, 2});
    }
    dsk.insert(dsk.end(), head.begin(), head.end());
    const auto from = d.begin() + static_cast<std::ptrdiff_t>(track * kTrack);
    dsk.insert(dsk.end(), from, from + kTrack);
  }
  const auto m = media::open_medium(dsk, "a.dsk");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  CHECK(m.volumes[0].files->name() == "Xtal DOS (Tatung Einstein)");
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "GAME.COM");
  Bytes game(2048, 0x11);
  game.insert(game.end(), 128, 0x22);
  CHECK(m.volumes[0].files->read(list[0]).bytes == game);
}

// A JV3 image of double-density tracks of 18 sectors, listed in the order that the disk has them.
Bytes jv3(const Bytes& sectors, unsigned first) {
  Bytes image(8704, 0xFF), data;
  const auto count = sectors.size() / 256;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t track = i / 18, number = i % 18 * 7 % 18;
    put(image, i * 3, {static_cast<unsigned>(track), static_cast<unsigned>(number) + first, 0x80});
    const auto from = sectors.begin() + static_cast<std::ptrdiff_t>((track * 18 + number) * 256);
    data.insert(data.end(), from, from + 256);
  }
  image.insert(image.end(), data.begin(), data.end());
  return image;
}

TEST_CASE("Media: a TRSDOS 1.3 disk, and a NEWDOS/80 one, from a JV3 image", "[media]") {
  const auto all = numbers(5 * 256 + 20);
  Bytes d(40 * 18 * 256, 0);
  const auto file = [&](std::size_t sector) {
    std::ranges::copy(all, d.begin() + static_cast<std::ptrdiff_t>(sector * 256));
  };
  SECTION("TRSDOS 1.3: the sectors are numbered from 1, a file's length counts its full ones") {
    constexpr std::size_t kDirectory = 17 * 18 * 256;
    put(d, 0, {0xFE, 17});
    put(d, kDirectory + 0xD0, "VITRINE 12/23/83");
    const auto at = kDirectory + 3 * 256 + 48;
    put(d, at, {0x10, 12, 83, 20, 0});
    put(d, at + 5, "PROGRAM CMD");
    put(d, at + 20, {5, 0, 3, 0x42, 0xFF, 0xFF}); // cylinder 3 from granule 2: two of three sectors
    file(3 * 18 + 6);
    const auto m = media::open_medium(jv3(d, 1), "a.dsk");
    REQUIRE(m.volumes.size() == 1);
    REQUIRE(m.volumes[0].files);
    CHECK(m.layout->sectors == 18);
    CHECK(m.layout->first_sector == 1);
    CHECK(m.layout->odd_sectors == 0);
    CHECK(m.volumes[0].files->name() == "TRSDOS 1.3");
    const auto list = m.volumes[0].files->list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "PROGRAM/CMD");
    CHECK(list[0].date == "1983-12");
    CHECK(m.volumes[0].files->read(list[0]).bytes == all);
  }
  SECTION("NEWDOS/80: the directory counts in tens of sectors") {
    constexpr std::size_t kDirectory = 17 * 10 * 256;
    put(d, 0, {0, 0xFE, 17});
    put(d, kDirectory + 2 * 256, {0x5E, 0, 0, 0, 0});
    put(d, kDirectory + 2 * 256 + 5, "BOOT    SYS");
    put(d, kDirectory + 2 * 256 + 20, {5, 0, 0, 0, 0xFF, 0xFF});
    const auto at = kDirectory + 4 * 256;
    put(d, at, {0x10, 0, 0, 20, 0});
    put(d, at + 5, "PROGRAM CMD");
    put(d, at + 20, {6, 0, 30, 0x21, 0xFF, 0xFF}); // unit 30 from granule 1: two of five sectors
    file(305);
    const auto m = media::open_medium(jv3(d, 0), "a.dsk");
    REQUIRE(m.volumes.size() == 1);
    REQUIRE(m.volumes[0].files);
    const auto list = m.volumes[0].files->list();
    REQUIRE(list.size() == 2);
    CHECK(m.volumes[0].files->read(list[1]).bytes == all);
  }
}

TEST_CASE("Media: a Watford DFS disc lists the files of both its catalogues", "[media]") {
  Bytes d(400 * 256, 0);
  put(d, 0, "WATFORD ");
  put(d, 8, "FIRST  $");
  put(d, 256 + 5, {8, 1, 0x90}); // one file; 400 sectors
  put(d, 256 + 8, {0, 0x19, 0, 0x19, 5, 0, 0, 4});
  put(d, 512, {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA});
  put(d, 520, "SECOND $");
  put(d, 768 + 5, {8, 1, 0x90});
  put(d, 768 + 8, {0, 0x19, 0, 0x19, 6, 0, 0, 5});
  put(d, 4 * 256, "one..");
  put(d, 5 * 256, "two...");
  const auto m = media::open_medium(d, "a.ssd");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.free_bytes() == (400 - 6) * 256);
  CHECK_FALSE(files.can_change());
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[1].name == "SECOND");
  CHECK(files.read(list[1]).bytes == Bytes{'t', 'w', 'o', '.', '.', '.'});
}

TEST_CASE("Media: a Didaktik disk follows its files' chains", "[media]") {
  Bytes d(80 * 2 * 10 * 512, 0);
  put(d, 0xB0, {0x81, 0x14, 80, 10});
  std::fill(d.begin() + 6 * 512, d.begin() + 14 * 512, std::uint8_t{0xE5});
  const auto link = [&](std::size_t n, unsigned to) {
    const auto at = 512 + n / 341 * 512 + n % 341 / 2 * 3;
    if (n % 341 % 2 == 0) {
      d[at] = static_cast<std::uint8_t>(to);
      d[at + 1] = static_cast<std::uint8_t>((d[at + 1] & 15) | to >> 8 << 4);
    } else {
      d[at + 2] = static_cast<std::uint8_t>(to);
      d[at + 1] = static_cast<std::uint8_t>((d[at + 1] & 0xF0) | to >> 8);
    }
  };
  for (std::size_t n = 0; n < 14; ++n) {
    link(n, 0xDDD);
  }
  // 1,100 bytes in sectors 340, 341 and 20: over the edge of the table's first sector
  link(340, 341);
  link(341, 20);
  link(20, 0xE00 + 1100 - 1024);
  const auto data = numbers(1100);
  put(d, 340 * 512, Bytes(data.begin(), data.begin() + 512));
  put(d, 341 * 512, Bytes(data.begin() + 512, data.begin() + 1024));
  put(d, 20 * 512, Bytes(data.begin() + 1024, data.end()));
  put(d, 6 * 512, "Bpicture\0\0"); // (the literal ends at its first zero; the rest are put below)
  put(d, 6 * 512 + 8, {0, 0, 0, 1100 & 0xFF, 1100 >> 8, 0, 0x40, 0, 0, 340 & 0xFF, 340 >> 8, 0, 0x8E, 0});
  const auto m = media::open_medium(d, "a.d80");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "MDOS (Didaktik)");
  CHECK(files.free_bytes() == (1600 - 14 - 3) * 512);
  auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "picture");
  CHECK(list[0].kind == "CODE 16384,1100");
  CHECK(files.read(list[0]).whole());
  CHECK(files.read(list[0]).bytes == data);
  link(341, 340); // it loops
  const auto broken = media::open_medium(d, "a.d80");
  REQUIRE(broken.volumes[0].files);
  CHECK_FALSE(broken.volumes[0].files->read(list[0]).whole());
}

TEST_CASE("Media: a DragonDOS file in five pieces goes on in a second entry", "[media]") {
  Bytes d(40 * 18 * 256, 0);
  const std::size_t directory = 20 * 18 * 256;
  put(d, directory, {0xFF}); // sectors 0 to 7 are free
  put(d, directory + 0xFC, {40, 18, 0xFF - 40, 0xFF - 18});
  for (std::size_t n = 0; n < 160; ++n) {
    d[directory + 512 + n / 10 * 256 + n % 10 * 25] = 0x89;
  }
  const auto entry = [&](std::size_t n) { return directory + 512 + n * 25; };
  put(d, entry(0), {0x20, 'P', 'A', 'R', 'T', 'S', 0, 0, 0, 'B', 'I', 'N', 0, 40, 1, 0, 50, 1, 1, 0, 1, 1, 10, 2, 1});
  put(d, entry(1), Bytes(25)); // seven runs from its second byte
  put(d, entry(1), {0x01, 0, 60, 1});
  put(d, entry(1) + 24, {100});
  const auto data = numbers(5 * 256 + 100);
  const std::vector<std::size_t> sectors = {40, 50, 256, 266, 267, 60};
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    const auto from = data.begin() + static_cast<std::ptrdiff_t>(i * 256);
    put(d, sectors[i] * 256, Bytes(from, from + (i == 5 ? 100 : 256)));
  }
  const auto check = [&](const Bytes& image, const char* name) {
    const auto m = media::open_medium(image, name);
    REQUIRE(m.volumes.size() == 1);
    REQUIRE(m.volumes[0].files);
    const auto& files = *m.volumes[0].files;
    CHECK(files.name() == "Dragon DOS");
    CHECK(files.free_bytes() == 8 * 256);
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "PARTS.BIN");
    CHECK(list[0].size == data.size());
    CHECK(files.read(list[0]).whole());
    CHECK(files.read(list[0]).bytes == data);
  };
  check(d, "a.dsk");
  Bytes jvc = {18, 1}; // a JVC's own bytes before the sectors
  jvc.insert(jvc.end(), d.begin(), d.end());
  check(jvc, "a.dsk");
  put(d, entry(1), {0x21}); // the second leads back to the first
  put(d, entry(1) + 24, {0});
  const auto broken = media::open_medium(d, "a.dsk");
  CHECK((broken.volumes.empty() || !broken.volumes[0].files || broken.volumes[0].files->name() != "Dragon DOS"));
}

TEST_CASE("Media: a SpartaDOS disk has folders, dates and files with gaps", "[media]") {
  Bytes d(16 + 720 * 128, 0);
  put(d, 0, {0x96, 0x02, 0x80, 0x16, 0x80, 0});
  const auto sector = [](std::size_t n) { return 16 + (n - 1) * 128; };
  put(d, sector(1), {0, 3, 0, 0x30, 0xE0, 7, 0x4C, 0x80, 0x30, 5, 0, 0xD0, 2, 0xF4, 1, 1, 0, 4, 0});
  put(d, sector(1) + 22, "WORK    ");
  put(d, sector(1) + 30, {40, 128, 0x20});
  // the main folder: map 5, entries in 6
  put(d, sector(5) + 4, {6, 0});
  put(d, sector(6), {0x28, 0, 0, 23 * 4, 0, 0});
  put(d, sector(6) + 6, "MAIN       ");
  put(d, sector(6) + 23, {0x09, 7, 0, 300 & 0xFF, 300 >> 8, 0});
  put(d, sector(6) + 29, "GAPS    DAT");
  put(d, sector(6) + 40, {23, 12, 87, 1, 2, 3});
  put(d, sector(6) + 46, {0x10, 7, 0, 1, 0, 0}); // erased
  put(d, sector(6) + 52, "GONE       ");
  put(d, sector(6) + 69, {0x28, 10, 0, 0, 0, 0});
  put(d, sector(6) + 75, "SUB        ");
  // the file: 128 bytes, a gap of 128 and 44 more
  put(d, sector(7) + 4, {8, 0, 0, 0, 9, 0});
  put(d, sector(8), numbers(128));
  put(d, sector(9), numbers(44));
  // the folder in it, with one empty file
  put(d, sector(10) + 4, {11, 0});
  put(d, sector(11), {0x28, 5, 0, 46, 0, 0});
  put(d, sector(11) + 6, "SUB        ");
  put(d, sector(11) + 23, {0x08, 12, 0, 0, 0, 0});
  put(d, sector(11) + 29, "EMPTY      ");
  const auto m = media::open_medium(d, "a.atr");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "SpartaDOS");
  CHECK(files.label() == "WORK");
  CHECK(files.free_bytes() == 500 * 128);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAPS.DAT");
  CHECK(list[0].attributes == "protected");
  CHECK(list[0].date == "1987-12-23 01:02:03");
  auto want = numbers(128);
  want.resize(256);
  const auto rest = numbers(44);
  want.insert(want.end(), rest.begin(), rest.end());
  CHECK(files.read(list[0]).whole());
  CHECK(files.read(list[0]).bytes == want);
  CHECK(list[1].folder);
  const auto inside = files.list(&list[1]);
  REQUIRE(inside.size() == 1);
  CHECK(inside[0].name == "EMPTY");
  CHECK(files.read(inside[0]).whole());
}

TEST_CASE("Media: a VZ DOS disk gives files through their chains and reports damage", "[media]") {
  constexpr std::size_t kTrack = 16 * 128, kSector = 128;
  Bytes d(40 * kTrack, 0);
  put(d, 0, {'T', ':'});
  put(d, 2, "HELLO   ");
  put(d, 10, {2, 3, 0x00, 0x00, 0x2C, 0x01}); // track 2 sector 3, 0x0000 to 0x012C
  put(d, 16, {'B', ':'});
  put(d, 18, "CODE    ");
  put(d, 26, {5, 4, 0x00, 0x10, 0xFC, 0x10}); // track 5 sector 4, 0x1000 to 0x10FC

  const auto sector = [&](std::size_t track, std::size_t number) { return track * kTrack + number * kSector; };
  put(d, sector(2, 3), Bytes(126, 0x11));
  put(d, sector(2, 3) + 126, {2, 7});
  put(d, sector(2, 7), Bytes(126, 0x22));
  put(d, sector(2, 7) + 126, {3, 2});
  put(d, sector(3, 2), Bytes(48, 0x33));
  put(d, sector(3, 2) + 126, {0, 0});
  put(d, sector(5, 4), Bytes(126, 0x44));
  put(d, sector(5, 4) + 126, {5, 8});
  put(d, sector(5, 8), Bytes(126, 0x55));
  put(d, sector(5, 8) + 126, {0, 0});

  for (const std::size_t n : {19, 27, 34, 68, 69}) {
    d[15 * kSector + n / 8] |= static_cast<std::uint8_t>(1u << (n % 8));
  }

  const auto source = std::make_shared<media::MemorySource>(d);
  const auto files = media::open_vz_dos(source);
  REQUIRE(files);
  CHECK(files->name() == "VZ DOS");
  CHECK(files->free_bytes() == 619 * kSector); // five sectors in use
  const auto list = files->list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "HELLO");
  CHECK(list[0].kind == "BASIC");
  CHECK(list[0].size == 300);
  const auto hello = files->read(list[0]);
  Bytes want(126, 0x11);
  want.insert(want.end(), 126, 0x22);
  want.insert(want.end(), 48, 0x33);
  CHECK(hello.whole());
  CHECK(hello.bytes == want);

  put(d, sector(2, 7) + 126, {2, 3}); // a loop
  const auto looped = media::open_vz_dos(std::make_shared<media::MemorySource>(d));
  REQUIRE(looped);
  const auto loop_list = looped->list();
  REQUIRE(loop_list.size() == 2);
  const auto loop = looped->read(loop_list[0]);
  CHECK_FALSE(loop.whole());
  CHECK(loop.problem == "the chain of blocks loops");

  put(d, sector(2, 7) + 126, {40, 0}); // a link beyond the disk
  const auto outside = media::open_vz_dos(std::make_shared<media::MemorySource>(d));
  REQUIRE(outside);
  const auto outside_read = outside->read(outside->list()[0]);
  CHECK_FALSE(outside_read.whole());
  CHECK(outside_read.problem == "its chain leaves the disk");
}

TEST_CASE("Media: a PCOS disk gives its files, whose numbers leave the directory's track out", "[media]") {
  constexpr std::size_t kSector = 256;
  const auto body = numbers(3 * kSector + 10);
  Bytes d(35 * 2 * 16 * kSector);
  put(d, 0x200 * kSector, "WORK");
  put(d, 0x202 * kSector, {0xFF, 'o', 'l', 'd'}); // deleted
  put(d, 0x202 * kSector + 18, "prog.bas");
  put(d, 0x202 * kSector + 18 + 14, {0, 0, 0x01, 0xFE});
  // the file's first sector, then two of its own there and two after the directory
  put(d, 0x1FE * kSector, {0, 0, 0x03, 0x0A, 0, 2});
  put(d, 0x1FE * kSector + 0x18, {0, 0, 0x01, 0xFF, 0, 1, 0, 0, 0x02, 0x00, 0, 3});
  put(d, 0x1FF * kSector, Bytes(body.begin(), body.begin() + kSector));
  put(d, 0x210 * kSector, Bytes(body.begin() + kSector, body.end()));
  const auto check = [&](const Bytes& image, const char* name) {
    INFO(name);
    const auto m = media::open_medium(image, name);
    REQUIRE(m.volumes.size() == 1);
    REQUIRE(m.volumes[0].files);
    const auto& files = *m.volumes[0].files;
    CHECK(files.name() == "PCOS (Olivetti M20)");
    CHECK(files.label() == "WORK");
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "prog.bas");
    CHECK(list[0].size == body.size());
    CHECK(files.read(list[0]).whole());
    CHECK(files.read(list[0]).bytes == body);
  };
  check(d, "a.img");
}

} // namespace vitrine
