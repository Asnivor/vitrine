// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The serial part of the X-07's gate array HD61L202F, with its divider: characters over the serial connector, and to
// and from the cassette as tones. Written from the ROM, which sets it up at DE2F to DE99 and uses it at E03E to E09F.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::x07 {

class SerialUnit {
public:
  void reset(std::int64_t now);

  // The divider's count, and whether the characters are for the cassette, a bit to a count, or for the connector.
  void set_speed(int count, bool cassette);
  // Port F6: a mode word, which has bit 7 set and is ignored, or a command.
  void write_command(std::uint8_t value);
  void write_data(std::uint8_t value) { waiting_ = value; }
  void send();
  [[nodiscard]] std::uint8_t status() const { return status_; }
  [[nodiscard]] bool received() const { return (status_ & kReceived) != 0; }
  [[nodiscard]] std::uint8_t data() const { return data_; }
  void taken() { status_ = static_cast<std::uint8_t>(status_ & ~kReceived); }

  // Often: `ear` is the cassette's signal. The one to be recorded is output().
  void run_to(std::int64_t now, bool ear);
  [[nodiscard]] bool output() const { return output_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kReceived = 0x02;

  void next_quarter();
  void hear(std::int64_t length);
  void receive(bool bit);

  bool cassette_ = false;
  std::int64_t quarter_ = 800; // of a bit
  std::uint8_t command_ = 0;
  std::uint8_t status_ = 0;

  std::uint8_t waiting_ = 0;
  std::uint16_t frame_ = 0; // the bits on their way, the next lowest
  std::uint8_t frame_bits_ = 0;
  std::uint8_t phase_ = 0; // the quarter of the bit
  bool bit_ = true;
  bool output_ = false;
  std::int64_t next_ = 0;

  bool ear_ = false;
  std::int64_t edge_ = 0;
  std::uint8_t long_waves_ = 0; // half waves that came one after another
  std::uint8_t short_waves_ = 0;
  std::uint8_t bits_in_ = 0; // with the start bit
  std::uint8_t shift_ = 0;
  std::uint8_t data_ = 0;
};

} // namespace vitrine::cores::x07
