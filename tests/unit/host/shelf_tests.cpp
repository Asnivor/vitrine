// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/shelf/game_shelf.h"
#include "host/shelf/recognise.h"
#include "host/shelf/start_game.h"
#include "host/state/codec.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>
#include <random>
#include <string>
#include <vector>

namespace vitrine::host {
namespace {

std::vector<std::uint8_t> bytes(std::string_view text, std::size_t size = 0) {
  std::vector<std::uint8_t> out(text.begin(), text.end());
  out.resize(std::max(size, out.size()));
  return out;
}

std::string first(const std::filesystem::path& path, const std::vector<std::uint8_t>& data) {
  const auto r = recognise(path, path.filename().string(), data, data.size());
  return r.known() ? r.machines.front().core + (r.sure ? "" : "?") : "";
}

void write(const std::filesystem::path& path, std::span<const std::byte> data) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary)
      .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

} // namespace

TEST_CASE("PlayStation shelf uses the licence before the filename", "[shelf][psx]") {
  std::vector<std::uint8_t> image(17 * 2048);
  const std::string volume = "CD001  PLAYSTATION";
  std::copy(volume.begin(), volume.end(), image.begin() + 16 * 2048 + 1);
  const std::string licence = "Sony Computer Entertainment Euro pe";
  std::copy(licence.begin(), licence.end(), image.begin() + 4 * 2048);
  const auto european = recognise("g/a.iso", "Game (USA).iso", image, image.size());
  REQUIRE(european.known());
  CHECK(european.machines.front().core == "psx");
  CHECK(european.machines.front().preset == "scph5502");
  // no licence text at all: homebrew, which a plain console refuses
  std::fill_n(image.begin() + 4 * 2048, licence.size(), std::uint8_t{0});
  const auto homebrew = recognise("g/a.iso", "Demo.iso", image, image.size());
  REQUIRE(homebrew.known());
  CHECK(homebrew.machines.front().preset == "modchip");
  const auto japanese = recognise("PSX/game.chd", "Game (Japan).chd", {}, 0);
  REQUIRE(japanese.known());
  CHECK(japanese.machines.front().preset == "scph5500");
}

TEST_CASE("What the shelf's own tables don't know, the media tool's formats tell", "[shelf]") {
  // an Exidy Sorcerer's tape: a leader, a 1, the header "GALX", its check
  std::vector<std::uint8_t> tape(100);
  const std::vector<std::uint8_t> header{'G', 'A', 'L', 'X', ' ', 0x55, 'F', 1, 0x1F, 0, 1, 0, 1, 0, 0, 0};
  tape.push_back(1);
  tape.insert(tape.end(), header.begin(), header.end());
  tape.push_back(0xE7);
  tape.resize(400);
  CHECK(first("roms/Galaxians (19xx)(-).tape", tape) == "sorcerer");
  CHECK(may_be_game("Galaxians (19xx)(-).tape"));
  CHECK(first("a.p81", bytes("", 100)) == "zx81");
  CHECK(first("a.moof", bytes("", 100)) == "mac");
  // names that say nothing
  CHECK(first("a.raw", bytes("", 100)).empty());
  CHECK(first("notes.txt", bytes("Remember the milk")).empty());
  CHECK_FALSE(may_be_game("notes.txt"));
  CHECK_FALSE(may_be_game("setup.exe"));
}

TEST_CASE("A game's machine is told by its contents, its extension and its folder", "[shelf]") {
  CHECK(first("g/Elite.tzx", bytes("ZXTape!\x1A")) == "zxspectrum");
  CHECK(first("g/Elite.cdt", bytes("ZXTape!\x1A")) == "amstradcpc");
  CHECK(first("g/x.adf", bytes("DOS")) == "amiga");
  CHECK(first("g/kickstart.adf", bytes("KICKSUP0")) == "amiga"); // the A3000's SuperKickstart disk
  CHECK(recognise("g/k.adf", "k.adf", bytes("KICKSUP0"), 901120).machines.front().preset == "a3000-superkickstart");
  // an Apple II's hard disk, and one with GS/OS
  auto volume = bytes("", 4096);
  volume[0x404] = 0xF6;
  constexpr std::uint64_t kHardDisk = 32'000'000;
  CHECK(recognise("g/x.hdv", "x.hdv", volume, kHardDisk).machines.front().core == "apple2");
  CHECK(recognise("g/x.hdv", "x.hdv", volume, kHardDisk).machines.front().preset == "enhanced iie");
  std::ranges::copy(std::string_view("\xD6SYSTEM"), volume.begin() + 0x404 + 39);
  CHECK(recognise("g/x.hdv", "x.hdv", volume, kHardDisk).machines.front().core == "apple2gs");
  CHECK(first("g/x.st", bytes("")) == "atarist");
  CHECK(first("g/x.msa", bytes("\x0E\x0F")) == "atarist");
  // the TT's and the Falcon's disks are an ST's by all but the name or the folder
  CHECK(first("g/x (1994)(-)(Falcon030).st", bytes("")) == "falcon030");
  CHECK(first("Atari Falcon/x.st", bytes("")) == "falcon030");
  CHECK(first("Atari Falcon/x.msa", bytes("\x0E\x0F")) == "falcon030");
  auto program = bytes("\x60\x1A", 128);
  program[5] = 100;
  CHECK(first("g/x.prg", program) == "atarist");
  CHECK(first("Atari Falcon030/x.prg", program) == "falcon030");
  CHECK(first("g/x (1994)(-)(Falcon030).prg", program) == "falcon030");
  CHECK(first("g/x.tos", program) == "atarist");
  CHECK(first("Commodore C64/x.prg", program) == "atarist");
  program[5] = 101; // longer than the file: a Commodore's, loaded at 1A60h
  CHECK(first("g/x.prg", program) == "c64?");
  CHECK(first("Commodore C64/x.prg", program) == "c64");
  CHECK(first("Commodore VIC-20/x.prg", program) == "vic20");
  program[5] = 100;
  program[9] = 1; // the same with its data's length
  CHECK(first("Commodore C64/x.prg", program) == "c64");
  CHECK(first("Commodore C64/x.prg", bytes("\x01\x08\x0B\x08")) == "c64"); // a BASIC program
  CHECK(first("Commodore C16/x.prg", bytes("\x01\x10\x0B\x10")) == "c16");
  CHECK(first("Atari TT030/x.st", bytes("")) == "atari030");
  CHECK(first("Atari ST/x (1991)(-)(TT).st", bytes("")) == "atari030");
  CHECK(first("Atari ST/x.st", bytes("")) == "atarist");
  CHECK(first("g/x.txt", bytes("")).empty());
  CHECK(first("g/x.imd", bytes("IMD 1.18: BOOT and then DIAG")) == "trs80m2");
  CHECK(first("g/x.phc", bytes("")) == "phc25");
  const std::string basic_tape = std::string(10, '\xD3') + "GAME  12345678"; // NEC's and Canon's have the same mark
  CHECK(first("g/x.cas", bytes(basic_tape)) == "pc88?");
  CHECK(first("Canon X-07/x.cas", bytes(basic_tape)) == "x07");
  CHECK(first("g/x.1dd", bytes("")) == "smc777");
  CHECK(first("Bandai RX-78/x.bin", bytes("\x01")) == "rx78");
  CHECK(first("Casio FP-1100/x.d88", bytes("DISK")) == "fp1100");
  CHECK(first("Mitsubishi Multi 8/x.cmt", bytes(":")) == "multi8");
  // one extension, several machines
  std::vector<std::uint8_t> tap = bytes("C64-TAPE-RAW", 20);
  CHECK(first("g/x.tap", tap) == "c64");
  tap[13] = 1;
  CHECK(first("g/x.tap", tap) == "vic20");
  CHECK(first("g/x.tap", bytes("\x13")) == "zxspectrum?");
  CHECK(first("Sinclair ZX Spectrum/Games/x.tap", bytes("\x13")) == "zxspectrum");
  CHECK(first("Tangerine Oric/x.tap", bytes("\x16\x16\x16\x24")) == "oric");
  {
    using Bytes = std::vector<std::uint8_t>;
    const auto oric = [](const char* folder, const Bytes& d) {
      const auto found = host::recognise(folder, "x.dsk", d, d.size());
      REQUIRE_FALSE(found.machines.empty());
      return found.machines[0].core + "/" + found.machines[0].preset;
    };
    const Bytes plain = bytes("MFM_DISK\x02");
    Bytes telemon = plain; // (its first sector says it)
    telemon.insert(telemon.end(), {0xA1, 0xFB, 0x00, 0x11, 0x2C, 0x00, 0xD4});
    CHECK(oric("Tangerine Oric Telestrat/x.dsk", plain) == "oric/telestrat");
    CHECK(oric("Tangerine Oric/x.dsk", telemon) == "oric/telestrat");
    CHECK(oric("Tangerine Oric/x.dsk", plain) == "oric/");
  }
  CHECK(first("g/x.sna", std::vector<std::uint8_t>(49179)) == "zxspectrum");
  CHECK(first("g/x.sna", bytes("MV - SNA", 0x10100)) == "amstradcpc");
  // a PC's disk by its boot sector; an MSX's is laid out alike
  auto boot = bytes("\xEB\x34\x90PCDOS3.3", 368640);
  boot[12] = 2;
  boot[21] = 0xFD;
  CHECK(first("g/x.img", boot) == "ibmpc");
  CHECK(first("g/x.dsk", boot) == "ibmpc");
  // and its model by the drive that reads it
  const auto model = [&](std::size_t size) {
    boot.resize(size);
    return recognise("g/x.img", "x.img", boot, size).machines.front().preset;
  };
  CHECK(model(737280) == "at486");
  CHECK(model(1228800) == "at286");
  CHECK(model(1474560) == "at486");
  CHECK(model(368640).empty());
  // or by its folder, where such a drive is not the wrong one
  const auto in_folder = [&](const std::filesystem::path& path, std::size_t size) {
    boot.resize(size);
    return recognise(path, path.filename().string(), boot, size).machines.front().preset;
  };
  CHECK(in_folder("Olivetti M24/x.img", 1228800) == "at286");
  CHECK(in_folder("Tandy 1000/x.img", 737280) == "1000tl");
  CHECK(in_folder("Tandy 1000/x.img", 368640) == "1000sx");
  CHECK(in_folder("Amstrad PC1640/x.img", 368640) == "pc1640");
  CHECK(in_folder("Olivetti M24/x.img", 368640) == "m24");
  auto flux = bytes("HXCMFM", 1024);
  flux[7] = 84;
  flux[12] = 0xF9;
  CHECK(recognise("IBM PC/x.mfm", "x.mfm", flux, flux.size()).machines.front().preset == "at486");
  flux[7] = 42;
  CHECK(recognise("IBM PC/x.mfm", "x.mfm", flux, flux.size()).machines.front().preset.empty());
  boot[1] = 0xFE;
  CHECK(first("g/x.dsk", boot) == "msx"); // the jump to itself
  CHECK(first("MSX/x.dsk", boot) == "msx");
  // disks and tapes that say what they are
  CHECK(first("g/x.dsk", bytes("MFM_DISK")) == "oric");
  CHECK(first("g/x.dsk", bytes("BLORP!    12\x09"
                               "DSK (")) == "ti99");
  CHECK(first("g/x.tap", bytes("\x02\x75\xCD\x72\x1C\x44\x51\x26")) == "enterprise");
  // a VIC-20's memory, by where its programs go
  const auto vic = [](const std::string& name, unsigned start, std::size_t length) {
    std::vector<std::uint8_t> program(length + 2);
    program[0] = static_cast<std::uint8_t>(start);
    program[1] = static_cast<std::uint8_t>(start >> 8);
    return recognise("VIC-20/" + name, name, program, program.size()).machines.front().preset;
  };
  CHECK(vic("x.prg", 0x1001, 3000).empty());
  CHECK(vic("x.prg", 0x0401, 3000) == "vic-3k");
  CHECK(vic("x.prg", 0x1201, 3000) == "vic-8k");
  CHECK(vic("x.prg", 0x1001, 8000) == "vic-8k");
  CHECK(vic("x.prg", 0x1201, 12000) == "vic-35k");
  CHECK(vic("x [16k].prg", 0x1201, 3000) == "vic-35k");
  CHECK(vic("x.prg", 0xA000, 8192).empty()); // a cartridge
  // a Japanese game's kana are a Japanese machine's
  const auto msx = [](const std::filesystem::path& path) {
    const std::vector<std::uint8_t> cartridge{'A', 'B', 0x10, 0x40};
    return recognise(path, path.filename().string(), cartridge, 32768).machines.front().preset;
  };
  CHECK(msx("MSX/Game (1986)(Enix)(JP).rom") == "japan");
  CHECK(msx("MSX2/Game (1986)(Enix)(JP).rom") == "hbf1xd");
  CHECK(msx("MSX2/Game (1986)(Enix).rom") == "nms8245");
  CHECK(first("IBM PC/x.img", bytes("")) == "ibmpc");
  // MS-DOS machines that aren't PCs: by their images' header or size, or by the folder
  CHECK(first("g/x.dsk", bytes("ACT Apricot disk image\x1A\x04")) == "apricot");
  auto apridisk = bytes("ACT Apricot disk image\x1A\x04", 4096);
  const std::vector<std::uint8_t> record = {0x01, 0x00, 0x1D, 0xE3, 0x90, 0x9E, 18, 0};
  std::ranges::copy(record, apridisk.begin() + 128);
  CHECK(recognise("g/x.dsk", "x.dsk", apridisk, apridisk.size()).machines.front().preset.empty());
  apridisk[128 + 18 + 11] = 2; // the label: for the later models
  CHECK(recognise("g/x.dsk", "x.dsk", apridisk, apridisk.size()).machines.front().preset == "portable");
  auto victor = bytes("", 626688);
  victor[27] = 2;
  CHECK(first("g/x.img", victor) == "victor9000");
  CHECK(first("Zenith Z-100/x.imd", bytes("IMD 1.18")) == "z100");
  CHECK(first("LSI Octopus/x.imd", bytes("IMD 1.18")) == "octopus");
  // machines that run MS-DOS without being a PC: by their maker's mark, or by the folder
  boot[1] = 0x34;
  CHECK(first("Mindset/x.img", boot) == "mindset");
  CHECK(first("RM Nimbus/x.img", boot) == "nimbus");
  std::ranges::copy(std::string_view("RML$"), boot.begin() + 3);
  CHECK(first("g/x.img", boot) == "nimbus");
  auto flp = bytes("PCM", 13);
  flp.insert(flp.end(), boot.begin(), boot.end());
  CHECK(first("g/x.flp", flp) == "nimbus");
  std::ranges::copy(std::string_view("R7TA8F$"), boot.begin() + 2);
  CHECK(first("g/x.img", boot) == "compis");
  std::ranges::copy(std::string_view("\x90\0YES     ", 10), boot.begin() + 2);
  CHECK(first("g/x.img", boot) == "yes");
  std::ranges::copy(std::string_view("\x34\x90PCDOS"), boot.begin() + 1);
  // the nearest folder that names a machine; not a word inside another
  CHECK(first("Amstrad CPC/Commodore C64/x.d64", bytes("")) == "c64");
  CHECK(first("Commodore C65/Demos/x.d81", bytes("")) == "c65");
  CHECK(first("g/x.d81", bytes("")) == "c64?"); // no folder names it: the C64 first, as before the C65
  CHECK(first("g/x.prg", bytes("")) == "c64?");
  CHECK(first("ABCPC/x.dsk", bytes("")) == "amstradcpc?");
  // a folder doesn't overrule what is in the file
  CHECK(first("Commodore Amiga/x.sna", bytes("MV - SNA", 0x10100)) == "amstradcpc");
  // a DSK by its sector numbers
  auto dsk = bytes("EXTENDED CPC DSK File\r\nDisk-Info\r\n", 0x300);
  std::ranges::copy(bytes("Track-Info\r\n"), dsk.begin() + 0x100);
  dsk[0x115] = 2;
  dsk[0x11A] = 0xC2;
  dsk[0x122] = 0xC1;
  CHECK(first("g/x.dsk", dsk) == "amstradcpc");
  CHECK(first("g/x (1988)(Erbe)(+3)(ES).dsk", dsk) == "zxspectrum?");
  dsk[0x11A] = 1;
  dsk[0x122] = 2;
  CHECK(first("g/x.dsk", dsk) == "zxspectrum?");
  CHECK(first("Amstrad CPC/x.dsk", dsk) == "amstradcpc");
  // a PC-98's disk, and a TR-DOS one of the same extension
  auto fdi = bytes("", 4096);
  fdi[4] = 0x90;
  fdi[9] = 0x10;
  fdi[17] = 0x04;
  fdi[20] = 8;
  fdi[24] = 2;
  fdi[28] = 77;
  CHECK(first("g/x.fdi", fdi) == "pc98");
  CHECK(first("NEC/PC-88VA/x.fdi", fdi) == "pc88va");
  CHECK(first("NEC/PC-88VA/x.d88", bytes("")) == "pc88va");
  CHECK(first("g/x.fdi", bytes("FDI")) == "zxspectrum");
  CHECK(first("g/x.nfd", bytes("T98FDDIMAGE.R0")) == "pc98");
  // and its hard disks, whose sectors tell the model
  auto hdi = bytes("", 4096);
  hdi[0x11] = 2;
  CHECK(recognise("g/x.hdi", "x.hdi", hdi, hdi.size()).machines.front().preset == "us");
  hdi[0x11] = 1;
  CHECK(recognise("g/x.hdi", "x.hdi", hdi, hdi.size()).machines.front().preset == "fs");
}

TEST_CASE("The shelf knows the smaller machines, by their folders and their files", "[shelf]") {
  CHECK(first("g/x.d77", bytes("")) == "fm7?");
  CHECK(first("g/x.kdi", bytes("")) == "korvet");
  CHECK(first("g/x.aim", bytes("")) == "agat");
  const auto agat = recognise("g/x[a9].dsk", "x[a9].dsk", bytes(""), 860164);
  CHECK(agat.machines.front().core == "agat");
  CHECK(agat.machines.front().preset == "agat9");
  CHECK(first("USSR/Agat-7/x.dsk", bytes("")) == "agat");
  const auto preset = [&](const char* path, const char* name, std::uint64_t size) {
    return recognise(path, name, bytes(""), size).machines.front().preset;
  };
  CHECK(preset("g/x.aim", "x.aim", 2'068'480) == "agat9");
  CHECK(preset("g/x.nib", "x.nib", 947'520) == "agat9");
  CHECK(preset("g/x[a7].dsk", "x[a7].dsk", 860'160) == "agat7");
  CHECK(preset("USSR/Agat-7/x.dsk", "x.dsk", 860'160) == "agat7");
  CHECK(preset("USSR/Agat-9/x.dsk", "x.dsk", 143'360) == "agat9");
  CHECK(first("USSR/UKNC/x.dsk", bytes("")) == "uknc");
  auto rt11 = bytes("\xA0", 819200); // NOP and a branch, at the start of a boot block
  rt11[2] = 0x0D;
  rt11[3] = 0x01;
  CHECK(first("g/x.dsk", rt11) == "uknc");
  rt11[0x8E] = 0x60; // the DVK's controller's address
  rt11[0x8F] = 0xF4;
  CHECK(first("g/x.dsk", rt11) == "dvk");
  CHECK(first("USSR/DVK-3/x.dsk", bytes("")) == "dvk");
  auto rx01 = bytes("", 256256); // the DVK-2's boot block is on the second track
  rx01[26 * 128] = 0xA0;
  rx01[26 * 128 + 2] = 0x0B;
  rx01[26 * 128 + 3] = 0x01;
  const auto dx = recognise("g/y.dsk", "y.dsk", rx01, rx01.size());
  REQUIRE_FALSE(dx.machines.empty());
  CHECK(dx.machines.front().core == "dvk");
  CHECK(dx.machines.front().preset == "dvk-2");
  CHECK(first("USSR/Korvet/x.cas", bytes("")) == "korvet");
  CHECK(first("USSR/PK8000/x.cas", bytes("")) == "pk8000");
  const std::string mark = "\x1F\xA6\xDE\xBA\xCC\x13\x7D\x74";
  const std::string listing = mark + std::string(10, '\xD3') + "GAME  " + mark;
  CHECK(first("g/x.cas", bytes(listing + "\x18\x40\x01")) == "pk8000"); // BASIC's program from &4001
  CHECK(first("g/x.cas", bytes(listing + "\x18\x80\x01")) == "msx");    // and from &8001
  CHECK(first("g/x.cas", bytes(listing + "\xDA\x7D\x01")) == "msx");    // no line is as long as that
  CHECK(first("USSR/PK8000/x.fdd", bytes("")) == "pk8000");
  CHECK(first("Peters Plus/Sprinter/x.img", bytes("")) == "sprinter");
  CHECK(first("g/x.exe", bytes(std::string("EXE\0\0\2\0\0", 8) + std::string(0x300, 'x'))) == "sprinter");
  CHECK(first("g/x.81", bytes("")) == "zx81");
  CHECK(first("g/x.cas", bytes("SORDM5")) == "m5");
  CHECK(first("g/x.cas", bytes(std::string(16, 'U') + "\x7F\xD3")) == "svi");
  // a TRS-80's disk that begins in double density isn't the Model I's
  const auto trs80 = [&](std::string_view name, std::vector<std::uint8_t> data) {
    data.resize(4096);
    return recognise("Tandy TRS-80/" + std::string(name), name, data, data.size()).machines.front().preset;
  };
  CHECK(trs80("x.dmk", {0, 40, 0x00, 0x19, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80, 0x80}) == "model4");
  CHECK(trs80("x.dmk", {0, 40, 0x00, 0x0D, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80, 0x00}).empty());
  CHECK(trs80("x.dsk", {0, 0, 0x80, 0, 1, 0x80, 0, 2, 0x80, 0, 3, 0x80}) == "model4");
  CHECK(trs80("x.dsk", {0, 0, 0x00, 0, 1, 0x00, 0, 2, 0x00, 0, 3, 0x00}).empty());
  CHECK(recognise("g/x.mdr", "x.mdr", {}, 0).machines.front().preset == "48k-if1");
  CHECK(first("g/x.k7", bytes("")) == "thomson?");
  CHECK(first("Philips/VG 5000/x.k7", bytes("")) == "vg5000");
  CHECK(first("g/x.comx", bytes("")) == "comx35");
  CHECK(first("COMX/COMX-35/Disks/x.img", bytes("")) == "comx35");
  CHECK(first("RCA/COSMAC VIP/x.ch8", bytes("")) == "vip");
  CHECK(first("RCA/COSMAC VIP/x.bin", bytes("")) == "vip");
  CHECK(first("Telercas/Telmac 1800/x.ch8", bytes("")) == "telmac");
  CHECK(first("g/x.pecom", bytes("")) == "pecom");
  CHECK(first("g/x.kim", bytes("KIM1")) == "kim1?"); // or a SYM-1's or an AIM 65's
  CHECK(first("MOS/KIM-1/x.hex", bytes("")) == "kim1");
  CHECK(first("Synertek/SYM-1/x.kim", bytes("KIM1")) == "sym1");
  CHECK(first("g/x.z26", bytes("")) == "aim65");
  CHECK(first("Talking Electronics/TEC-1/x.bin", bytes("")) == "tec1");
  CHECK(first("Tesla/PMI-80/x.hex", bytes("")) == "pmi80");
  CHECK(first("Heathkit/ET-3400/x.hex", bytes("")) == "et3400");
  CHECK(first("Science of Cambridge/MK14/x.bin", bytes("")) == "mk14");
  CHECK(first("g/x.pgm", bytes("\xC5")) == "instructor50");
  CHECK(first("g/x.pgm", bytes("\x1F\x09")) == "tvgc");
  CHECK(first("g/x.tvc", bytes("")) == "tvgc");
  CHECK(first("NEC/PC-8801/Games/x.d88", bytes("")) == "pc88");
  CHECK(first("Sharp/X1/Games/x.d88", bytes("")) == "x1");
  CHECK(first("Enterprise/64 & 128/x.dsk", bytes("")) == "enterprise");
  CHECK(first("g/x.d88", bytes("")).empty());
  CHECK(first("g/x.img", bytes("")).empty());
  CHECK(first("Osborne Computer Corporation/Osborne 1/Games/x.cpm", bytes("")) == "osborne");
  CHECK(first("Osborne Computer Corporation/Osborne Executive/x.cpm", bytes("")) == "osborne");
  CHECK(first("Epson QX-10/x.dsk", bytes("")) == "qx10");
  CHECK(first("qx10_flop/x.td0", bytes("")) == "qx10");
  CHECK(first("Olivetti M20/x.imd", bytes("")) == "m20");
  CHECK(first("Kaypro/x.com", bytes("")) == "kaypro");
  CHECK(first("Xerox 820-II/x.imd", bytes("")) == "xerox820");
  CHECK(first("Ferguson Big Board/x.imd", bytes("")) == "xerox820");
  CHECK(first("Zorba/x.imd", bytes("")) == "zorba");
  CHECK(first("Otrona Attache/x.imd", bytes("")) == "attache");
  CHECK(first("Visual 1050/x.imd", bytes("")) == "v1050");
  CHECK(first("RC702 Piccolo/x.imd", bytes("")) == "rc702");
  CHECK(first("Philips P2000C/x.imd", bytes("")) == "p2000c");
  CHECK(first("Iskra Delta Partner/x.imd", bytes("")) == "idpartner");
  CHECK(first("Ampro Little Board/x.imd", bytes("")) == "ampro");
  CHECK(first("Amstrad PcW16/x.dsk", bytes("")) == "pcw16");
  CHECK(first("Bondwell 12/x.imd", bytes("")) == "bondwell");
  CHECK(first("g/x.com", bytes("")).empty());
  // a game's own folder names no machine
  CHECK(first("Fujitsu/FM-7/Dragon Buster (1987)(Dempa)/x.d88", bytes("")) == "fm7");
  // an FM-11's disk by its folder or its size, with the drives and the processor that it is for
  const auto fm11 = [](std::uint8_t kind, std::uint8_t jump) {
    std::vector<std::uint8_t> image(0x400);
    image[0x1B] = kind;
    image[0x2C0] = jump;
    return recognise("Fujitsu FM-11/x.d88", "x.d88", image, image.size()).machines.front();
  };
  CHECK(fm11(0x20, 0x20).core == "fm11");
  CHECK(fm11(0x20, 0x20).preset == "ad2");
  CHECK(fm11(0x00, 0xEB).preset == "ex-2d");
  // a BBC Micro disc that uses the commands of Watford's DFS
  const auto bbc = [](std::string_view program) {
    std::vector<std::uint8_t> disc(2560);
    std::ranges::copy(program, disc.begin() + 0x200);
    return host::preset_of("bbcmicro", "a.ssd", "a.ssd", disc, disc.size());
  };
  CHECK(bbc("*KEY0 * MLOAD \"GAME\"|M") == "b-watford");
  CHECK(bbc("*mrun CLASSIC\r") == "b-watford");
  CHECK(bbc("*KEY0 PAGE=&E00|MRUN|M") == "");
  // a Spectravideo disk whose system knows only the 80-column card
  const auto svi = [](std::string_view command) {
    std::vector<std::uint8_t> disk(172032);
    std::ranges::copy(command, disk.begin() + 0x6F6);
    return host::preset_of("svi", "a.dsk", "a.dsk", disk, disk.size());
  };
  CHECK(svi("LDR SYS.ENV;ZEX INIT") == "328-disk-80");
  CHECK(svi("") == "");
  // an Orion-128 disk with a system that monitor 3.5 starts, by the first sector's code or name
  const auto orion = [](std::vector<std::uint8_t> code, std::string_view system) {
    std::vector<std::uint8_t> disk(819200);
    disk[0] = 0xC3;
    disk[1] = 0x30;
    std::ranges::copy(system, disk.begin() + 0x20);
    std::ranges::copy(code, disk.begin() + 0x30);
    return host::preset_of("orion128", "a.odi", "a.odi", disk, disk.size());
  };
  CHECK(orion({0x31, 0x00, 0x01}, "OS-DOS 60K") == "z80-card-2-disk");
  CHECK(orion({0x21, 0x00, 0xCB}, "") == "z80-card-2-disk");
  CHECK(orion({0x31, 0x00, 0x01}, "") == "");
  // a Z80NE's disk by the first instructions of its system, which a DMK has twice over
  const auto z80ne = [](std::vector<std::uint8_t> code) {
    std::vector<std::uint8_t> image(0x1000);
    image[1] = 40;
    image[3] = 0x0D;
    for (std::size_t i = 0; i < code.size(); ++i) {
      image[0x200 + 2 * i] = image[0x201 + 2 * i] = code[i];
    }
    return recognise("g/x.dmk", "x.dmk", image, 16 + 40 * 0x0D00).machines.front();
  };
  CHECK(z80ne({0x31, 0xFC, 0x41, 0x21, 0xDC, 0x42}).core == "z80ne");
  CHECK(z80ne({0x31, 0xFC, 0x41, 0x21, 0xDC, 0x42}).preset == "z80netf");
  CHECK(z80ne({0x31, 0xFC, 0x41, 0xCD, 0xDA, 0x42}).preset == "z80neg");
  CHECK(z80ne({0xC3, 0x21, 0x10, 'I', 'P', 'L'}).preset == "z80neg-sone");
  CHECK(z80ne({0x31, 0xE0, 0x41}).core == "trs80");
  CHECK(recognise("g/x.img", "x.img", bytes(" 7"), 1'021'696).machines.front().core == "fm11");
  // the Vector's disks and programs, a PMD 85's tape by its folder or its contents, and a Pasopia by its folder
  CHECK(first("g/x.fdd", bytes("")) == "vector06");
  CHECK(first("g/x.r0m", bytes("")) == "vector06");
  CHECK(first("g/x.rku", bytes("")) == "ut88");
  CHECK(first("g/x.rkp", bytes("")) == "radio86rk");
  CHECK(first("Mikro-80/Games/x.rk8", bytes("")) == "ut88");
  CHECK(first("USSR Vector-06C/Games/x.rom", bytes("")) == "vector06");
  CHECK(first("Processor Technology/Sol-20/x.ent", bytes("")) == "sol20");
  CHECK(first("g/x.svt", bytes("")) == "sol20");
  CHECK(first("Heathkit/HDOS 2.0.h8d", bytes("")) == "heathkit");
  CHECK(first("g/x.h8t", bytes("")) == "heathkit");
  CHECK(first("MITS Altair 8800/CPM 2.2.dsk", bytes("")) == "altair");
  CHECK(first("MITS Altair 8800/4K BASIC.hex", bytes(":0100000000FF\r\n")) == "altair");
  const auto imsai = recognise("IMSAI 8080/IMDOS.dsk", "IMDOS.dsk", {}, 0);
  CHECK(imsai.machines.front().core == "altair");
  CHECK(imsai.machines.front().preset == "imsai8080");
  CHECK(first("g/x.rmm", bytes("")) == "pmd85");
  CHECK(first("Tesla PMD 85/x.ptp", bytes("")) == "pmd85");
  // the IQ 151's disks by their name, an Ondra's program by its contents
  CHECK(first("g/x.juk", bytes("")) == "juku");
  // the Commander X16 shares two extensions with the Commodores
  CHECK(first("g/x.cx16", bytes("")) == "x16");
  CHECK(first("g/x.bin", bytes(std::string(0x40, '\0') + std::string("MOS\0\1", 5))) == "agon");
  CHECK(first("Agon Light/x.bas", bytes("10 PRINT\r\n")) == "agon");
  CHECK(first("Agon Light/sdcard.img", bytes("")) == "agon");
  CHECK(first("g/x.neo", bytes("\x03NEO")) == "neo6502");
  CHECK(first("Neo6502/x.bas", bytes("")) == "neo6502");
  CHECK(first("Neo6502/stick.img", bytes("")) == "neo6502");
  CHECK(first("g/AUTOBOOT.X16", bytes("")) == "x16");
  CHECK(first("Commander X16/x.prg", bytes("\x01\x08")) == "x16");
  CHECK(first("g/petaxian_cx16.prg", bytes("\x01\x08")) == "x16");
  CHECK(first("g/cx16-maze.prg", bytes("\x01\x08")) == "x16");
  CHECK(first("g/max16.prg", bytes("\x01\x08")) == "c64?");
  CHECK(first("Commander X16/x.bas", bytes("10 PRINT")) == "x16");
  CHECK(first("Commander X16/sdcard.img", bytes("")) == "x16");
  CHECK(first("g/x.crt", bytes("CX16 CARTRIDGE\r\n")) == "x16");
  CHECK(first("g/x.crt", bytes("C64 CARTRIDGE   ")) == "c64");
  CHECK(first("Robotron A5105/x.dump", bytes("")) == "a5105");
  CHECK(first("g/x.iqd", bytes("")) == "iq151");
  const auto iqd = [&](const char* jump) { // the system's first bytes, on the fourteenth sector
    return recognise("g/x.iqd", "x.iqd", bytes(std::string(0x680, '\0') + jump), 256256).machines.front().preset;
  };
  CHECK(iqd("\xC3\x5C\x6B") == "iq151-disk-32k");
  CHECK(iqd("\xC3\x5C\xD3") == "iq151-disk");
  CHECK(first("g/x.bin", bytes(std::string_view("\x01\x00\x46\x02\x00\xAA\xBB\x02\x00\x46", 10))) == "ondra");
  // only a file's first bytes are at hand: here a hex file's second line is cut short
  const std::string line = ":50600000" + std::string(160, '0') + "50\r\n";
  const auto hex = recognise("g/x.hex", "x.hex", bytes(line + ":5060"), 4000);
  REQUIRE(hex.machines.size() == 1);
  CHECK(hex.machines.front().core == "iq151");
  // an A 5105's BASIC program begins as an MSX's, so the folder tells
  CHECK(first("a5105/games/x.bas", bytes("\xFF")) == "a5105");
  CHECK(first("g/x.bas", bytes("\xFF")).empty());
  const auto pasopia = recognise("Toshiba Pasopia 7 - Games/x.dsk", "x.dsk", {}, 0);
  CHECK(pasopia.machines.front().core == "pasopia");
  CHECK(pasopia.machines.front().preset == "pasopia7");
  // sectors numbered from 1 are many machines'
  auto dsk = bytes("EXTENDED CPC DSK File\r\nDisk-Info\r\n", 0x300);
  std::ranges::copy(bytes("Track-Info\r\n"), dsk.begin() + 0x100);
  dsk[0x115] = 1;
  dsk[0x11A] = 1;
  CHECK(first("Tatung Einstein TC-01/x.dsk", dsk) == "einstein");
  // a ROM is an MSX's by its header alone
  CHECK(first("g/x.rom", bytes("AB")) == "msx");
  CHECK(first("g/x.rom", bytes("\xF3")).empty());
  CHECK(first("Coleco Adam/x.rom", bytes("\xF3")) == "adam");
  // a Macintosh's disks, by their file systems
  auto hfs = bytes("LK", 819200);
  hfs[0x400] = 0x42;
  hfs[0x401] = 0x44;
  CHECK(first("g/x.img", hfs) == "mac");
  CHECK(first("g/x.dsk", hfs) == "mac");
  CHECK(first("Apple Macintosh/x.dsk", hfs) == "mac");
  hfs.resize(1474560);
  const auto high_density = recognise("g/x.img", "x.img", hfs, hfs.size());
  REQUIRE(high_density.machines.size() == 1);
  CHECK(high_density.machines.front().preset == "iicx");
  CHECK(first("g/x.moof", bytes("MOOF", 100)) == "mac");
  CHECK(first("g/x.hda", bytes("ER", 512)) == "mac");
  CHECK(first("g/x.dc42", bytes("")) == "mac?"); // or an Apple IIGS's
  CHECK(first("g/x.image", bytes("")) == "mac?");
  auto flux = bytes("A2R2", 100); // of a 5.25-inch disk, then of a 3.5-inch one
  flux[49] = 1;
  CHECK(first("g/x.a2r", flux) == "apple2");
  flux[49] = 2;
  CHECK(first("g/x.a2r", flux) == "mac?"); // or an Apple IIGS's
  // a Lisa's disks: the Office System's, MacWorks', one that doesn't start, and a ProFile's
  auto lisa = bytes("\x16-not a Macintosh disk-", 419284);
  lisa[0x52] = 0x01;
  CHECK(first("g/x.image", lisa) == "mac?");
  CHECK(first("Apple Lisa - Applications/x.image", lisa) == "lisa");
  std::ranges::copy(std::vector<std::uint8_t>{0x4E, 0xFA, 0x00, 0x0E, 0xAA, 0xAA}, lisa.begin() + 0x54);
  CHECK(first("g/x.image", lisa) == "lisa");
  CHECK(first("g/x.dc42", lisa) == "lisa");
  std::ranges::copy(std::vector<std::uint8_t>{0x46, 0xFC, 0x27, 0x00}, lisa.begin() + 0x54);
  CHECK(first("g/x.image", lisa) == "lisa");
  CHECK(recognise("Macintosh XL/x.image", "x.image", lisa, lisa.size()).machines.front().preset == "xl");
  // the first Lisa's own 860K disks are its alone
  auto twiggy = bytes("\x04-Demo", 0x400);
  std::ranges::copy(std::vector<std::uint8_t>{0x00, 0x0D, 0x4C, 0x00, 0x00, 0x00, 0x4F, 0xC8}, twiggy.begin() + 0x40);
  twiggy[0x52] = 0x01;
  const auto first_lisa = recognise("g/x.dc42", "x.dc42", twiggy, 891932);
  CHECK(first_lisa.machines.front().core == "lisa");
  CHECK(first_lisa.machines.front().preset == "1");
  auto profile = bytes("", 0x1800);
  CHECK(recognise("g/x.img", "x.img", profile, 9728 * 532).machines.empty());
  CHECK(first("g/x.profile", profile) == "lisa");
  profile[4] = profile[5] = 0xAA;
  CHECK(recognise("g/x.img", "x.img", profile, 9728 * 532).machines.front().core == "lisa");
  // a WOZ disk of 3.5 inches
  auto woz = bytes("WOZ2", 100);
  woz[21] = 2;
  CHECK(first("g/x.woz", woz) == "apple2gs?");
  CHECK(first("Apple II/x.woz", woz) == "apple2");
  // a Bally BASIC program among the Commodores' .prg files
  CHECK(first("g/x.prg", bytes("10 i\r20 t\"HELLO\"\r")) == "astrocade");
  CHECK(first("g/x.prg", bytes("\x01\x08")) == "c64?");
  CHECK(first("Bally Professional Arcade & Astrocade - Games/x.prg", bytes("i\r")) == "astrocade");
  CHECK(first("g/game.pce", bytes("")) == "pcengine");
  CHECK(first("g/game.sgx", bytes("")) == "pcengine");
  CHECK(first("PC Engine/board/game.bin", bytes("")) == "pcengine");
  // the cartridges of three consoles, by their folders alone
  CHECK(first("astrocde/muncher/muncher.bin", bytes("")) == "astrocade");
  CHECK(first("vidbrain/tennis/tennis.bin", bytes("")) == "videobrain");
  CHECK(first("channelf/robotwar/robotwar.bin", bytes("")) == "channelf");
  CHECK(first("studio2/tennis/tennis.bin", bytes("")) == "studio2");
  CHECK(first("sv8000/pacpac/pacpac.bin", bytes("")) == "sv8000");
  CHECK(first("a2600/combat/combat.bin", bytes("")) == "atari2600");
  CHECK(first("vc4000/boxing/boxing.bin", bytes("")) == "vc4000");
  CHECK(first("arcadia 2001/escape/escape.bin", bytes("")) == "arcadia");
  CHECK(first("ColecoVision/zaxxon.bin", bytes("")) == "coleco");
  CHECK(first("zaxxon.col", bytes("")) == "coleco?");
  CHECK(first("Atari 5200/qix.bin", bytes("")) == "atari5200");
  CHECK(first("qix.a52", bytes("")) == "atari5200");
  CHECK(first("Vectrex/x.bin", bytes("")) == "vectrex");
  CHECK(first("My Vision/x.bin", bytes("")) == "myvision");
  CHECK(first("PV-1000/x.bin", bytes("")) == "pv1000");
  CHECK(first("SCV/x.bin", bytes("")) == "scv");
  CHECK(first("CTVBoy/x.bin", bytes("")) == "ctvboy");
  CHECK(first("Gamepock/x.bin", bytes("")) == "gamepock");
  CHECK(first("BBCBC/x.bin", bytes("")) == "bbcbc");
  CHECK(first("SMS/x.bin", bytes("")) == "sms");
  CHECK(first("g/x.sms", bytes("")) == "sms");
  CHECK(first("g/x.gg", bytes("")) == "sms");
  CHECK(recognise("g/x.gg", "x.gg", bytes(""), 0x8000).machines.front().preset == "gg");
  CHECK(recognise("g/x (Japan).gg", "x (Japan).gg", bytes(""), 0x8000).machines.front().preset == "gg-jp");
  CHECK(recognise("Game Gear/x.bin", "x.bin", bytes(""), 0x8000).machines.front().preset == "gg");
  CHECK(first("Atari 7800/x.bin", bytes("")) == "atari7800");
  CHECK(first("g/x.a78", bytes("")) == "atari7800");
  CHECK(first("Video Art/x.bin", bytes("")) == "videoart");
  CHECK(first("Socrates/x.bin", bytes("")) == "socrates");
  CHECK(first("x.nes", bytes("NES\x1A")) == "nes");
  CHECK(first("Mega Drive/x.bin", bytes("")) == "megadrive");
  CHECK(first("x.smd", bytes("")) == "megadrive");
  CHECK(first("x.sfc", bytes("")) == "snes");
  CHECK(first("x.st", bytes("BANDAI SFC-ADX")) == "snes");
  CHECK(first("x.bs", bytes("")) == "snes");
  CHECK(first("Super Nintendo/x.bin", bytes("")) == "snes");
  CHECK(recognise("g/x (Japan).sfc", "x (Japan).sfc", bytes(""), 0x8000).machines.front().preset == "sfc");
  CHECK(recognise("g/x (Europe).smc", "x (Europe).smc", bytes(""), 0x8000).machines.front().preset == "snes-pal");
  CHECK(first("x.gbc", bytes("")) == "gameboy");
  CHECK(first("x.j64", bytes("")) == "jaguar");
  CHECK(first("x.z64", bytes("")) == "n64");
  CHECK(first("Nintendo 64/x.bin", bytes("")) == "n64");
  CHECK(first("N64/x.bin", bytes("")) == "n64");
  CHECK(first("other-n64/x.bin", bytes("")) == first("x.bin", bytes("")));
  CHECK(first("x.bin", bytes("\x80\x37\x12\x40")) == "n64");
  CHECK(first("x.v64", bytes("\x37\x80\x40\x12")) == "n64");
  CHECK(first("x.n64", bytes("\x40\x12\x37\x80")) == "n64");
  auto n64_image = bytes("\x37\x80\x40\x12", 64);
  const auto n64_model = [&](std::uint8_t country) {
    n64_image[0x3f] = country; // byte-swapped
    const auto result = recognise("g/x.bin", "x.bin", n64_image, 0x800000);
    return result.known() ? result.machines.front().preset : std::string{};
  };
  CHECK(n64_model('J') == "jp");
  CHECK(n64_model('E') == "us");
  CHECK(n64_model('B') == "br");
  CHECK(n64_model('U') == "au");
  CHECK(n64_model('P') == "eu");
  CHECK(n64_model('Z') == "eu");
  CHECK(n64_model('F') == "eu");
  n64_image[0x3d] = 'E';
  n64_image[0x3c] = 'D';
  n64_image[0x3e] = 2;
  CHECK(n64_model('P').empty());
  CHECK(first("lk3000/x.bin", bytes("")) == "lk3000");
  CHECK(first("x.bin", bytes("\x01\x02", 5072)) == "cassvisn");
  CHECK(first("Atari Jaguar/x.bin", bytes("")) == "jaguar");
  CHECK(first("Game Master/x.bin", bytes("")) == "gamemaster");
  CHECK(first("Mega Duck/x.bin", bytes("")) == "megaduck");
  CHECK(first("x.neo", bytes("NEO\x01")) == "neogeo");
  const std::vector<std::string> set = {"201-c1.c1", "201-c2.c2", "201-m1.m1", "201-p1.p1"};
  REQUIRE(host::recognise_set(set).known());
  CHECK(host::recognise_set(set).machines.front().core == "neogeo");
  CHECK_FALSE(host::recognise_set(std::span(set).first(2)).known());
  const std::vector<std::string> board = {"tk2=ch=_23.8f", "TK2_QA.5K", "tk2_gfx1.rom"};
  REQUIRE(host::recognise_set(board).known());
  CHECK(host::recognise_set(board).machines.front().core == "cpschanger");
  CHECK(first("x.cps", bytes("VCPS\x01")) == "cpschanger");
  CHECK(first("x.vb", bytes("")) == "vboy");
  CHECK(first("Virtual Boy/x.bin", bytes("")) == "vboy");
  CHECK(first("x.ws", bytes("")) == "wonderswan");
  CHECK(first("x.wsc", bytes("")) == "wonderswan");
  CHECK(first("x.ngp", bytes("")) == "ngp");
  CHECK(first("x.ngc", bytes("")) == "ngp");
  CHECK(first("x.tgc", bytes("")) == "gamecom");
  CHECK(first("Denshi Mangajuku/x.bin", bytes("")) == "mangajuku");
  CHECK(first("x.vms", bytes("")) == "vmu");
  CHECK(first("x.gme", bytes("")) == "pockstat");
  CHECK(first("Casio Loopy/x.bin", bytes("")) == "loopy");
  CHECK(first("x.gba", bytes("")) == "gba");
  CHECK(first("Nintendo - Game Boy Advance/x.bin", bytes("")) == "gba");
  CHECK(first("Super A'Can/x.bin", bytes("")) == "supracan");
  const std::string stack_and_start("\x00\xFF\x02\x00\x00\x00\x03\xF0", 8); // of either
  CHECK(first("x.bin", bytes(stack_and_start)) == "supracan");
  CHECK(first("x.bin", bytes(stack_and_start + std::string(0xF8, '\0') + "SEGA 32X        ")) == "megadrive");
  CHECK(first("x.lnx", bytes("LYNX")) == "atarilynx");
  CHECK(first("Atari Lynx/x.bin", bytes("")) == "atarilynx");
  CHECK(first("g/x.o", bytes("123456BS93")) == "atarilynx");
  CHECK(first("Game Boy/x.bin", bytes("")) == "gameboy");
  CHECK(first("g/x.bin", bytes(std::string(0x100, '\0') + "SEGA GENESIS", 4096)) == "megadrive");
  CHECK(first("g/x.md", bytes(std::string(0x100, '\0') + "SEGATOYS PICO", 4096)) == "pico");
  CHECK(first("Sega Pico/x.bin", bytes("")) == "pico");
  CHECK(first("Copera/x.bin", bytes("")) == "pico");
  CHECK(first("Tandy VIS/x.iso", bytes("")) == "vis");
  CHECK(first("3DO/x.iso", bytes("")) == "threedo");
  CHECK(first("Neo Geo CD/x.chd", bytes("")) == "neogeocd");
  CHECK(first("Jaguar CD/x.cue", bytes("")) == "jaguar");
  CHECK(recognise("Jaguar CD/x.cue", "x.cue", bytes(""), 1).machines.front().preset == "cd-ntsc");
  CHECK(first("Super NES/x.bin", bytes("")) == "snes");
  CHECK(first("x.iso", bytes("\x01ZZZZZ\x01")) == "threedo");
  CHECK(first("g/x.iso", bytes("SEGADISCSYSTEM  ")) == "megadrive");
  CHECK(first("Sega CD/x.chd", bytes("")) == "megadrive");
  CHECK(first("x.32x", bytes("")) == "megadrive");
  CHECK(recognise("g/x (Europe).32x", "x (Europe).32x", bytes(""), 0x8000).machines.front().preset == "megadrive-32x");
  CHECK(
      recognise("g/x.bin", "x.bin", bytes(std::string(0x100, '\0') + "SEGA 32X", 4096), 4096).machines.front().preset ==
      "genesis-32x");
  CHECK(first("x.fds", bytes("\x01*NINTENDO-HVC*")) == "nes");
  CHECK(first("g/x.bin", bytes("\x03"
                               "ATARI7800",
                               4096)) == "atari7800");
  CHECK(first("g/x.bin", bytes("H\x04\xD2\xFF", 8192)) == "scv");
  CHECK(first("g/x.vec", bytes("")) == "vectrex");
  CHECK(first("g/x.bin", bytes("g GCE 1983\x80", 4096)) == "vectrex");
  CHECK(first("g/x.car", bytes(std::string_view("CART\0\0\0\6", 8), 16)) == "atari5200");
  CHECK(first("videopac/rally/rally.bin", bytes("")) == "odyssey2");
  CHECK(first("unichamp/pac_02/pac-02.bin", bytes("")) == "champion2711");
  CHECK(first("intellivision/astrosmash.bin", bytes("")) == "intellivision");
  CHECK(first("astrosmash.int", bytes("")) == "intellivision");
  CHECK(first("odyssey2/kcmunch/kcmunch.bin", bytes("")) == "odyssey2");
  CHECK(first("g/x.a26", bytes("")) == "atari2600");
  CHECK(first("g/x.st2", bytes("RCA2")) == "studio2");
  CHECK(first("muncher/muncher.bin", bytes("")).empty());
  const auto console = recognise("APF M-1000 - Games/x.bin", "x.bin", {}, 0);
  REQUIRE_FALSE(console.machines.empty());
  CHECK(console.machines.front().preset == "m1000");
  const auto imagination = recognise("APF Imagination Machine - Games/x.cpf", "x.cpf", {}, 0);
  REQUIRE_FALSE(imagination.machines.empty());
  CHECK(imagination.machines.front().preset == "imagination");
  // SOS's first block, which an Apple II's disks haven't
  auto sos = bytes("\x4C\x6E\xA0SOS BOOT  1.1", 143'360);
  CHECK(first("g/x.dsk", sos) == "apple3");
  CHECK(first("g/x.dsk", bytes("\x01", 143'360)) == "apple2");
  CHECK(first("Apple/Apple III/x.dsk", bytes("\x01", 143'360)) == "apple3");
  CHECK(first("Apple/Apple II/x.dsk", bytes("\x01", 143'360)) == "apple2");
  CHECK(first("Apple/Apple I/x.wav", bytes("")).empty()); // a recording is no game by itself
  CHECK(first("g/Life (1976)(Apple)[2000.21FFR, 2000R].wav", bytes("")) == "apple1"); // but its addresses tell
  CHECK(first("g/Hangman (19xx)(-)[req BASIC][4A.00FFR300.3FFFR, E2B3R].wav", bytes("")) == "apple1");
  CHECK(first("g/Apple 30th (2006)(Schmenk, Dave)[load at 280.FFFR, enter at 280R].wav", bytes("")) == "apple1");
  CHECK(first("g/Song [1.2][v2.10].wav", bytes("")).empty());
  CHECK(first("g/x.snp", bytes("LOAD:\x02\x80")) == "apple1");
  // a TRS-80 program, and a Windows script of the same extension
  CHECK(first("g/x.cmd", bytes("\x05\x06")) == "trs80");
  CHECK(first("g/x.cmd", bytes("@echo off")).empty());
  // Acorn's others
  CHECK(first("Acorn/System 3/x.ssd", bytes("")) == "bbcmicro?");
  CHECK(first("Acorn System 3/x.ssd", bytes("")) == "acornsys");
  CHECK(first("Acorn/Risc PC/x.adf", bytes("")) == "riscpc");
  // the two East German families share their tape files; a program's first record tells them apart
  auto kc_tape = bytes("\xC3KC-TAPE by AF. ", 145);
  CHECK(first("g/x.tap", kc_tape) == "kc87");
  kc_tape[16] = 1;
  CHECK(first("g/x.tap", kc_tape) == "kc85?");
  CHECK(first("Robotron/KC 87/x.tap", kc_tape) == "kc87");
  CHECK(first("Robotron KC 85-3/x.kcc", bytes("")) == "kc85");
  CHECK(first("g/x.img", bytes("SYSL\xAF", 819200)) == "kc85"); // MicroDOS on the D004's disk
  CHECK(first("Philips/P2000/Games/x.rom", bytes("\xC3\x03\xC0\xF3\x3E\xC3\x32", 16384)) == "pv2000"); // misfiled
  CHECK(first("VEB Robotron Z9001/x.sss", bytes("")) == "kc87");
  CHECK(first("g/x.com", bytes("\xCD\x20"
                               "B:")) == "kc87");
  CHECK(first("g/x.com", bytes("\xE9\x10\x01")).empty());
  // a Model 100's programs, and a Tandy 200's
  CHECK(first("g/x.ba", bytes("10 REM")) == "m100");
  CHECK(first("Tandy Radio Shack TRS-80 Model 100 - Games/x.do", bytes("10 REM")) == "m100");
  CHECK(recognise("Tandy 200/x.co", "x.co", {}, 0).machines.front().preset == "t200");
  CHECK(first("g/x.asc", bytes("10 REM")) == "hx20");
  CHECK(first("Epson HX-20 - Games/x.bas", bytes("10 REM")) == "hx20");
  auto card = bytes("", 0x18000); // a Sega AI Card, by its mark
  card[2] = 0x55;
  card[3] = 0xAA;
  CHECK(first("g/x.bin", card) == "segaai");
  CHECK(recognise("Olivetti M10/x.co", "x.co", {}, 0).machines.front().preset == "m10");
  CHECK(recognise("NEC PC-8201A/x.ba", "x.ba", {}, 0).machines.front().preset == "pc8201a");
  CHECK(recognise("NEC PC-8201/x.ba", "x.ba", {}, 0).machines.front().preset == "pc8201");
  CHECK(first("Tandy TRS-80 Model III/x.cas", bytes("")) == "trs80");
  CHECK(first("Tomy Tutor & Pyuuta - Games/x.bin", bytes("")) == "tutor");
  CHECK(recognise("Tomy Pyuuta/x.bin", "x.bin", {}, 0).machines.front().preset == "pyuuta");
  // Datapaks, and a Husky's programs
  CHECK(first("g/x.opk", bytes("OPK")) == "psion2");
  CHECK(recognise("Psion Organiser I/x.op1", "x.op1", {}, 0).machines.front().preset == "org1");
  CHECK(first("g/x.hba", bytes("\xF1")) == "husky");
  CHECK(recognise("Husky Hunter 2/x.hba", "x.hba", {}, 0).machines.front().preset == "hunter2");
  auto flash = bytes("\xA5\xF1", 0x20000); // a Psion's Solid State Disk, by its mark and size
  CHECK(first("g/x.bin", flash) == "psion3");
  flash.resize(0x18000);
  CHECK(first("g/x.bin", flash) != "psion3");
  CHECK(recognise("Psion Series 3c/x.bin", "x.bin", {}, 0).machines.front().preset == "3c");
  CHECK(recognise("Acorn Pocket Book/x.rom", "x.rom", {}, 0).machines.front().preset == "pocketbook");
  // an NC100's cards and an NC200's disks
  CHECK(first("g/x.rom", bytes(std::string(0x200, ' ') + "NC100PRG")) == "nc100");
  CHECK(first("g/x.img", bytes("abcdNCBOOT")) == "nc100");
  CHECK(first("g/x.rom", bytes(std::string("\xE5\x37") + "H80BASIC")) == "px8?"); // an Epson capsule, or a PX-4's
  CHECK(first("Epson PX-4/x.rom", bytes(std::string("\xE5\x37") + "H80BASIC")) == "px4");
  CHECK(recognise("Amstrad NC-200 - Games/x.rom", "x.rom", {}, 0).machines.front().preset == "nc200");
  // a Z88's cards
  CHECK(first("g/x.epr", bytes("")) == "z88");
  CHECK(first("Cambridge Z88/x.bin", bytes("")) == "z88");
  // a BK's program, by the address and the length it begins with; any other .bin is no game of the shelf's
  auto program = bytes("", 0x204);
  program[1] = 0x02;
  program[3] = 0x02;
  CHECK(first("g/x.bin", program) == "bk");
  program[1] = 0x90;
  CHECK(first("Elektronika BK-0010/x.bin", program).empty());
  CHECK(first("g/x.bkd", bytes("")) == "bk");
  CHECK(first("Elektronika BK-0011M/x.img", bytes("")) == "bk");
  // a NewBrain's tape begins with a block of its name, whose sum must be right; any other .bas is a listing
  const std::vector<std::uint8_t> tape{0x00, 0x01, 0x00, 'a', 0x81, 0x1E, 0x01};
  CHECK(first("g/x.bas", tape) == "newbrain");
  CHECK(first("Grundy NewBrain/x.bas", bytes("10 PRINT")).empty());
  CHECK(first("g/x.nex", bytes("NextV1.2")) == "specnext");
  CHECK(first("g/x.spg", std::vector<std::uint8_t>(0x600)) == "tsconf");
  CHECK(first("ZX Evolution/x.trd", std::vector<std::uint8_t>(655360)) == "tsconf");
  CHECK(first("CoBra/x.td0", bytes("")) == "zxspectrum");
  CHECK(first("Tiki Data Kontiki-100 & Tiki-100/Games/x.dsk", bytes("")) == "tiki100");
  CHECK(first("Triumph-Adler Alphatronic PC/x.td0", bytes("")) == "alphatronic");
  CHECK(first("Research Machines 380Z/x.imd", bytes("")) == "rm380z");
  CHECK(first("Research Machines 480Z/x.wav", bytes("")).empty()); // a sound recording says nothing of its machine
  CHECK(first("g/x.htp", bytes("")) == "homelab");
  CHECK(first("HomeLab BraiLab/Games/x.htp", bytes("")) == "homelab");
  CHECK(first("g/x.ct2", {'C', 'T', 'K', '2', 'C', 'A', 0, 0}) == "mpf2");
  std::vector<std::uint8_t> geneve(0x400, 0); // a TI-99/4A's disk with the Geneve's system
  std::ranges::copy(std::string_view("DSK"), geneve.begin() + 13);
  CHECK(first("g/x.dsk", geneve) != "geneve");
  std::ranges::copy(std::string_view("SYSTEM/SYS"), geneve.begin() + 0x200);
  CHECK(first("g/x.dsk", geneve) == "geneve");
  CHECK(first("Myarc Geneve 9640/x.dsk", bytes("")) == "geneve");
  CHECK(first("Texas Instruments TI-99-8/x.dsk", bytes("")) == "ti998");
  CHECK(first("Texas Instruments TI-99-2/x.dsk", bytes("")) == "ti992");
  std::vector<std::uint8_t> orao(400, 0xFF); // a tape as it was heard
  orao[0] = 0x4F;
  CHECK(first("g/x.tap", orao) == "orao");
  CHECK(first("g/x.prg", bytes(std::string_view("PROG\1\0\0\0", 8))) == "jr100");
  CHECK(first("g/x.s", bytes("S107100001020304DE\r\n")) == "basicmaster");
  CHECK(first("g/x.s", bytes("main: movl %eax,%ebx")).empty());
  std::vector<std::uint8_t> level3(90, 0xFF);
  for (const int value : std::initializer_list<int>{1, 0x3C, 0, 0x14, 'M', 'A', 'Z', 'Y', ' ', ' ', ' ', ' ', 2}) {
    level3.push_back(static_cast<std::uint8_t>(value));
  }
  level3.resize(level3.size() + 11);
  level3.push_back(0xD7);
  CHECK(first("g/x.l3", level3) == "bml3");
  // an S1's bits begin with the same header, each byte with a zero before it and two ones behind
  std::string bits;
  for (const std::uint8_t value : level3) {
    bits += '0';
    for (int number = 0; number < 8; ++number) {
      bits += ((value >> number) & 1) != 0 ? '1' : '0';
    }
    bits += "11";
  }
  const auto s1 = recognise("g/x.l3b", "x.l3b", bytes(bits), bits.size());
  REQUIRE(s1.machines.size() == 1);
  CHECK(s1.machines.front().core == "bml3");
  CHECK(s1.machines.front().preset == "mbs1");
  CHECK(first("g/x.l3c", bytes("0110HHLL01")) == "bml3");
  const auto s1_disk = recognise("Hitachi S1/x.hfe", "x.hfe", {}, 0);
  REQUIRE(s1_disk.machines.size() == 1);
  CHECK(s1_disk.machines.front().preset == "mbs1");
  const std::vector<std::uint8_t> cjr = {0x02, 0x2A, 0x00, 0x02, 0x01, 0x02, 0x10, 0x20, 0x61};
  CHECK(first("g/x.cjr", cjr) == "jr200");
  CHECK(first("Hitachi Basic Master Jr. Level 3 - Games - [L3]/x.hfe", bytes("")) == "bml3");
  CHECK(first("Hitachi Basic Master Jr. Level 2 - Games - [S]/x.hfe", bytes("")) == "basicmaster");
  // a folder may name the model
  const auto coco = recognise("Tandy TRS 80 Color Computer/x.cas", "x.cas", {}, 0);
  CHECK(coco.machines.front().core == "dragon");
  CHECK(coco.machines.front().preset == "coco");
  CHECK(coco.sure);
  CHECK(recognise("Dragon Data Dragon/x.cas", "x.cas", {}, 0).machines.front().preset == "dragon32-tape");
  for (const auto& [folder, preset] : std::vector<std::pair<std::string, std::string>>{
           {"Dragon Data Dragon Alpha - Demos (TOSEC-v2018-03-08)", "dragonpro"},
           {"Eurohard Dragon 200-E", "dragon200e"},
           {"Eurohard Dragon 200", "dragon200"},
           {"Prologica CP-400", "cp400"},
           {"Dynacom MX-1600", "mx1600"}}) {
    INFO(folder);
    const auto relative = recognise(folder + "/x.vdk", "x.vdk", {}, 0);
    CHECK(relative.machines.front().core == "dragon");
    CHECK(relative.machines.front().preset == preset);
  }
}

TEST_CASE("The shelf knows a Nascom's disks by their directory, their size or the mark of CP/M's", "[shelf]") {
  const auto preset = [](const std::vector<std::uint8_t>& disk) {
    const auto r = recognise("g/x.dsk", "x.dsk", disk, disk.size());
    return r.known() && r.machines.front().core == "nascom" ? r.machines.front().preset : "";
  };
  auto nas_dos = std::vector<std::uint8_t>(655'360, 0xFF);
  std::ranges::copy(bytes("GAMES   "), nas_dos.begin() + 0x100);
  CHECK(preset(nas_dos) == "nascom2-nasdos");
  CHECK(preset(std::vector<std::uint8_t>(394'240, 0xE5)) == "nascom-2-cp-m");
  CHECK(preset(bytes("NCB", 788'480)) == "nascom-2-cp-m");
}

TEST_CASE("The shelf tells a Dragon Beta's disk by its folder", "[shelf]") {
  const auto beta = recognise("Dragon Data Dragon Beta/x.dmk", "x.dmk", {}, 0);
  CHECK(beta.machines.front().core == "dragonbeta");
}

TEST_CASE("The shelf tells the machines that share DMK images by the disk's shape and folder", "[shelf]") {
  const auto dmk = [](int tracks, int length) {
    std::vector<std::uint8_t> header(16);
    header[1] = static_cast<std::uint8_t>(tracks);
    header[2] = static_cast<std::uint8_t>(length & 0xFF);
    header[3] = static_cast<std::uint8_t>(length >> 8);
    return header;
  };
  CHECK(first("g/x.dmk", dmk(40, 0x1900)) == "trs80?");
  CHECK(first("g/x.dmk", dmk(77, 0x2940)) == "trs80m2?");
  CHECK(first("g/x.dmk", dmk(80, 0x2980)) == "dragonbeta?");
  CHECK(first("Tandy TRS-80 Model II/x.dmk", dmk(77, 0x2940)) == "trs80m2");
  CHECK(first("Lobo MAX-80/x.dmk", dmk(77, 0x2940)) == "trs80");
  CHECK(first("Tandy TRS-80 Model III/x.dmk", dmk(40, 0x1900)) == "trs80");

  // the folder's own machine is kept for a disk in double density, which else is a Model 4's
  const auto preset = [&](std::string_view folder, std::vector<std::uint8_t> data) {
    data.resize(4096);
    data[17] = 0x80;
    return recognise(std::string(folder) + "/x.dmk", "x.dmk", data, data.size()).machines.front().preset;
  };
  CHECK(preset("Tandy TRS-80", dmk(40, 0x1900)) == "model4");
  CHECK(preset("Tandy TRS-80 Model III", dmk(40, 0x1900)) == "modeliii");
  CHECK(preset("Aster CT-80", dmk(80, 0x1900)) == "ct80");
  CHECK(preset("Lobo MAX-80", dmk(77, 0x2940)) == "max80");
  CHECK(preset("EACA Genie III", dmk(80, 0x1900)) == "genieiii");
  CHECK(preset("Prologica CP-500", dmk(40, 0x1900)) == "cp500");
  CHECK(preset("Mera-Elzab Meritum II", dmk(40, 0x1900)) == "meritumii");
}

TEST_CASE("The presets the shelf asks for exist", "[shelf]") {
  const std::vector<std::pair<std::string, std::string>> names{
      {"g/a.tzx", "a.tzx"},
      {"g/a (128K).tzx", "a (128K).tzx"},
      {"g/a (16K).tzx", "a (16K).tzx"},
      {"g/a.trd", "a.trd"},
      {"g/a.dsk", "a.dsk"},
      {"g/a (AGA).adf", "a (AGA).adf"},
      {"g/a.lha", "a.lha"},
      {"g/a.cpr", "a.cpr"},
      {"g/a.hdi", "a.hdi"},
      {"g/a.ccc", "a.ccc"},
      {"g/a.bkd", "a.bkd"},
      {"g/a.iqd", "a.iqd"},
      {"Elektronika BK-0010/a.wav", "a.wav"},
      {"CoCo 3/a.dsk", "a.dsk"},
      {"Color Computer/a.dsk", "a.dsk"},
      {"MSX2/a.dsk", "a.dsk"},
      {"Kaypro II/a.cpm", "a.cpm"},
      {"Kaypro 4/a.cpm", "a.cpm"},
      {"Kaypro 10/a.cpm", "a.cpm"},
      {"Alice 32/a.k7", "a.k7"},
      {"Aster CT-80/a.dmk", "a.dmk"},
      {"Lobo MAX-80/a.dmk", "a.dmk"},
      {"EACA Genie III/a.dmk", "a.dmk"},
      {"Tandy TRS-80 Model II/a.dmk", "a.dmk"},
      {"Tandy TRS-80 Model III/a.dmk", "a.dmk"},
      {"Tandy TRS-80 Model 12/a.dmk", "a.dmk"},
      {"Alice 90/a.k7", "a.k7"},
      {"FM77-AV/a.d77", "a.d77"},
      {"MZ-700/a.mzf", "a.mzf"},
      {"MZ-800/a.mzf", "a.mzf"},
      {"MZ-1500/a.mzf", "a.mzf"},
      {"MZ-80K/a.mzf", "a.mzf"},
      {"MZ-80B/a.mzf", "a.mzf"},
      {"MZ-2000/a.mzf", "a.mzf"},
      {"PC-8001/a.cmt", "a.cmt"},
      {"Laser 310/a.vz", "a.vz"},
      {"Laser 110/a.vz", "a.vz"},
      {"Hector/2HR/a.k7", "a.k7"},
      {"Interact/a.cin", "a.cin"},
      {"APF M-1000/a.bin", "a.bin"},
      {"APF Imagination Machine/a.cas", "a.cas"},
      {"g/a_mo5.k7", "a_mo5.k7"},
      {"Thomson/TO8/a.fd", "a.fd"},
      {"Thomson/TO7/a.k7", "a.k7"},
      {"Thomson/TO9/a.fd", "a.fd"},
      {"Thomson/MO6/a.k7", "a.k7"},
      {"Mega-CD/a.chd", "a.chd"},
      {"Mega-CD/a (USA).chd", "a (USA).chd"},
      {"Mega-CD/a (Japan).chd", "a (Japan).chd"},
      {"Mega-CD/a (Europe).chd", "a (Europe).chd"},
      {"Acorn A7000/a.adf", "a.adf"},
      {"Risc PC/a.adf", "a.adf"},
  };
  for (const auto& [path, name] : names) {
    for (const auto& machine : recognise(path, name, {}, 0).machines) {
      const auto* factory = cores::find_core(machine.core);
      INFO(name << " " << machine.core << " " << machine.preset);
      if (factory == nullptr) {
        continue; // (a machine still to come)
      }
      const auto presets = factory->presets();
      CHECK((machine.preset.empty() ||
             std::ranges::any_of(presets, [&](const auto& p) { return p.id == machine.preset; })));
    }
  }
}

TEST_CASE("A ZX81 program that uses a board for its picture gets the machine with it", "[shelf]") {
  const auto file = std::filesystem::temp_directory_path() / "vitrine-shelf-zx81.p";
  const auto preset = [&](std::string_view code) {
    const std::string program = std::string(200, '\0') + std::string(code) + std::string(50, '\0');
    write(file, std::as_bytes(std::span(program)));
    return recognise(file, "game.p", {}, program.size()).machines.front().preset;
  };
  CHECK(preset("").empty());
  CHECK(preset(std::string_view("\x01\xEF\x7F\xED\x78", 5)) == "zx81-chroma");     // LD BC,&7FEF : IN A,(C)
  CHECK(preset(std::string_view("\x21\0\x1E\x11\0\x84\x01\0\2", 9)) == "zx81-qs"); // LD HL,&1E00 : LD DE,&8400
  CHECK(preset(std::string_view("\x21\0\x1E\x11\0\x40", 6)).empty());
  std::filesystem::remove(file);
}

TEST_CASE("A tape that needs the BASIC cartridge has it put in", "[shelf]") {
  const auto file = std::filesystem::temp_directory_path() / "vitrine-shelf-companion.wav";
  std::vector<std::uint8_t> wav(44 + 8000, 0x80); // a second of silence, 8 bits at 8 kHz
  std::ranges::copy(
      std::string_view("RIFF\x64\x1F\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x40\x1F\0\0\x40\x1F\0\0\1\0\x08\0data\x40\x1F\0\0",
                       44),
      wav.begin());
  write(file, std::as_bytes(std::span(wav)));
  const auto& factory = *cores::find_core("m5");
  const auto start = [&](bool have) {
    SessionOptions options;
    options.firmware = [have](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
      return id == "m5.fd5" || (id == "m5.basic_i" && !have) ? std::nullopt
                                                             : std::optional(std::vector<std::uint8_t>(8192));
    };
    Session session(factory, emu::SettingsValues(factory.sync_schema()), emu::SettingsValues(factory.settings_schema()),
                    options);
    const auto result = insert_game(session, std::span(&file, 1));
    const auto cart = session.core().service<emu::MediaBay>()->current(0);
    CHECK(cart.has_value() == have);
    CHECK(session.core().service<emu::MediaBay>()->current(1).has_value()); // the tape, either way
    return result.companion;
  };
  CHECK(start(true) == "BASIC-I");
  CHECK(start(false).empty()); // without the ROM the tape goes in alone
  std::filesystem::remove(file);
}

TEST_CASE("A Sord M5's tape has the BASIC put in that it was written for", "[shelf]") {
  const auto file = std::filesystem::temp_directory_path() / "vitrine-shelf-m5.cas";
  const auto& factory = *cores::find_core("m5");
  SessionOptions options;
  options.firmware = [](std::string_view id) {
    return std::optional(std::vector<std::uint8_t>(id == "m5.basic_g" ? 0x4000 : id == "m5.basic_f" ? 0x5000 : 0x2000));
  };
  const auto put_in = [&](std::uint8_t type) {
    auto tape = bytes(std::string("SORDM5") + std::string(10, '\0') + "\x48\x1F" + static_cast<char>(type));
    tape.resize(16 + 34);
    write(file, std::as_bytes(std::span(tape)));
    Session session(factory, emu::SettingsValues(factory.sync_schema()), emu::SettingsValues(factory.settings_schema()),
                    options);
    return insert_game(session, std::span(&file, 1)).companion + " " +
           recognise("g/x.cas", "x.cas", tape, tape.size()).machines.front().preset;
  };
  CHECK(put_in(0x20) == "BASIC-I ");
  CHECK(put_in(0x03) == "BASIC-I "); // machine code
  CHECK(put_in(0x60) == "BASIC-G m5-em5");
  CHECK(put_in(0x82) == "BASIC-F m5-em5");
  std::filesystem::remove(file);
}

TEST_CASE("A Sord M5's disk goes to the drive it is for", "[shelf]") {
  std::vector<std::uint8_t> fd5(40 * 16 * 256);
  const auto table =
      bytes(std::string_view("\x28\0\0\1\0\x10\0\x80\2\0\x0D\0\0\x1D\0\0\x44\0\0\x08\0\0\x0C\0\0\x1E", 26));
  std::ranges::copy(table, fd5.begin() + 0x1C);
  const auto machine = [](std::span<const std::uint8_t> disk) {
    const auto found = recognise("g/x.dsk", "x.dsk", disk, disk.size()).machines.front();
    return found.core + "/" + found.preset;
  };
  CHECK(machine(fd5) == "m5/m5-fd5");
  std::vector<std::uint8_t> brno(860'416);
  std::ranges::copy(bytes("EXTENDED CPC DSK File\r\nDisk-Info\r\n"), brno.begin());
  std::ranges::copy(bytes("SYR"), brno.begin() + 0x200);
  CHECK(machine(brno) == "m5/m5-brno");
}

TEST_CASE("A Bally tape has the BASIC of its speed put in", "[shelf]") {
  const auto dir = std::filesystem::temp_directory_path() / "vitrine-shelf-bally";
  std::filesystem::create_directories(dir);
  const auto& factory = *cores::find_core("astrocade");
  SessionOptions options;
  options.firmware = [](std::string_view id) {
    return std::optional(std::vector<std::uint8_t>(id.ends_with("basic") ? 4096 : 8192));
  };
  std::vector<std::uint8_t> wav(44 + 8000, 0x80);
  std::ranges::copy(
      std::string_view("RIFF\x64\x1F\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x40\x1F\0\0\x40\x1F\0\0\1\0\x08\0data\x40\x1F\0\0",
                       44),
      wav.begin());
  const auto put_in = [&](const char* name, std::span<const std::uint8_t> data) {
    const auto file = dir / name;
    write(file, std::as_bytes(data));
    Session session(factory, emu::SettingsValues(factory.sync_schema()), emu::SettingsValues(factory.settings_schema()),
                    options);
    return insert_game(session, std::span(&file, 1)).companion;
  };
  CHECK(put_in("a.wav", wav) == "AstroBASIC");
  CHECK(put_in("a [300 baud].wav", wav) == "Bally BASIC");
  CHECK(put_in("a.prg", bytes("10 t1\r:p;j\r")) == "Bally BASIC");
  std::filesystem::remove_all(dir);
}

TEST_CASE("A machine that can't take a game is fitted for it", "[shelf]") {
  const auto dir = std::filesystem::temp_directory_path() / "vitrine-shelf-fit";
  std::filesystem::remove_all(dir);
  const std::vector<std::uint8_t> ace{2, 0, 0xFF, 0xFF};
  const std::vector<std::uint8_t> zeros(64);
  const auto& factory = *cores::find_core("jupace");
  const std::vector<std::filesystem::path> files{dir / "game.tap"};
  write(files.front(), std::as_bytes(std::span(ace)));
  // no firmware: there is no machine to fit anything to
  CHECK_FALSE(fit_game(factory, emu::SettingsValues(factory.sync_schema()), {}, files));

  const auto& test = *cores::find_core("testcore");
  const auto sync = emu::SettingsValues(test.sync_schema());
  write(dir / "game.tap", std::as_bytes(std::span(zeros)));
  CHECK_FALSE(fit_game(test, sync, {}, files)); // taken as it is
  const std::vector<std::filesystem::path> odd{dir / "game.xyz"};
  write(odd.front(), std::as_bytes(std::span(zeros)));
  CHECK_FALSE(fit_game(test, sync, {}, odd)); // and nothing takes this
  std::filesystem::remove_all(dir);
}

TEST_CASE("A game's name is read from its file's", "[shelf]") {
  auto n = game_name("Elite (1985)(Firebird)(128K)(Side A)[a].tzx");
  CHECK(n.title == "Elite");
  CHECK(n.year == "1985");
  CHECK(n.publisher == "Firebird");
  CHECK(n.part == "Side A");
  CHECK(n.version == "(128K)[a]");
  n = game_name("Zool (19xx)(-)(Disk 1 of 2).adf");
  CHECK(n.title == "Zool");
  CHECK(n.year.empty());
  CHECK(n.publisher.empty());
  CHECK(n.part == "Disk 1 of 2");
  CHECK(game_name("C:/games/manic.miner.z80").title == "manic.miner");
  CHECK(game_name("(bracketed) name.tap").title == "(bracketed) name");
}

TEST_CASE("Shelf: a zip too large to be read is known by the names in it", "[shelf]") {
  const auto folder = std::filesystem::temp_directory_path() / "vitrine_shelf_large";
  std::filesystem::create_directories(folder);
  // as large as it says only on paper: a hole, then the archive's list, whose places are counted from the file's start
  constexpr std::uint32_t kHole = 65u * 1024 * 1024;
  std::string list;
  const auto number = [&](std::uint32_t value, int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      list.push_back(static_cast<char>(value >> (8 * byte)));
    }
  };
  for (const std::string name : {"271-c1.c1", "271-m1.m1", "271-p1.p1"}) {
    list += "PK\x01\x02";
    number(20, 2);
    number(20, 2);
    number(0, 4);
    number(0, 4); // flags, method, time, date
    for (int field = 0; field < 3; ++field) {
      number(0, 4); // the sum and both sizes
    }
    number(static_cast<std::uint32_t>(name.size()), 2);
    for (int field = 0; field < 4; ++field) {
      number(0, 4); // nothing more, and its place
    }
    list += name;
  }
  const auto size = static_cast<std::uint32_t>(list.size());
  list += "PK\x05\x06";
  number(0, 4);
  number(3, 2);
  number(3, 2);
  number(size, 4);
  number(kHole, 4);
  number(0, 2);
  const auto path = folder / "samsho5.zip";
  {
    std::ofstream out(path, std::ios::binary);
    out.seekp(kHole);
    out.write(list.data(), static_cast<std::streamsize>(list.size()));
  }
  const auto found = host::recognise_file(path);
  std::filesystem::remove(path);
  REQUIRE(found.has_value());
  CHECK(found->machines.front().core == "neogeo");
}

TEST_CASE("The shelf's recent-first order uses recent entries once and stays stable", "[shelf]") {
  const auto root = std::filesystem::temp_directory_path() / "vitrine-shelf-recent-test";
  const auto file = root / "shelf.json";
  GameShelf shelf(file);
  shelf.set_games({
      {"Alpha", "", "", "", {root / "Alpha.dsk"}, {}, false},
      {"Beta", "", "", "", {root / "Beta (Disk 1).dsk", root / "Beta (Disk 2).dsk"}, {}, false},
      {"Gamma", "", "", "", {root / "Gamma.dsk"}, {}, false},
  });
  const std::vector<RecentMedia::Entry> recent{
      {root / "Beta (Disk 2).dsk"},
      {root / "Alpha.dsk"},
  };
  CHECK(shelf.find("", recent) == std::vector<std::size_t>{1, 0, 2});
  CHECK(shelf.find("beta", recent) == std::vector<std::size_t>{1});
  std::filesystem::remove_all(root);
}

TEST_CASE("The shelf finds games in folders, keeps sets together and remembers what was chosen", "[shelf]") {
  const auto root = std::filesystem::temp_directory_path() / "vitrine-shelf-test";
  std::filesystem::remove_all(root);
  const auto games = root / "games";
  write(games / "Amiga" / "Zool (1992)(Gremlin)(Disk 2 of 2).adf", as_bytes("DOS"));
  write(games / "Amiga" / "Zool (1992)(Gremlin)(Disk 1 of 2).adf", as_bytes("DOS"));
  write(games / "Amiga" / "Zool (1992)(Gremlin)(AGA)(Disk 1 of 2).adf", as_bytes("DOS"));
  write(games / "readme.txt", as_bytes("no game"));
  write(games / "broken.zip", as_bytes("PK no zip"));
  ZipWriter zip;
  zip.add_text("readme.txt", "x");
  zip.add_text("ELITE.TZX", "ZXTape!");
  write(games / "Elite (1985)(Firebird).zip", zip.finish());

  const std::vector<std::filesystem::path> folders{games, root / "missing"};
  GameShelf::Progress progress;
  auto found = GameShelf::scan(folders, &progress);
  CHECK(progress.files > 0);
  REQUIRE(found.size() == 3);
  CHECK(found[0].title == "Elite");
  CHECK(found[0].machines.front().core == "zxspectrum");
  CHECK(found[0].files.front().extension() == ".zip");
  const auto& set = found[1].files.size() == 2 ? found[1] : found[2];
  REQUIRE(set.files.size() == 2);
  CHECK(set.files[0].filename().string().find("Disk 1") != std::string::npos);

  const auto file = root / "shelf.json";
  {
    GameShelf shelf(file);
    CHECK(shelf.games().empty());
    shelf.set_games(std::move(found));
    shelf.remember(shelf.games()[0], {"zxspectrum", R"({"machine":"ZXSpectrum128"})"});
  }
  GameShelf shelf(file);
  REQUIRE(shelf.games().size() == 3);
  CHECK(shelf.games()[0].publisher == "Firebird");
  CHECK(shelf.choice(shelf.games()[0])->sync_settings == R"({"machine":"ZXSpectrum128"})");
  CHECK_FALSE(shelf.choice(shelf.games()[1]).has_value());
  CHECK(shelf.find("").size() == 3);
  CHECK(shelf.find("zool gremlin").size() == 2);
  CHECK(shelf.find("firebird 1985") == std::vector<std::size_t>{0});
  shelf.forget(shelf.games()[0]);
  CHECK_FALSE(GameShelf(file).choice(shelf.games()[0]).has_value());
  std::filesystem::remove_all(root);
}

TEST_CASE("The shelf's game gives the medium that its box art is found by", "[shelf][artwork]") {
  const auto root =
      std::filesystem::temp_directory_path() / ("vitrine-shelf-art-" + std::to_string(std::random_device{}()));
  std::filesystem::create_directories(root);
  ZipWriter zip;
  zip.add_text("notes.txt", "words");
  zip.add_text("disk/Game (1985)(Someone).tap", "the tape");
  write(root / "Game.zip", zip.finish());
  write(root / "Other (1986)(Someone).tap", as_bytes("another"));
  write(root / "words.txt", as_bytes("words"));

  const auto inside = first_medium(root / "Game.zip");
  REQUIRE(inside.has_value());
  CHECK(inside->name == "Game (1985)(Someone).tap");
  CHECK(inside->data.size() == 8);
  const auto alone = first_medium(root / "Other (1986)(Someone).tap");
  REQUIRE(alone.has_value());
  CHECK(alone->name == "Other (1986)(Someone).tap");
  CHECK_FALSE(first_medium(root / "words.txt").has_value());
  std::filesystem::remove_all(root);
}

TEST_CASE("The shelf knows an EXL 100's disk by ExelDOS's marks, and a Thomson's .fd from it", "[shelf]") {
  auto disk = std::vector<std::uint8_t>(655'360);
  std::ranges::copy(bytes(std::string_view("\xA5\x5A\x55\xAA\x00\xFF", 6)), disk.begin());
  CHECK(recognise("g/x.fd", "x.fd", disk, disk.size()).machines.front().core == "thomson");
  std::ranges::copy(bytes("\xD0\x0D"), disk.begin() + 512);
  const auto r = recognise("g/x.fd", "x.fd", disk, disk.size());
  REQUIRE(r.known());
  CHECK((r.machines.front().core == "exl100" && r.machines.front().preset == "exl100-disk"));
}

TEST_CASE("The shelf knows a Color Computer's disk by its directory, or OS-9's first sector", "[shelf]") {
  const auto folder = std::filesystem::temp_directory_path() / "vitrine_shelf_disk_basic";
  constexpr std::size_t kTrack = 18 * 256;
  std::vector<std::uint8_t> disk(35 * kTrack, 0xFF);
  const std::size_t directory = 17 * kTrack + 512;
  std::ranges::copy(std::string_view("GAME    BIN\x02\0\0\0\x10", 16),
                    disk.begin() + static_cast<std::ptrdiff_t>(directory));
  const auto machine = [&](std::string_view name) {
    const auto path = folder / std::filesystem::path(name);
    write(path, std::as_bytes(std::span(disk)));
    const auto found = recognise_file(path);
    return found && found->known() ? found->machines.front().core + ":" + found->machines.front().preset
                                   : std::string();
  };
  CHECK(machine("game.dsk") == "dragon:coco");
  CHECK(machine("game (Coco 3).dsk") == "dragon:coco3");
  disk[1000] = 0xB7; // STA $FF99, the third model's video mode
  disk[1001] = 0xFF;
  disk[1002] = 0x99;
  CHECK(machine("game.dsk") == "dragon:coco3");
  const std::string fast("\0\x10\0\0\0\xA5\xFF\x36\x2C\xAB\x36\x01\0TETRIS\xFF\x3D\x01\0\0\0\0", 26);
  for (const auto& [bytes, preset] : {std::pair{fast, "galaksija:galaksija-plus"},
                                      std::pair{std::string("\0\x05\0\0\0\xA5\x36\x2C\xAE\x36", 10), "galaksija:"}}) {
    const auto tape = folder / "tape.gtp";
    write(tape, std::as_bytes(std::span(bytes)));
    const auto found = recognise_file(tape);
    REQUIRE((found && found->known()));
    CHECK(found->machines.front().core + ":" + found->machines.front().preset == preset);
  }
  disk[directory + 2] = 0x01; // no name has this
  CHECK(!machine("game.dsk").starts_with("dragon"));
  std::ranges::copy(std::string_view("\0\x02\x76\x12", 4), disk.begin()); // 630 sectors
  disk[0x11] = 0;
  disk[0x12] = 18;
  CHECK(machine("game.dsk") == "dragon:coco3");
  std::filesystem::remove_all(folder);
}

TEST_CASE("A tape that names no machine still tells which model of the user's it wants", "[shelf][apple2]") {
  // Integer BASIC, which only the first Apple II has: a record of two bytes, its length, and then the program
  constexpr double kRate = 44100;
  std::vector<std::uint8_t> sound;
  bool high = false;
  double end = 0;
  const auto half = [&](double microseconds) {
    end += microseconds * kRate / 1e6;
    sound.resize(static_cast<std::size_t>(end), high ? 0xE0 : 0x20);
    high = !high;
  };
  const auto record = [&](std::vector<std::uint8_t> data) {
    for (int i = 0; i < 4000; ++i) {
      half(650);
    }
    half(200);
    half(250);
    data.push_back(std::accumulate(data.begin(), data.end(), std::uint8_t{0xFF}, std::bit_xor<std::uint8_t>{}));
    for (const auto byte : data) {
      for (int bit = 7; bit >= 0; --bit) {
        const double length = (byte >> bit & 1) != 0 ? 500 : 250;
        half(length);
        half(length);
      }
    }
    half(650);
  };
  record({0x40, 0x00});
  record(std::vector<std::uint8_t>(0x40, 0x11));
  std::vector<std::uint8_t> wav(44);
  std::ranges::copy(
      std::string_view("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x44\xAC\0\0\x44\xAC\0\0\1\0\x08\0data\0\0\0\0", 44),
      wav.begin());
  for (int i = 0; i < 4; ++i) {
    wav[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((sound.size() + 36) >> (8 * i));
    wav[40 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(sound.size() >> (8 * i));
  }
  wav.insert(wav.end(), sound.begin(), sound.end());

  const auto dir = std::filesystem::temp_directory_path() / "vitrine-shelf-named";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  write(dir / "tape.wav", std::as_bytes(std::span(wav)));
  CHECK_FALSE(recognise_file(dir / "tape.wav", true));
  CHECK(preset_of_file(dir / "tape.wav", "apple2") == "ii");
  CHECK(preset_of_file(dir / "tape.wav", "jupace").empty());
  std::filesystem::remove_all(dir);
}

} // namespace vitrine::host
