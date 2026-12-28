// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z80sio/z80sio.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace {

using vitrine::devices::Z80Sio;

constexpr int kA = 0;

void wr(Z80Sio& sio, int reg, std::uint8_t value) {
  if (reg != 0) {
    sio.write(kA, true, static_cast<std::uint8_t>(reg));
  }
  sio.write(kA, true, value);
}

std::uint8_t rr(Z80Sio& sio, int reg) {
  if (reg != 0) {
    sio.write(kA, true, static_cast<std::uint8_t>(reg));
  }
  return sio.read(kA, true);
}

// The MZ-1E14's set-up (its SIOLD table): bisync with &16 &16, x1 clock, CRC-16.
void bisync_setup(Z80Sio& sio, std::uint8_t sync1, std::uint8_t sync2) {
  wr(sio, 0, 0x58);  // reset Rx CRC checker, channel reset
  wr(sio, 4, 0x10);  // x1 clock, 16-bit sync
  wr(sio, 5, Z80Sio::kWr5Crc16);
  wr(sio, 6, sync1);
  wr(sio, 7, sync2);
}

} // namespace

TEST_CASE("Z80 SIO: bisync sends sync characters, data and its CRC, and a receiver finds them", "[z80sio]") {
  Z80Sio tx;
  Z80Sio rx;
  bisync_setup(tx, 0x16, 0x16);
  bisync_setup(rx, 0x16, 0x16);
  // The transmitter: on, with the CRC generator; the receiver hunting, sync characters not loaded.
  wr(tx, 0, 0x80);  // reset Tx CRC generator
  wr(tx, 5, Z80Sio::kWr5TxEnable | Z80Sio::kWr5Crc16 | Z80Sio::kWr5TxCrcEnable | Z80Sio::kWr5Rts);
  wr(rx, 3, 0xD3);  // 8 bits, hunt, sync load inhibit, Rx enable
  CHECK(rx.hunting(kA));

  const std::vector<std::uint8_t> block = {0xA5, 0x00, 0x40, 0x00, 'T', 'E', 'S', 'T'};
  std::size_t sent = 0;
  std::vector<std::uint8_t> received;
  bool crc_enabled = false;
  for (int bit = 0; bit < 8 * 64; ++bit) {
    // Feed the transmitter whenever its buffer empties, after a few sync characters; once the block's gone, reset
    // the underrun latch so the CRC follows it.
    if (bit > 8 * 6 && sent < block.size() && (rr(tx, 0) & Z80Sio::kRr0TxEmpty) != 0) {
      tx.write(kA, false, block[sent]);
      ++sent;
      if (sent == 1) {
        wr(tx, 0, 0xC0);  // reset Tx underrun/EOM latch
      }
    }
    rx.receive_bit(kA, tx.transmit_bit(kA));
    if (!rx.hunting(kA) && !crc_enabled && (rr(rx, 0) & Z80Sio::kRr0RxAvailable) != 0) {
      // The first character after the sync characters is the mark: turn the checker on now, as the MZ's ROM does;
      // the 8-bit delay still counts the mark.
      wr(rx, 3, 0xC9);  // 8 bits, Rx CRC enable, Rx enable
      crc_enabled = true;
    }
    while ((rr(rx, 0) & Z80Sio::kRr0RxAvailable) != 0) {
      received.push_back(rx.read(kA, false));
    }
    // The ROMs check the CRC as soon as one character has followed the block's two CRC bytes.
    if (received.size() >= block.size() + 3) {
      break;
    }
  }
  REQUIRE(received.size() >= block.size() + 3);
  for (std::size_t i = 0; i < block.size(); ++i) {
    CHECK(received[i] == block[i]);
  }
  // After the two CRC bytes and one more character, the checker's remainder is zero.
  CHECK((rr(rx, 1) & Z80Sio::kRr1CrcError) == 0);
  CHECK((rr(tx, 0) & Z80Sio::kRr0TxUnderrun) != 0);
}

TEST_CASE("Z80 SIO: a corrupted block reads with a CRC error", "[z80sio]") {
  Z80Sio rx;
  bisync_setup(rx, 0x55, 0x7E);
  wr(rx, 3, 0xD9);  // AQ-DOS's: 8 bits, hunt, Rx CRC enable, Rx enable
  const std::vector<std::uint8_t> stream = {0x55, 0x7E, 0x55, 0x7E, 0xAA, 0x12, 0x34, 0x00, 0x00, 0x55};
  for (const auto byte : stream) {
    for (int bit = 0; bit < 8; ++bit) {
      rx.receive_bit(kA, ((byte >> bit) & 1) != 0);
    }
    while ((rr(rx, 0) & Z80Sio::kRr0RxAvailable) != 0) {
      rx.read(kA, false);
    }
    if (byte == 0xAA) {
      wr(rx, 0, 0x40);  // reset Rx CRC checker after the mark, as AQ-DOS does
    }
  }
  CHECK((rr(rx, 1) & Z80Sio::kRr1CrcError) != 0);
}

TEST_CASE("Z80 SIO: the modem lines", "[z80sio]") {
  Z80Sio sio;
  sio.set_dcd(1, true);
  sio.write(1, true, 5);
  sio.write(1, true, 0x80);  // DTR on channel B: the Quick Disk's motor
  CHECK(sio.dtr(1));
  CHECK(!sio.rts(1));
  sio.write(1, true, 0x10);
  CHECK((sio.read(1, true) & Z80Sio::kRr0Dcd) != 0);
  sio.set_cts(0, false);
  CHECK((sio.read(0, true) & Z80Sio::kRr0Cts) == 0);
}

TEST_CASE("Z80 SIO: each character received interrupts, with channel B's vector", "[z80sio]") {
  constexpr int kB = 1;
  Z80Sio sio;
  const auto set = [&](int reg, std::uint8_t value) {
    sio.write(kB, true, static_cast<std::uint8_t>(reg));
    sio.write(kB, true, value);
  };
  const auto send = [&](std::uint8_t value) {
    for (int bit = 0; bit < 8; ++bit) {
      sio.receive_bit(kB, ((value >> bit) & 1) != 0);
    }
  };
  set(2, 0xC0);
  set(4, Z80Sio::kWr4Bisync);
  set(6, 0x16);
  set(7, 0x02);
  set(3, 0xD1); // 8 bits, hunt, receiver on
  set(1, 0x14); // every character, the status in the vector
  send(0x16);
  send(0x16);
  send(0x02);
  CHECK_FALSE(sio.interrupt_request());
  send(0x41);
  REQUIRE(sio.interrupt_request());
  CHECK(sio.ieo(true));
  CHECK(sio.acknowledge() == 0xC4);
  CHECK_FALSE(sio.interrupt_request());
  CHECK_FALSE(sio.ieo(true));
  CHECK(sio.read(kB, false) == 0x41);
  sio.reti();
  CHECK_FALSE(sio.interrupt_request());
  for (int character = 0; character < 4; ++character) {
    send(0x55); // one more than the buffer holds
  }
  CHECK(sio.vector_peek() == 0xC6); // a special condition
}

TEST_CASE("Z80 SIO: reset sets the idle status and clears programmable registers", "[z80sio]") {
  Z80Sio sio;
  sio.write(0, true, 0x18); // WR0 command: channel reset

  // RR0: Tx empty (0x04), Sync/Hunt (0x10), and Tx underrun/EOM (0x40).
  CHECK((sio.read(0, true) & 0x55) == 0x54);
  // RR1: All Sent (0x01); no overrun or CRC error.
  sio.write(0, true, 1);
  CHECK(sio.read(0, true) == Z80Sio::kRr1AllSent);
  CHECK_FALSE(sio.dtr(0));
  CHECK_FALSE(sio.rts(0));
  CHECK(sio.wr(0, 1) == 0);
  CHECK(sio.wr(0, 3) == 0);
  CHECK(sio.wr(0, 5) == 0);
}

TEST_CASE("Z80 SIO: a loaded byte goes out least significant bit first then bisync sync", "[z80sio]") {
  Z80Sio sio;
  sio.write(0, true, 4); // WR4
  sio.write(0, true, Z80Sio::kWr4Bisync);
  sio.write(0, true, 6); // WR6
  sio.write(0, true, 0x16);
  sio.write(0, true, 7); // WR7
  sio.write(0, true, 0x16);
  sio.write(0, false, 0xA5);
  sio.write(0, true, 5);
  sio.write(0, true, Z80Sio::kWr5TxEnable);

  const bool first[] = {true, false, true, false, false, true, false, true};
  for (int bit = 0; bit < 8; ++bit) {
    CHECK(sio.transmit_bit(0) == first[bit]);
  }
  // 0xA5 has ended. With no underrun latch reset and no CRC, the idle source is WR6.
  const bool sync[] = {false, true, true, false, true, false, false, false};
  for (int bit = 0; bit < 8; ++bit) {
    CHECK(sio.transmit_bit(0) == sync[bit]);
  }
}

TEST_CASE("Z80 SIO: send break holds the mark line low and clearing it restores the mark", "[z80sio]") {
  Z80Sio sio;
  sio.write(0, true, 5);
  sio.write(0, true, Z80Sio::kWr5TxEnable | Z80Sio::kWr5SendBreak);
  for (int bit = 0; bit < 8; ++bit) {
    CHECK_FALSE(sio.transmit_bit(0));
  }

  sio.write(0, true, 5);
  sio.write(0, true, 0);
  for (int bit = 0; bit < 8; ++bit) {
    CHECK(sio.transmit_bit(0));
  }
}

TEST_CASE("Z80 SIO: a fourth character replaces the last FIFO entry and sets overrun", "[z80sio]") {
  Z80Sio sio;
  sio.write(0, true, 4); // WR4
  sio.write(0, true, Z80Sio::kWr4Bisync);
  sio.write(0, true, 6); // WR6
  sio.write(0, true, 0x55);
  sio.write(0, true, 7); // WR7
  sio.write(0, true, 0x7E);
  sio.write(0, true, 3); // WR3
  sio.write(0, true, Z80Sio::kWr3EnterHunt | Z80Sio::kWr3RxEnable);

  for (const std::uint8_t sync : {std::uint8_t{0x55}, std::uint8_t{0x7E}}) {
    for (int bit = 0; bit < 8; ++bit) {
      sio.receive_bit(0, ((sync >> bit) & 1) != 0);
    }
  }
  CHECK_FALSE(sio.hunting(0));
  for (const std::uint8_t value : {std::uint8_t{0x11}, std::uint8_t{0x22}, std::uint8_t{0x33}, std::uint8_t{0x44}}) {
    for (int bit = 0; bit < 8; ++bit) {
      sio.receive_bit(0, ((value >> bit) & 1) != 0);
    }
  }
  sio.write(0, true, 1);
  CHECK((sio.read(0, true) & Z80Sio::kRr1AllSent) != 0);
  sio.write(0, true, 1);
  CHECK((sio.read(0, true) & Z80Sio::kRr1RxOverrun) != 0);
  CHECK(sio.read(0, false) == 0x11);
  CHECK(sio.read(0, false) == 0x22);
  CHECK(sio.read(0, false) == 0x44);

  sio.write(0, true, 0x30); // WR0 command: error reset
  sio.write(0, true, 1);
  CHECK((sio.read(0, true) & Z80Sio::kRr1RxOverrun) == 0);
}

TEST_CASE("Z80 SIO: restoring a mid-byte transmit state continues alike", "[z80sio]") {
  Z80Sio original;
  original.write(0, true, 6);
  original.write(0, true, 0x16);
  original.write(0, true, 7);
  original.write(0, true, 0x16);
  original.write(0, true, 4);
  original.write(0, true, Z80Sio::kWr4Bisync);
  original.write(0, true, 5);
  original.write(0, true, Z80Sio::kWr5TxEnable);
  original.write(0, false, 0xA5);

  const bool halfway[] = {
      original.transmit_bit(0),
      original.transmit_bit(0),
      original.transmit_bit(0),
  };
  CHECK(halfway[0]);
  CHECK_FALSE(halfway[1]);
  CHECK(halfway[2]);

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    original.sync_state(archive);
  }
  Z80Sio restored;
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    restored.sync_state(archive);
    archive.finish();
  }

  for (int bit = 0; bit < 5; ++bit) {
    CHECK(restored.transmit_bit(0) == original.transmit_bit(0));
  }
  for (int bit = 0; bit < 8; ++bit) {
    CHECK(restored.transmit_bit(0) == original.transmit_bit(0));
  }
}
