// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/uart4510/uart4510.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::Uart4510;

namespace {

constexpr int kData = 0, kStatus = 1, kControl = 2, kDividerLow = 3, kMask = 5;

void run(Uart4510& uart, int periods) {
  for (int i = 0; i < periods; ++i) {
    uart.clock(1);
    uart.set_rxd(uart.txd());
  }
}

} // namespace

TEST_CASE("4510 UART: a byte goes round from the transmitter to the receiver", "[c65][uart4510]") {
  for (const int control : {0xC0, 0xC2, 0xC3}) {  // no parity, odd, even
    Uart4510 uart;
    uart.reset();
    uart.write(kDividerLow, 0x0D);  // MIDI's speed
    uart.write(kControl, static_cast<std::uint8_t>(control));
    CHECK((uart.read(kStatus) & 0xC1) == 0xC0);
    uart.write(kData, 0xA6);
    CHECK((uart.read(kStatus) & 0xC1) == 0);
    run(uart, 16);  // the byte is on its way: there is room for another
    CHECK((uart.read(kStatus) & 0xC1) == 0x40);
    run(uart, 14 * 16 * 12);
    CHECK((uart.read(kStatus) & 0xCF) == 0xC1);
    CHECK(uart.read(kData) == 0xA6);
    CHECK((uart.read(kStatus) & 0x0F) == 0);
  }
}

TEST_CASE("4510 UART: a byte takes its bits' time, and its interrupt goes where the mask says", "[c65][uart4510]") {
  Uart4510 uart;
  uart.reset();
  uart.write(kDividerLow, 0);
  uart.write(kMask, 0x40);  // the receiver, to IRQ
  uart.write(kControl, 0xC0);
  uart.write(kData, 0x00);
  run(uart, 16 * 9);
  CHECK_FALSE(uart.irq());
  run(uart, 16 * 2);
  CHECK(uart.irq());
  CHECK_FALSE(uart.nmi());
  uart.write(kMask, 0x10);
  CHECK_FALSE(uart.irq());
  CHECK(uart.nmi());
  (void)uart.read(kData);
  CHECK_FALSE(uart.nmi());
}

TEST_CASE("4510 UART: reset clears all public register values", "[c65][uart4510]") {
  Uart4510 uart;
  uart.write(kData, 0xA5);
  uart.write(kStatus, 0x30);
  uart.write(kControl, 0xC0);
  uart.write(kDividerLow, 0x34);
  uart.write(4, 0x12);
  uart.write(kMask, 0xF5);
  uart.reset();

  CHECK(uart.peek(kStatus) == 0xC0);
  CHECK(uart.peek(kControl) == 0x00);
  CHECK(uart.peek(kDividerLow) == 0x00);
  CHECK(uart.peek(4) == 0x00);
  CHECK(uart.peek(kMask) == 0x00);
  CHECK(uart.peek(kData) == 0x00);
  CHECK_FALSE(uart.irq());
  CHECK_FALSE(uart.nmi());
  CHECK(uart.txd());
}

TEST_CASE("4510 UART: status write sets idle and end of transmission without changing them by read",
          "[c65][uart4510]") {
  Uart4510 uart;
  uart.reset();
  uart.write(kStatus, 0x30);

  CHECK(uart.read(kStatus) == 0xF0);
  CHECK(uart.peek(kStatus) == 0xF0);
  uart.write(kStatus, 0x10);
  CHECK(uart.peek(kStatus) == 0xD0);
  uart.write(kStatus, 0);
  CHECK(uart.peek(kStatus) == 0xC0);
}

TEST_CASE("4510 UART: the divider and interrupt mask use their own register widths", "[c65][uart4510]") {
  Uart4510 uart;
  uart.reset();
  uart.write(kDividerLow, 0xCD);
  uart.write(4, 0x12);
  uart.write(kMask, 0xF5);

  CHECK(uart.peek(kDividerLow) == 0xCD);
  CHECK(uart.peek(4) == 0x12);
  CHECK(uart.peek(kMask) == 0xF0);
  CHECK(uart.peek(6) == 0x00);
}

TEST_CASE("4510 UART: a second received byte before the data read sets overrun", "[c65][uart4510]") {
  Uart4510 uart;
  uart.reset();
  uart.write(kDividerLow, 0);
  uart.write(kControl, 0xC0);

  uart.write(kData, 0xA6);
  run(uart, 16 * 11);
  REQUIRE((uart.read(kStatus) & 0x81) == 0x81);

  // Refill after a read is not enough: the status read drains the first byte.
  uart.write(kData, 0x5C);
  run(uart, 16 * 11);
  CHECK((uart.peek(kStatus) & 0x03) == 0x03);
  CHECK(uart.peek(kData) == 0xA6);
  (void)uart.read(kData);
  CHECK((uart.peek(kStatus) & 0x03) == 0);
}

TEST_CASE("4510 UART: a low stop bit raises a frame fault until the receive data is read", "[c65][uart4510]") {
  Uart4510 uart;
  uart.reset();
  uart.write(kDividerLow, 0);
  uart.write(kControl, 0x40); // receiver on, eight data bits and no parity

  uart.set_rxd(true);
  uart.set_rxd(false);
  for (int period = 0; period < 16; ++period) {
    uart.clock(1);
  }
  for (int bit = 0; bit < 8; ++bit) {
    // 0x01: the least significant data bit is high, the other seven are low.
    uart.set_rxd(bit == 0);
    for (int period = 0; period < 16; ++period) {
      uart.clock(1);
    }
  }
  uart.set_rxd(false); // a low stop bit is a framing error
  for (int period = 0; period < 16; ++period) {
    uart.clock(1);
  }

  CHECK((uart.peek(kStatus) & 0x08) == 0x08);
  (void)uart.read(kData);
  CHECK((uart.peek(kStatus) & 0x08) == 0);
}

TEST_CASE("4510 UART: reading received data acknowledges receive errors and interrupts", "[c65][uart4510]") {
  Uart4510 uart;
  uart.reset();
  uart.write(kDividerLow, 0);
  uart.write(kMask, 0x50);
  uart.write(kControl, 0xC0);
  uart.write(kData, 0x00);
  run(uart, 16 * 11);

  CHECK(uart.irq());
  CHECK(uart.nmi());
  (void)uart.read(kData);
  CHECK_FALSE(uart.irq());
  CHECK_FALSE(uart.nmi());
  CHECK((uart.read(kStatus) & 0x0F) == 0);
}

TEST_CASE("4510 UART: halfway savestate continues transmitter and receiver alike", "[c65][uart4510]") {
  Uart4510 uart;
  uart.reset();
  uart.write(kDividerLow, 0);
  uart.write(kControl, 0xC0);
  uart.write(kData, 0xA6);
  run(uart, 16);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  uart.sync_state(writer);
  Uart4510 copy;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy.sync_state(reader);

  for (int period = 0; period < 16 * 12; ++period) {
    uart.clock(1);
    uart.set_rxd(uart.txd());
    copy.clock(1);
    copy.set_rxd(copy.txd());
  }

  CHECK(copy.txd() == uart.txd());
  CHECK(copy.peek(kStatus) == uart.peek(kStatus));
  CHECK(copy.peek(kData) == uart.peek(kData));
  CHECK(copy.irq() == uart.irq());
  CHECK(copy.nmi() == uart.nmi());
}
