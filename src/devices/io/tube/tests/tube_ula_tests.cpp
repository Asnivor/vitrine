// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tube ULA: bytes and flags across each FIFO, FIFO 1's 24 bytes to the host, FIFO 3's one- and
// two-byte modes and its NMI, the interrupt enables, and the reset's FIFO 3.

#include "devices/io/tube/tube_ula.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::TubeUla;

namespace {

constexpr std::uint8_t kAvailable = 0x80, kNotFull = 0x40;

TubeUla fresh() {
  TubeUla t;
  t.reset();
  return t;
}

} // namespace

TEST_CASE("Tube: FIFOs 2 and 4 carry a byte each way, the flags following", "[tube]") {
  auto t = fresh();
  CHECK(t.host_read(2) == kNotFull);
  t.host_write(3, 0x42);
  CHECK(t.host_read(2) == 0);                    // full
  CHECK(t.parasite_read(2) == (kAvailable | kNotFull));
  CHECK(t.parasite_read(3) == 0x42);
  CHECK(t.parasite_read(2) == kNotFull);
  CHECK(t.host_read(2) == kNotFull);
  t.parasite_write(7, 0x99);
  CHECK((t.host_read(6) & kAvailable) != 0);
  CHECK(t.host_read(7) == 0x99);
  CHECK((t.host_read(6) & kAvailable) == 0);
}

TEST_CASE("Tube: FIFO 1 holds 24 bytes from the parasite", "[tube]") {
  auto t = fresh();
  for (int i = 0; i < 24; ++i) {
    CHECK((t.parasite_read(0) & kNotFull) != 0);
    t.parasite_write(1, static_cast<std::uint8_t>(i));
  }
  CHECK((t.parasite_read(0) & kNotFull) == 0);
  t.parasite_write(1, 0xEE);  // full: dropped
  for (int i = 0; i < 24; ++i) {
    CHECK((t.host_read(0) & kAvailable) != 0);
    CHECK(t.host_read(1) == i);
  }
  CHECK((t.host_read(0) & kAvailable) == 0);
  CHECK(t.host_read(1) == 0xEE);  // empty: the last byte that crossed
}

TEST_CASE("Tube: the control flags, and the interrupts they enable", "[tube]") {
  auto t = fresh();
  t.host_write(0, 0x80 | 0x02 | 0x04 | 0x01);  // set I, J and Q
  CHECK((t.host_read(0) & 0x07) == 0x07);
  CHECK_FALSE(t.parasite_irq());
  t.host_write(1, 0x55);  // FIFO 1 to the parasite: PIRQ (I)
  CHECK(t.parasite_irq());
  (void)t.parasite_read(1);
  CHECK_FALSE(t.parasite_irq());
  t.host_write(7, 0x66);  // FIFO 4 to the parasite: PIRQ (J)
  CHECK(t.parasite_irq());
  (void)t.parasite_read(7);
  CHECK_FALSE(t.parasite_irq());
  t.parasite_write(7, 0x77);  // FIFO 4 to the host: HIRQ (Q)
  CHECK(t.host_irq());
  (void)t.host_read(7);
  CHECK_FALSE(t.host_irq());
  t.host_write(0, 0x01);  // clear Q
  t.parasite_write(7, 0x78);
  CHECK_FALSE(t.host_irq());
  // P and T
  t.host_write(0, 0x80 | 0x20);
  CHECK(t.parasite_reset());
  t.host_write(0, 0x20);
  CHECK_FALSE(t.parasite_reset());
}

TEST_CASE("Tube: FIFO 3, one byte and two (V), and the parasite's NMI (M)", "[tube]") {
  auto t = fresh();
  // out of reset FIFO 3 holds a byte for the host
  CHECK((t.host_read(4) & kAvailable) != 0);
  (void)t.host_read(5);
  t.host_write(0, 0x80 | 0x08);  // M: NMI on
  // the host emptying FIFO 3 asks the parasite for the next byte: its NMI
  CHECK(t.parasite_nmi());
  t.parasite_write(5, 0x10);  // which it sends: the NMI drops
  CHECK_FALSE(t.parasite_nmi());
  CHECK(t.host_read(5) == 0x10);
  CHECK(t.parasite_nmi());
  // one-byte mode: a byte from the host raises the parasite's NMI until it reads it
  t.host_write(5, 0x11);
  CHECK(t.parasite_nmi());
  CHECK(t.parasite_read(5) == 0x11);
  CHECK_FALSE(t.parasite_nmi());
  // two-byte mode: the NMI waits for both
  t.host_write(0, 0x80 | 0x10);  // V
  t.host_write(5, 0x21);
  CHECK_FALSE(t.parasite_nmi());
  t.host_write(5, 0x22);
  CHECK(t.parasite_nmi());
  CHECK(t.parasite_read(5) == 0x21);
  CHECK(t.parasite_nmi());
  CHECK(t.parasite_read(5) == 0x22);
  CHECK_FALSE(t.parasite_nmi());
}
