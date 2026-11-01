// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The serial-bus printer as a listener: a talker driven by hand, at the KERNAL's pace, addresses it and sends bytes.

#include "devices/printer/cbm_serial_printer/cbm_serial_printer.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

using vitrine::devices::CbmSerialPrinter;

// The computer's side of the bus (true: pulled), ticking the printer a microsecond at a time.
struct Talker {
  CbmSerialPrinter& p;
  bool atn = false, clk = false, data = false;

  void wait(int us) {
    for (int i = 0; i < us; ++i) {
      p.tick(atn, clk, data);
    }
  }
  // Waits until the printer's DATA is `pulled`; false after `limit` us.
  bool until_data(bool pulled, int limit = 2000) {
    for (int i = 0; i < limit; ++i) {
      if (p.pulls_data() == pulled) {
        return true;
      }
      p.tick(atn, clk, data);
    }
    return false;
  }
  // One byte, as the KERNAL sends it: false if the printer does not take it.
  bool send(std::uint8_t value, bool eoi = false) {
    if (!p.pulls_data()) {
      return false;  // nobody there
    }
    clk = false;  // ready to send
    wait(1);
    if (!until_data(false)) {
      return false;
    }
    if (eoi) {
      wait(250);  // CLK held released past 200 us: the last byte
      if (!until_data(true) || !until_data(false)) {
        return false;
      }
    }
    clk = true;
    wait(40);
    for (int b = 0; b < 8; ++b) {
      data = (value >> b & 1) == 0;  // released is 1
      wait(20);
      clk = false;
      wait(20);
      clk = true;
      wait(20);
    }
    data = false;
    return until_data(true, 1000);
  }
  bool command(std::initializer_list<std::uint8_t> bytes) {
    atn = clk = true;
    data = false;
    wait(1000);
    for (const auto b : bytes) {
      if (!send(b)) {
        return false;
      }
    }
    atn = false;
    wait(20);
    return true;
  }
};

} // namespace

TEST_CASE("CbmSerialPrinter: prints what is sent on a DATA channel, not commands or file names", "[printer][iec]") {
  CbmSerialPrinter p(4);
  p.power_on();
  Talker t{p};
  t.wait(100);
  CHECK_FALSE(p.pulls_data());

  // OPEN 4,4,0,"X": the file name is not printed
  REQUIRE(t.command({0x24, 0xF0}));
  REQUIRE(t.send('X', true));
  REQUIRE(t.command({0x3F}));
  CHECK_FALSE(p.pulls_data());  // unlistened: it lets go
  CHECK(p.printed().empty());

  // PRINT#4,"HI": LISTEN 4, DATA 0, the bytes (the last with EOI), UNLISTEN
  REQUIRE(t.command({0x24, 0x60}));
  REQUIRE(t.send('H'));
  REQUIRE(t.send('I'));
  REQUIRE(t.send('\r', true));
  REQUIRE(t.command({0x3F}));
  CHECK(std::string(p.printed().begin(), p.printed().end()) == "HI\r");

  // another device's data passes it by
  p.clear_printed();
  REQUIRE(t.command({0x28, 0x60}));
  CHECK_FALSE(p.pulls_data());
  CHECK_FALSE(t.send('Z'));  // (with no drive there, nobody takes it)
  t.atn = true;
  t.wait(10);
  t.atn = false;
  t.wait(10);
  CHECK(p.printed().empty());
}

TEST_CASE("CbmSerialPrinter: its state round-trips", "[printer][iec]") {
  CbmSerialPrinter p(4);
  p.power_on();
  Talker t{p};
  REQUIRE(t.command({0x24, 0x60}));
  std::vector<std::byte> blob;
  auto w = vitrine::emu::StateArchive::writer(blob);
  p.sync_state(w);
  CbmSerialPrinter q(4);
  q.power_on();
  auto r = vitrine::emu::StateArchive::reader(blob);
  q.sync_state(r);
  Talker u{q};
  REQUIRE(u.send('A', true));
  CHECK(q.printed() == std::vector<std::uint8_t>{'A'});
}
