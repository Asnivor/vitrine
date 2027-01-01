// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Visual 1050: the pair of 8255s between its processors; and, with local firmware and media, CP/M Plus from its
// disk to a prompt that takes every key, its clock, a printed line, WordStar, a disk that keeps what was written on it,
// and a run that is deterministic.

#include "cores/cpm/tests/cpm_test_support.h"
#include "cores/v1050/handshake.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "v1050";
const std::filesystem::path kDisks = kMedia / "mame-sl/v1050";

bool ready() { return have_firmware(kCore) && std::filesystem::exists(kDisks / "cpm disk1.imd"); }

// The screen has no characters, only dots: the lit bytes of a part of it, to tell one picture from another.
std::size_t lit(host::Session& session, int from_row, int rows) {
  constexpr std::uint64_t kLines = 0x2000;
  auto* memory = domain(session, "Display RAM");
  std::size_t count = 0;
  for (std::uint64_t line = 1; line < 4; ++line) {
    for (int at = from_row * 80; at < (from_row + rows) * 80; ++at) {
      count += memory->peek(line * kLines + static_cast<std::uint64_t>(at)) != 0 ? 1 : 0;
    }
  }
  return count;
}

// What the machine prints while a script is typed.
std::string printed(host::Session& session, std::string_view script) {
  host::Typist typist(session.core(), kCore);
  typist.type(script);
  std::string text;
  for (int frame = 0; frame < 4000 && typist.busy(); ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
    const auto bytes = session.core().service<emu::Printer>()->printed();
    text.append(bytes.begin(), bytes.end());
  }
  return text;
}

// A machine at CP/M's prompt, past Visual's menu, that prints all it shows from here on.
std::unique_ptr<host::Session> start() {
  auto session = boot(kCore, {});
  insert(*session, 0, kDisks / "cpm disk1.imd");
  run(*session, 1750);
  type(*session, kCore, "{F8}~400{Ctrl+P}", 10);
  return session;
}

} // namespace

TEST_CASE("Visual 1050: the pair of 8255s passes a byte each way", "[v1050]") {
  cores::v1050::Handshake left(0x80, 0x40);
  cores::v1050::Handshake right(0x40, 0x80);
  left.connect(right);
  right.connect(left);
  for (auto* port : {&left, &right}) {
    port->reset();
    for (const int value : {0xB4, 0x05, 0x09, 0x0D, 0x0F}) { // mode 1, both interrupts on, both lines high
      port->write(3, static_cast<std::uint8_t>(value));
    }
  }
  CHECK((left.read(2) & 0x01) != 0); // ready to send
  CHECK((right.read(2) & 0x08) == 0);
  left.write(1, 0x5A);
  CHECK((left.read(2) & 0x03) == 0); // full
  left.write(3, 0x0E);
  left.write(3, 0x0F);
  CHECK((right.read(2) & 0x28) == 0x28); // it has come
  CHECK(right.read(0) == 0x5A);
  CHECK((right.read(2) & 0x28) == 0);
  CHECK((left.read(2) & 0x01) == 0);
  right.write(3, 0x0E);
  right.write(3, 0x0F);
  CHECK((left.read(2) & 0x03) == 0x03);
}

TEST_CASE("Visual 1050: a run is deterministic and a savestate halfway replays it (local)", "[v1050][local]") {
  if (!ready()) {
    SKIP("the Visual 1050's ROMs or its disk are not in tests/data/local");
  }
  check_deterministic(
      [] {
        auto session = boot(kCore, {});
        insert(*session, 0, kDisks / "cpm disk1.imd");
        return session;
      },
      900);
}

TEST_CASE("Visual 1050: CP/M Plus starts, takes every key, prints and tells the time (local)", "[v1050][disk][local]") {
  if (!ready()) {
    SKIP("the Visual 1050's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  const auto text = printed(*session, "DIR\n~400DATE\n~400");
  INFO(text);
  CHECK(text.find("DISKCOPY COM") != std::string::npos);
  CHECK(text.find("Sun 01/01/84 00:00:") != std::string::npos);
  for (const std::string line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-=[];',./\\`", "@#$%^&*()_+\"<>|?"}) {
    const auto shown = printed(*session, line + "~20\n~300");
    INFO(shown);
    CHECK(shown.find(line) != std::string::npos);
  }
}

TEST_CASE("Visual 1050: what CP/M sends to the serial port is printed (local)", "[v1050][disk][printer][local]") {
  if (!ready()) {
    SKIP("the Visual 1050's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  const auto text = printed(*session, "PIP AUX:=MAKEDATE.DOC\n~1200");
  INFO(text);
  CHECK(text.find("demonstrates the use of") != std::string::npos);
}

TEST_CASE("Visual 1050: PIP takes a file from a computer on the serial port (local)", "[v1050][disk][serial][local]") {
  if (!ready()) {
    SKIP("the Visual 1050's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  const auto slots = session->core().service<emu::MediaBay>()->slots();
  const auto slot = static_cast<std::size_t>(std::ranges::find(slots, "serial", &emu::MediaSlot::id) - slots.begin());
  REQUIRE(slot < slots.size());
  std::string text;
  for (int line = 1; line <= 20; ++line) {
    text += "LINE " + std::to_string(line) + " CAME BY CABLE\n";
  }
  session->insert_media(slot, std::vector<std::uint8_t>(text.begin(), text.end()), "cable.txt");
  const auto shown = printed(*session, "PIP CON:=AUX:\n~1500");
  INFO(shown);
  CHECK(shown.find("LINE 1 CAME BY CABLE") != std::string::npos);
  CHECK(shown.find("LINE 20 CAME BY CABLE") != std::string::npos);
}

TEST_CASE("Visual 1050: a file on a disk of ours can be renamed and is still there (local)", "[v1050][disk][local]") {
  if (!ready()) {
    SKIP("the Visual 1050's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  session->insert_media(1, std::vector<std::uint8_t>{0xC9}, "HELLO.COM");
  const auto text = printed(*session, "RENAME B:KEPT.COM=B:HELLO.COM\n~500DIR B:\n~400");
  INFO(text);
  CHECK(text.find("KEPT     COM") != std::string::npos);
  const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
  REQUIRE(written.has_value());
  REQUIRE_FALSE(written->image.empty());

  const auto again = start();
  again->insert_media(1, written->image, "saved." + written->extension);
  const auto listed = printed(*again, "DIR B:\n~400");
  INFO(listed);
  CHECK(listed.find("KEPT     COM") != std::string::npos);
}

TEST_CASE("Visual 1050: WordStar opens from the menu of its disk (local)", "[v1050][disk][local]") {
  if (!ready() || !std::filesystem::exists(kDisks / "wordstar.imd")) {
    SKIP("the Visual 1050's ROMs or its disks are not in tests/data/local");
  }
  const auto session = boot(kCore, {});
  insert(*session, 0, kDisks / "wordstar.imd");
  run(*session, 1750);
  const auto menu = lit(*session, 0, 100);
  type(*session, kCore, "{F1}~900{F1}", 900);
  CHECK(lit(*session, 0, 100) > menu * 2);
}
