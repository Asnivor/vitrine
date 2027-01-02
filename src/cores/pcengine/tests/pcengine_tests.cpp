// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/pcengine/huc6202.h"
#include "cores/pcengine/hucard.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

namespace {
using namespace vitrine::cores::testing;
using vitrine::cores::pcengine::HuCard;

TEST_CASE("HuCard separate ROM selects and Fighter address banking", "[pcengine]") {
  HuCard card;
  std::vector<std::uint8_t> image(HuCard::kMaximum);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i >> 17);
  }
  card.insert(std::span(image).first(0x60000));
  CHECK(card.read(0x40000) == 0);
  CHECK(card.read(0x60000) == 1);
  CHECK(card.read(0xa0000) == 2);
  card.insert(std::span(image).first(0xc0000));
  CHECK(card.read(0xc0000) == 4);
  card.insert(image);
  card.write(0x1ff3, 0);
  CHECK(card.read(0) == 0);
  CHECK(card.read(0x80000) == 16);
}

TEST_CASE("HuCard battery windows and lock", "[pcengine]") {
  HuCard card;
  card.insert(std::vector<std::uint8_t>(8192));
  card.select(HuCard::Board::Populous);
  card.write(0x87fff, 12);
  CHECK(card.read(0x87fff) == 12);
  CHECK(card.read(0x88000) == 0);
  card.select(HuCard::Board::Tennokoe);
  card.write(0x80000, 44);
  card.write(0xf0000, 1);
  CHECK(card.read(0x80000) == 255);
  card.write(0x80000, 55);
  CHECK(card.read(0x82000) == 55);
  card.write(0xf0000, 0);
  CHECK(card.read(0x80000) == 255);
}

// CSH, map RAM and I/O, pulse CLR, then copy the two active-low halves to RAM.
std::vector<std::uint8_t> pad_rom() {
  std::vector<std::uint8_t> image(8192);
  constexpr std::uint8_t kCode[] = {0xd4, 0xa9, 0xf8, 0x53, 2,    0xa9, 0xff, 0x53, 1,    0xa9, 3,    0x8d,
                                    0,    0x10, 0xa9, 1,    0x8d, 0,    0x10, 0xad, 0,    0x10, 0x85, 0,
                                    0x9c, 0,    0x10, 0xad, 0,    0x10, 0x85, 1,    0x4c, 9,    0xe0};
  std::copy(std::begin(kCode), std::end(kCode), image.begin());
  image[8191] = 0xe0;
  return image;
}

TEST_CASE("CD interface supplies RAM and the expansion port bit", "[pcengine][pcecd]") {
  TestMachine machine("pcengine", "PCECD", {{"system_card", std::string("HuCard")}});
  machine.insert("cartridge", pad_rom(), "external.pce");
  machine.press({"P1 I"}, 1, 0);
  REQUIRE(machine.peek(1, "Work RAM") == 0x7e);
  REQUIRE(machine.peek(0, "BRAM") == 'H');
  REQUIRE(machine.peek(0, "CD RAM") == 0);
  check_replay(machine, 4, [](int) { return std::vector<std::string>{"P1 Run"}; });
}

TEST_CASE("TurboGrafx-CD starts Monster Lair with the host script and replays a load", "[pcengine][pcecd][local]") {
  const auto path = kLocalData / "consoles/pce/cd/Monster Lair (US).chd";
  if (!std::filesystem::exists(path)) {
    SKIP("Monster Lair is not installed");
  }
  TestMachine machine("pcengine", "TGCD");
  auto& session = machine.session();
  const auto name = path.filename().string();
  session.insert_media_file(1, path, name);
  const auto script = vitrine::host::loading_script(session.factory(), session.sync_settings(), name, {});
  REQUIRE_FALSE(script.empty());
  vitrine::host::Typist typist(session.core(), "pcengine");
  typist.type(script);
  auto input = session.make_input();
  for (int frame = 0; frame < 180; ++frame) {
    typist.fill(input);
    session.run_frame(input);
  }
  check_replay(machine, 6, [](int) { return std::vector<std::string>{}; });
  machine.run(80);
  const auto* ram = session.core().service<vitrine::emu::MemoryDomains>()->find("CD RAM");
  REQUIRE(ram != nullptr);
  int loaded = 0;
  for (int i = 0; i < 65536; ++i) {
    if (ram->peek(i)) {
      ++loaded;
    }
  }
  CHECK(loaded > 2048);
}

TEST_CASE("PC Engine pad lines, region, header and replay", "[pcengine]") {
  TestMachine machine("pcengine", "PCE");
  auto image = pad_rom();
  image.insert(image.begin(), 512, 0);
  machine.insert("cartridge", image, "test.pce");
  machine.press({"P1 I", "P1 Left"}, 1, 0);
  CHECK(machine.peek(0, "Work RAM") == 0xf7);
  CHECK(machine.peek(1, "Work RAM") == 0xfe);
  check_replay(machine, 4, [](int) { return std::vector<std::string>{"P1 II"}; });
  TestMachine usa("pcengine", "TG16");
  image = pad_rom();
  for (auto& value : image) {
    int reversed = 0;
    for (int i = 0; i < 8; ++i) {
      reversed |= ((value >> i) & 1) << (7 - i);
    }
    value = static_cast<std::uint8_t>(reversed);
  }
  usa.insert("cartridge", image, "test.pce");
  usa.run(1);
  CHECK(usa.peek(0, "Work RAM") == 0xbf);
}

TEST_CASE("TurboTap scans five pads through SEL and CLR", "[pcengine]") {
  TestMachine tap("pcengine", "PCE", {{"tap", true}});
  auto image = pad_rom();
  // Replace the final jump with four more button reads, clocking SEL between them.
  int offset = 32;
  for (std::uint8_t i = 2; i <= 5; ++i) {
    const std::uint8_t next[] = {0xa9, 1, 0x8d, 0, 0x10, 0x9c, 0, 0x10, 0xad, 0, 0x10, 0x85, i};
    for (auto byte : next) {
      image[offset++] = byte;
    }
  }
  image[offset++] = 0x4c;
  image[offset++] = 9;
  image[offset] = 0xe0;
  tap.insert("cartridge", image, "tap.pce");
  tap.press({"P2 I", "P3 II", "P4 Select", "P5 Run"}, 2, 0);
  for (int i = 2; i <= 5; ++i) {
    CHECK(tap.peek(static_cast<std::uint16_t>(i), "Work RAM") == (255 ^ (1 << (i - 2))));
  }
}

TEST_CASE("Memory Base 128: a program calls it, and its memory is kept", "[pcengine][memorybase]") {
  // Sends the call, lowest bit first, then 0 and 1, and keeps the port after each of the last two.
  std::vector<std::uint8_t> image = pad_rom();
  int offset = 19;
  const auto put = [&](std::initializer_list<std::uint8_t> bytes) {
    std::ranges::copy(bytes, image.begin() + offset), offset += static_cast<int>(bytes.size());
  };
  const auto send = [&](std::uint8_t bit) {
    put({0xa9, bit, 0x8d, 0, 0x10, 0xa9, static_cast<std::uint8_t>(bit | 2), 0x8d, 0, 0x10});
  };
  for (int i = 0; i < 8; ++i) {
    send(0xa8 >> i & 1);
  }
  send(0);
  put({0xad, 0, 0x10, 0x85, 0});
  send(1);
  put({0xad, 0, 0x10, 0x85, 1});
  put({0x80, 0xfe});
  TestMachine with("pcengine", "PCE", {{"memory_base", true}});
  with.insert("cartridge", image, "base.pce");
  with.run(2);
  CHECK((with.peek(0, "Work RAM") & 15) == 0);
  CHECK((with.peek(1, "Work RAM") & 15) == 4);
  auto saved = with.session().save_ram().value();
  saved[saved.size() - 128 * 1024 + 5] = 0x42;
  with.session().load_save_ram(saved);
  CHECK(with.peek(5, "Memory Base 128") == 0x42);

  TestMachine without("pcengine", "PCE");
  without.insert("cartridge", image, "base.pce");
  without.run(2);
  CHECK((without.peek(1, "Work RAM") & 15) != 4);
  without.session().load_save_ram(saved);
  CHECK((without.session().save_ram().value() == saved)); // its saves aren't lost while it is out

  TestMachine again("pcengine", "PCE", {{"memory_base", true}});
  again.session().load_save_ram(saved);
  CHECK(again.peek(5, "Memory Base 128") == 0x42);
  check_replay(with, 4, [](int) { return std::vector<std::string>{}; });
}

TEST_CASE("PC Engine mouse button and Avenue Pad signature", "[pcengine]") {
  TestMachine mouse("pcengine", "PCE", {{"pad", std::string("Mouse")}});
  mouse.insert("cartridge", pad_rom(), "mouse.pce");
  mouse.press({"Mouse Left"}, 1, 0);
  CHECK(mouse.peek(1, "Work RAM") == 0xfd);
  TestMachine six("pcengine", "PCE", {{"pad", std::string("Six")}});
  auto image = pad_rom();
  image[32] = 0x80;
  image[33] = 0xfe;
  six.insert("cartridge", image, "six.pce");
  six.press({"P1 IV"}, 1, 0);
  CHECK(six.peek(0, "Work RAM") == 0xf0);
  CHECK(six.peek(1, "Work RAM") == 0xfd);
}

TEST_CASE("PC Engine Bomberman '94 (local)", "[pcengine][local]") {
  TestMachine machine("pcengine", "PCE");
  machine.insert_file("cartridge", kLocalData / "consoles/pce/pce/bombmn94/bomberman '94 (japan).pce");
  machine.run(90);
  machine.press({"P1 Run"}, 6, 0);
  machine.run(500);
  CHECK(machine.lit_pixels() > 1000);
  check_replay(machine, 4, [](int) { return std::vector<std::string>{"P1 Run"}; });
}

TEST_CASE("PC Engine Battle Royale sees the timer borrow and US port (local)", "[pcengine][local]") {
  TestMachine machine("pcengine", "PCE");
  machine.insert_file("cartridge", kLocalData / "consoles/pce/tg16/batlroyl/battle royale (usa).pce");
  machine.run(240);
  CHECK(machine.lit_pixels() > 100);
}

TEST_CASE("PC Engine interrupted frames resume a long TII", "[pcengine]") {
  TestMachine machine("pcengine", "PCE");
  auto image = pad_rom();
  // Map every data page to work RAM except the code bank. A zero length
  // transfer at low speed spans thirteen frames. RAM holds its own copy.
  constexpr std::uint8_t kMove[] = {0xa9, 0xf8, 0x53, 0x7f, 0x73, 0, 0, 0, 0, 0, 0, 0xa9, 0x77, 0x85, 0, 0x80, 0xfe};
  std::copy(std::begin(kMove), std::end(kMove), image.begin());
  machine.insert("cartridge", image, "long.pce");
  machine.run(2);
  CHECK(machine.peek(0, "Work RAM") == 0);
  check_replay(machine, 14, [](int) { return std::vector<std::string>{}; });
  CHECK(machine.peek(0, "Work RAM") == 0x77);
}

TEST_CASE("HuC6202 windows and sprite priority", "[pcengine][sgx]") {
  vitrine::cores::pcengine::HuC6202 chip;
  std::array<std::uint16_t, 5> first{1, 2, 0x103, 4, 5};
  std::array<std::uint16_t, 5> second{6, 0x107, 8, 9, 10};
  chip.write(8, 0x71);
  chip.write(9, 0x23);
  chip.write(10, 64);
  chip.write(12, 68);
  chip.mix(first, second, 4);
  CHECK(first == std::array<std::uint16_t, 5>{1, 0x107, 0x103, 9, 10});
  chip.write(9, 0xbb);
  chip.mix(first, second, 4);
  CHECK(first[2] == 0x103);
  chip.write(12, 0);
  chip.mix(first, second, 4);
  CHECK(first[2] == 8);
}

TEST_CASE("SuperGrafx banks, indirect ST selection and replay", "[pcengine][sgx]") {
  TestMachine machine("pcengine", "SGX");
  machine.insert_file("cartridge", std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/pcengine/supergrafx.bin");
  machine.run(4);
  CHECK(machine.peek(0, "Work RAM") == 'S');
  CHECK(machine.peek(0x6000, "Work RAM") == 0x31);
  CHECK(machine.peek(0x1000, "VRAM") == 0xff);
  CHECK(machine.peek(0x1001, "VRAM 2") == 0xc0);
  check_replay(machine, 4, [](int) { return std::vector<std::string>{}; });
}

TEST_CASE("SuperGrafx detected by Battle Ace content (local)", "[pcengine][sgx][local]") {
  TestMachine machine("pcengine", "PCE");
  machine.insert_file("cartridge", kLocalData / "consoles/pce/sgx/battlace/battle ace (japan).pce");
  machine.run(180);
  CHECK(machine.lit_pixels() > 100);
  check_replay(machine, 4, [](int) { return std::vector<std::string>{}; });
}

} // namespace
