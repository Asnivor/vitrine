// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PCD8572 driven as the Master Compact's MOS drives it, by bit-banging the I2C lines: bytes written
// at an address land there, are read back in turn, every byte is acknowledged, and another chip's
// address is ignored.

#include "devices/nvram/pcd8572/pcd8572.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

using vitrine::devices::Pcd8572;

namespace {

// An I2C master on the two lines; the data line reads low if either side pulls it low.
struct Master {
  Pcd8572& chip;
  bool clock = true, data = true;

  void set(bool c, bool d) {
    clock = c;
    data = d;
    chip.update(clock, data);
  }
  [[nodiscard]] bool line() const { return data && chip.data_output(); }

  void start() {
    set(true, true);
    set(true, false);
    set(false, false);
  }
  void stop() {
    set(false, false);
    set(true, false);
    set(true, true);
  }
  // A byte out, then the ninth clock for the acknowledge: true if the chip pulled the line low.
  bool send(std::uint8_t v) {
    for (int i = 7; i >= 0; --i) {
      const bool bit = ((v >> i) & 1) != 0;
      set(false, bit);
      set(true, bit);
      set(false, bit);
    }
    set(false, true);  // let go of the line
    set(true, true);
    const bool ack = !line();
    set(false, true);
    return ack;
  }
  // A byte in, acknowledged (or not, for the last).
  std::uint8_t receive(bool ack) {
    std::uint8_t v = 0;
    for (int i = 0; i < 8; ++i) {
      set(false, true);
      set(true, true);
      v = static_cast<std::uint8_t>((v << 1) | (line() ? 1 : 0));
    }
    set(false, true);
    set(false, !ack);
    set(true, !ack);
    set(true, !ack);  // the port written again with the clock still high: the chip sees the acknowledge
    set(false, !ack);
    return v;
  }
};

} // namespace

TEST_CASE("Pcd8572: bytes written over I2C read back, each acknowledged", "[pcd8572]") {
  Pcd8572 chip;
  Master m{chip};

  // write &11 &22 &33 from address 5
  m.start();
  CHECK(m.send(0xA0));
  CHECK(m.send(5));
  CHECK(m.send(0x11));
  CHECK(m.send(0x22));
  CHECK(m.send(0x33));
  m.stop();
  CHECK(chip.contents()[5] == 0x11);
  CHECK(chip.contents()[7] == 0x33);

  // read them back: the address written, then a read from there
  m.start();
  CHECK(m.send(0xA0));
  CHECK(m.send(5));
  m.start();
  CHECK(m.send(0xA1));
  CHECK(m.receive(true) == 0x11);
  CHECK(m.receive(true) == 0x22);
  CHECK(m.receive(false) == 0x33);
  m.stop();

  // another chip's address: no acknowledge, nothing written
  m.start();
  CHECK_FALSE(m.send(0xA2));
  m.stop();
  CHECK(chip.contents()[8] == 0);

  // the address wraps at 128
  m.start();
  CHECK(m.send(0xA0));
  CHECK(m.send(127));
  CHECK(m.send(0x7E));
  CHECK(m.send(0x55));
  m.stop();
  CHECK(chip.contents()[127] == 0x7E);
  CHECK(chip.contents()[0] == 0x55);
}

TEST_CASE("Pcd8572: set contents fills the 128 byte array and ignores an oversized tail", "[pcd8572]") {
  Pcd8572 chip;
  const std::array<std::uint8_t, 130> input = {
      0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80,
  };

  chip.set_contents(input);
  CHECK(chip.contents()[0] == 0x10);
  CHECK(chip.contents()[7] == 0x80);
  CHECK(chip.contents()[8] == 0);
  CHECK(chip.contents()[127] == 0);

  const std::array<std::uint8_t, 2> short_input = {0xA5, 0x5A};
  chip.set_contents(short_input);
  CHECK(chip.contents()[0] == 0xA5);
  CHECK(chip.contents()[1] == 0x5A);
  CHECK(chip.contents()[2] == 0);
  CHECK(chip.contents()[127] == 0);
}

TEST_CASE("Pcd8572: a foreign slave address is ignored and not acknowledged", "[pcd8572]") {
  Pcd8572 chip;
  Master master{chip};

  master.start();
  CHECK_FALSE(master.send(0xA2)); // &A0 and &A1 are the device; &A2 selects another address
  master.start();
  CHECK(master.send(0xA0)); // a real write can start after the rejected address
  CHECK(master.send(12));
  CHECK(master.send(0xC3));
  master.stop();

  CHECK(chip.contents()[12] == 0xC3);
}

TEST_CASE("Pcd8572: STOP discards a partial write", "[pcd8572]") {
  Pcd8572 chip;
  Master master{chip};

  master.start();
  CHECK(master.send(0xA0));
  CHECK(master.send(9));
  master.stop();

  master.start();
  CHECK(master.send(0xA1));
  CHECK(master.receive(false) == 0);
  master.stop();
  CHECK(chip.contents()[9] == 0);
}

TEST_CASE("Pcd8572: a sequential read wraps and advances only after an acknowledge", "[pcd8572]") {
  Pcd8572 chip;
  Master master{chip};

  master.start();
  CHECK(master.send(0xA0));
  CHECK(master.send(127));
  CHECK(master.send(0x6A));
  CHECK(master.send(0x9C));
  master.stop();

  master.start();
  CHECK(master.send(0xA0));
  CHECK(master.send(127));
  master.start();
  CHECK(master.send(0xA1));
  CHECK(master.receive(true) == 0x6A);
  CHECK(master.receive(true) == 0x9C);
  CHECK(master.receive(false) == 0);
  master.stop();
}

TEST_CASE("Pcd8572: write acknowledgements pull the data line low only for the acknowledge clock", "[pcd8572]") {
  Pcd8572 chip;
  Master master{chip};

  master.start();
  CHECK(master.send(0xA0));
  CHECK(chip.data_output());
  CHECK(master.send(42));
  CHECK(chip.data_output());
  master.stop();
  CHECK(chip.data_output());
}

TEST_CASE("Pcd8572: state restores a transfer in the middle of a write", "[pcd8572]") {
  Pcd8572 first;
  Master first_master{first};
  first_master.start();
  CHECK(first_master.send(0xA0));
  CHECK(first_master.send(23));

  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    first.sync_state(writer);
  }

  Pcd8572 second;
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    second.sync_state(reader);
  }
  Master second_master{second};
  second_master.set(false, true); // restore the same clock and data line level as the saved master

  CHECK(first_master.send(0x5D));
  CHECK(second_master.send(0x5D));
  first_master.stop();
  second_master.stop();
  CHECK(first.contents()[23] == 0x5D);
  CHECK(second.contents()[23] == first.contents()[23]);
}
