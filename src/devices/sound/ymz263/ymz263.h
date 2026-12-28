// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: 86Box @ be2200c23e src/sound/snd_ymz263b.c, snd_adlibgold.c (GPL-2.0-or-later; the registers, the
// formats and the times), Copyright 2026 Xeon3D and the 86Box contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Yamaha's YMZ263B, the MMA: two channels that play or record samples through queues of 128 bytes, three timers and a
// MIDI port. The AdLib Gold has one, and Yamaha's Copera.
class Ymz263 {
public:
  static constexpr int kTicksPerSecond = 529'200; // twelve to a sample at 44.1 kHz
  static constexpr std::size_t kChannels = 2;

  Ymz263() { reset(); }
  void reset();
  // One tick of 1.89 microseconds.
  void step();

  void select(std::uint8_t index) { index_ = index; }
  // Each channel has a data port of its own. The registers that they share are behind the first.
  void write(std::size_t channel, std::uint8_t value);
  std::uint8_t read(std::size_t channel);
  // Reading takes back what has been reported: the queues, the timers and an overrun.
  std::uint8_t read_status();
  [[nodiscard]] bool interrupt() const;

  // A channel's output, and to which sides it goes.
  [[nodiscard]] int left() const { return side(kLeft); }
  [[nodiscard]] int right() const { return side(kRight); }
  // What a recording channel hears.
  void set_input(int sample) { input_ = sample; }

  // MIDI: a byte that has come in, and one that has gone out.
  void receive(std::uint8_t value);
  [[nodiscard]] bool take_sent(std::uint8_t& value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kQueue = 128;
  static constexpr std::uint32_t kMidiQueue = 16;
  // the channels' control, register 9
  static constexpr unsigned kGo = 0x01, kPlay = 0x02, kPcm = 0x04, kLeft = 0x20, kRight = 0x40, kReset = 0x80;
  // the status
  static constexpr unsigned kQueues = 0x03, kReceived = 0x04, kSendMore = 0x08, kTimer0 = 0x10, kTimer1 = 0x20,
                            kTimer2 = 0x40, kOverrun = 0x80;

  struct Channel {
    std::array<std::uint8_t, kQueue> queue{};
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    std::uint8_t control = 0;
    std::uint8_t volume = 0xFF;
    std::uint8_t format = 0;
    std::int32_t wait = 0; // ticks to the next sample
    std::int32_t sample = 0;
    std::int32_t width = 0;  // the ADPCM's step
    std::uint8_t packed = 0; // the half of a byte that waits for the other
    bool second = false;     // the lower half is next
  };

  [[nodiscard]] static int period(const Channel& channel);
  [[nodiscard]] static std::uint32_t threshold(const Channel& channel);
  [[nodiscard]] int side(unsigned bit) const;
  static std::uint8_t take(Channel& channel);
  static void decode(Channel& channel, unsigned code);
  static void start_adpcm(Channel& channel);
  void put(Channel& channel, unsigned value);
  void write_control(std::size_t index, std::uint8_t value);
  void play(std::size_t index);
  void record(std::size_t index);
  void record_nibble(Channel& channel);
  void count_timers();
  void step_midi();

  std::array<Channel, kChannels> channels_{};
  std::uint8_t index_ = 0;
  std::uint8_t status_ = 0;
  std::array<std::uint8_t, 16> registers_{};
  std::int32_t timer0_ = 0;
  std::int32_t base_ = 0;
  std::int32_t timer1_ = 0;
  std::int32_t timer2_ = 0;
  std::uint8_t timer2_high_ = 0; // as it was when the low half was read
  std::int32_t input_ = 0;

  std::array<std::uint8_t, kMidiQueue> received_{};
  std::uint32_t received_count_ = 0;
  std::array<std::uint8_t, kMidiQueue> sending_{};
  std::uint32_t sending_count_ = 0;
  std::int32_t midi_wait_ = 0;
  std::uint8_t sent_ = 0;
  bool has_sent_ = false;
  bool asks_for_more_ = false; // to send; a read of the status takes the request back, though not the bit
};

} // namespace vitrine::devices
