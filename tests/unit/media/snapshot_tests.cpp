// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/zx_spectrum/rzx.h"
#include "devices/storage/snapshot/zx_spectrum/zx_snapshot.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;
namespace zx = devices::zx;

std::string fact(const media::Medium& m, std::string_view name) {
  const auto it = std::ranges::find(m.facts, name, &media::Fact::name);
  return it != m.facts.end() ? it->value : "";
}

// A part's bytes; empty if there is none of that name.
Bytes part(const media::Medium& m, std::string_view name) {
  if (m.volumes.empty() || m.volumes[0].files == nullptr) {
    return {};
  }
  for (const auto& e : m.volumes[0].files->list()) {
    if (e.name == name) {
      return m.volumes[0].files->read(e).bytes;
    }
  }
  return {};
}

// The likeliest format of an image, and that it is sure of it.
media::Medium open(const Bytes& image, const std::string& name, std::string_view format,
                   media::Certainty least = media::Certainty::Contents) {
  auto m = media::open_medium(image, name);
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == format);
  CHECK(m.matches.front().certainty >= least);
  CHECK(m.problem.empty());
  return m;
}

void put(Bytes& image, std::size_t at, std::uint16_t value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

zx::Snapshot spectrum(zx::Snapshot::Machine machine) {
  zx::Snapshot s;
  s.machine = machine;
  s.pc = 0x8123;
  s.sp = 0x7FF0;
  s.af = 0x1234;
  s.im = 2;
  for (const auto bank : {0, 1, 2, 3, 4, 5, 6, 7}) {
    if (machine != zx::Snapshot::Machine::K48 || bank == 0 || bank == 2 || bank == 5) {
      s.banks[static_cast<std::size_t>(bank)] = Bytes(0x4000, static_cast<std::uint8_t>(bank + 1));
    }
  }
  return s;
}

} // namespace

TEST_CASE("Media: a Spectrum's snapshots show their machine, registers, screen and memory", "[media][snapshot]") {
  const auto small = spectrum(zx::Snapshot::Machine::K48);
  for (const auto& [image, name, format] :
       {std::tuple{zx::write_z80(small), "game.z80", "z80"}, std::tuple{zx::write_szx(small), "game.szx", "szx"}}) {
    INFO(name);
    const auto m = open(image, name, format);
    CHECK(fact(m, "machine") == "ZX Spectrum 48K");
    CHECK(fact(m, "PC") == "&8123");
    CHECK(fact(m, "SP") == "&7FF0");
    CHECK(fact(m, "interrupts") == "off, mode 2");
    CHECK(part(m, "screen.scr") == Bytes(6912, 6));
    CHECK(part(m, "memory-8000.bin") == Bytes(0x4000, 3));
    CHECK(part(m, "memory-C000.bin") == Bytes(0x4000, 1));
  }
  auto large = spectrum(zx::Snapshot::Machine::K128);
  large.port_7ffd = 0x08; // the other screen
  const auto m = open(zx::write_z80(large), "game.z80", "z80");
  CHECK(fact(m, "machine") == "ZX Spectrum 128");
  CHECK(part(m, "screen.scr") == Bytes(6912, 8));
  CHECK(part(m, "bank-4.bin") == Bytes(0x4000, 5));
}

TEST_CASE("Media: a .z80 of the first version is known by its size, packed or not", "[media][snapshot]") {
  Bytes plain(30 + 0xC000, 0x11);
  plain[12] = 0;
  plain[29] = 1;
  put(plain, 6, 0x6000);
  CHECK(part(open(plain, "a.z80", "z80"), "memory-4000.bin") == Bytes(0x4000, 0x11));

  Bytes packed(plain.begin(), plain.begin() + 30);
  packed[12] = 0x20;
  for (int i = 0; i < 0xC000 / 0x80; ++i) {
    packed.insert(packed.end(), {0xED, 0xED, 0x80, 0x22});
  }
  packed.insert(packed.end(), {0x00, 0xED, 0xED, 0x00});
  CHECK(part(open(packed, "a.z80", "z80"), "memory-C000.bin") == Bytes(0x4000, 0x22));
  packed.push_back(0);
  CHECK_FALSE(zx::is_z80(packed));
}

TEST_CASE("Media: a Spectrum's .sna isn't an Amstrad CPC's", "[media][snapshot]") {
  Bytes image(49179, 0);
  put(image, 23, 0x8000);
  image[25] = 1;
  put(image, 27 + 0x4000, 0x1234); // the PC, on the stack
  const auto m = open(image, "game.sna", "sna");
  CHECK(fact(m, "PC") == "&1234");
  CHECK(fact(m, "SP") == "&8002");

  Bytes cpc(0x100 + 0x10000, 0x55);
  std::ranges::copy(std::string_view("MV - SNA"), cpc.begin());
  cpc[0x10] = 1;
  cpc[0x25] = 1;
  put(cpc, 0x23, 0xABCD);
  put(cpc, 0x6B, 64);
  cpc[0x43 + 12] = 0x30;
  const auto c = open(cpc, "game.sna", "cpcsna");
  CHECK(fact(c, "PC") == "&ABCD");
  CHECK(fact(c, "memory") == "64K");
  CHECK(part(c, "memory-0.bin") == Bytes(0x10000, 0x55));
  CHECK(part(c, "screen.bin") == Bytes(0x4000, 0x55));
}

TEST_CASE("Media: a Spectrum's screen and its input recording", "[media][snapshot]") {
  Bytes screen(6912, 7);
  CHECK(part(open(screen, "title.scr", "scr", media::Certainty::Size), "colours.bin") == Bytes(768, 7));

  zx::Rzx r;
  r.creator = "Vitrine";
  auto& segment = r.segments.emplace_back();
  segment.snapshot_ext = "z80";
  segment.snapshot = zx::write_z80(spectrum(zx::Snapshot::Machine::K48));
  segment.frames.resize(3100);
  const auto m = open(zx::write_rzx(r), "run.rzx", "rzx");
  CHECK(fact(m, "length") == "3100 frames (1:02)");
  CHECK(part(m, "snapshot-1.z80") == segment.snapshot);
}

TEST_CASE("Media: the smaller machines' snapshots", "[media][snapshot]") {
  SECTION("Jupiter Ace: runs, then an end mark") {
    Bytes image;
    for (int i = 0; i < 0x6000 / 0x80; ++i) {
      image.insert(image.end(), {0xED, 0x80, 0x01});
    }
    image.insert(image.end(), {0xED, 0x00});
    const auto m = open(image, "game.ace", "ace");
    CHECK(fact(m, "registers") == "none");
    CHECK(part(m, "memory-2000.bin") == Bytes(0x6000, 1));
  }
  SECTION("Galaksija") {
    Bytes image(8268, 9);
    put(image, 0x18, 0x2C3A);
    const auto m = open(image, "game.gal", "gal", media::Certainty::Size);
    CHECK(fact(m, "PC") == "&2C3A");
    CHECK(part(m, "memory-2800.bin") == Bytes(0x1800, 9));
  }
  SECTION("Exidy Sorcerer") {
    Bytes image(28 + 0x10000, 4);
    image[25] = 0;
    put(image, 26, 0x0100);
    const auto m = open(image, "game.snp", "snp", media::Certainty::Size);
    CHECK(fact(m, "PC") == "&0100");
    CHECK(part(m, "screen.bin") == Bytes(1920, 4));
  }
  SECTION("Nascom: each stretch of memory by itself") {
    std::string text;
    for (const auto* at : {"0C80", "0C88", "1000", "1008"}) {
      text += std::string(at) + " 01 02 03 04 05 06 07 08 24\r\n";
    }
    const auto m = open(Bytes(text.begin(), text.end()), "game.nas", "nas");
    CHECK(part(m, "memory-0C80.bin").size() == 16);
    CHECK(part(m, "memory-1000.bin").size() == 16);
  }
  SECTION("Nascom: lines that end as Nas-Sys ends them, with 1F") {
    const std::string text = "0C50 01 02 03 04 05 06 07 08 95\x1D\x1D\x1F"
                             "0C58 11 12 13 14 15 16 17 18 0C\x1D\x1D\x1F";
    const auto m = open(Bytes(text.begin(), text.end()), "game.nas", "nas");
    CHECK(part(m, "memory-0C50.bin") == Bytes{1, 2, 3, 4, 5, 6, 7, 8, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18});
  }
  SECTION("Microtan 65") {
    Bytes image(8192 + 64 + 7, 3);
    put(image, 8192 + 64, 0x0400);
    const auto m = open(image, "game.m65", "m65", media::Certainty::Size);
    CHECK(fact(m, "PC") == "&0400");
    CHECK(part(m, "screen.bin") == Bytes(512, 3));
  }
  SECTION("Primo") {
    Bytes image(38 + 0xC000, 5);
    std::ranges::copy(std::string_view("PS01"), image.begin());
    put(image, 20, 0x4400);
    const auto m = open(image, "game.pss", "pss");
    CHECK(fact(m, "PC") == "&4400");
    CHECK(part(m, "memory-4000.bin") == Bytes(0xC000, 5));
  }
}

TEST_CASE("Media: programs that go straight into memory", "[media][program]") {
  SECTION("VTech") {
    Bytes image{'V', 'Z', 'F', '0', 'H', 'E', 'L', 'L',  'O',  0,    0, 0, 0, 0,
                0,   0,   0,   0,   0,   0,   0,   0xF0, 0xE9, 0x7A, 1, 2, 3};
    const auto m = open(image, "hello.vz", "vz");
    CHECK(fact(m, "name") == "HELLO");
    CHECK(fact(m, "type") == "BASIC");
    CHECK(part(m, "memory-7AE9.bin") == Bytes{1, 2, 3});
  }
  SECTION("Primo") {
    const Bytes image{0x00, 0x50, 0x02, 0x50, 1, 2, 3};
    const auto m = open(image, "game.pp", "pp", media::Certainty::Name);
    CHECK(fact(m, "starts at") == "&5002");
    CHECK(part(m, "memory-5000.bin") == Bytes{1, 2, 3});
  }
  SECTION("Microtan 65: remarks, then addresses and bytes between braces") {
    const std::string text =
        "a border\nG0400\n{\n0400 A2 1F 01 02 03 04 05 06\tldx #31\n0408 A9 2A 01 02 03 04 05 06\n}\n";
    const auto m = open(Bytes(text.begin(), text.end()), "border.hex", "microtanhex");
    CHECK(fact(m, "starts at") == "&0400");
    CHECK(part(m, "memory-0400.bin").size() == 16);
  }
}

} // namespace vitrine
