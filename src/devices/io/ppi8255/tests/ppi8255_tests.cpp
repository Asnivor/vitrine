// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ppi8255/ppi8255.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

namespace {

struct PpiListener {
  int a_input = 0;
  int b_input = 0;
  int c_pins = 0;
  int a_output = -1;
  int b_output = -1;
  int c_latch = -1;
  int c_lower_mask = 0;
  int c_upper_mask = 0;

  int ppi_port_a_input() { return a_input; }
  int ppi_port_b_input() { return b_input; }
  int ppi_port_c_pins() { return c_pins; }
  void ppi_port_a_output(int value) { a_output = value; }
  void ppi_port_b_output(int value) { b_output = value; }
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out) {
    c_latch = latch;
    c_lower_mask = lower_out ? 0x0F : 0;
    c_upper_mask = upper_out ? 0xF0 : 0;
  }
};

} // namespace

using vitrine::devices::Ppi8255;

TEST_CASE("8255 PPI: mode 0 port directions, outputs and port C commands", "[ppi8255][io]") {
  PpiListener listener;
  Ppi8255<PpiListener> ppi(listener);

  ppi.write(3, 0x9B); // D7=mode set; every port an input
  listener.a_input = 0x5A;
  listener.b_input = 0xC3;
  listener.c_pins = 0xA5;
  CHECK(ppi.read(0) == 0x5A);
  CHECK(ppi.read(1) == 0xC3); // port B reads external pins in input mode
  CHECK(ppi.read(2) == 0xA5);

  ppi.write(2, 0xAB);
  CHECK(ppi.port_c_latch() == 0xAB);
  CHECK(listener.c_latch == 0xAB);
  CHECK(ppi.read(2) == 0xA5); // lower pins replace PC0-3; upper pins replace PC4-7

  ppi.write(3, 0x01); // set PC0
  CHECK(ppi.port_c_latch() == 0xAB);
  ppi.write(3, 0x06); // clear PC3
  CHECK(ppi.port_c_latch() == 0xA3);
  ppi.write(3, 0x07); // set PC3
  CHECK(ppi.port_c_latch() == 0xAB);

  ppi.write(3, 0x80); // every port an output, at 0
  CHECK(ppi.port_b_latch() == 0);
  CHECK(ppi.port_c_latch() == 0);
  CHECK(ppi.port_a_bus() == 0);
  ppi.write(1, 0x37);
  CHECK(listener.b_output == 0x37);
}

TEST_CASE("8255 PPI: port A output, port C nibbles and reset", "[ppi8255][io]") {
  PpiListener listener;
  Ppi8255<PpiListener> ppi(listener);

  ppi.write(3, 0x8A); // D7=mode set; A output, B input, lower output, upper input
  ppi.write(0, 0x34);
  CHECK(listener.a_output == 0x34);
  CHECK(ppi.read(0) == 0x34);
  CHECK(ppi.port_a_bus() == 0x34);

  ppi.write(2, 0xF5);
  listener.c_pins = 0xAC;
  CHECK(ppi.read(2) == 0xA5); // lower latch 5 is output, upper pins A are input
  ppi.reset();
  CHECK(ppi.port_a_bus() == 0xFF);
  CHECK(ppi.port_c_latch() == 0xFF);
}

TEST_CASE("8255 PPI: Plus ASIC mode and read quirks", "[ppi8255][amstradcpc][io]") {
  PpiListener listener;
  Ppi8255<PpiListener> ppi(listener);
  ppi.asic_quirks = true;

  ppi.write(3, 0x9B);
  CHECK(ppi.port_c_latch() == 0xFF); // the ASIC leaves port C alone
  ppi.write(2, 0x6C);
  CHECK(ppi.read(2) == 0x6C);
  listener.b_input = 0xD3;
  CHECK(ppi.read(1) == 0xD3);
  listener.a_input = 0x5E;
  ppi.write(3, 0x90);
  CHECK(ppi.read(3) == 0x5E); // the control port answers with port A while that is an input
  CHECK(ppi.read(0) == 0x5E);
}

TEST_CASE("8255 PPI: mode 2 handshake and state reload", "[ppi8255][io]") {
  PpiListener listener;
  Ppi8255<PpiListener> ppi(listener);

  ppi.write(3, 0xC1); // mode 2: bidirectional port A; PC0-2 are inputs
  CHECK(ppi.mode_two());
  CHECK_FALSE(ppi.output_full());
  CHECK_FALSE(ppi.input_full());

  ppi.write(0, 0x34);
  CHECK(listener.a_output == 0x34);
  CHECK(ppi.output_full());
  ppi.strobe_input(0xD6);
  CHECK(ppi.input_full());
  listener.c_pins = 0x03;
  CHECK(ppi.read(2) == 0x23); // PC7=OBF low, PC5=IBF high, PC0-2 pins

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  ppi.sync_state(writer);
  ppi.write(0, 0x77);
  ppi.ack_output();
  CHECK(ppi.read(0) == 0xD6);
  CHECK_FALSE(ppi.input_full());

  auto reader = vitrine::emu::StateArchive::reader(state);
  ppi.sync_state(reader);
  CHECK(ppi.output_full());
  CHECK(ppi.input_full());
  CHECK(ppi.read(0) == 0xD6);
  CHECK_FALSE(ppi.input_full());
  ppi.ack_output();
  CHECK_FALSE(ppi.output_full());
  CHECK(ppi.read(2) == 0x83); // PC7=OBF inactive, PC5=IBF clears with port A read
}
