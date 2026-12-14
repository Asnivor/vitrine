// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/jupace/dti.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/io/mc6850/mc6850.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace vitrine::cores::jupace {

// A Deep Thought disk in the drive. The 5.25" disk rotates at 300 rpm: one revolution is 200 ms, which at
// 3.25 MHz is 650,000 T-states, or 25,000 UART bit times of 8 us (26 T-states) at 125 kbit/s. Each track is
// kept as those 25,000 NRZ serial bits (the drive's FM-like flux recording decoded: a reversal alone is a 1,
// a reversal plus a mid-bit reversal a 0), plus the slots where the read separator is clocked (the written
// part of a track; the rest of an unwritten disk has no flux transitions, so no ACIA clock).
class DeepThoughtMedium {
public:
  static constexpr int kTrackSlots = 25000;  // UART bit times in a revolution: 200 ms at 125 kbit/s
  static constexpr int kPackedBytes = (kTrackSlots + 7) / 8;

  struct Track {
    std::vector<std::uint8_t> bits;     // packed kTrackSlots bits; empty: all idle mark bits (1)
    std::vector<std::uint8_t> clocked;  // packed kTrackSlots bits; empty: no read clock
    std::uint8_t flags = 0;             // the .dti track flags
  };

  DeepThoughtMedium() = default;
  // Builds the tracks' bit streams from a .dti image. Throws std::runtime_error if a track is too long for a
  // revolution.
  explicit DeepThoughtMedium(const DtiImage& image);

  [[nodiscard]] static DeepThoughtMedium blank(std::uint8_t tracks_per_side = 40, std::uint8_t sides = 1,
                                               std::uint16_t track_block_size = 2304);
  [[nodiscard]] int tracks_per_side() const { return tracks_per_side_; }
  [[nodiscard]] int sides() const { return sides_; }
  [[nodiscard]] int track_block_size() const { return track_block_size_; }

  bool write_protected = false;

  [[nodiscard]] bool read_bit(int cylinder, int side, int slot) const;
  [[nodiscard]] bool has_clock(int cylinder, int side, int slot) const;
  // A write by the drive at one bit slot: sets the slot's value and clocks it. Records the track's original
  // before the first bit value changes, for the disk panel and savestates.
  void write_slot(int cylinder, int side, int slot, bool value);

  [[nodiscard]] DtiImage to_dti() const;
  [[nodiscard]] bool has_writes() const { return !originals_.empty(); }
  // Counts every bit change and a state's writes (the disk panel's report cache checks it).
  [[nodiscard]] std::uint64_t changes() const { return changes_; }

  // The written tracks in savestates; the image itself is not in the state.
  void sync_writes(emu::StateArchive& archive);

private:
  struct TrackState {
    Track track;
  };

  [[nodiscard]] int track_index(int cylinder, int side) const;
  [[nodiscard]] Track* mutable_track(int cylinder, int side);
  [[nodiscard]] const Track* track(int cylinder, int side) const;
  void remember_original(int index);
  void revert_writes();
  void restore_track(int index, Track track);

  int tracks_per_side_ = 40;
  int sides_ = 1;
  int track_block_size_ = 2304;
  std::vector<Track> tracks_;
  std::map<int, TrackState> originals_;
  std::uint64_t changes_ = 0;
};

// The Deep Thought interface: an MC6821 PIA (the drive's control and status lines) and an MC6850 ACIA (the
// serial data at 125 kbit/s), on a Shugart 5.25" drive, as J. Shepherd and S. Leask's board (schematic of
// 1986). The Z80's I/O cycle strobes the chips' E input and address line A5 is wired to their R/W pins (so
// writes use A5=0 and reads A5=1: the DOS's PIA/ACIA addresses are &09-&0F/&29 and &01-&03/&21-&23):
//   ACIA: CS0=A0, CS1=NOR(A4,A6), /CS2=A3, RS=A1  (A2, A7 and above not decoded)
//   PIA:  CS0=A0, CS1=A3, /CS2=OR(A4,A6), RS0=A1, RS1=A2 (A7 and above not decoded)
// The PIA's port A and B lines are as the schematic has them (docs/jupace.md).
class DeepThought {
public:
  static constexpr int kTstatesPerBit = 26;  // 8 us at 3.25 MHz (125 kbit/s)
  static constexpr int kIndexSlots = 125;    // the index pulse, 1 ms of the 200 ms revolution (active low)

  DeepThought();

  void power_on();
  void reset();
  // Brings the drive and the ACIA's shifter up to the CPU's current cycle count.
  void advance(std::int64_t cycle);
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port, std::int64_t cycle);
  void write_port(std::uint16_t port, std::uint8_t value, std::int64_t cycle);

  void set_medium(DeepThoughtMedium* medium) { medium_ = medium; }
  [[nodiscard]] DeepThoughtMedium* medium() const { return medium_; }

  [[nodiscard]] bool motor_on() const { return (pia_.a_output() & 0x40) == 0; }
  [[nodiscard]] int head_track() const { return head_; }
  [[nodiscard]] std::uint64_t steps() const { return steps_; }
  [[nodiscard]] std::uint64_t bumps() const { return bumps_; }

  void sync_state(emu::StateArchive& archive, std::int64_t cycle);

private:
  static bool acia_selected(std::uint16_t port);
  static bool pia_selected(std::uint16_t port);
  static bool frame_bit(std::uint8_t byte, int index);

  void tick();
  void step_head(int delta);
  void reset_transmitter();
  [[nodiscard]] std::uint8_t drive_status() const;

  devices::Mc6821 pia_;
  devices::Mc6850 acia_;
  DeepThoughtMedium* medium_ = nullptr;

  std::int64_t last_cycle_ = 0;
  std::int64_t bit_phase_ = 0;
  int position_ = 0;  // slot in the revolution, 0 at the index pulse
  int head_ = 0;
  std::uint64_t steps_ = 0;
  std::uint64_t bumps_ = 0;

  // The ACIA transmitter: a holding register (the CPU's data write) and an 11-bit shifter (start, 8 data
  // bits LSB first, odd parity, stop) clocked at 125 kHz. Mc6850's TDRE bit follows the holding register.
  bool tx_holding_valid_ = false;
  std::uint8_t tx_holding_ = 0;
  bool tx_active_ = false;
  std::uint8_t tx_byte_ = 0;
  int tx_bit_index_ = 0;
};

} // namespace vitrine::cores::jupace
