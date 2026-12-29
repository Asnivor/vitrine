// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/specnext/file_calls.h"
#include "cores/specnext/program_card.h"
#include "devices/storage/hard_disk/disk_image.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::specnext {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint16_t kName = 0x8000;
constexpr std::uint16_t kBuffer = 0x9000;

// A program's memory and the card that came with it.
struct Program {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  std::shared_ptr<devices::DiskImage> card;
  FileCalls calls{{[this](std::uint16_t address) { return memory[address]; },
                   [this](std::uint16_t address, std::uint8_t value) { memory[address] = value; }}};

  Program() {
    const Bytes nex{1, 2, 3, 4, 5, 6};
    Bytes level(3000);
    for (std::size_t at = 0; at < level.size(); ++at) {
      level[at] = static_cast<std::uint8_t>(at * 7);
    }
    const Bytes other{9};
    const std::array<emu::NamedFile, 4> files{
        {{"Game/Tools/other.nex", other}, {"Game/play.NEX", nex}, {"Game/gfx/", {}}, {"Game/gfx/level one.bin", level}}};
    card = devices::DiskImage::open(card_with(files).value());
    calls.insert(card);
    calls.reset(program_on(*card));
  }

  void name(std::string_view text, std::uint16_t at = kName) {
    std::ranges::copy(text, memory.begin() + at);
    memory[at + text.size()] = 0;
  }
  [[nodiscard]] std::string text(std::uint16_t at) const {
    std::string out;
    while (memory[at] != 0) {
      out += static_cast<char>(memory[at++]);
    }
    return out;
  }
  FileCalls::Registers open(std::string_view path, int mode) {
    name(path);
    FileCalls::Registers r;
    r.a = '*';
    r.bc = static_cast<std::uint16_t>(mode << 8);
    r.ix = kName;
    calls.call(0x9A, r);
    return r;
  }
};

} // namespace

TEST_CASE("Next programs: the one nearest to the root starts", "[specnext]") {
  const Program program;
  CHECK(program_on(*program.card) == "Game/play.NEX");
  const Bytes text{'a'};
  const std::array<emu::NamedFile, 1> none{{{"readme.txt", text}}};
  CHECK_FALSE(card_with(none).has_value());
}

TEST_CASE("Next programs: a file is found from the program's folder, read and moved about in", "[specnext]") {
  Program program;
  auto r = program.open("GFX\\Level One.bin", 1);
  REQUIRE_FALSE(r.carry);
  const std::uint8_t handle = r.a;
  CHECK(handle != 0);

  r.ix = kBuffer;
  r.bc = 2000;
  CHECK(program.calls.call(0x9D, r).bytes == 2000);
  CHECK((r.bc == 2000 && r.de == 2000 && r.hl == kBuffer + 2000));
  CHECK(program.memory[kBuffer + 1999] == static_cast<std::uint8_t>(1999 * 7));

  r.a = handle; // back by 1990
  r.bc = 0;
  r.de = 1990;
  r.ix = 2;
  program.calls.call(0x9F, r);
  CHECK((r.bc == 0 && r.de == 10));

  r.a = handle; // more than there is
  r.ix = kBuffer;
  r.bc = 5000;
  program.calls.call(0x9D, r);
  CHECK_FALSE(r.carry);
  CHECK(r.bc == 2990);
  CHECK(program.memory[kBuffer] == 70);

  r.a = handle;
  r.ix = kBuffer;
  program.calls.call(0xA1, r);
  CHECK((program.memory[kBuffer + 7] | (program.memory[kBuffer + 8] << 8)) == 3000);

  r.a = handle;
  program.calls.call(0x9B, r);
  CHECK((!r.carry && r.a == 0));
  r.a = handle;
  program.calls.call(0x9D, r);
  CHECK((r.carry && r.a == 13));
  r = program.open("C:/nothing.bin", 1);
  CHECK((r.carry && r.a == 5));
}

TEST_CASE("Next programs: what is written stays on the program's card", "[specnext]") {
  Program program;
  auto r = program.open("scores.dat", 0x0C); // who makes a file may write it
  REQUIRE_FALSE(r.carry);
  program.name("0123456789", kBuffer);
  r.ix = kBuffer;
  r.bc = 10;
  program.calls.call(0x9E, r);
  CHECK((!r.carry && r.bc == 10));
  CHECK(program.card->has_writes());

  program.name("/Game/scores.dat");
  FileCalls::Registers cut;
  cut.ix = kName;
  cut.de = 4;
  program.calls.call(0xAE, cut);
  CHECK_FALSE(cut.carry);
  r = program.open("scores.dat", 1);
  r.ix = kBuffer + 100;
  r.bc = 10;
  program.calls.call(0x9D, r);
  CHECK(r.bc == 4);
  CHECK(program.text(kBuffer + 100) == "0123");

  r = program.open("scores.dat", 4); // only a new one
  CHECK((r.carry && r.a == 18));
}

TEST_CASE("Next programs: folders", "[specnext]") {
  Program program;
  program.name("gfx");
  FileCalls::Registers r;
  r.ix = kName;
  program.calls.call(0xA9, r);
  CHECK_FALSE(r.carry);
  r.a = '*';
  r.ix = kBuffer;
  program.calls.call(0xA8, r);
  CHECK(program.text(kBuffer) == "C:/Game/gfx/");

  program.name(".");
  r.ix = kName;
  r.bc = 0x9828; // long and short names, sorted, without the dots
  program.calls.call(0xA3, r);
  REQUIRE_FALSE(r.carry);
  const std::uint8_t handle = r.a;
  r.ix = kBuffer;
  program.calls.call(0xA4, r);
  CHECK(r.a == 1);
  CHECK(program.text(kBuffer + 1) == "level one.bin");
  CHECK(program.text(kBuffer + 15).ends_with(".BIN"));
  r.a = handle;
  program.calls.call(0xA4, r);
  CHECK((!r.carry && r.a == 0));
}

TEST_CASE("Next programs: a file's blocks on the card, and the system's memory", "[specnext]") {
  Program program;
  auto r = program.open("gfx/level one.bin", 1);
  r.ix = kBuffer;
  r.de = 4;
  program.calls.call(0x85, r);
  CHECK((!r.carry && r.de == 3 && r.hl == kBuffer + 6 && r.a == 2));
  const auto& memory = program.memory;
  const std::uint32_t block = memory[kBuffer] | (memory[kBuffer + 1] << 8) | (memory[kBuffer + 2] << 16);
  CHECK(memory[kBuffer + 4] == 6); // sectors
  devices::DiskImage::Sector sector{};
  REQUIRE(program.card->read(block, sector));
  CHECK((sector[0] == 0 && sector[1] == 7 && sector[2] == 14));

  FileCalls::Registers bank;
  bank.de = 0x01BD;
  bank.hl2 = 0x0001;
  program.calls.call(0x94, bank);
  CHECK((bank.carry && (bank.de & 0xFF) == 223)); // +3DOS's calls set it when all is well
  bank.de = 0x01BD;
  bank.hl2 = 0x0004;
  program.calls.call(0x94, bank);
  CHECK((bank.de & 0xFF) == 224 - 18 - 1);
}

} // namespace vitrine::cores::specnext
