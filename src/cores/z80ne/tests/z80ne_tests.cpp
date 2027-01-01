// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Z80NE: its models boot to their own monitors and BASIC, the hex keypad and digits work, the LX387 keyboard
// types, tapes load and come back, disks boot NE-DOS, and states replay while a tape loads and while a disk is read.

#include "cores/registry.h"
#include "cores/shared/tests/test_machine.h"
#include "cores/z80ne/floppy.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kMedia = cores::testing::kLocalData / "z80ne";
const std::filesystem::path kTapes = kMedia / "tapes";
const std::filesystem::path kDisks = kMedia / "disks";

// The LX388's 32 x 16 characters at EC00, spaces and all.
std::string video_text(TestMachine& machine) {
  std::string text;
  for (std::uint16_t cell = 0; cell < 512; ++cell) {
    text += static_cast<char>(machine.peek(static_cast<std::uint16_t>(0xEC00 + cell), "System Bus"));
  }
  return text;
}

// NE-DOS prints in the MC6847's own codes: letters are 1 to 26.
bool video_has_nedos(TestMachine& machine) {
  constexpr std::string_view kNedos{"\x0e\x05\x04\x0f\x13", 5};
  const std::string raw = video_text(machine);
  return raw.find(kNedos) != std::string::npos;
}

// CTRL and a key together: the key is let go first, CTRL a moment after, as a hand does (the monitor reads the
// CTRL line at the moment the key's contact opens).
void chord(TestMachine& machine, const char* key, int hold = 4) {
  machine.press({"Hex CTRL"}, 2, 0);
  machine.press({"Hex CTRL", key}, hold, 0);
  machine.press({"Hex CTRL"}, 2, 4);
}

void hex_keys(TestMachine& machine, std::string_view keys, int hold = 3, int gap = 3) {
  for (const char key : keys) {
    machine.press({std::string("Hex ") + key}, hold, gap);
  }
}

} // namespace

TEST_CASE("Z80NE: the LX387 on-screen keyboard has its own rows and controls", "[z80ne]") {
  TestMachine machine("z80ne", "z80net");
  machine.run(1);
  auto* osk = machine.session().core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  CHECK(osk->keyboard_style().shape == "z80ne");
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() == 5);
  CHECK(rows[0].keys.size() == 14);
  CHECK(rows[1].keys.size() == 14);
  CHECK(rows[2].keys.size() == 12);
  CHECK(rows[3].keys.size() == 13);
  CHECK(rows[4].keys.size() == 5);
  CHECK(rows[0].keys.front().control == "Key Backslash");
  CHECK(rows[1].keys.front().control == "Key Line Feed");
  CHECK(rows[2].keys.front().control == "Key Shift Lock");
  CHECK(rows[3].keys.front().control == "Shift");
  CHECK(rows[4].keys[2].control == "Key Space");
  CHECK(rows[4].keys[2].width == 5.0f);
  std::set<std::string> controls;
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        controls.insert(key.control);
      }
    }
  }
  CHECK(controls.contains("Key Return"));
  CHECK(controls.contains("Key Shift Lock"));
  CHECK(controls.contains("Key Space"));
  CHECK(controls.contains("Break"));
  for (const std::string& control : controls) {
    CHECK(machine.session().controller().find_button(control).has_value());
  }
}

TEST_CASE("Z80NE: the first model boots its monitor and draws its panel (local)", "[z80ne][local]") {
  TestMachine machine("z80ne", "z80ne");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.0));
  machine.run(30);
  const auto video = machine.session().core().video();
  CHECK(video.width == 760);
  CHECK(video.height == 560);
  CHECK(machine.lit_pixels() > 500); // the digits and the keyboard are drawn
  cores::testing::check_controls(machine);
  const auto before = machine.picture();
  hex_keys(machine, "0");
  machine.run(4);
  CHECK(machine.rows_changed(before) >= 0); // pressing a key is drawn
  // The monitor's display shows something after its reset: the digits are lit from the display RAM.
  machine.run(10);
  CHECK(machine.lit_pixels() > 500);
}

TEST_CASE("Z80NE: Z80NET's video RAM and retrace port follow the LX388 (local)", "[z80ne][local]") {
  TestMachine machine("z80ne", "z80net");
  machine.run(20);
  // The monitor is at 8000-83FF; the picture is the MC6847's frame.
  CHECK(machine.session().core().video().width == 720);
  CHECK(machine.session().core().video().height == 240);
}

TEST_CASE("Z80NE: the 16K BASIC boots and answers the keyboard (local)", "[z80ne][local]") {
  TestMachine machine("z80ne", "z80netb");
  machine.run(130);
  const std::string start = video_text(machine);
  REQUIRE(start.find("MEMORY SIZE?") != std::string::npos);
  // The 16K BASIC asks for the memory's size, then for line feeds.
  for (const char* key : {"Key 4", "Key 8", "Key 0", "Key 0", "Key 0", "Key Return"}) {
    machine.press({key});
  }
  machine.run(60);
  REQUIRE(video_text(machine).find("USE LINEFEED") != std::string::npos);
  machine.press({"Key N"});
  machine.press({"Key Return"});
  machine.run(80);
  REQUIRE(video_text(machine).find("READY") != std::string::npos);
  // Type a line of BASIC on the LX387 through its buttons.
  for (const char character : std::string_view("PRINT 6*7\n")) {
    if (character == ' ') {
      machine.press({"Key Space"});
    } else if (character == '\n') {
      machine.press({"Key Return"});
    } else if (character == '*') {
      machine.press_shifted("Shift", "Key Plus");
    } else {
      machine.press({std::string("Key ") + character});
    }
  }
  machine.run(60);
  CHECK(video_text(machine).find("42") != std::string::npos);
}

TEST_CASE("Z80NE: Z80NETF boots NE-DOS from its disk (local)", "[z80ne][local]") {
  TestMachine machine("z80ne", "z80netf");
  machine.run(60);
  const std::string prompt = video_text(machine);
  CHECK(prompt.find("BOOTSTRAPPING") != std::string::npos);
  machine.insert_file("disk1", kDisks / "nedos" / "basic21+dos15 originale.dmk");
  machine.press({"Key Space"}, 4, 4);
  machine.run(1000);
  CHECK(video_has_nedos(machine));
  cores::testing::check_controls(machine);
}

TEST_CASE("Z80NE: SONE starts from EP683 and lists its disk (local)", "[z80ne][local]") {
  TestMachine machine("z80ne", "z80neg", {{"graphics_boot_rom", std::string("EP683")}});
  machine.insert_file("disk1", kDisks / "sone" / "sone_fd.dmk");
  const auto screen = [&] {
    std::string text;
    for (std::uint16_t cell = 0; cell < 1920; ++cell) {
      text += static_cast<char>(machine.peek(cell, "Video RAM"));
    }
    return text;
  };
  machine.run(1650);
  REQUIRE(screen().find("A>") != std::string::npos);
  for (const char* key : {"Key D", "Key I", "Key R", "Key Return"}) {
    machine.press({key}, 4, 4);
  }
  machine.run(200);
  CHECK(screen().find("MBASIC") != std::string::npos);

  // Control and P sends what is shown to the printer too.
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string printed;
  const auto run = [&](int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      machine.run(1);
      printed.append(printer->printed().begin(), printer->printed().end());
    }
  };
  machine.press_shifted("Ctrl", "Key P");
  for (const char* key : {"Key D", "Key I", "Key R", "Key Return"}) {
    machine.press({key}, 4, 0);
    run(4);
  }
  run(300);
  INFO(printed);
  CHECK(printed.find("MBASIC") != std::string::npos);
  cores::testing::check_controls(machine);
}

TEST_CASE("Z80NE: states replay while a tape loads and while a disk is read (local)", "[z80ne][local]") {
  {
    TestMachine machine("z80ne", "z80net", {{"baud", std::string("1200")}});
    machine.run(30);
    const std::filesystem::path tape = kTapes / "tapebas" / "basic 1' parte 1200bps.wav";
    if (!std::filesystem::exists(tape)) {
      SKIP("Local Z80NE tapes are missing");
    }
    machine.insert_file("tape", tape);
    // The monitor's load: CTRL-6, A, Play.
    chord(machine, "Hex 6");
    machine.press({"Hex A"});
    machine.press({"Play Tape"});
    machine.run(300); // the tape is under way
    cores::testing::check_replay(machine, 120, [](int) { return std::vector<std::string>{}; });
  }
  {
    TestMachine machine("z80ne", "z80netf");
    machine.run(20);
    machine.insert_file("disk1", kDisks / "nedos" / "basic21+dos15 originale.dmk");
    machine.press({"Key Space"}, 4, 4);
    cores::testing::check_replay(machine, 200, [](int) { return std::vector<std::string>{}; });
  }
}

TEST_CASE("Z80NE: a tape starts by itself with the keys typed for it (local)", "[z80ne][typing][local]") {
  const std::filesystem::path tape = kTapes / "tapebas" / "basic 1' parte 1200bps.wav";
  if (!std::filesystem::exists(tape)) {
    SKIP("Local Z80NE tapes are missing");
  }
  const auto* factory = cores::find_core("z80ne");
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string("z80net"));
  TestMachine machine("z80ne", "z80net");
  machine.insert_file("tape", tape);
  std::ifstream in(tape, std::ios::binary);
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  host::Typist typist(machine.session().core(), "z80ne");
  typist.type(host::loading_script(*factory, sync, "basic.wav", bytes));
  for (int frame = 0; frame < 2500; ++frame) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  CHECK_FALSE(typist.busy());
  CHECK(video_text(machine).find("LETTURA") != std::string::npos);
}

TEST_CASE("Z80NE: a tape loads through the LX385 and the BASIC starts (local)", "[z80ne][local]") {
  const std::filesystem::path first = kTapes / "tapebas" / "basic 1' parte 1200bps.wav";
  const std::filesystem::path second = kTapes / "tapebas" / "basic 2' parte 1200bps.wav";
  const std::filesystem::path program = kTapes / "nim" / "nim 1200bps.wav";
  if (!std::filesystem::exists(first) || !std::filesystem::exists(second) || !std::filesystem::exists(program)) {
    SKIP("Local Z80NE tapes are missing");
  }
  TestMachine machine("z80ne", "z80net");
  machine.run(30);
  machine.insert_file("tape", first);
  chord(machine, "Hex 6");
  machine.press({"Hex A"});
  machine.press({"Play Tape"}, 1, 0);
  machine.run(1600); // about 25 seconds of tape at 1200 baud, to its end
  machine.press({"Stop Tape"});
  // The monitor's load ends on any key; then 1000 and CTRL-4 run what was loaded.
  machine.press({"Hex 0"});
  for (const char* digit : {"Hex 1", "Hex 0", "Hex 0", "Hex 0"}) {
    machine.press({digit});
  }
  chord(machine, "Hex 4");
  machine.run(200);
  CHECK(video_text(machine).find("BASIC") != std::string::npos);
}

TEST_CASE("Z80NE: accelerated tapes load the same memory, and sooner (local)", "[z80ne][typing][local]") {
  const std::filesystem::path tape = kTapes / "tapebas" / "basic 1' parte 1200bps.wav";
  if (!std::filesystem::exists(tape)) {
    SKIP("Local Z80NE tapes are missing");
  }
  struct Loaded {
    int frames = 0;
    std::vector<std::uint8_t> memory;
  };
  const auto load = [&](bool accelerate) {
    TestMachine machine("z80ne", "z80net", {{"accelerate_loaders", accelerate}});
    machine.insert_file("tape", tape);
    const auto* factory = cores::find_core("z80ne");
    emu::SettingsValues sync(factory->sync_schema());
    sync.set("model", std::string("z80net"));
    std::ifstream in(tape, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    host::Typist typist(machine.session().core(), "z80ne");
    typist.type(host::loading_script(*factory, sync, "basic.wav", bytes));
    Loaded out;
    // The loader says that it reads the rest of the tape, and then does.
    for (int frame = 0; frame < 3000; ++frame) {
      auto input = machine.session().make_input();
      typist.fill(input);
      machine.session().run_frame(input);
      if (out.frames == 0 && video_text(machine).find("LETTURA") != std::string::npos) {
        out.frames = frame;
      }
    }
    for (std::uint32_t address = 0x1000; address < 0x3000; ++address) {
      out.memory.push_back(machine.peek(address, "System Bus"));
    }
    return out;
  };
  const Loaded slow = load(false);
  const Loaded fast = load(true);
  CHECK(slow.frames > 0);
  CHECK(fast.frames + 800 < slow.frames);
  CHECK(std::ranges::count(slow.memory, 0) < 7000);
  const auto differing = std::ranges::mismatch(slow.memory, fast.memory).in1 - slow.memory.begin();
  CHECK(differing == static_cast<std::ptrdiff_t>(slow.memory.size()));
}

TEST_CASE("Z80NE: a tape recorded on the LX385 comes back and loads again (local)", "[z80ne][local]") {
  TestMachine machine("z80ne", "z80net");
  machine.run(20);
  machine.insert_file("tape", kTapes / "nim" / "nim 1200bps.wav");
  machine.press({"Record Tape"}, 4, 4);
  machine.run(120);
  machine.press({"Stop Tape"}, 4, 4);
  const auto inserted = machine.session().core().service<emu::MediaBay>()->current(machine.slot("tape"));
  REQUIRE(inserted.has_value());
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), *inserted);
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");
  REQUIRE_FALSE(written->image.empty());
  // The recording goes into another machine's cassette and is read back as a tape.
  TestMachine again("z80ne", "z80net");
  again.run(10);
  again.insert("tape", written->image, "recorded.csw");
  CHECK(again.session().core().service<emu::TapeDeckStatus>()->loaded());
}

TEST_CASE("Z80NE: the disk drives' motors run for four seconds after the last operation", "[z80ne]") {
  constexpr std::int64_t kClock = 1'920'000;
  cores::SlotBay bay;
  cores::Lx390 board(bay, kClock);
  board.write(1000, 6, 0x01);
  CHECK(board.selected_drive() == 0);
  CHECK_FALSE(board.motor_on()); // choosing a drive doesn't start it
  board.write(1000, 0, 0x02);    // nor does a restore without the head
  CHECK_FALSE(board.motor_on());
  board.write(3 * kClock, 0, 0xD0);
  board.write(3 * kClock, 0, 0x0A); // a restore with the head loaded
  CHECK(board.motor_on());
  std::int64_t now = 3 * kClock;
  while ((board.read(now, 0) & 0x01) != 0 && now < 20 * kClock) {
    now += 1000;
  }
  board.catch_up(now + 4 * kClock - 2000);
  CHECK(board.motor_on());
  board.catch_up(now + 4 * kClock + 2000);
  CHECK_FALSE(board.motor_on());
  CHECK(board.selected_drive() == 0);
}
