// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from J. Shepherd and S. Leask's Deep Thought schematic, Jeff Shepherd's DOS disassembly (the port
// numbers and the write/read sequences), Motorola's MC6821 and MC6850 data sheets and Simon Owen's
// deepthought/dti.txt (the recording's format). See docs/jupace.md.

#include "cores/jupace/deep_thought.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <string>

namespace vitrine::cores::jupace {

namespace {

constexpr int kFrameBits = 11;  // start, 8 data, odd parity, stop
constexpr int kLoadStartSlot = 250;  // 2 ms after index: the DOS's blank before its block header
constexpr int kIdleGuardSlots = 125;  // 1 ms of idle clock pulses after a block

bool packed_get(const std::vector<std::uint8_t>& packed, int bit) {
  return (packed[static_cast<std::size_t>(bit >> 3)] & (1U << (bit & 7))) != 0;
}

void packed_set(std::vector<std::uint8_t>& packed, int bit, bool value) {
  auto& byte = packed[static_cast<std::size_t>(bit >> 3)];
  if (value) {
    byte |= static_cast<std::uint8_t>(1U << (bit & 7));
  } else {
    byte &= static_cast<std::uint8_t>(~(1U << (bit & 7)));
  }
}

bool odd_parity_bit(std::uint8_t byte) {
  // the parity bit makes the total number of one bits (8 data bits plus parity) odd
  return (std::popcount(static_cast<unsigned>(byte)) & 1) == 0;
}

// Encodes the .dti track bytes as UART frames in the revolution, starting 2 ms after the index when they fit
// there (as the DOS writes them) and at the index otherwise.
void encode_track(const std::vector<std::uint8_t>& bytes, std::vector<std::uint8_t>& bits,
                  std::vector<std::uint8_t>& clocked) {
  if (bytes.empty()) {
    return;
  }
  const int frame_bits = static_cast<int>(bytes.size()) * kFrameBits;
  if (frame_bits > DeepThoughtMedium::kTrackSlots) {
    throw std::runtime_error("The .dti image has a track of " + std::to_string(bytes.size()) +
                             " bytes, more than a 300 rpm revolution can carry (" +
                             std::to_string(DeepThoughtMedium::kTrackSlots / kFrameBits) + " bytes)");
  }
  const int start = frame_bits <= DeepThoughtMedium::kTrackSlots - kLoadStartSlot ? kLoadStartSlot : 0;
  bits.assign(DeepThoughtMedium::kPackedBytes, 0xFF);
  clocked.assign(DeepThoughtMedium::kPackedBytes, 0x00);
  int slot = start;
  for (const std::uint8_t byte : bytes) {
    for (int i = 0; i < kFrameBits; ++i) {
      bool value = true;
      if (i == 0) {
        value = false;  // start bit
      } else if (i <= 8) {
        value = (byte & (1U << (i - 1))) != 0;
      } else if (i == 9) {
        value = odd_parity_bit(byte);
      }
      packed_set(bits, slot, value);
      ++slot;
    }
  }
  // The separator is clocked over the written block and the idle clock pulses the DOS leaves around it.
  const int clock_end = std::min(DeepThoughtMedium::kTrackSlots, start + frame_bits + kIdleGuardSlots);
  for (int i = 0; i < clock_end; ++i) {
    packed_set(clocked, i, true);
  }
}

// Decodes the UART frames of a track's bit stream back to .dti bytes, stopping at the first idle after the
// block (the format's trimming rule).
std::vector<std::uint8_t> decode_track(const std::vector<std::uint8_t>& bits) {
  std::vector<std::uint8_t> bytes;
  if (bits.empty()) {
    return bytes;
  }
  int first = -1;
  for (int i = 0; i < DeepThoughtMedium::kTrackSlots; ++i) {
    if (!packed_get(bits, i)) {
      first = i;
      break;
    }
  }
  if (first < 0) {
    return bytes;
  }
  constexpr int kMaxBytes = DeepThoughtMedium::kTrackSlots / kFrameBits;
  int pos = first;
  for (int n = 0; n < kMaxBytes; ++n) {
    if (packed_get(bits, pos)) {
      break;  // not a start bit: the line is idle
    }
    std::uint8_t byte = 0;
    for (int b = 0; b < 8; ++b) {
      if (packed_get(bits, (pos + 1 + b) % DeepThoughtMedium::kTrackSlots)) {
        byte |= static_cast<std::uint8_t>(1U << b);
      }
    }
    const bool stop = packed_get(bits, (pos + 10) % DeepThoughtMedium::kTrackSlots);
    if (!stop) {
      break;  // a framing error; the DOS rejects the track and the block ends here
    }
    bytes.push_back(byte);
    pos = (pos + kFrameBits) % DeepThoughtMedium::kTrackSlots;
    if (packed_get(bits, pos)) {
      break;  // an idle bit after the stop bit: the block's end
    }
  }
  return bytes;
}

} // namespace

// ---- DeepThoughtMedium ----

DeepThoughtMedium::DeepThoughtMedium(const DtiImage& image)
    : tracks_per_side_(image.tracks_per_side), sides_(image.sides), track_block_size_(image.track_block_size) {
  const std::size_t count = static_cast<std::size_t>(tracks_per_side_) * static_cast<std::size_t>(sides_);
  if (image.tracks.size() != count) {
    throw std::runtime_error("The .dti image's track table does not match its geometry");
  }
  tracks_.resize(count);
  for (std::size_t i = 0; i < count; ++i) {
    tracks_[i].flags = image.tracks[i].flags;
    encode_track(image.tracks[i].data, tracks_[i].bits, tracks_[i].clocked);
  }
}

DeepThoughtMedium DeepThoughtMedium::blank(std::uint8_t tracks_per_side, std::uint8_t sides,
                                           std::uint16_t track_block_size) {
  DeepThoughtMedium medium;
  medium.tracks_per_side_ = tracks_per_side;
  medium.sides_ = sides;
  medium.track_block_size_ = track_block_size;
  medium.tracks_.resize(static_cast<std::size_t>(tracks_per_side) * sides);
  return medium;
}

int DeepThoughtMedium::track_index(int cylinder, int side) const {
  if (cylinder < 0 || side < 0 || cylinder >= tracks_per_side_ || side >= sides_) {
    return -1;
  }
  return side * tracks_per_side_ + cylinder;
}

const DeepThoughtMedium::Track* DeepThoughtMedium::track(int cylinder, int side) const {
  const int index = track_index(cylinder, side);
  return index >= 0 && static_cast<std::size_t>(index) < tracks_.size() ? &tracks_[static_cast<std::size_t>(index)]
                                                                        : nullptr;
}

DeepThoughtMedium::Track* DeepThoughtMedium::mutable_track(int cylinder, int side) {
  const int index = track_index(cylinder, side);
  return index >= 0 && static_cast<std::size_t>(index) < tracks_.size() ? &tracks_[static_cast<std::size_t>(index)]
                                                                        : nullptr;
}

bool DeepThoughtMedium::read_bit(int cylinder, int side, int slot) const {
  const Track* t = track(cylinder, side);
  if (t == nullptr || t->bits.empty()) {
    return true;  // an unwritten track is all idle mark bits
  }
  return packed_get(t->bits, slot);
}

bool DeepThoughtMedium::has_clock(int cylinder, int side, int slot) const {
  const Track* t = track(cylinder, side);
  if (t == nullptr || t->clocked.empty()) {
    return false;
  }
  return packed_get(t->clocked, slot);
}

void DeepThoughtMedium::remember_original(int index) {
  if (originals_.find(index) == originals_.end()) {
    originals_.emplace(index, TrackState{tracks_[static_cast<std::size_t>(index)]});
  }
}

void DeepThoughtMedium::write_slot(int cylinder, int side, int slot, bool value) {
  const int index = track_index(cylinder, side);
  if (index < 0 || static_cast<std::size_t>(index) >= tracks_.size()) {
    return;
  }
  Track& t = tracks_[static_cast<std::size_t>(index)];
  const bool old = t.bits.empty() ? true : packed_get(t.bits, slot);
  if (old != value) {
    remember_original(index);
    if (t.bits.empty()) {
      t.bits.assign(kPackedBytes, 0xFF);
    }
    packed_set(t.bits, slot, value);
    t.flags = 0;
    ++changes_;
  }
  if (t.clocked.empty()) {
    t.clocked.assign(kPackedBytes, 0x00);
  }
  packed_set(t.clocked, slot, true);
}

DtiImage DeepThoughtMedium::to_dti() const {
  DtiImage image;
  image.tracks_per_side = static_cast<std::uint8_t>(tracks_per_side_);
  image.sides = static_cast<std::uint8_t>(sides_);
  image.track_block_size = static_cast<std::uint16_t>(track_block_size_);
  image.tracks.resize(tracks_.size());
  for (std::size_t i = 0; i < tracks_.size(); ++i) {
    image.tracks[i].flags = tracks_[i].flags;
    image.tracks[i].data = decode_track(tracks_[i].bits);
  }
  return image;
}

void DeepThoughtMedium::revert_writes() {
  for (const auto& [index, original] : originals_) {
    tracks_[static_cast<std::size_t>(index)] = original.track;
  }
  if (!originals_.empty()) {
    ++changes_;
  }
  originals_.clear();
}

void DeepThoughtMedium::restore_track(int index, Track track) {
  if (index < 0 || static_cast<std::size_t>(index) >= tracks_.size()) {
    return;
  }
  if (originals_.find(index) == originals_.end()) {
    originals_.emplace(index, TrackState{tracks_[static_cast<std::size_t>(index)]});
  }
  tracks_[static_cast<std::size_t>(index)] = std::move(track);
  ++changes_;
}

void DeepThoughtMedium::sync_writes(emu::StateArchive& archive) {
  archive.section("DeepThoughtDiskWrites", 1, [&] {
    auto count = static_cast<std::uint32_t>(originals_.size());
    archive.sync("count", count);
    if (archive.is_reading()) {
      revert_writes();
    }
    std::vector<int> keys;
    if (!archive.is_reading()) {
      for (const auto& [index, original] : originals_) {
        (void)original;
        keys.push_back(index);
      }
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      const auto n = std::to_string(i);
      int index = archive.is_reading() ? 0 : keys[i];
      std::vector<std::uint8_t> bits;
      std::vector<std::uint8_t> clocked;
      std::uint8_t flags = 0;
      if (!archive.is_reading()) {
        const Track& t = tracks_[static_cast<std::size_t>(index)];
        bits = t.bits;
        clocked = t.clocked;
        flags = t.flags;
      }
      archive.sync("key" + n, index);
      archive.sync_vector("bits" + n, bits);
      archive.sync_vector("clocked" + n, clocked);
      archive.sync("flags" + n, flags);
      if (archive.is_reading()) {
        Track track;
        track.bits = std::move(bits);
        track.clocked = std::move(clocked);
        track.flags = flags;
        restore_track(index, std::move(track));
      }
    }
  });
}

// ---- DeepThought ----

DeepThought::DeepThought() {
  power_on();
}

void DeepThought::power_on() {
  pia_.reset();
  acia_.power_on();
  last_cycle_ = 0;
  bit_phase_ = 0;
  position_ = 0;
  head_ = 0;
  steps_ = 0;
  bumps_ = 0;
  reset_transmitter();
}

void DeepThought::reset() {
  // the board's RESET line goes to the PIA and to nothing else; the ROM's Setup reinitialises the ACIA
  pia_.reset();
  acia_.power_on();
  reset_transmitter();
}

void DeepThought::reset_transmitter() {
  tx_holding_valid_ = false;
  tx_holding_ = 0;
  tx_active_ = false;
  tx_byte_ = 0;
  tx_bit_index_ = 0;
}

bool DeepThought::acia_selected(std::uint16_t port) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  // CS0=A0 high, CS1=NOR(A4,A6) high (A4=0, A6=0), /CS2=A3 low
  return (low & 0x01) != 0 && (low & 0x08) == 0 && (low & 0x10) == 0 && (low & 0x40) == 0;
}

bool DeepThought::pia_selected(std::uint16_t port) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  // CS0=A0 high, CS1=A3 high, /CS2=OR(A4,A6) low (A4=0, A6=0)
  return (low & 0x01) != 0 && (low & 0x08) != 0 && (low & 0x10) == 0 && (low & 0x40) == 0;
}

bool DeepThought::frame_bit(std::uint8_t byte, int index) {
  if (index == 0) {
    return false;  // start bit
  }
  if (index <= 8) {
    return (byte & (1U << (index - 1))) != 0;
  }
  if (index == 9) {
    return odd_parity_bit(byte);
  }
  return true;  // stop bit
}

void DeepThought::advance(std::int64_t cycle) {
  if (cycle <= last_cycle_) {
    return;
  }
  const std::int64_t delta = cycle - last_cycle_;
  last_cycle_ = cycle;
  bit_phase_ += delta;
  const std::int64_t ticks = bit_phase_ / kTstatesPerBit;
  bit_phase_ %= kTstatesPerBit;
  if (ticks <= 0) {
    return;
  }
  // Nothing in a tick changes anything while the motor is stopped and the transmitter is idle.
  if (!motor_on() && !tx_active_ && !tx_holding_valid_) {
    return;
  }
  for (std::int64_t i = 0; i < ticks; ++i) {
    tick();
  }
}

std::uint8_t DeepThought::drive_status() const {
  const std::uint8_t b = pia_.b_output();
  const bool selected = (b & 0x02) == 0;  // DS1 active low: drive 0
  const bool motor = motor_on();
  const bool has_disk = medium_ != nullptr;
  const bool index_low = motor && selected && has_disk && position_ < kIndexSlots;
  const bool track0 = selected && head_ == 0;
  const bool write_protected = selected && has_disk && medium_->write_protected;
  std::uint8_t value = 0xFF;
  if (!index_low) {
    value |= 0x01;
  } else {
    value &= static_cast<std::uint8_t>(~0x01);
  }
  // PA1 reads the drive's /TRACK0: low at track 0
  if (!track0) {
    value |= 0x02;
  } else {
    value &= static_cast<std::uint8_t>(~0x02);
  }
  // PA2 reads the drive's /WRITE PROTECT: low when protected
  if (!write_protected) {
    value |= 0x04;
  } else {
    value &= static_cast<std::uint8_t>(~0x04);
  }
  return value;
}

void DeepThought::step_head(int delta) {
  const int max_tracks = medium_ != nullptr ? medium_->tracks_per_side() : 40;
  int next = head_ + delta;
  ++steps_;
  if (next < 0) {
    next = 0;
    ++bumps_;
  } else if (next >= max_tracks) {
    next = max_tracks - 1;
    ++bumps_;
  }
  head_ = next;
}

void DeepThought::tick() {
  const std::uint8_t a = pia_.a_output();
  const std::uint8_t b = pia_.b_output();
  const bool motor = (a & 0x40) == 0;       // PA6: MOTOR ON, active low
  const bool write_gate = (a & 0x08) == 0;  // PA3: WRITE ENABLE, active low
  const bool selected = (b & 0x02) == 0;    // PB1: DS1, active low
  const int side = (b & 0x01) == 0 ? 1 : 0; // PB0: side select, low for side 1

  if (!tx_active_ && tx_holding_valid_) {
    tx_active_ = true;
    tx_byte_ = tx_holding_;
    tx_holding_valid_ = false;
    tx_bit_index_ = 0;
    acia_.transmit();  // the data register is empty again once its byte moves to the shifter
  }
  const bool tx_bit = tx_active_ ? frame_bit(tx_byte_, tx_bit_index_) : true;

  if (medium_ != nullptr && motor && selected) {
    if (write_gate) {
      if (!medium_->write_protected) {
        medium_->write_slot(head_, side, position_, tx_bit);
      }
    } else if (medium_->has_clock(head_, side, position_)) {
      acia_.receive_bit(medium_->read_bit(head_, side, position_));
    }
  }

  if (tx_active_) {
    ++tx_bit_index_;
    if (tx_bit_index_ == kFrameBits) {
      tx_bit_index_ = 0;
      if (tx_holding_valid_) {
        tx_byte_ = tx_holding_;
        tx_holding_valid_ = false;
        acia_.transmit();
      } else {
        tx_active_ = false;
      }
    }
  }

  if (motor) {
    position_ = (position_ + 1) % DeepThoughtMedium::kTrackSlots;
  }
}

std::uint8_t DeepThought::read_port(std::uint16_t port, std::int64_t cycle) {
  advance(cycle);
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  const bool read_direction = (low & 0x20) != 0;
  if (acia_selected(port)) {
    if (!read_direction) {
      return 0xFF;
    }
    return acia_.read((low & 0x02) != 0 ? 1 : 0);
  }
  if (pia_selected(port)) {
    if (!read_direction) {
      return 0xFF;
    }
    pia_.input_a = drive_status();
    const int reg = (low >> 1) & 3;
    return pia_.read_access(reg);
  }
  return 0xFF;
}

void DeepThought::write_port(std::uint16_t port, std::uint8_t value, std::int64_t cycle) {
  advance(cycle);
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  const bool write_direction = (low & 0x20) == 0;
  if (acia_selected(port)) {
    if (!write_direction) {
      return;
    }
    if ((low & 0x02) == 0) {
      const bool master_reset = (value & 0x03) == 0x03;
      acia_.write(0, value);
      if (master_reset) {
        reset_transmitter();
      }
    } else {
      acia_.write(1, value);
      tx_holding_ = value;
      tx_holding_valid_ = true;
    }
    return;
  }
  if (pia_selected(port)) {
    if (!write_direction) {
      return;
    }
    const int reg = (low >> 1) & 3;
    const std::uint8_t old_a = pia_.a_output();
    pia_.write(reg, value);
    const std::uint8_t new_a = pia_.a_output();
    if (reg == 0 && (pia_.cra() & 0x04) != 0) {
      // PA5 is STEP, active low: one pulse per write of 1 then 0 (the DOS's Step routine)
      if ((old_a & 0x20) != 0 && (new_a & 0x20) == 0) {
        // PA4 1 steps towards track 0, 0 steps away from it
        step_head((new_a & 0x10) != 0 ? -1 : 1);
      }
    }
  }
}

void DeepThought::sync_state(emu::StateArchive& archive, std::int64_t cycle) {
  if (!archive.is_reading()) {
    advance(cycle);
  }
  archive.section("DeepThought", 1, [&] {
    archive.sync("last_cycle", last_cycle_);
    archive.sync("bit_phase", bit_phase_);
    archive.sync("position", position_);
    archive.sync("head", head_);
    archive.sync("steps", steps_);
    archive.sync("bumps", bumps_);
    archive.sync("tx_holding_valid", tx_holding_valid_);
    archive.sync("tx_holding", tx_holding_);
    archive.sync("tx_active", tx_active_);
    archive.sync("tx_byte", tx_byte_);
    archive.sync("tx_bit_index", tx_bit_index_);
    pia_.sync_state(archive);
    acia_.sync_state(archive);
  });
}

} // namespace vitrine::cores::jupace
