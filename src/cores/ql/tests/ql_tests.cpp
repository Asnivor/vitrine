// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/ql.h"
#include "cores/ql/tests/ql_machine.h"
#include "devices/rtc/mc146818/mc146818.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <ranges>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using ql::QlMachine;

constexpr std::string_view kModels[] = {"ql", "ql_us", "ql_de", "ql_es", "ql_it", "ql_gr", "ql_fr", "ql_se", "ql_fi"};
constexpr std::uint32_t kCode = 0x38000; // free memory once SuperBASIC is running
constexpr const char* kNoRoms = "The QL's ROMs are not in tests/data/local/firmware/ql";

// The 68008's cycles for each pass of a loop of `body` closed by DBRA D0, with interrupts off:
// the mean over 100 frames of loops of 64 passes, without each loop's last.
double cycles_per_pass(QlMachine& ql, const std::vector<std::uint16_t>& body, std::uint32_t where = kCode) {
  std::vector<std::uint16_t> code{0x41f9, 0x0003, 0x0000, // LEA $30000,A0
                                  0x43f9, 0x0003, 0x4000, // LEA $34000,A1
                                  0x703f};                // MOVEQ #63,D0
  const auto address = [&] { return static_cast<std::uint32_t>(where + code.size() * 2); };
  const auto loop = address();
  code.insert(code.end(), body.begin(), body.end());
  const auto back = static_cast<std::uint16_t>(loop - (address() + 2));
  code.insert(code.end(), {0x51c8, back}); // DBRA D0,loop
  const auto end = address();
  code.insert(code.end(), {0x6000, static_cast<std::uint16_t>(where - (end + 2))}); // BRA start
  auto* bus = ql.memory("System Bus");
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus->poke(where + i * 2, static_cast<std::uint8_t>(code[i] >> 8));
    bus->poke(where + i * 2 + 1, static_cast<std::uint8_t>(code[i]));
  }
  auto* debug = ql.service<emu::Debuggable>();
  std::uint64_t first = 0;
  std::uint64_t last = 0;
  std::uint64_t cycles = 0;
  int passes = 0;
  ql.service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t at) {
    if (at == loop) {
      last = debug->total_cycles();
      first = first == 0 ? last : first;
    } else if (at == end && first != 0) {
      cycles += last - first;
      passes += 63;
      first = 0;
    }
  });
  debug->set_register("SR", 0x2700);
  debug->set_register("PC", where);
  ql.run(100);
  ql.service<emu::ExecHooks>()->set_exec_hook({});
  REQUIRE(passes > 0);
  return static_cast<double>(cycles) / passes;
}

} // namespace

TEST_CASE("QL: every model starts SuperBASIC and obeys a typed line (local)", "[ql]") {
  const auto model = GENERATE(from_range(std::begin(kModels), std::end(kModels)));
  CAPTURE(model);
  QlMachine ql({{"model", std::string(model)}});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.start_basic();
  if (model == "ql_it") { // the Italian keyboard has its digits on SHIFT
    ql.type("POKE ");
    for (const char* digit : {"2", "2", "9", "3", "7", "6"}) {
      ql.press(std::string("Key ") + digit, true);
    }
    ql.type(",");
    ql.press("Key 7", true);
    ql.press("Key 7", true);
    ql.type("\n");
  } else if (model == "ql_fr") { // AZERTY: the comma is where the M was
    ql.type("POKE 229376m77\n");
  } else {
    ql.type("POKE 229376,77\n");
  }
  ql.run(20);
  CHECK(ql.peek(229376) == 77);
}

TEST_CASE("QL: every system ROM starts SuperBASIC (local)", "[ql]") {
  const auto [model, setting, rom] =
      GENERATE(table<std::string, std::string, std::string>({{"ql", "rom", "js"},
                                                             {"ql", "rom", "jm"},
                                                             {"ql", "rom", "ah"},
                                                             {"ql", "rom", "tb"},
                                                             {"ql", "rom", "minerva"},
                                                             {"ql_de", "rom_de", "mf"},
                                                             {"ql_se", "rom_se", "mgs113"},
                                                             {"ql_se", "rom_se", "mgs115"},
                                                             {"ql_de", "rom_de", "minerva"}}));
  CAPTURE(model, rom);
  QlMachine ql({{"model", model}, {setting, rom}});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.start_basic();
  ql.type("POKE 229376,77\n");
  ql.run(20);
  CHECK(ql.peek(229376) == 77);
}

TEST_CASE("QL: loops in its own RAM run at a real QL's speed (local)", "[ql]") {
  // Measured on a real QL as counts of 64 passes in 500 frames (docs/ql.md §2); each count has about 210 cycles
  // of the program's own.
  struct Loop {
    const char* name;
    std::vector<std::uint16_t> body;
    double count;
  };
  const Loop loop = GENERATE(Loop{"DBRA", {}, 33251}, Loop{"MOVE.B (A0)+,(A1)+", {0x12d8}, 17625},
                             Loop{"MOVE.B D4,(A1)+", {0x12c4}, 19867}, Loop{"MOVE.B (A0)+,D4", {0x1818}, 20316},
                             Loop{"MOVE.W (A0)+,(A1)+", {0x32d8}, 14231}, Loop{"MOVE.W D4,(A0)+", {0x30c4}, 17443});
  CAPTURE(loop.name);
  QlMachine ql({});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.start_basic();
  constexpr double kFiveHundredFrames = 500 * 149760.0;
  const double measured = (kFiveHundredFrames / loop.count - 210) / 64;
  CHECK(cycles_per_pass(ql, loop.body) == Catch::Approx(measured).epsilon(0.005));
}

TEST_CASE("QL: instructions in expansion RAM take the 68008 data sheet's times (local)", "[ql]") {
  struct Instruction {
    const char* name;
    std::vector<std::uint16_t> code;
    int cycles;
  };
  // MC68008 data sheet, instruction execution times. Expansion RAM is never held up, so they are exact.
  const Instruction instruction =
      GENERATE(Instruction{"NOP", {0x4e71}, 8}, Instruction{"MOVE.B D1,D2", {0x1401}, 8},
               Instruction{"MOVE.L D1,D2", {0x2401}, 8}, Instruction{"MOVEQ #0,D1", {0x7200}, 8},
               Instruction{"ADD.L D1,D2", {0xd481}, 12}, Instruction{"MOVE.B $50000,D1", {0x1239, 0x0005, 0x0000}, 28},
               Instruction{"MOVE.W $50000,D1", {0x3239, 0x0005, 0x0000}, 32},
               Instruction{"MOVE.L $50000,D1", {0x2239, 0x0005, 0x0000}, 40},
               Instruction{"MOVE.L D1,$50000", {0x23c1, 0x0005, 0x0000}, 40}, Instruction{"EXG D1,D2", {0xc342}, 10});
  CAPTURE(instruction.name);
  QlMachine ql({{"expansion", "ram256"}});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.start_basic(1100);
  constexpr int kDbra = 18;
  CHECK(cycles_per_pass(ql, instruction.code, 0x60000) == instruction.cycles + kDbra);
}

TEST_CASE("QL: a blank cartridge is formatted, saved to and started from (local)", "[ql]") {
  std::vector<std::uint8_t> image;
  {
    QlMachine ql({});
    if (!ql.ready()) {
      SKIP(kNoRoms);
    }
    ql.insert("mdv1", std::vector<std::uint8_t>(174930), "blank.mdv");
    ql.start_basic(420);
    ql.run(600);
    ql.type("format mdv1_test\n");
    ql.run(2500);
    ql.type("10 poke 229376,55\nsave mdv1_boot\n");
    ql.run(1500);
    const auto* bay = ql.service<emu::MediaBay>();
    const auto written = bay->written(0, bay->current(0).value());
    REQUIRE(written);
    CHECK(written->extension == "mdv");
    image = written->image;
  }
  QlMachine ql({});
  ql.insert("mdv1", image, "saved.mdv");
  ql.start_basic();
  ql.run(1100);
  CHECK(ql.peek(229376) == 55);
}

TEST_CASE("QL: a ROM cartridge starts with the machine (local)", "[ql]") {
  // The header QDOS looks for, no SuperBASIC words, and a routine that leaves its mark.
  std::vector<std::uint8_t> rom{0x4a, 0xfb, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0e, 0x00, 0x04, 'T',
                                'e',  's',  '\n', 0x13, 0xfc, 0x00, 0x42, 0x00, 0x02, 0x80, 0xff, // MOVE.B #$42,$280FF
                                0x4e, 0x75};
  QlMachine ql({});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  bool ran = false;
  ql.service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t at) { ran = ran || at == 0xc00e; });
  ql.insert("rom", rom, "test.rom");
  ql.run(420);
  CHECK(ran);
}

TEST_CASE("QL: QDOS finds all the memory fitted (local)", "[ql]") {
  const auto [expansion, top] = GENERATE(table<std::string, int>({{"none", 0x40000},
                                                                  {"ram128", 0x60000},
                                                                  {"ram256", 0x80000},
                                                                  {"ram512", 0xc0000},
                                                                  {"trump256", 0x80000},
                                                                  {"trump512", 0xc0000},
                                                                  {"trump768", 0x100000}}));
  CAPTURE(expansion);
  QlMachine ql({{"expansion", expansion}});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.run(1200);
  constexpr std::uint32_t kRamTop = 0x28020; // SV.RAMT
  CHECK((ql.peek(kRamTop) << 24 | ql.peek(kRamTop + 1) << 16 | ql.peek(kRamTop + 2) << 8 | ql.peek(kRamTop + 3)) ==
        top);
}

TEST_CASE("QL: the Trump Card formats, saves to and starts from a disk (local)", "[ql]") {
  const std::map<std::string, std::string> kCard{{"expansion", "trump256"}};
  std::vector<std::uint8_t> image;
  {
    QlMachine ql(kCard);
    if (!ql.ready()) {
      SKIP(kNoRoms);
    }
    ql.insert("flp1", std::vector<std::uint8_t>(737280), "blank.img");
    ql.start_basic(800);
    ql.run(600);
    ql.type("format flp1_test\n");
    ql.run(4600); // 160 tracks, each written and then checked
    ql.type("10 poke 229376,55\nsave flp1_boot\n");
    ql.run(600);
    const auto slot = ql.slot_index("flp1");
    const auto* bay = ql.service<emu::MediaBay>();
    const auto written = bay->written(slot, bay->current(slot).value());
    REQUIRE(written);
    CHECK(std::string(written->image.begin(), written->image.begin() + 4) == "QL5A");
    image = written->image;
  }
  QlMachine ql(kCard);
  ql.insert("flp1", image, "saved.img");
  ql.start_basic(800);
  ql.run(500);
  CHECK(ql.peek(229376) == 55);
}

TEST_CASE("QL: SER1 prints, and a lead to SER2 brings bytes in through the 8049 (local)", "[ql]") {
  QlMachine printing({{"ser1", "printer"}});
  if (!printing.ready()) {
    SKIP(kNoRoms);
  }
  printing.start_basic();
  printing.type("open#6,ser1\nprint#6,\"hello ql\"");
  std::string printed;
  printing.set("Key ENTER", true);
  for (int i = 0; i < 50; ++i) {
    printing.run(1);
    if (i == 3) {
      printing.set("Key ENTER", false);
    }
    for (const auto byte : printing.service<emu::Printer>()->printed()) {
      printed += static_cast<char>(byte);
    }
  }
  CHECK(printed.ends_with("llo ql\n"));

  QlMachine joined({{"ser1", "ser2"}});
  joined.start_basic();
  joined.type("open#5,ser2\nopen#6,ser1\nprint#6,\"m\"\npoke 229376,code(inkey$(#5,50))\n");
  joined.run(100);
  CHECK(joined.peek(229376) == 'm');
}

TEST_CASE("QL: the joysticks press the keys their sockets are wired to (local)", "[ql]") {
  QlMachine ql({});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.start_basic();
  ql.type("10 poke 229376,keyrow(1):poke 229377,keyrow(0)\n20 goto 10\nrun\n");
  ql.run(20);
  struct Contact {
    const char* control;
    int cursor_row;
    int function_row;
  };
  // QL User Guide, Keywords, KEYROW.
  for (const auto& [control, cursor_row, function_row] :
       {Contact{"P1 Left", 2, 0}, Contact{"P1 Up", 4, 0}, Contact{"P1 Right", 16, 0}, Contact{"P1 Fire", 64, 0},
        Contact{"P1 Down", 128, 0}, Contact{"P2 Up", 0, 1}, Contact{"P2 Left", 0, 2}, Contact{"P2 Down", 0, 8},
        Contact{"P2 Right", 0, 16}, Contact{"P2 Fire", 0, 32}}) {
    CAPTURE(control);
    ql.set(control, true);
    ql.run(10);
    CHECK(ql.peek(229376) == cursor_row);
    CHECK(ql.peek(229377) == function_row);
    ql.set(control, false);
    ql.run(10);
  }
}

TEST_CASE("QL: SDATE sets the clock and it goes on counting (local)", "[ql]") {
  QlMachine ql({});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.start_basic();
  const auto seconds = [&] {
    return ql.peek(0x18000) << 24 | ql.peek(0x18001) << 16 | ql.peek(0x18002) << 8 | ql.peek(0x18003);
  };
  ql.type("sdate 1990,1,2,3,4,5\n");
  ql.run(5);
  constexpr int kDays = 29 * 365 + 7 + 1; // 1961 to 1990 with its leap years, and 1 January
  const int set = kDays * 86400 + 3 * 3600 + 4 * 60 + 5;
  CHECK(seconds() == set);
  ql.run(501);
  CHECK(seconds() == set + 10);
}

TEST_CASE("QL: BEEP's pitch and length come from the 8049's program (local)", "[ql]") {
  // What the ROM's program makes of 13888 units; docs/ql.md has the figures. Nothing outside the core confirms them.
  struct Beep {
    int pitch;
    double hertz;
    double seconds;
  };
  const auto beep = GENERATE(Beep{0, 1100, 0.92}, Beep{20, 378, 0.70}, Beep{100, 103.7, 0.65});
  CAPTURE(beep.pitch);
  QlMachine ql({});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.start_basic();
  ql.type("beep 13888," + std::to_string(beep.pitch));
  ql.set("Key ENTER", true);
  std::vector<int> sound;
  for (int i = 0; i < 80; ++i) {
    ql.run(1);
    if (i == 3) {
      ql.set("Key ENTER", false);
    }
    const auto samples = ql.session().core().audio().samples;
    for (std::size_t s = 0; s < samples.size(); s += 2) {
      sound.push_back(samples[s]);
    }
  }
  const auto peak = std::ranges::max(sound);
  REQUIRE(peak > 3000);
  const auto loud = [&](int sample) { return std::abs(sample) > peak * 3 / 10; };
  const auto first = std::ranges::find_if(sound, loud) - sound.begin();
  const auto last = sound.size() - static_cast<std::size_t>(std::ranges::find_if(std::views::reverse(sound), loud) -
                                                            std::views::reverse(sound).begin());
  const double length = static_cast<double>(last - static_cast<std::size_t>(first)) / emu::kAudioSampleRate;
  std::vector<std::size_t> rises;
  for (auto i = static_cast<std::size_t>(first) + 1; i < last; ++i) {
    if (sound[i - 1] <= 0 && sound[i] > 0) {
      rises.push_back(i);
    }
  }
  REQUIRE(rises.size() > 2);
  const double hertz =
      static_cast<double>(rises.size() - 1) * emu::kAudioSampleRate / static_cast<double>(rises.back() - rises.front());
  CHECK(length == Catch::Approx(beep.seconds).epsilon(0.03));
  CHECK(hertz == Catch::Approx(beep.hertz).epsilon(0.03));
}

TEST_CASE("QL: the US machine starts at 60 Hz and goes to 50 Hz for a monitor (local)", "[ql]") {
  const auto [key, hertz, height] =
      GENERATE(table<const char*, double, int>({{"Key F1", 50.08, 288}, {"Key F2", 59.64, 240}}));
  CAPTURE(key);
  QlMachine ql({{"model", "ql_us"}});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.run(420);
  CHECK(ql.session().core().refresh_rate().to_double() == Catch::Approx(59.64).epsilon(0.001));
  ql.press(key);
  ql.run(30);
  CHECK(ql.session().core().refresh_rate().to_double() == Catch::Approx(hertz).epsilon(0.001));
  CHECK(ql.session().core().video().height == height);
}

TEST_CASE("QL: a state taken halfway replays to the same frames (local)", "[ql]") {
  const auto model = GENERATE(from_range(std::begin(kModels), std::end(kModels)));
  CAPTURE(model);
  QlMachine ql({{"model", std::string(model)}, {"expansion", "trump256"}, {"ser1", "ser2"}});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  // The state falls in the middle of a FORMAT, with the tape turning and half written.
  ql.insert("mdv1", std::vector<std::uint8_t>(174930), "blank.mdv");
  ql.insert("flp1", std::vector<std::uint8_t>(737280), "blank.img");
  ql.start_basic(800);
  ql.run(700);
  ql.press("Key F");
  ql.type("ORMAT MDV1");
  ql.press("Key F4"); // whatever the national keyboard has for an underscore, the machine must do the same twice
  ql.type("\n");
  ql.run(200);
  const auto state = ql.session().save_state();
  const auto replay = [&] {
    ql.type("PRINT 1\n");
    ql.run(200);
    return ql.session().digest();
  };
  const auto expected = replay();
  ql.session().load_state(state);
  CHECK(replay() == expected);
  CHECK(ql.session().save_state().size() > 0);
}

TEST_CASE("QL: a state restores a half-written cartridge (local)", "[ql]") {
  QlMachine ql({});
  if (!ql.ready()) {
    SKIP(kNoRoms);
  }
  ql.insert("mdv1", std::vector<std::uint8_t>(174930), "blank.mdv");
  ql.start_basic();
  ql.run(600);
  ql.type("format mdv1_test\n");
  ql.run(300);
  const auto state = ql.session().save_state();
  const auto finish = [&] {
    ql.run(2300);
    const auto* bay = ql.service<emu::MediaBay>();
    return bay->written(0, bay->current(0).value()).value().image;
  };
  const auto expected = finish();
  ql.session().load_state(state);
  CHECK(finish() == expected);
}

TEST_CASE("QL: software from each kind of medium starts (local)", "[ql]") {
  struct Title {
    const char* file;
    const char* slot;
    const char* expansion;
    const char* rom; // a ROM cartridge it needs
    const char* typed;
    bool eight_colours;
  };
  const Title title = GENERATE(Title{"dilwyn/vdrive/PACMAN.MDV", "mdv1", "none", nullptr, "", true},
                               Title{"dilwyn/vdrive/PUDGE.MDV", "mdv1", "none", nullptr, "", false},
                               Title{"dilwyn/other/quill163.mdv", "mdv1", "none", nullptr, "", false},
                               Title{"dilwyn/vdrive/Cavern.mdv", "mdv1", "none", "extracted/ql_cart/tk2/tk2_210.bin",
                                     "lrun mdv1_cavern_boot\n", true},
                               Title{"extracted/ql_flop/quill/qlquill.img", "flp1", "trump256", nullptr, "", false});
  CAPTURE(title.file);
  const auto image = ql::local_file(title.file);
  const auto rom = title.rom != nullptr ? ql::local_file(title.rom) : std::vector<std::uint8_t>();
  QlMachine ql({{"expansion", title.expansion}});
  if (!ql.ready() || image.empty() || (title.rom != nullptr && rom.empty())) {
    SKIP("Not in tests/data/local/ql");
  }
  if (!rom.empty()) {
    ql.insert("rom", rom, "tk2.rom");
  }
  ql.insert(title.slot, image, title.file);
  ql.start_basic(800);
  ql.run(1200);
  ql.type(title.typed);
  ql.run(1500);
  // SuperBASIC's white listing window is gone, and the display mode is the program's.
  const auto view = ql.session().core().video();
  CHECK(view.row(100)[60] != 0xffffffffu);
  constexpr std::uint32_t kDisplayMode = 0x28034; // SV.MCSTA
  CHECK(((ql.peek(kDisplayMode) & 8) != 0) == title.eight_colours);
}

namespace {

constexpr const char* kNoThor = "The CST Thor's ROM isn't in tests/data/local/firmware";

// The Thor's keys are a PC's.
void type_on_thor(QlMachine& thor, std::string_view text) {
  const auto press = [&](std::string_view key, bool shifted) {
    if (shifted) {
      thor.set("Key Left Shift", true);
      thor.run(3);
    }
    thor.set(key, true);
    thor.run(4);
    thor.set(key, false);
    thor.set("Key Left Shift", false);
    thor.run(4);
  };
  for (const char c : text) {
    if (c == '\n') {
      press("Key Enter", false);
    } else if (c == ' ') {
      press("Key Space", false);
    } else if (c == '"') {
      press("Key '", true);
    } else if (c == '_') {
      press("Key -", true);
    } else if (c == '*') {
      press("Key 8", true);
    } else {
      press(std::string("Key ") + static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c), false);
    }
  }
}

void start_thor(QlMachine& thor) {
  thor.run(1250);
  thor.set("Key F1", true);
  thor.run(4);
  thor.set("Key F1", false);
  thor.run(900);
}

std::unique_ptr<QlMachine> make_thor(std::map<std::string, std::string> settings) {
  settings["model"] = "thor8";
  try {
    auto thor = std::make_unique<QlMachine>(settings);
    return thor->ready() ? std::move(thor) : nullptr;
  } catch (const std::runtime_error&) {
    return nullptr;
  }
}

} // namespace

TEST_CASE("QL: the CST Thor keeps the clock chip's memory between sessions", "[ql]") {
  const auto thor = make_thor({});
  if (!thor) {
    SKIP(kNoThor);
  }
  auto* bus = thor->memory("System Bus");
  bus->poke(0xFFFFC0, 14);
  bus->poke(0xFFFF80, 0xA5);
  CHECK(bus->peek(0xFFFF80) == 0xA5);

  auto* save_ram = thor->service<emu::SaveRam>();
  REQUIRE(save_ram != nullptr);
  CHECK(save_ram->save_ram_name() == "Thor8-cmos");
  const auto kept = save_ram->save_ram();
  REQUIRE(kept.size() == devices::Mc146818::kRamSize);
  CHECK(kept[0] == 0xA5);

  const auto other = make_thor({});
  REQUIRE(other != nullptr);
  auto* restored = other->service<emu::SaveRam>();
  REQUIRE(restored != nullptr);
  restored->load_save_ram(kept);
  auto* other_bus = other->memory("System Bus");
  other_bus->poke(0xFFFFC0, 14);
  CHECK(other_bus->peek(0xFFFF80) == 0xA5);
  CHECK(restored->save_ram() == kept);
}

TEST_CASE("QL: the CST Thor formats its SCSI hard disk, and a state in the middle goes on alike (local)", "[ql]") {
  const auto thor = make_thor({{"hard_disk", "scsi"}});
  if (!thor) {
    SKIP(kNoThor);
  }
  constexpr std::size_t kBlocks = 41'820; // the Rodime RO652 that CST fitted
  thor->insert("win1", std::vector<std::uint8_t>(kBlocks * 512), "blank.img");
  start_thor(*thor);
  type_on_thor(*thor, "format \"win1_*vitrine\"\n");
  thor->run(150);
  const auto state = thor->session().save_state();
  const auto finish = [&] {
    thor->run(1500);
    const auto* bay = thor->service<emu::MediaBay>();
    return bay->written(thor->slot_index("win1"), 0).value().image;
  };
  const auto formatted = finish();
  const std::string_view text(reinterpret_cast<const char*>(formatted.data()), 32);
  CHECK(text.find("vitrine") != std::string_view::npos);
  thor->session().load_state(state);
  CHECK(finish() == formatted);
}

TEST_CASE("QL: the CST Thor starts a disk's boot program (local)", "[ql]") {
  const auto image = ql::local_file("dilwyn/flop/pawn.img");
  const auto thor = make_thor({});
  if (!thor || image.empty()) {
    SKIP(kNoThor);
  }
  thor->insert("flp1", image, "pawn.img");
  start_thor(*thor);
  thor->run(900);
  const auto view = thor->session().core().video();
  CHECK(view.row(100)[60] != 0xffffffffu); // BASIC's white window is gone
}

} // namespace vitrine::cores
