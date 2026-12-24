// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "devices/storage/tape/formats/dai_tape/dai_tape.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "emu/core.h"
#include "host/session.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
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
class Keyboard final : public emu::Core {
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

} // namespace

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
  CHECK(typed(keys, "", "{Play}{Tape}a") == "4:Key A 4:");
  // a PC's colon is a shifted semicolon, whatever other machines' twos and eights give
  Keyboard pc{"Key Left Shift", "Key ;", "Key 8", "Key \\"};
  CHECK(typed(pc, "ibmpc", ":") == "2:Key Left Shift 4:Key Left Shift,Key ; 1:Key Left Shift 4:");
  CHECK(typed(pc, "ibmpc", "*") == "2:Key Left Shift 4:Key Left Shift,Key 8 1:Key Left Shift 4:");
  CHECK(typed(pc, "ibmpc", "|") == "2:Key Left Shift 4:Key Left Shift,Key \\ 1:Key Left Shift 4:");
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

TEST_CASE("What loads a tape or a disk is told by what is on it", "[typing]") {
  // a Dragon's machine code and BASIC
  const auto code = bytes(std::string_view("\x55\x3C\x00\x0FGAME    \x02\x00\x00\x00\x00\x00\x00", 19));
  auto basic = code;
  basic[12] = 0;
  CHECK(loading("dragon", "a.cas", code).starts_with("~150CLOADM:EXEC\n"));
  CHECK(loading("dragon", "a.cas", basic).ends_with("{Tape}RUN\n"));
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
  CHECK(loading("trs80", "a.cas", system, {{"model", "LNW80"}}).starts_with("~150\n~200SYSTEM\n"));
  // a NewBrain's tape stands still for longer; its expansion has a menu first
  CHECK(loading("newbrain", "a.bas", {}) == "~450LOAD\n{Play}{Tape*400}RUN\n");
  CHECK(loading("newbrain", "a.nbb", {}, {{"expansion", "true"}}).starts_with("~450\n~150LOAD\n"));
  // a BK-0010's monitor starts the disk's ROM, and its programs start themselves
  CHECK(loading("bk", "a.bkd", {}) == "~250S160000\n");
  CHECK(loading("bk", "a.bin", {}).empty());
  CHECK(loading("uknc", "a.dsk", {}) == "~250{1}\n");
  CHECK(loading("uknc", "a.bin", {}) == "~250{2}\n");
  CHECK(loading("uknc", "a.wav", {}) == "~250{5}\n~50{Play}");
  CHECK(loading("bk", "a.img", {}, {{"model", "bk-0011m"}}).empty());
  // a Pasopia asks its questions first, the 7 one more
  CHECK(loading("pasopia", "a.wav", {}) == "~300\n~100\n~150CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("pasopia", "a.wav", {}, {{"model", "pasopia"}}) == "~300\n~150CLOAD\n{Play}{Tape}RUN\n");
  CHECK(loading("pasopia", "a.pac", {}).empty());
  // a Vector's boot ROM reads its disk and waits; a program in memory runs
  CHECK(loading("vector06", "a.fdd", {}) == "~100{Lock+Load}~200{Lock+Reset}");
  CHECK(loading("vector06", "a.rom", {}).empty());
  // a DAI's file says whether BASIC or the utility loads it
  const auto dai = [](char type, std::uint16_t address, std::uint16_t text) {
    const auto low = [](std::uint16_t value) { return static_cast<std::uint8_t>(value & 0xFF); };
    const auto high = [](std::uint16_t value) { return static_cast<std::uint8_t>(value >> 8); };
    std::vector<std::uint8_t> file{static_cast<std::uint8_t>(type), 0, 1, 0, 'A', 0, 0, 2, 0, low(address),
                                   high(address), 0, 0, 7, 0, 0, 0, 0, 0, low(text), high(text), 0, 0};
    file[3] = devices::dai_tape_check(std::span(file).subspan(1, 2));
    file[5] = devices::dai_tape_check(std::span(file).subspan(4, 1));
    file[8] = devices::dai_tape_check(std::span(file).subspan(6, 2));
    file[11] = devices::dai_tape_check(std::span(file).subspan(9, 2));
    file[14] = devices::dai_tape_check(std::span(file).subspan(12, 2));
    file[22] = devices::dai_tape_check(std::span(file).subspan(15, 7));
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
  // a Z 9001's BASIC, which has no name of its own in an SSS, and a program for the operating system
  CHECK(loading("kc87", "a.sss", bytes("\x10\x04")).find("CLOAD\"A\"\n") != std::string::npos);
  auto program = bytes(std::string_view("GO\0\0\0\0\0\0COM", 11));
  program.resize(256);
  CHECK(loading("kc87", "a.kcc", program) == "~120GO\n~20{Play}\n");
  CHECK(loading("kc87", "a.rom", program).empty());
  // a Model 100's listing by the serial port, its machine code from tape
  CHECK(loading("m100", "a.ba", {}) == "~120\n~60RUN\"COM:98N1E\"\n");
  CHECK(loading("m100", "a.co", {0x50, 0xC3, 1, 0, 0x52, 0xC3, 0xC9}) ==
        "~120\n~60CLEAR 256,50000\n~30RUNM\"CAS:\"\n{Play}");
  CHECK(loading("m100", "a.co", {0x50, 0xC3, 1, 0, 0, 0, 0xC9}) ==
        "~120\n~60CLEAR 256,50000\n~30CLOADM\n{Play}{Tape}~30CALL 50000\n");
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
    for (const auto bit : devices::spc1000_tape_bits(image)) {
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
}

} // namespace vitrine::host
