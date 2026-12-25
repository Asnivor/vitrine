// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/uart4510/uart4510.h"

#include <catch2/catch_test_macros.hpp>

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
