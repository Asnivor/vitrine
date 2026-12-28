// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: 86Box @ be2200c23e src/sound/snd_ymz263b.c, snd_adlibgold.c (GPL-2.0-or-later; the registers, the
// formats and the times), Copyright 2026 Xeon3D and the 86Box contributors

#include "devices/sound/ymz263/ymz263.h"

#include <algorithm>
#include <span>
#include <string>

namespace vitrine::devices {
namespace {

enum Register : std::uint8_t {
  kTimer0Low = 2,
  kTimer0High,
  kBaseLow,
  kBaseHigh, // and, in its upper half, timer 1
  kTimer2Low,
  kTimer2High,
  kTimerControl,
  kControl,
  kVolume,
  kData,
  kFormat,
  kMidiControl,
  kMidiData
};

// the timers' control: a bit starts each, and three more keep their interrupts back
constexpr unsigned kRunTimer0 = 0x01, kRunTimer1 = 0x02, kRunTimer2 = 0x04, kRunBase = 0x08;
constexpr unsigned kTimerMasks = 0x70;
// the MIDI port's
constexpr unsigned kReceiveMask = 0x01, kReceiveReset = 0x02, kSendMask = 0x04, kSendReset = 0x08, kOverrunMask = 0x10,
                   kOverrunReset = 0x20;
constexpr unsigned kQueueMask = 0x02; // the format's
constexpr int kMidiTicks = 169;       // ten bits at 31,250 a second

constexpr std::int32_t kSmallestWidth = 127;
constexpr std::int32_t kLargestWidth = 24'576;
constexpr std::int32_t kMost = 32'767;

// A counter that is set to 0 goes round.
constexpr std::int32_t from(std::int32_t value, std::int32_t whole) { return value != 0 ? value : whole; }

} // namespace

void Ymz263::reset() {
  channels_ = {};
  for (Channel& channel : channels_)
    start_adpcm(channel);
  index_ = status_ = 0;
  registers_ = {};
  registers_[kMidiControl] = 0x3F;
  registers_[kTimerControl] = kTimerMasks;
  timer0_ = base_ = timer1_ = timer2_ = 0;
  timer2_high_ = 0;
  received_count_ = sending_count_ = 0;
  midi_wait_ = 0;
  has_sent_ = false;
  asks_for_more_ = false;
}

int Ymz263::period(const Channel& channel) {
  constexpr std::array<int, 4> kPcmTicks{12, 24, 48, 72};
  constexpr std::array<int, 4> kAdpcmTicks{24, 48, 72, 96};
  const std::size_t rate = channel.control >> 3 & 3;
  return (channel.control & kPcm) != 0 ? kPcmTicks[rate] : kAdpcmTicks[rate];
}

std::uint32_t Ymz263::threshold(const Channel& channel) { return (7U - (channel.format >> 2 & 7U)) * 16; }

int Ymz263::side(unsigned bit) const {
  int total = 0;
  for (const Channel& channel : channels_)
    total += (channel.control & bit) != 0 ? channel.sample * channel.volume / 0xFF : 0;
  return total;
}

// ---- the registers ----

void Ymz263::write(std::size_t index, std::uint8_t value) {
  Channel& channel = channels_[index];
  switch (index_) {
  case kControl:
    write_control(index, value);
    return;
  case kVolume:
    channel.volume = value;
    return;
  case kData:
    put(channel, value);
    if (channel.count >= threshold(channel))
      status_ = static_cast<std::uint8_t>(status_ & ~(1U << index));
    return;
  case kFormat:
    channel.format = value;
    return;
  default:
    break;
  }
  if (index != 0 || index_ >= registers_.size())
    return;
  const unsigned before = registers_[index_];
  registers_[index_] = value;
  if (index_ == kTimerControl) {
    const unsigned starts = value & ~before;
    if ((starts & kRunTimer0) != 0)
      timer0_ = from(registers_[kTimer0Low] | registers_[kTimer0High] << 8, 0x10000);
    if ((starts & kRunTimer1) != 0)
      timer1_ = from(registers_[kBaseHigh] >> 4, 0x10);
    if ((starts & kRunTimer2) != 0)
      timer2_ = from(registers_[kTimer2Low] | registers_[kTimer2High] << 8, 0x10000);
    if ((starts & kRunBase) != 0)
      base_ = from(registers_[kBaseLow] | (registers_[kBaseHigh] & 0x0F) << 8, 0x1000);
  } else if (index_ == kMidiControl) {
    if ((value & kReceiveReset) != 0) {
      received_count_ = 0;
      status_ &= static_cast<std::uint8_t>(~kReceived);
    }
    if ((value & kSendReset) != 0) {
      sending_count_ = 0;
      midi_wait_ = 0;
      status_ &= static_cast<std::uint8_t>(~kSendMore);
    } else if (sending_count_ == 0) {
      status_ |= kSendMore;
      asks_for_more_ = true;
    }
    if ((value & kOverrunReset) != 0)
      status_ &= static_cast<std::uint8_t>(~kOverrun);
  } else if (index_ == kMidiData && (registers_[kMidiControl] & kSendReset) == 0) {
    if (sending_count_ < kMidiQueue)
      sending_[sending_count_++] = value;
    status_ &= static_cast<std::uint8_t>(~kSendMore);
  }
}

std::uint8_t Ymz263::read(std::size_t index) {
  Channel& channel = channels_[index];
  switch (index_) {
  case kControl:
    return channel.control;
  case kVolume:
    return channel.volume;
  case kData:
    return (channel.control & kPlay) != 0 ? std::uint8_t{0} : take(channel);
  case kFormat:
    return channel.format;
  case kTimer2Low:
    timer2_high_ = static_cast<std::uint8_t>(timer2_ >> 8);
    return static_cast<std::uint8_t>(timer2_);
  case kTimer2High:
    return timer2_high_;
  case kMidiData: {
    if (received_count_ == 0)
      return 0;
    const std::uint8_t value = received_[0];
    std::copy(received_.begin() + 1, received_.end(), received_.begin());
    if (--received_count_ == 0)
      status_ &= static_cast<std::uint8_t>(~kReceived);
    return value;
  }
  default:
    return index == 0 && index_ < registers_.size() ? registers_[index_] : std::uint8_t{0xFF};
  }
}

std::uint8_t Ymz263::read_status() {
  const std::uint8_t status = status_;
  status_ &= kReceived | kSendMore;
  asks_for_more_ = false; // the Copera's programs answer with nothing when they have no more to send
  return status;
}

bool Ymz263::interrupt() const {
  unsigned held = registers_[kTimerControl] & kTimerMasks; // these stand in the status's places
  for (std::size_t index = 0; index < kChannels; ++index)
    held |= (channels_[index].format & kQueueMask) != 0 ? 1U << index : 0;
  const unsigned midi = registers_[kMidiControl];
  held |= (midi & kReceiveMask) != 0 ? kReceived : 0;
  held |= (midi & kSendMask) != 0 || !asks_for_more_ ? kSendMore : 0;
  held |= (midi & kOverrunMask) != 0 ? kOverrun : 0;
  return (status_ & ~held) != 0;
}

void Ymz263::write_control(std::size_t index, std::uint8_t value) {
  Channel& channel = channels_[index];
  const unsigned changed = channel.control ^ value;
  if ((value & kReset) != 0 || (changed & (kPcm | kPlay)) != 0)
    start_adpcm(channel);
  if ((value & kReset) != 0) {
    channel.first = channel.count = 0;
    channel.sample = 0;
    status_ = static_cast<std::uint8_t>(status_ & ~(1U << index));
  }
  channel.control = value;
  if ((changed & value & kGo) != 0)
    channel.wait = period(channel);
}

// ---- samples ----

void Ymz263::start_adpcm(Channel& channel) {
  channel.sample = 0;
  channel.width = kSmallestWidth;
  channel.packed = 0;
  channel.second = false;
}

void Ymz263::put(Channel& channel, unsigned value) {
  if (channel.count < kQueue)
    channel.queue[(channel.first + channel.count++) % kQueue] = static_cast<std::uint8_t>(value);
  else if ((channel.control & kPlay) == 0)
    status_ |= kOverrun;
}

std::uint8_t Ymz263::take(Channel& channel) {
  if (channel.count == 0)
    return 0;
  const std::uint8_t value = channel.queue[channel.first];
  channel.first = (channel.first + 1) % kQueue;
  --channel.count;
  return value;
}

// Yamaha's ADPCM, four bits to a sample.
void Ymz263::decode(Channel& channel, unsigned code) {
  constexpr std::array<std::int32_t, 8> kWider{57, 57, 57, 57, 77, 102, 128, 153}; // in 64ths
  const unsigned size = code & 7;
  const std::int32_t change = static_cast<std::int32_t>(size * 2 + 1) * channel.width >> 3;
  channel.sample = std::clamp(channel.sample + ((code & 8) != 0 ? -change : change), -kMost - 1, kMost);
  channel.width = std::clamp(channel.width * kWider[size] >> 6, kSmallestWidth, kLargestWidth);
}

void Ymz263::play(std::size_t index) {
  Channel& channel = channels_[index];
  if ((channel.control & kPcm) == 0) {
    if (channel.second) {
      decode(channel, channel.packed & 0x0FU);
      channel.second = false;
    } else if (channel.count != 0) {
      channel.packed = take(channel);
      decode(channel, channel.packed >> 4);
      channel.second = true;
    }
  } else {
    const unsigned format = channel.format >> 5 & 3;
    const bool pair = format == 1 || format == 2;
    if (channel.count >= (pair ? 2U : 1U)) { // or the last one stays
      const int low = take(channel);
      if (!pair)
        channel.sample = static_cast<std::int8_t>(low) * 256;
      else if (const int high = take(channel); format == 1)
        channel.sample = static_cast<std::int16_t>((low | high << 8) << 4);
      else
        channel.sample = static_cast<std::int16_t>((low & 0xF0) | high << 8);
    }
  }
  if (channel.count < threshold(channel))
    status_ = static_cast<std::uint8_t>(status_ | 1U << index);
}

void Ymz263::record_nibble(Channel& channel) {
  const std::int32_t away = input_ - channel.sample;
  const std::int32_t size = std::min((away < 0 ? -away : away) * 4 / channel.width, 7);
  const auto code = static_cast<unsigned>(size) | (away < 0 ? 8U : 0U);
  decode(channel, code);
  if (channel.second)
    put(channel, channel.packed | code);
  else
    channel.packed = static_cast<std::uint8_t>(code << 4);
  channel.second = !channel.second;
}

void Ymz263::record(std::size_t index) {
  Channel& channel = channels_[index];
  if ((channel.control & kPcm) == 0) {
    record_nibble(channel);
  } else {
    const int sample = input_ >> 4; // twelve bits
    switch (channel.format >> 5 & 3) {
    case 1:
      put(channel, static_cast<unsigned>(sample) & 0xFF);
      put(channel, static_cast<unsigned>(sample >> 8) & 0xFF);
      break;
    case 2:
      put(channel, static_cast<unsigned>(sample << 4) & 0xF0);
      put(channel, static_cast<unsigned>(sample >> 4) & 0xFF);
      break;
    default:
      put(channel, static_cast<unsigned>(sample >> 4) & 0xFF);
      break;
    }
  }
  if (channel.count > threshold(channel))
    status_ = static_cast<std::uint8_t>(status_ | 1U << index);
}

// ---- time ----

void Ymz263::step() {
  for (std::size_t index = 0; index < kChannels; ++index) {
    Channel& channel = channels_[index];
    if ((channel.control & kGo) == 0 || --channel.wait > 0)
      continue;
    channel.wait = period(channel);
    if ((channel.control & kPlay) != 0)
      play(index);
    else
      record(index);
  }
  if ((registers_[kTimerControl] & (kRunTimer0 | kRunBase)) != 0)
    count_timers();
  if (midi_wait_ != 0 || sending_count_ != 0)
    step_midi();
}

void Ymz263::count_timers() {
  const unsigned control = registers_[kTimerControl];
  if ((control & kRunTimer0) != 0 && --timer0_ <= 0) {
    timer0_ = from(registers_[kTimer0Low] | registers_[kTimer0High] << 8, 0x10000);
    status_ |= kTimer0;
  }
  if ((control & kRunBase) == 0 || --base_ > 0)
    return;
  base_ = from(registers_[kBaseLow] | (registers_[kBaseHigh] & 0x0F) << 8, 0x1000);
  if ((control & kRunTimer1) != 0 && --timer1_ <= 0) {
    timer1_ = from(registers_[kBaseHigh] >> 4, 0x10);
    status_ |= kTimer1;
  }
  if ((control & kRunTimer2) != 0 && --timer2_ <= 0) {
    timer2_ = from(registers_[kTimer2Low] | registers_[kTimer2High] << 8, 0x10000);
    status_ |= kTimer2;
  }
}

void Ymz263::step_midi() {
  if (midi_wait_ != 0 && --midi_wait_ != 0)
    return;
  if (sending_count_ == 0)
    return;
  sent_ = sending_[0];
  has_sent_ = true;
  std::copy(sending_.begin() + 1, sending_.end(), sending_.begin());
  midi_wait_ = kMidiTicks;
  if (--sending_count_ == 0) {
    status_ |= kSendMore;
    asks_for_more_ = true;
  }
}

bool Ymz263::take_sent(std::uint8_t& value) {
  value = sent_;
  const bool any = has_sent_;
  has_sent_ = false;
  return any;
}

void Ymz263::receive(std::uint8_t value) {
  if ((registers_[kMidiControl] & kReceiveReset) != 0)
    return;
  if (received_count_ < kMidiQueue)
    received_[received_count_++] = value;
  else
    status_ |= kOverrun;
  status_ |= kReceived;
}

void Ymz263::sync_state(emu::StateArchive& archive) {
  archive.section("ymz263", 1, [&] {
    for (std::size_t index = 0; index < kChannels; ++index) {
      Channel& channel = channels_[index];
      archive.section("channel" + std::to_string(index), 1, [&] {
        archive.sync_array("queue", std::span(channel.queue));
        archive.sync("first", channel.first);
        archive.sync("count", channel.count);
        archive.sync("control", channel.control);
        archive.sync("volume", channel.volume);
        archive.sync("format", channel.format);
        archive.sync("wait", channel.wait);
        archive.sync("sample", channel.sample);
        archive.sync("width", channel.width);
        archive.sync("packed", channel.packed);
        archive.sync("second", channel.second);
      });
    }
    archive.sync("index", index_);
    archive.sync("status", status_);
    archive.sync_array("registers", std::span(registers_));
    archive.sync("timer0", timer0_);
    archive.sync("base", base_);
    archive.sync("timer1", timer1_);
    archive.sync("timer2", timer2_);
    archive.sync("timer2_high", timer2_high_);
    archive.sync_array("received", std::span(received_));
    archive.sync("received_count", received_count_);
    archive.sync_array("sending", std::span(sending_));
    archive.sync("sending_count", sending_count_);
    archive.sync("midi_wait", midi_wait_);
    archive.sync("sent", sent_);
    archive.sync("has_sent", has_sent_);
    archive.sync("asks_for_more", asks_for_more_);
  });
  if (archive.is_reading()) {
    for (Channel& channel : channels_) {
      channel.first %= kQueue;
      channel.count = std::min(channel.count, kQueue);
      channel.width = std::clamp(channel.width, kSmallestWidth, kLargestWidth);
    }
    received_count_ = std::min(received_count_, kMidiQueue);
    sending_count_ = std::min(sending_count_, kMidiQueue);
  }
}

} // namespace vitrine::devices
