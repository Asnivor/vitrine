// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CERBERUS as a whole: CAT's prompt and commands, both processors, the mailbox, the buzzer, the card, states.

#include "cores/cerberus/cat.h"
#include "cores/cerberus/programs.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/sd_card/fat32_card.h"
#include "devices/storage/sd_card/fat32_files.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kSecond = 60;
constexpr int kBoot = 4 * kSecond; // CAT's reset, jingle and prompt

std::uint8_t video_token(TestMachine& machine, int column, int row) {
  return machine.peek(static_cast<std::uint16_t>(0xF800 + row * 40 + column));
}

// Whether `text` stands on the token row of the screen (characters 32 to 126).
bool row_has(TestMachine& machine, int row, std::string_view text) {
  for (int column = 0; column + static_cast<int>(text.size()) <= 40; ++column) {
    bool same = true;
    for (std::size_t i = 0; i < text.size() && same; ++i) {
      same = video_token(machine, column + static_cast<int>(i), row) == static_cast<std::uint8_t>(text[i]);
    }
    if (same) {
      return true;
    }
  }
  return false;
}

// The controller button of a character: the letter keys are named in capitals.
std::string key_of(char c) {
  if (c == ' ') {
    return "Key Space";
  }
  if (c == '\n') {
    return "Key Enter";
  }
  if (c >= 'a' && c <= 'z') {
    c = static_cast<char>(c - 'a' + 'A');
  }
  return std::string("Key ") + c;
}

// Types a line at CAT's prompt, one character every few frames. A symbol that is shifted on a US keyboard is
// typed with Left Shift held.
void type_line(TestMachine& machine, std::string_view line) {
  for (const char c : line) {
    switch (c) {
    case '#': machine.press({"Key Left Shift", "Key 3"}, 2, 3); break;
    case '"': machine.press({"Key Left Shift", "Key '"}, 2, 3); break;
    default: machine.press({key_of(c)}, 2, 2); break;
    }
  }
  machine.run(30);
}

// A card of the maker's kind with the core's own chardefs, so that CAT starts its screen.
std::vector<std::uint8_t> boot_card() {
  const auto chardefs =
      cores::testing::read_file(std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware/cerberus/chardefs.bin");
  const std::vector<devices::CardFile> files{{"chardefs.bin", chardefs}};
  return devices::make_fat32_card(files);
}

// A Z80 program that marks the memory at 0300 and stops. Its first instruction, JP, is no 6502 opcode.
const std::vector<std::uint8_t> kZ80Mark{0xC3, 0x08, 0x02, 0x00, 0x00, 0x00, 0x3E, 0x5A, 0x32, 0x00, 0x03, 0x18, 0xFE};
// A 6502 one: LDA #$5A; STA $0300; JMP $0205.
const std::vector<std::uint8_t> k6502Mark{0xA9, 0x5A, 0x8D, 0x00, 0x03, 0x4C, 0x05, 0x02};

} // namespace

TEST_CASE("CERBERUS: a program's processor is told by following the 6502's instructions", "[cerberus]") {
  CHECK(cerberus::is_6502_program(k6502Mark));
  CHECK_FALSE(cerberus::is_6502_program(kZ80Mark));
  CHECK_FALSE(cerberus::is_card_image(kZ80Mark));
  // A card made of files starts a FAT32 volume.
  const std::vector<devices::CardFile> files{{"CHARDE~1.BIN", {1, 2, 3}}};
  CHECK(cerberus::is_card_image(devices::make_fat32_card(files)));
}

TEST_CASE("CERBERUS: Arduino's tone() gives a square wave of whole timer steps", "[cerberus]") {
  cerberus::Buzzer buzzer;
  buzzer.tone(440, 1000);
  // 16 MHz / 440 / 2 / 128 - 1 = 141: a half period of 142 timer ticks of 128 clocks each.
  const std::uint64_t half = 142u * 128u * 1007u; // in 640ths of a pixel clock
  int changes = 0;
  std::uint64_t first = 0;
  std::uint64_t last = 0;
  for (std::uint64_t t = 0; t < half * 880u / 640u + 60000; ++t) {
    if (buzzer.tick()) {
      if (changes == 0) {
        first = t;
      }
      last = t;
      ++changes;
    }
  }
  // 2 x frequency x duration / 1000 toggles, and the line then taken low.
  CHECK(changes == 880);
  CHECK(first + 1 == (half + 639) / 640);
  CHECK(last - first + 1 == (half * 879u + 639u) / 640u); // 879 half periods between the first and the last
  // 750 Hz, the click: 16 MHz / 750 / 2 / 64 - 1 = 165 -> 166 ticks of 64 clocks.
  buzzer.tone(750, 5);
  int clicks = 0;
  for (int t = 0; t < 140000; ++t) {
    clicks += buzzer.tick() ? 1 : 0;
  }
  CHECK(clicks == 8); // seven toggles (2 x 750 x 5 / 1000 - 1) and the line taken low after them
  buzzer.tone(0, 100); // silence changes nothing
  CHECK_FALSE(buzzer.sounding());
}

TEST_CASE("CERBERUS: both models boot to CAT's prompt", "[cerberus]") {
  for (const char* model : {"2100", "2080"}) {
    INFO(model);
    TestMachine machine("cerberus", model);
    check_controls(machine);
    // Without a card from the user it has one of its own, with the maker's files.
    machine.run(kBoot);
    // The prompt's '>' and the mode and speed line.
    CHECK(video_token(machine, 1, 28) == '>');
    CHECK(row_has(machine, 26, std::string("CERBERUS ") + model + ": "));
    CHECK(machine.lit_pixels() > 2000);
    if (std::string(model) == "2100") {
      CHECK(row_has(machine, 26, "Z80, 8 MHz"));
    } else {
      // The 2080's earlier BIOS comes up on the 6502 at 4 MHz with an empty EEPROM.
      CHECK(row_has(machine, 26, "6502, 4 MHz"));
    }
  }
}

TEST_CASE("CERBERUS: CAT's prompt takes its commands", "[cerberus]") {
  TestMachine machine("cerberus", "2100");
  machine.insert("sd", boot_card(), "card.img");
  machine.run(kBoot);
  // A typed line appears in the edit line, and cls clears the message row.
  machine.press({key_of('h')}, 2, 2);
  machine.run(10);
  CHECK(video_token(machine, 2, 28) == 'h');
  machine.press({"Key Down"}, 2, 2); // the down arrow clears the edit line
  machine.run(10);
  CHECK(video_token(machine, 1, 28) == '>');
  type_line(machine, "cls\n");
  CHECK(row_has(machine, 26, "Alright, done!"));
  // An unknown command is answered with the beep and its message.
  type_line(machine, "frobnicate\n");
  CHECK(row_has(machine, 26, "Darn, unrecognized command"));
  // The 0x command writes bytes and checks its checksum: A starts at 1, each byte adds to A and A adds to B:
  // A = 01+01+22+33 = 57, B = 02+24+57 = 7D.
  type_line(machine, "0x0250 01 22 33 #577d\n");
  CHECK(machine.peek(0x0250) == 0x01);
  CHECK(machine.peek(0x0251) == 0x22);
  CHECK(machine.peek(0x0252) == 0x33);
  // mode and speed: the command answers READY; the status line shows the mode and speed when a key is pressed
  const auto show_status = [&] {
    machine.press({"Key Down"}, 2, 2);
    machine.run(10);
  };
  type_line(machine, "6502\n");
  show_status();
  CHECK(row_has(machine, 26, "6502, 8 MHz"));
  type_line(machine, "slow\n");
  show_status();
  CHECK(row_has(machine, 26, "6502, 4 MHz"));
  type_line(machine, "z80\n");
  type_line(machine, "fast\n");
  show_status();
  CHECK(row_has(machine, 26, "Z80, 8 MHz"));
  // list shows the bytes at an address, a digit each
  type_line(machine, "list 250\n");
  CHECK(row_has(machine, 1, "0x250"));
  // the bytes stand at columns 12, 15, 18 and so on: 1, 22, 33, 0 ...
  CHECK(video_token(machine, 11, 1) == '1');
  CHECK(video_token(machine, 14, 1) == '2');
  CHECK(video_token(machine, 15, 1) == '2');
  CHECK(video_token(machine, 17, 1) == '3');
  // move and testmem run to their end
  type_line(machine, "move 250 252 0260\n");
  CHECK(machine.peek(0x0260) == 0x01);
  CHECK(machine.peek(0x0262) == 0x33);
  type_line(machine, "move 250 252 251\n");
  CHECK(row_has(machine, 26, "Oops, invalid address range!"));
}

TEST_CASE("CERBERUS: a program put on the card starts by itself on its processor", "[cerberus]") {
  for (const char* model : {"2100", "2080"}) {
    for (const bool z80 : {true, false}) {
      INFO(model << (z80 ? " Z80" : " 6502"));
      TestMachine machine("cerberus", model);
      machine.insert("sd", z80 ? kZ80Mark : k6502Mark, z80 ? "mark.bin" : "mark65.bin");
      const int frames = z80 ? 330 : 420;
      machine.run(frames);
      CHECK(machine.peek(0x0300) == 0x5A);
    }
  }
}

TEST_CASE("CERBERUS: the debugger follows whichever processor CAT has started", "[cerberus]") {
  for (const bool z80 : {true, false}) {
    INFO(std::string(z80 ? "Z80" : "65C02"));
    TestMachine machine("cerberus", "2100");
    machine.insert("sd", z80 ? kZ80Mark : k6502Mark, z80 ? "mark.bin" : "mark65.bin");
    // Before any program has run there is no processor for the debugger to look at.
    CHECK(machine.session().core().service<emu::ExecHooks>() == nullptr);
    machine.run(z80 ? 330 : 420);
    auto* debuggable = machine.session().core().service<emu::Debuggable>();
    auto* disassembler = machine.session().core().service<emu::Disassembler>();
    auto* hooks = machine.session().core().service<emu::ExecHooks>();
    REQUIRE(debuggable != nullptr);
    REQUIRE(disassembler != nullptr);
    REQUIRE(hooks != nullptr);
    const std::string wanted = z80 ? "Z80" : "65C02";
    CHECK(disassembler->cpu_name() == wanted);
    CHECK(disassembler->pc_register() == "PC");
    std::uint64_t pc = 0;
    for (const auto& reg : debuggable->registers()) {
      if (reg.name == "PC") {
        pc = reg.value;
      }
    }
    CHECK(pc >= 0x0205);
    CHECK(pc < 0x0300);
    CHECK_FALSE(disassembler->disassemble(pc).text.empty());
    int seen = 0;
    hooks->set_exec_hook([&seen](std::uint64_t) { ++seen; });
    machine.run(2);
    CHECK(seen > 100);
    hooks->set_exec_hook(std::function<void(std::uint64_t)>{});
  }
}

TEST_CASE("CERBERUS: a card is written and read back", "[cerberus]") {
  TestMachine machine("cerberus", "2100");
  machine.insert("sd", boot_card(), "card.img");
  machine.run(kBoot);
  CHECK(row_has(machine, 26, "Z80, 8 MHz"));
  type_line(machine, "0x0300 11 22 33 44\n");
  type_line(machine, "save 300 303 saved.bin\n");
  CHECK(row_has(machine, 26, "Alright, done!"));
  // The card's image now holds the file, as the media bay writes it out.
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  auto written = bay->written(0, 0);
  REQUIRE(written.has_value());
  const auto image = devices::DiskImage::open(std::move(written->image));
  const auto saved = devices::read_fat32_file(*image, "saved.bin", 16);
  REQUIRE(saved.size() == 4);
  CHECK(saved[0] == 0x11);
  CHECK(saved[3] == 0x44);
  // And CAT reads it back into other memory.
  type_line(machine, "0x0310 00 00 00 00\n");
  type_line(machine, "load saved.bin 0310\n");
  CHECK(machine.peek(0x0310) == 0x11);
  CHECK(machine.peek(0x0313) == 0x44);
  // A file that is not there, and one that is already there.
  type_line(machine, "load nothere.bin 0310\n");
  CHECK(row_has(machine, 26, "Oops, file doesn't seem to exist"));
  type_line(machine, "save 300 303 saved.bin\n");
  CHECK(row_has(machine, 26, "The file already exists!"));
  // del removes it, and dir shows the card's root.
  type_line(machine, "del saved.bin\n");
  CHECK(row_has(machine, 26, "Alright, done!"));
  type_line(machine, "dir\n");
  CHECK(row_has(machine, 26, "Alright, done!"));
}

TEST_CASE("CERBERUS: a state saved while a program runs replays the same", "[cerberus]") {
  TestMachine machine("cerberus", "2100");
  // The program keeps writing to the screen, so the picture shows the speed of both processors.
  const std::vector<std::uint8_t> program{
      0x3E, 0x00,             // LD A,0
      0x32, 0x00, 0xF8,       // LD (F800),A
      0x3C,                   // INC A
      0x18, 0xFA};            // JR back to the store
  machine.insert("sd", program, "spin.bin");
  cores::testing::check_replay(machine, 700, [](int) { return std::vector<std::string>{}; });
}

TEST_CASE("CERBERUS: the 2080 and 2100 in play", "[cerberus][local]") {
  const auto card = cores::testing::kLocalData / "cerberus/card";
  if (!std::filesystem::exists(card / "cellz80.bin")) {
    SKIP("Local software is missing");
  }
  // The cellular automatons fill the screen by themselves; the typewriters show the keys pressed.
  for (const auto& name : {"cellz80.bin", "cell6502.bin"}) {
    INFO(name);
    TestMachine machine("cerberus", "2100");
    machine.insert_file("sd", card / name);
    machine.run(kBoot + 3 * kSecond);
    const auto before = machine.picture();
    machine.run(kSecond);
    CHECK(machine.picture() != before);
    machine.press({"Key F12"}, 4, 30); // back to CAT's prompt
    machine.run(kSecond);
    CHECK(row_has(machine, 26, "CERBERUS 2100: "));
  }
  for (const auto& name : {"typez80.bin", "type6502.bin"}) {
    INFO(name);
    TestMachine machine("cerberus", "2100");
    machine.insert_file("sd", card / name);
    machine.run(kBoot + 3 * kSecond);
    const auto before = machine.picture();
    machine.press({"Key A"}, 4, 10);
    machine.run(kSecond);
    CHECK(machine.picture() != before);
  }
  // BBC BASIC, from the card, runs a listing.
  {
    TestMachine machine("cerberus", "2100");
    machine.insert_file("sd", card / "cube.bbc");
    machine.run(kBoot + 6 * kSecond);
    CHECK(machine.lit_pixels() > 500);
  }
}
