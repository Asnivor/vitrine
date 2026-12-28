// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osi/osi.cpp (the 4800 Hz Kansas City modulator and the 40 kHz tone sampler)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc6850/mc6850.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/tape_block.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::osi {

// The OSI/UK101 cassette: a 6850 ACIA clocked at 4800 Hz (300 baud with its /16 divider) and
// Kansas City FSK on the tape, 2400 Hz for a one and 1200 Hz for a zero. MAME's osi.cpp kansas_w
// (4800 Hz, toggling the tape output every 1 or 2 ticks) and kansas_r (40 kHz, measuring the tape's
// half-periods and setting the ACIA's RXD pin). The timers are ticked by the core's event loop at
// exact absolute times; the ACIA's own receiver state machine receives one bit per 300-baud cell.
class Cassette {
public:
  void reset();
  // A master reset of the ACIA aborts its transmitter and receiver.
  void master_reset();

  // One 4800 Hz tick: the ACIA's transmit clock and shift register, the modulator, and the
  // receiver's 16x sample clock.
  void tick_4800(std::int64_t cpu_cycle, devices::Mc6850& acia, devices::TapeDeck& deck);
  // One 40 kHz tick: the tape input's transition and half-period decision on the RXD pin.
  void tick_40000(std::int64_t cpu_cycle, devices::TapeDeck& deck);
  // The deck started or stopped: put the tape-input decoder in a clean idle state.
  void tape_transport(bool playing, bool level);

  [[nodiscard]] bool output_level() const { return output_; }
  [[nodiscard]] bool transmitting() const { return tx_busy_; }

  void sync_state(emu::StateArchive& archive);

private:
  void deliver(devices::Mc6850& acia, bool bit);
  static int bit_ticks(const devices::Mc6850& acia);

  // transmitter and modulator
  std::uint16_t tx_frame_ = 0;
  int tx_bit_ = 0;
  int tx_ticks_ = 0;
  bool tx_busy_ = false;
  bool txd_ = true;
  int cass_phase_ = 0;
  bool cass_old_ = true;
  bool output_ = false;
  // tape input: the 40 kHz sampler and the ACIA's 16x receiver front end
  int sample_ticks_ = 0;
  bool ear_prev_ = false;
  bool rxd_ = true;
  bool prev_rxd_ = true;
  bool rx_idle_ = true;
  int rx_bit_ = 0;
  int rx_ticks_ = 0;
};

// A .lod image: the text an OSI cassette carries, as typed to the ACIA (the monitor's hex records
// ".0200/A2<CR>..." or a BASIC listing), played as 300-baud 8N1 Kansas City tones with a mark
// leader. One block per file.
[[nodiscard]] std::vector<devices::TapeBlock> read_lod(std::span<const std::uint8_t> image, std::string_view title);
// Decodes a KCS tape made by this machine back to the ACIA's bytes: 300 baud, start, eight data
// bits low first, one stop bit, each bit a 2400 Hz (1) or 1200 Hz (0) tone.
[[nodiscard]] std::vector<std::uint8_t> decode_lod(const std::vector<devices::TapeBlock>& blocks);
// A recorded tape written out as a 44.1 kHz mono 16-bit WAV, and as the .lod text it carries.
[[nodiscard]] std::vector<std::uint8_t> write_wav(const std::vector<devices::TapeBlock>& blocks);
[[nodiscard]] std::vector<std::uint8_t> write_lod(const std::vector<devices::TapeBlock>& blocks);

} // namespace vitrine::cores::osi
