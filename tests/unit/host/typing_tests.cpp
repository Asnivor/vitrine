// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "emu/core.h"
#include "host/session.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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

TEST_CASE("A PC's disk has DOS on it or needs it, and its program is found by name", "[typing]") {
  struct File {
    std::string_view name; // eight letters and three
    std::string_view contents;
  };
  // 360 KB: the boot sector's parameters, two tables of two sectors, 112 entries, and a cluster of 1 KB to a file
  const auto disk = [](const std::vector<File>& files) {
    std::vector<std::uint8_t> d(368640);
    constexpr std::array<std::uint8_t, 19> kParameters{0x00, 0x02, 2, 1, 0, 2, 112, 0, 0xD0, 0x02,
                                                       0xFD, 2,    0, 9, 0, 2, 0,   0, 0};
    std::ranges::copy(kParameters, d.begin() + 11);
    constexpr std::size_t kTable = 512, kFolder = 5 * 512, kData = 12 * 512, kCluster = 1024;
    std::vector<unsigned> entries{0xFFD, 0xFFF};
    for (std::size_t i = 0; i < files.size(); ++i) {
      std::ranges::copy(files[i].name, d.begin() + static_cast<std::ptrdiff_t>(kFolder + i * 32));
      d[kFolder + i * 32 + 26] = static_cast<std::uint8_t>(i + 2);
      d[kFolder + i * 32 + 28] = static_cast<std::uint8_t>(files[i].contents.size());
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
  };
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
  // a Lynx's its name and type
  CHECK(loading("lynx", "a.tap", bytes("\"PENGO\"M..")).find("MLOAD\"PENGO\"") != std::string::npos);
  // the model decides on a Spectrum
  CHECK(loading("zxspectrum", "a.tzx", {}, {{"machine", "ZXSpectrum48"}}).find("J\"\"\n") != std::string::npos);
  CHECK(loading("zxspectrum", "a.tzx", {}, {{"machine", "ZXSpectrum128"}}) == "~160\n{Play}");
  // a CPC with a drive is sent to its tape first
  CHECK(loading("amstradcpc", "a.cdt", {}, {{"machine", "CPC6128"}}).starts_with("~150|TAPE\nRUN\"\n"));
  CHECK(loading("amstradcpc", "a.cdt", {}, {{"machine", "CPC464"}}).starts_with("~150RUN\"\n"));
  // and those that start by themselves are left alone
  CHECK(loading("amiga", "a.adf", {}).empty());
  CHECK(loading("c64", "a.d64", {}).empty());
}

} // namespace vitrine::host
