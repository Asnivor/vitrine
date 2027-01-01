// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Exercise the board through the same session and media slots as the frontend.
// Our cartridge fixes the bar positions. The local cases use real kernel timings.

#include "cores/shared/tests/test_machine.h"

#include "common/crc32.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

// Independent expectations from the clock-counted cartridge in tests/roms/uzebox.
constexpr int kWidth = 1440;
constexpr int kHeight = 240;
constexpr int kTestRow = 100;
constexpr int kBarStart = 120;
constexpr int kBarWidth = 160;
constexpr int kArithmeticResult = 0;
constexpr int kTimerResult = 16;
constexpr int kStartIndicator = 32;
constexpr int kTitleFrames = 180;
constexpr int kFlashSize = 65536;
constexpr int kRamSize = 4096;
constexpr int kSdFrames = 240;

bool audible(TestMachine& machine) {
  constexpr int kNoiseFloor = 32;
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > kNoiseFloor || value < -kNoiseFloor; });
}

TEST_CASE("Uzebox colour bars, timer, pads, PWM and replay", "[uzebox]") {
  TestMachine machine("uzebox", "");
  for (const auto& [control, binding] : machine.session().factory().default_bindings()) {
    INFO(control);
    CHECK_FALSE(vitrine::host::Binding::parse(binding).empty());
  }
  machine.run(1);
  CHECK(machine.lit_pixels() == 0);
  machine.insert_file("game", std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/uzebox/uzebox.bin");
  machine.run(4);
  CHECK(machine.peek(kArithmeticResult, "RAM") == 'A');
  CHECK(machine.peek(kTimerResult, "RAM") == 'T');
  CHECK(machine.peek(kStartIndicator, "RAM") == 255);
  CHECK(audible(machine));

  // The first three bars are red, green and blue. Only the final bar
  // changes on Start, and the change must reach every visible row.
  const auto bars = machine.picture();
  constexpr int kRedSample = kTestRow * kWidth + kBarStart;
  CHECK(bars[kRedSample] == 0xffff0000u);
  CHECK(bars[kRedSample + kBarWidth] == 0xff00ff00u);
  CHECK(bars[kRedSample + 2 * kBarWidth] == 0xff0000ffu);
  machine.run(1);
  CHECK(machine.rows_changed(bars) == 0);
  machine.press({"P1 Start"}, 3, 0);
  CHECK(machine.peek(kStartIndicator, "RAM") == 0);
  CHECK(machine.rows_changed(bars) == kHeight);
  check_replay(machine, 6, [](int) { return std::vector<std::string>{"P2 B"}; });
}

TEST_CASE("Uzebox validates game media and resets into Intel HEX", "[uzebox]") {
  TestMachine machine("uzebox", "");
  CHECK_THROWS(machine.insert("game", {1, 2}, "bad.uze"));
  CHECK_THROWS(machine.insert("game", {1, 2}, "bad.hex"));
  CHECK_THROWS(machine.insert("game", std::vector<std::uint8_t>(kFlashSize + 1), "big.bin"));

  // RJMP -1, followed by the Intel HEX end record.
  const std::string hex = ":02000000FFCF30\n:00000001FF\n";
  machine.insert("game", {hex.begin(), hex.end()}, "loop.hex");
  CHECK(machine.peek(1, "Flash") == 0xcf);
}

TEST_CASE("Uzebox .uze checks the program CRC32", "[uzebox]") {
  constexpr std::size_t kHeader = 512;
  std::vector<std::uint8_t> image(kHeader + 4);
  std::copy_n("UZEBOX", 6, image.begin());
  image[6] = 1;
  image[7] = 0;
  image[8] = 4;
  image[9] = 0;
  image[10] = 0;
  image[11] = 0;
  image[kHeader] = 1;
  image[kHeader + 1] = 2;
  image[kHeader + 2] = 3;
  image[kHeader + 3] = 4;
  const std::uint32_t correct = vitrine::crc32(std::span(image).subspan(kHeader));
  for (int byte = 0; byte < 4; ++byte) {
    image[334 + byte] = static_cast<std::uint8_t>(correct >> (byte * 8));
  }

  TestMachine machine("uzebox", "");
  machine.insert("game", image, "correct.uze");
  CHECK(machine.told().empty());
  CHECK(machine.peek(0, "Flash") == 1);

  image[334] ^= 1;
  machine.insert("game", image, "wrong.uze");
  CHECK(machine.told().find("damaged") != std::string::npos);

  for (int byte = 334; byte < 338; ++byte) {
    image[byte] = 0;
  }
  TestMachine without("uzebox", "");
  without.insert("game", image, "zero.uze");
  CHECK(without.told().empty());
}

TEST_CASE("Uzebox games generate a picture (local)", "[uzebox][local]") {
  for (auto file : {"megatris/megatris.bin", "arkanoid/arkanoid.bin", "bcdash/bc-dash.bin", "2048/2048.bin",
                    "airhockey/airhockey.bin", "atomix/atomix.bin", "smariod/super-mario-demo.bin",
                    "videod/video-demo.bin", "blockboy/blockboy.uze"}) {
    DYNAMIC_SECTION(file) {
      TestMachine machine("uzebox", "");
      machine.insert_file("game", kLocalData / "modern/uzebox" / file);
      bool sound = false;
      for (int frame = 0; frame < kTitleFrames; ++frame) {
        machine.run(1);
        sound |= audible(machine);
      }

      // These two games are silent during the opening sample.
      const auto title = machine.picture();
      std::set<std::uint32_t> colours(title.begin(), title.end());
      if (!std::string_view(file).starts_with("bcdash") && !std::string_view(file).starts_with("blockboy")) {
        CHECK(sound);
      }
      CHECK(colours.size() >= 2);
      machine.run(1);
      CHECK(machine.rows_changed(title) < kHeight);

      if (std::string_view(file).starts_with("megatris")) {
        // The kernel has formatted EEPROM with the Uzebox signature.
        constexpr int kSignatureLow = 0x5a;
        constexpr int kSignatureHigh = 0x55;
        constexpr int kGameplayRows = 180;
        CHECK(machine.peek(0, "EEPROM") == kSignatureLow);
        CHECK(machine.peek(1, "EEPROM") == kSignatureHigh);
        machine.press({"P1 Start"}, 8, 30);
        CHECK(machine.rows_changed(title) > kGameplayRows);
        check_replay(machine, 8, [](int) { return std::vector<std::string>{"P1 Right"}; });
      }
    }
  }
}

TEST_CASE("Uzebox SD demo reads sector zero (local)", "[uzebox][local]") {
  TestMachine machine("uzebox", "");
  machine.insert_file("game", kLocalData / "modern/uzebox/sdcardd/sd-card-demo.bin");

  // The SD demo leaves the first read in its sector buffer in SRAM.
  constexpr int kCardBytes = 1024 * 1024;
  std::vector<std::uint8_t> card(kCardBytes);
  const std::string marker = "VITRINE SECTOR ZERO";
  std::copy(marker.begin(), marker.end(), card.begin());
  machine.insert("sd", std::move(card), "sd.img");
  machine.run(kSdFrames);
  auto* ram = machine.session().core().service<vitrine::emu::MemoryDomains>()->main_memory();
  std::string bytes;
  for (int address = 0; address < kRamSize; ++address) {
    bytes += static_cast<char>(ram->peek(address));
  }
  CHECK(bytes.find(marker) != std::string::npos);
}

} // namespace
