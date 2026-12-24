// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/cuts/cuts_interface.h"

namespace vitrine::devices {
namespace {

constexpr int kFastCell = 16; // ticks in a bit
constexpr int kSlowCell = 64;
// Between a 1's two changes there is half a cell, between two 0s a whole one.
constexpr int kFastHalf = 12;
// At 300 baud, between half a cycle of 2400 Hz and one of 1200 Hz.
constexpr int kSlowHalf = 6;
constexpr int kSilence = 3 * kFastCell;
constexpr int kSamplesPerBit = 16;
constexpr int kStopBit = 9;
constexpr int kCharacterBits = 11; // a start bit, eight of data, two stop bits

} // namespace

void CutsInterface::reset() {
  since_edge_ = 0;
  in_middle_ = false;
  line_ = true;
  sample_ticks_ = 0;
  bit_number_ = 0;
  received_ = false;
  overrun_ = false;
  framing_error_ = false;
  bit_out_ = true;
  cell_tick_ = 0;
  bits_left_ = 0;
  waiting_ = false;
}

void CutsInterface::set_slow(bool slow) {
  if (slow == slow_) {
    return;
  }
  slow_ = slow;
  bit_number_ = 0;
  sample_ticks_ = 0;
  in_middle_ = false;
  line_ = true;
  cell_tick_ = 0;
}

void CutsInterface::tick(bool tape_level) {
  if (since_edge_ < kSilence) {
    ++since_edge_;
    if (since_edge_ == kSilence) {
      // no tone at all is the line at rest; what was arriving is lost
      bit_number_ = 0;
      in_middle_ = false;
      line_ = true;
    }
  }
  if (tape_level != level_) {
    level_ = tape_level;
    const int ticks = since_edge_;
    since_edge_ = 0;
    edge(ticks);
  }
  if (slow_) {
    sample_line();
  }
  send_tick();
}

void CutsInterface::edge(int ticks) {
  if (ticks >= kSilence) {
    return;
  }
  if (slow_) {
    line_ = ticks < kSlowHalf;
    return;
  }
  // Only a 0 is a whole cell without a change, so each 0 shows which changes are the cells' starts.
  if (ticks >= kFastHalf) {
    in_middle_ = false;
    receive_bit(false);
  } else if (in_middle_) {
    in_middle_ = false;
    receive_bit(true);
  } else {
    in_middle_ = true;
  }
}

// At 300 baud the UART's own clock, sixteen to a bit, finds the bits' middles from the start bit's edge.
void CutsInterface::sample_line() {
  constexpr int kTicksPerSample = kSlowCell / kSamplesPerBit;
  if (bit_number_ == 0) {
    if (!line_) {
      bit_number_ = 1;
      shift_in_ = 0;
      sample_ticks_ = kSlowCell + kSlowCell / 2;
    }
    return;
  }
  --sample_ticks_;
  // a start bit that is over by its middle was none
  if (bit_number_ == 1 && sample_ticks_ == kSlowCell + kTicksPerSample && line_) {
    bit_number_ = 0;
    return;
  }
  if (sample_ticks_ == 0) {
    sample_ticks_ = kSlowCell;
    receive_bit(line_);
  }
}

void CutsInterface::receive_bit(bool bit) {
  if (bit_number_ == 0) {
    if (!bit) {
      bit_number_ = 1;
      shift_in_ = 0;
    }
    return;
  }
  if (bit_number_ == kStopBit) {
    deliver(bit);
    bit_number_ = 0;
    return;
  }
  if (bit) {
    shift_in_ = static_cast<std::uint8_t>(shift_in_ | (1 << (bit_number_ - 1)));
  }
  ++bit_number_;
}

void CutsInterface::deliver(bool stop_bit) {
  overrun_ = received_;
  framing_error_ = !stop_bit;
  data_in_ = shift_in_;
  received_ = true;
}

void CutsInterface::write_data(std::uint8_t value) {
  data_out_ = value;
  waiting_ = true;
}

std::uint8_t CutsInterface::read_data() {
  received_ = false;
  return data_in_;
}

bool CutsInterface::next_bit() {
  if (bits_left_ == 0) {
    if (!waiting_) {
      return true;
    }
    waiting_ = false;
    constexpr unsigned kStopBits = 0x600;
    shift_out_ = static_cast<std::uint16_t>(kStopBits | static_cast<unsigned>(data_out_ << 1));
    bits_left_ = kCharacterBits;
  }
  const bool bit = (shift_out_ & 1) != 0;
  shift_out_ = static_cast<std::uint16_t>(shift_out_ >> 1);
  --bits_left_;
  return bit;
}

void CutsInterface::send_tick() {
  if (cell_tick_ == 0) {
    bit_out_ = next_bit();
  }
  bool change = false;
  if (slow_) {
    constexpr int kHighHalf = 4; // of 2400 Hz
    constexpr int kLowHalf = 8;  // of 1200 Hz
    change = cell_tick_ % (bit_out_ ? kHighHalf : kLowHalf) == 0;
  } else {
    change = cell_tick_ == 0 || (bit_out_ && cell_tick_ == kFastCell / 2);
  }
  if (change) {
    output_ = !output_;
  }
  ++cell_tick_;
  if (cell_tick_ == (slow_ ? kSlowCell : kFastCell)) {
    cell_tick_ = 0;
  }
}

void CutsInterface::sync_state(emu::StateArchive& archive) {
  archive.section("cuts", 1, [&] {
    archive.sync("slow", slow_);
    archive.sync("level", level_);
    archive.sync("since_edge", since_edge_);
    archive.sync("in_middle", in_middle_);
    archive.sync("line", line_);
    archive.sync("sample_ticks", sample_ticks_);
    archive.sync("bit_number", bit_number_);
    archive.sync("shift_in", shift_in_);
    archive.sync("data_in", data_in_);
    archive.sync("received", received_);
    archive.sync("overrun", overrun_);
    archive.sync("framing_error", framing_error_);
    archive.sync("output", output_);
    archive.sync("bit_out", bit_out_);
    archive.sync("cell_tick", cell_tick_);
    archive.sync("bits_left", bits_left_);
    archive.sync("shift_out", shift_out_);
    archive.sync("data_out", data_out_);
    archive.sync("waiting", waiting_);
  });
}

} // namespace vitrine::devices
