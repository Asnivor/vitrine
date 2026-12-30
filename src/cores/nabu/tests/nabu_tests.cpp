// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The NABU PC: the network's packets, programs from the network, CP/M from disks, the keyboard and joysticks, and that
// states replay.

#include "cores/nabu/network_adapter.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::nabu::Cycle;
using cores::nabu::NetworkAdapter;
using cores::testing::TestMachine;

const std::filesystem::path kMedia = cores::testing::kLocalData / "vdp3" / "nabu";
constexpr int kDiskFrames = 1500;

using Bytes = std::vector<std::uint8_t>;

Bytes numbers(std::size_t size) {
  Bytes out(size);
  for (std::size_t index = 0; index < size; ++index) {
    out[index] = static_cast<std::uint8_t>(index * 5 + index / 256);
  }
  return out;
}

// What the adapter answers to these characters.
Bytes answer(NetworkAdapter& adapter, std::int64_t& now, std::initializer_list<int> characters) {
  for (const int character : characters) {
    adapter.receive(static_cast<std::uint8_t>(character), now);
  }
  Bytes out;
  constexpr int kLongEnough = 10'000;
  for (int silent = 0; silent < kLongEnough; silent += 100) {
    now += 100;
    if (const auto value = adapter.send(now)) {
      out.push_back(*value);
      silent = 0;
    }
  }
  return out;
}

// The picture's memory as text: the ROM and CP/M keep characters by their codes there.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int address = 0; address < 0x4000; ++address) {
    const std::uint8_t value = machine.peek(static_cast<std::uint16_t>(address), "VRAM");
    text += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Go"});
    } else {
      machine.press({character == ' ' ? std::string("Key Space") : "Key " + std::string(1, character)});
    }
  }
}

} // namespace

TEST_CASE("NABU: a program goes out in packets", "[nabu]") {
  const Bytes program = numbers(2 * Cycle::kPayload + 100);
  const Cycle cycle = Cycle::read(program, "game.nabu");
  Bytes packet;
  cycle.read_packet(1, 0, packet);
  REQUIRE(packet.size() == 16 + Cycle::kPayload + 2);
  CHECK(packet[2] == 1);
  CHECK(packet[11] == 0xA1);
  CHECK((Bytes(packet.begin() + 16, packet.end() - 2) == Bytes(program.begin(), program.begin() + Cycle::kPayload)));
  cycle.read_packet(1, 2, packet);
  REQUIRE(packet.size() == 16 + 100 + 2);
  CHECK(packet[11] == 0x30);
  CHECK(packet[12] == 2);
  CHECK((packet[14] << 8 | packet[15]) == static_cast<int>(2 * Cycle::kPayload));
  std::uint16_t crc = devices::crc16::kInit;
  for (const std::uint8_t byte : packet) {
    crc = devices::crc16::update(crc, byte);
  }
  CHECK(crc == 0x1D0F); // what is left of a good packet and its sum
  cycle.read_packet(1, 3, packet);
  CHECK(packet.empty());
  cycle.read_packet(2, 0, packet);
  CHECK(packet.empty());
}

TEST_CASE("NABU: a .pak file holds its packets", "[nabu]") {
  const Bytes program = numbers(Cycle::kPayload + 40);
  const Cycle whole = Cycle::read(program, "a.nabu");
  Bytes file;
  Bytes packet;
  for (int number = 0; number < 2; ++number) {
    whole.read_packet(1, number, packet);
    file.push_back(static_cast<std::uint8_t>(packet.size() & 0xFF));
    file.push_back(static_cast<std::uint8_t>(packet.size() >> 8));
    file.insert(file.end(), packet.begin(), packet.end());
  }
  const Cycle cut = Cycle::read(file, "000001.PAK");
  Bytes same;
  for (int number = 0; number < 2; ++number) {
    whole.read_packet(1, number, packet);
    cut.read_packet(1, number, same);
    CHECK((same == packet));
  }
  cut.read_packet(1, 2, same);
  CHECK(same.empty());
  // as in the preserved cycles: filler behind the last packet, or its last byte gone
  Bytes filled = file;
  filled.insert(filled.end(), 18, 0x1A);
  Bytes shorter = file;
  shorter.pop_back();
  for (const Bytes& odd : {filled, shorter}) {
    const Cycle read = Cycle::read(odd, "000001.pak");
    whole.read_packet(1, 1, packet);
    read.read_packet(1, 1, same);
    CHECK((same == packet));
    read.read_packet(1, 2, same);
    CHECK(same.empty());
  }
  shorter.resize(100);
  CHECK_THROWS_AS(Cycle::read(shorter, "000001.pak"), std::runtime_error);
  CHECK_THROWS_AS(Cycle::read({}, "a.nabu"), std::runtime_error);
}

TEST_CASE("NABU: the adapter answers", "[nabu]") {
  NetworkAdapter adapter;
  adapter.reset();
  Bytes program(20, 0x10); // each of these must be sent twice
  adapter.set_cycle(Cycle::read(program, "a.nabu"));
  std::int64_t now = 0;
  CHECK(answer(adapter, now, {0x83}) == Bytes{0x10, 0x06, 0xE4});
  CHECK(answer(adapter, now, {0x82}) == Bytes{0x10, 0x06});
  CHECK(answer(adapter, now, {0x01}) == Bytes{0x1F, 0x10, 0xE1});
  CHECK(answer(adapter, now, {0x84}) == Bytes{0x10, 0x06});
  CHECK(answer(adapter, now, {0x00, 0x02, 0x00, 0x00}) == Bytes{0xE4, 0x90}); // there is no program 2
  CHECK(answer(adapter, now, {0x10, 0x06}).empty());
  CHECK(answer(adapter, now, {0x84}) == Bytes{0x10, 0x06});
  CHECK(answer(adapter, now, {0x00, 0x01, 0x00, 0x00}) == Bytes{0xE4, 0x91});
  const Bytes packet = answer(adapter, now, {0x10, 0x06});
  REQUIRE(packet.size() >= 16 + 40 + 2 + 2);
  CHECK(packet[16] == 0x10);
  CHECK(packet[55] == 0x10);
  CHECK(packet[packet.size() - 2] == 0x10);
  CHECK(packet.back() == 0xE1);
}

TEST_CASE("NABU: controls", "[nabu]") {
  TestMachine machine("nabu", "nabu");
  cores::testing::check_controls(machine);
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(3579545.0 / 59736));
}

TEST_CASE("NABU: the later ROMs ask where to load from", "[nabu]") {
  for (const char* rom : {"ver14", "ver17", "revb", "ver29"}) {
    INFO(rom);
    TestMachine machine("nabu", "nabu", {{"rom", std::string(rom)}});
    CHECK(machine.run_until([&] { return shows(machine, "2. FLOPPY DISK"); }, 1000)); // the later ones test for longer
  }
}

TEST_CASE("NABU: programs come from the network", "[nabu]") {
  for (const char* name : {"snake.nabu", "frogger.nabu", "000001.PAK"}) {
    INFO(name);
    TestMachine machine("nabu", "nabu");
    machine.insert_file("network", kMedia / "programs" / name);
    machine.run(2600); // the network's menu fetches several programs
    CHECK_FALSE(shows(machine, "PLEASE WAIT"));
    CHECK_FALSE(shows(machine, "FAILURE"));
    CHECK(machine.lit_pixels() > 1000);
  }
}

TEST_CASE("NABU: CP/M starts from disks, and takes what is typed", "[nabu]") {
  for (const char* name : {"NABU_CPM22_BOOT.s4.img", "NABU_CPM22_BOOT.d8.img", "NABU_CPM3_BOOT.s4.img"}) {
    INFO(name);
    TestMachine machine("nabu", "nabu");
    machine.insert_file("disk1", kMedia / "disks" / name);
    CHECK(machine.run_until([&] { return shows(machine, "2. FLOPPY DISK"); }, 600));
    machine.press({"Key 2"});
    machine.run(60);
    machine.press({"Key Go"});
    CHECK(machine.run_until([&] { return shows(machine, "A>") || shows(machine, "A0>"); }, kDiskFrames));
    type(machine, "DIR\n");
    machine.run(200);
    CHECK(shows(machine, "COM"));
  }
}

TEST_CASE("NABU: CP/M starts from a hard disk, whose files change (local)", "[nabu][local]") {
  const auto image = cores::testing::kLocalData / "nabu/nabunetwork/x/hdd_leo2_mbasic/hdd.chd";
  TestMachine machine("nabu", "nabu");
  machine.insert_file("hard_disk", image);
  CHECK(machine.run_until([&] { return shows(machine, "3. HARD DISK"); }, 1000));
  machine.press({"Key 3"});
  machine.run(60);
  machine.press({"Key Go"});
  const bool started = machine.run_until([&] { return shows(machine, "E>"); }, 3000);
  REQUIRE(started);
  type(machine, "DIR\n");
  machine.run(300);
  CHECK(shows(machine, "SUBMIT"));
  type(machine, "PIP ZZZ.TST=RS232.SUB\n");
  machine.run(400);
  type(machine, "DIR ZZZ.TST\n");
  machine.run(200);
  CHECK((shows(machine, "ZZZ       TST") || shows(machine, "ZZZ      TST")));
}

TEST_CASE("NABU: the network of 1984, from its start to a game (local)", "[nabu][local]") {
  TestMachine machine("nabu", "nabu");
  machine.insert_file("network", cores::testing::kLocalData / "nabu/cycles/cycle1.npz");
  const auto choose = [&](const char* key) {
    machine.press({key});
    machine.run(60);
    machine.press({"Key Go"});
  };
  const auto colours = [&] {
    const auto picture = machine.picture();
    return std::set<std::uint32_t>(picture.begin(), picture.end()).size();
  };
  machine.run(2450);
  const auto on_the_menu = colours();
  choose("Key 4"); // the World of Games
  machine.run(400);
  choose("Key 1"); // Antarctic Venture
  machine.run(500); // its title page
  CHECK(colours() > on_the_menu + 2);
}

TEST_CASE("NABU: states replay", "[nabu]") {
  TestMachine machine("nabu", "nabu");
  machine.insert_file("network", kMedia / "programs" / "snake.nabu");
  machine.run(300); // so that the first state is taken while packets come
  cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    if ((frame / 6) % 4 != 0) {
      return {};
    }
    return {frame % 48 < 24 ? "P1 Right" : "P1 Fire", "Key Go"};
  });
}
