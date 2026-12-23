// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ins8250/ins8250.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Ins8250;
using Model = Ins8250::Model;

// 9600 baud, eight bits, no parity, one stop bit.
constexpr std::int64_t kCharacter = 10 * 16 * 12;

void set_up(Ins8250& uart, std::uint8_t interrupts = 0) {
  uart.write(3, 0x80);
  uart.write(0, 12);
  uart.write(1, 0);
  uart.write(3, 0x03);
  uart.write(1, interrupts);
}

} // namespace

TEST_CASE("INS8250: registers after a reset, and which model has which", "[devices][ins8250]") {
  Ins8250 old(Model::k8250);
  Ins8250 at(Model::k16450);
  Ins8250 broken(Model::k16550);
  Ins8250 fifo(Model::k16550A);
  CHECK(at.read(1) == 0);
  CHECK(at.read(2) == 1);
  CHECK(at.read(5) == 0x60);
  for (Ins8250* uart : {&old, &at, &broken, &fifo}) {
    uart->write(7, 0xA5);
    uart->write(2, 0x01);
  }
  CHECK(old.read(7) == 0xFF);
  CHECK(at.read(7) == 0xA5);
  CHECK(at.read(2) == 0x01);
  CHECK(broken.read(2) == 0x81);
  CHECK(fifo.read(2) == 0xC1);
}

TEST_CASE("INS8250: a character takes its time on the line", "[devices][ins8250]") {
  Ins8250 uart;
  set_up(uart);
  CHECK(uart.character_clocks() == kCharacter);
  std::uint8_t value = 0;

  uart.write(0, 0x41);
  CHECK(uart.read(5) == 0x00);
  uart.clock(1);
  CHECK(uart.read(5) == 0x20); // the holding register is free again
  uart.write(0, 0x42);
  uart.clock(kCharacter - 2);
  CHECK_FALSE(uart.take_sent(value));
  uart.clock(1);
  REQUIRE(uart.take_sent(value));
  CHECK(value == 0x41);
  CHECK(uart.read(5) == 0x20);
  CHECK(uart.next_event() == kCharacter);
  uart.clock(kCharacter);
  REQUIRE(uart.take_sent(value));
  CHECK(value == 0x42);
  CHECK(uart.read(5) == 0x60);

  uart.write(3, 0x0C + 0x03); // parity and two stop bits
  CHECK(uart.character_clocks() == 12 * 16 * 12);
  uart.write(3, 0x04); // five bits, and one and a half
  CHECK(uart.character_clocks() == 15 * 8 * 12);
  uart.write(0, 0xFF);
  uart.clock(15 * 8 * 12);
  REQUIRE(uart.take_sent(value));
  CHECK(value == 0x1F);
}

TEST_CASE("INS8250: interrupts by their priority", "[devices][ins8250]") {
  Ins8250 uart;
  set_up(uart);
  CHECK_FALSE(uart.interrupt());
  uart.write(1, 0x0F);
  CHECK(uart.interrupt()); // the holding register is empty
  uart.set_modem_inputs({.clear_to_send = true});
  uart.receive(0x55, Ins8250::kParityError);

  CHECK(uart.read(2) == 0x06);
  CHECK(uart.read(5) == 0x65);
  CHECK(uart.read(2) == 0x04);
  CHECK(uart.read(0) == 0x55);
  CHECK(uart.read(2) == 0x02); // and asking ends this one
  CHECK(uart.read(2) == 0x00);
  CHECK(uart.read(6) == 0x11);
  CHECK(uart.read(2) == 0x01);
  CHECK_FALSE(uart.interrupt());

  uart.write(0, 0x20);
  CHECK_FALSE(uart.interrupt());
  uart.clock(1);
  CHECK(uart.read(2) == 0x02);
}

TEST_CASE("INS8250: a character not read in time is lost", "[devices][ins8250]") {
  Ins8250 uart;
  set_up(uart);
  uart.receive(0x01);
  uart.receive(0x02);
  CHECK(uart.read(5) == 0x63);
  CHECK(uart.read(5) == 0x61);
  CHECK(uart.read(0) == 0x02);
  CHECK(uart.read(5) == 0x60);
}

TEST_CASE("INS8250: the modem's lines", "[devices][ins8250]") {
  Ins8250 uart;
  uart.set_modem_inputs({.ring_indicator = true, .carrier_detect = true});
  CHECK(uart.read(6) == 0xC8); // the ring's start doesn't count
  uart.set_modem_inputs({});
  CHECK(uart.read(6) == 0x0C); // its end does
  CHECK(uart.read(6) == 0x00);
  uart.write(4, 0x0B);
  CHECK(uart.request_to_send());
  CHECK(uart.data_terminal_ready());
  CHECK(uart.out2());
  CHECK_FALSE(uart.out1());
}

TEST_CASE("INS8250: the status registers can be written, as the PCjr's BIOS does", "[devices][ins8250]") {
  Ins8250 uart(Ins8250::Model::k8250);
  uart.write(1, 0x0F);
  (void)uart.read(2); // ends the transmitter's
  uart.write(5, uart.read(5) | 0x01);
  CHECK(uart.read(2) == 0x04);
  (void)uart.read(0);
  CHECK(uart.read(2) == 0x01);
  for (const int error : {0x02, 0x04, 0x08, 0x10}) {
    uart.write(5, static_cast<std::uint8_t>(uart.read(5) | error));
    CHECK(uart.read(2) == 0x06);
    CHECK((uart.read(5) & 0x1E) == error);
    CHECK(uart.read(2) == 0x01);
  }
  for (const int change : {0x01, 0x02, 0x04, 0x08}) {
    uart.write(6, static_cast<std::uint8_t>(uart.read(6) | change));
    CHECK(uart.read(2) == 0x00);
    CHECK((uart.read(6) & 0x0F) == change);
    CHECK(uart.read(2) == 0x01);
  }

  Ins8250 later(Ins8250::Model::k16450);
  later.write(1, 0x0D);
  later.write(5, 0x01);
  CHECK(later.read(2) == 0x01);
}

TEST_CASE("INS8250: loopback", "[devices][ins8250]") {
  Ins8250 uart;
  set_up(uart, 0x01);
  uart.write(4, 0x1F);
  CHECK((uart.read(6) & 0xF0) == 0xF0);
  CHECK_FALSE(uart.request_to_send());
  CHECK_FALSE(uart.out2());
  uart.write(4, 0x12); // RTS comes back as CTS
  CHECK((uart.read(6) & 0xF0) == 0x10);
  uart.receive(0x11); // nothing gets in from outside
  CHECK((uart.read(5) & 1) == 0);
  uart.write(0, 0x5A);
  uart.clock(kCharacter);
  CHECK(uart.interrupt());
  CHECK(uart.read(0) == 0x5A);
  std::uint8_t value = 0;
  CHECK_FALSE(uart.take_sent(value));
}

TEST_CASE("16550A: the FIFOs", "[devices][ins8250]") {
  Ins8250 uart(Model::k16550A);
  set_up(uart, 0x01);
  uart.write(2, 0x81); // eight characters

  SECTION("the trigger") {
    for (int i = 0; i < 7; ++i) {
      uart.receive(static_cast<std::uint8_t>(i));
    }
    CHECK_FALSE(uart.interrupt());
    uart.receive(7);
    CHECK(uart.read(2) == 0xC4);
    CHECK(uart.read(0) == 0);
    CHECK_FALSE(uart.interrupt());
  }
  SECTION("the time-out") {
    uart.receive(0x33);
    uart.clock(kCharacter * 4 - 1);
    CHECK_FALSE(uart.interrupt());
    CHECK(uart.next_event() == 1);
    uart.clock(1);
    CHECK(uart.read(2) == 0xCC);
    CHECK(uart.read(0) == 0x33);
    CHECK_FALSE(uart.interrupt());
  }
  SECTION("the seventeenth character is lost, not the others") {
    for (int i = 0; i < 17; ++i) {
      uart.receive(static_cast<std::uint8_t>(i));
    }
    CHECK((uart.read(5) & 0x02) != 0);
    for (int i = 0; i < 16; ++i) {
      CHECK(uart.read(0) == i);
    }
    CHECK((uart.read(5) & 0x01) == 0);
  }
  SECTION("an error shows with its character") {
    uart.receive(0x01);
    uart.receive(0x02, Ins8250::kFramingError);
    CHECK(uart.read(5) == 0xE1);
    CHECK(uart.read(0) == 0x01);
    CHECK(uart.read(5) == 0x69);
  }
  SECTION("sixteen characters go out in a row") {
    uart.write(1, 0x02);
    for (int i = 0; i < 16; ++i) {
      uart.write(0, static_cast<std::uint8_t>(i));
    }
    CHECK_FALSE(uart.interrupt());
    std::uint8_t value = 0;
    for (int i = 0; i < 16; ++i) {
      CHECK((uart.read(5) & 0x20) == 0);
      uart.clock(kCharacter);
      REQUIRE(uart.take_sent(value));
      CHECK(value == i);
      if (i == 14) {
        break;
      }
    }
    CHECK(uart.read(2) == 0xC2); // the last one has moved to the shift register
  }
  SECTION("turned off, they are emptied") {
    uart.receive(0x01);
    uart.write(2, 0x00);
    CHECK(uart.read(5) == 0x60);
    CHECK(uart.read(2) == 0x01);
  }
}

TEST_CASE("INS8250: a state goes on the same", "[devices][ins8250]") {
  Ins8250 uart(Model::k16550A);
  set_up(uart, 0x0F);
  uart.write(2, 0x01);
  uart.write(0, 0x10);
  uart.write(0, 0x11);
  uart.receive(0x22, Ins8250::kParityError);
  uart.clock(kCharacter / 2);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  uart.sync_state(writer);
  Ins8250 copy(Model::k16550A);
  auto reader = vitrine::emu::StateArchive::reader(state);
  copy.sync_state(reader);
  for (int i = 0; i < 6; ++i) {
    for (int address = 1; address < 7; ++address) {
      CHECK(uart.read(address) == copy.read(address));
    }
    uart.clock(kCharacter / 2);
    copy.clock(kCharacter / 2);
    std::uint8_t value = 0;
    std::uint8_t copied = 0;
    CHECK(uart.take_sent(value) == copy.take_sent(copied));
    CHECK(value == copied);
  }
}
