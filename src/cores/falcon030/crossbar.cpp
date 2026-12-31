// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: Hatari @ 7deb4ff4c4 src/falcon/crossbar.c
//   Falcon Crossbar (Matrice) emulation, (C) Laurent Sallafranque and Hatari contributors
//   (GPL-2.0-or-later; see licenses/Hatari-GPL-2.0-or-later.txt)

#include "cores/falcon030/crossbar.h"

#include "common/least.h"
#include "cores/atari030/clocks.h"

#include <algorithm>
#include <climits>
#include <utility>

namespace vitrine::cores::falcon030 {
namespace {
using atari030::kBoardClock;
using atari030::kBoardTicks;
using atari030::kMasterClock;

constexpr std::int64_t kCodecClock = 25175000;
constexpr int kCodecDivider = 256; // of either crystal, before FF8935's own
constexpr int kSteDivider = 640;   // of the board's clock, for the fastest STE rate
constexpr std::int64_t kNever = INT64_MAX;

// The registers, from FF8900.
constexpr int kInterrupts = 0x00;
constexpr int kControl = 0x01;
constexpr int kStart = 0x03;
constexpr int kCounter = 0x09;
constexpr int kEnd = 0x0f;
constexpr int kEndLow = 0x13;
constexpr int kTracks = 0x20;
constexpr int kMode = 0x21;
constexpr int kMicrowire = 0x22;
constexpr int kSource = 0x31;
constexpr int kDestination = 0x33;
constexpr int kDivider = 0x35;
constexpr int kCodecInput = 0x37;
constexpr int kAdcInput = 0x38;
constexpr int kGain = 0x39;
constexpr int kAttenuationLeft = 0x3a;
constexpr int kAttenuationRight = 0x3b;

constexpr std::uint8_t kPlay = 0x01;
constexpr std::uint8_t kPlayLoop = 0x02;
constexpr std::uint8_t kRecord = 0x10;
constexpr std::uint8_t kRecordLoop = 0x20;
constexpr std::uint8_t kSelectRecord = 0x80; // the address registers are the record channel's
constexpr std::uint8_t kSixteenBits = 0x40;
constexpr std::uint8_t kMono = 0x80;

// 1.5 dB a step. The YM2149 comes in at 2.67 times its level, over 16384.
constexpr std::array<std::uint16_t, 16> kGains = {3276,  3894,  4628,  5500,  6537,  7769,  9234,  10975,
                                                  13043, 15502, 18424, 21897, 26025, 30931, 36761, 43691};
constexpr std::array<std::uint16_t, 16> kAttenuations = {65535, 55142, 46396, 39037, 32846, 27636, 23253, 19565,
                                                         16462, 13851, 11654, 9806,  8250,  6942,  5841,  4915};

// The converter's own filter: a windowed sinc between the samples, at each quarter of the way from one to the next.
// It takes away the images of a low sample rate, as the codec's does. (Kaiser window, beta 6; each row adds up to 1.)
constexpr int kFilterShift = 14;
constexpr std::array<std::array<std::int16_t, 12>, 4> kFilter = {{
    {-13, 93, -279, 574, -918, 1200, 15057, 1200, -918, 574, -279, 93},
    {-20, 127, -420, 1031, -2210, 5507, 13724, -1679, 340, 21, -71, 34},
    {-8, 81, -344, 1028, -2717, 10152, 10152, -2717, 1028, -344, 81, -8},
    {34, -71, 21, 340, -1679, 13724, 5507, -2210, 1031, -420, 127, -20},
}};

int limit(std::int64_t value) { return static_cast<int>(std::clamp<std::int64_t>(value, -32768, 32767)); }
} // namespace

Crossbar::Crossbar() : synth_(4096) { synth_.set_rates(kBoardClock, emu::kAudioSampleRate); }

void Crossbar::reset(std::int64_t now) {
  registers_.fill(0);
  registers_[kInterrupts] = 0x05;
  registers_[kMode] = 0x03;
  registers_[kCodecInput] = 0x03;
  registers_[kAdcInput] = 0x03;
  registers_[0x3c] = 0x24;
  registers_[0x3d] = 0x01;
  play_ = {};
  record_ = {};
  codec_clock_ = {};
  board_clock_ = {};
  time_ = now;
  play_position_ = 0;
  dsp_position_ = 0;
  adc_position_ = 0;
  play_paced_ = false;
  play_wanted_ = false;
  play_last_ = 0;
  repeated_gpip_ = false;
  repeated_timer_ = false;
  left_.fill(0);
  right_.fill(0);
  next_left_ = 0;
  sample_time_ = now;
  sample_period_ = 0;
  steps_done_ = 0; // the output goes back to nothing
  set_rates();
}

// The rates that the codec can't make, which it answers with silence.
bool Crossbar::muted() const {
  const int divider = registers_[kDivider] & 15;
  if (divider == 0) {
    return (registers_[kMode] & 3) == 0;
  }
  return divider == 6 || divider == 8 || divider == 10 || divider >= 12;
}

// True when no word can go anywhere, so that the clocks needn't be followed.
bool Crossbar::idle() const {
  const bool dsp_sends = (registers_[kSource] & 0x80) != 0;
  const bool dsp_listens = (registers_[kDestination] & 0x80) != 0;
  return !play_.running && !record_.running && !dsp_sends && !dsp_listens;
}

void Crossbar::set_rates() {
  const int words = words_a_frame();
  const int divider = registers_[kDivider] & 15;
  Clock codec = codec_clock_;
  Clock board = board_clock_;
  if (divider == 0) {
    codec.step = words;
    codec.period = static_cast<std::int64_t>(kSteDivider) << (3 - (registers_[kMode] & 3));
    board.step = codec.step;
    board.period = codec.period;
  } else {
    codec.step = words * kCodecClock;
    codec.period = kCodecDivider * (divider + 1) * kMasterClock;
    board.step = words;
    board.period = kCodecDivider * (divider + 1);
  }
  if (codec.step != codec_clock_.step || codec.period != codec_clock_.period) {
    codec_clock_ = {0, codec.step, codec.period};
    board_clock_ = {0, board.step, board.period};
  }
}

std::uint8_t Crossbar::read(int offset) const {
  if (offset >= kStart && offset <= kEndLow) {
    if ((offset & 1) == 0) {
      return 0;
    }
    const Channel& channel = (registers_[kControl] & kSelectRecord) != 0 ? record_ : play_;
    const int shift = 16 - (offset - kStart) % 6 * 4;
    std::uint32_t address = channel.from + channel.offset;
    if (offset < kCounter) {
      address = channel.start;
    } else if (offset >= kEnd) {
      address = channel.end;
    }
    return static_cast<std::uint8_t>(address >> shift);
  }
  return registers_[static_cast<std::size_t>(offset)];
}

void Crossbar::write(int offset, std::uint8_t value, devices::Dsp56001& dsp) {
  if (offset >= kStart && offset <= kEndLow) {
    if ((offset & 1) == 0 || (offset >= kCounter && offset < kEnd)) {
      return;
    }
    Channel& channel = (registers_[kControl] & kSelectRecord) != 0 ? record_ : play_;
    std::uint32_t& address = offset < kCounter ? channel.start : channel.end;
    const int shift = 16 - (offset - kStart) % 6 * 4;
    address = (address & ~(0xffU << shift)) | static_cast<std::uint32_t>(value) << shift;
    address &= ~1U;
    return;
  }
  if (offset == kMicrowire || offset == kMicrowire + 1) {
    return; // no tone chip is on the other end: the data goes nowhere, and the mask only comes round again
  }
  registers_[static_cast<std::size_t>(offset)] = value;
  switch (offset) {
  case kControl:
    control_written();
    break;
  case kTracks:
  case kMode:
  case kDivider:
    set_rates();
    break;
  case kDestination:
    // the DSP may ask for the DMA's words one by one: until it does, they come at the clock's rate
    play_paced_ = false;
    play_wanted_ = (value >> 4 & 7) == 0;
    static_cast<void>(dsp.take_receive_request());
    break;
  default:
    break;
  }
}

void Crossbar::begin(Channel& channel) {
  channel.from = channel.start;
  channel.to = channel.end;
  channel.offset = 0;
}

// The loop bits count only as a channel starts (measured on a Falcon: Hatari crossbar.c, "Additional notes").
void Crossbar::control_written() {
  const std::uint8_t control = registers_[kControl];
  const auto set = [&](Channel& channel, std::uint8_t run, std::uint8_t loop) {
    const bool wanted = (control & run) != 0;
    if (wanted && !channel.running) {
      channel.running = true;
      channel.looping = (control & loop) != 0;
      begin(channel);
    } else if (!wanted) {
      channel.running = false;
      channel.looping = false;
    }
  };
  set(play_, kPlay, kPlayLoop);
  set(record_, kRecord, kRecordLoop);
}

void Crossbar::finish_buffer(Channel& channel, bool playing) {
  if (channel.from + channel.offset < channel.to) {
    return;
  }
  if (channel.looping) {
    begin(channel);
    repeated_gpip_ |= (registers_[kInterrupts] & (playing ? kPlayGpip : kRecordGpip)) != 0;
    repeated_timer_ |= (registers_[kInterrupts] & (playing ? kPlayTimer : kRecordTimer)) != 0;
    return;
  }
  channel.running = false;
  registers_[kControl] &= static_cast<std::uint8_t>(playing ? ~kPlay : ~kRecord);
}

bool Crossbar::take_repeat(bool& gpip, bool& timer) {
  gpip = std::exchange(repeated_gpip_, false);
  timer = std::exchange(repeated_timer_, false);
  return gpip || timer;
}

std::int64_t Crossbar::next_event() const {
  if (idle()) {
    return kNever;
  }
  std::int64_t due = codec_clock_.due();
  if (!ste_rates()) {
    due = std::min(due, board_clock_.due());
  }
  return time_ + due;
}

void Crossbar::advance(std::int64_t now, std::span<std::uint8_t> ram, devices::Dsp56001& dsp) {
  if (idle()) {
    time_ = now;
    emit(now);
    return;
  }
  while (time_ < now) {
    const std::int64_t next = std::min(next_event(), now);
    const std::int64_t gone = next - time_;
    time_ = next;
    codec_clock_.phase += gone * codec_clock_.step;
    board_clock_.phase += gone * board_clock_.step;
    emit(time_);
    if (codec_clock_.phase >= codec_clock_.period) {
      codec_clock_.phase -= codec_clock_.period;
      tick(Rate::kCodec, ram, dsp);
    }
    if (board_clock_.phase >= board_clock_.period) {
      board_clock_.phase -= board_clock_.period;
      if (!ste_rates()) {
        tick(Rate::kBoard, ram, dsp);
      }
    }
    if (idle()) {
      time_ = now;
      emit(now);
    }
  }
}

// One word's time on one of the two clocks. FF8930 and FF8931 say which clock each source keeps: 0 the codec's and 2
// the board's. With 1, the external connector's, nothing comes.
void Crossbar::tick(Rate rate, std::span<std::uint8_t> ram, devices::Dsp56001& dsp) {
  const int wanted = rate == Rate::kCodec ? 0 : 2;
  if (rate == Rate::kCodec) {
    adc_word(ram, dsp);
  }
  if (ste_rates() || (registers_[kSource] >> 5 & 3) == wanted) {
    dsp_word(ram, dsp);
  }
  if (ste_rates() || (registers_[kSource] >> 1 & 3) == wanted) {
    play_word(ram, dsp);
  }
}

void Crossbar::play_word(std::span<std::uint8_t> ram, devices::Dsp56001& dsp) {
  if (!play_.running) {
    return;
  }
  const bool handshake = (registers_[kDestination] >> 4 & 7) == 0; // the DSP receives from the DMA, and paces it
  if (handshake && dsp.take_receive_request()) {
    play_paced_ = true;
    play_wanted_ = true;
  }
  if (handshake && play_paced_ && !play_wanted_) {
    return;
  }
  const std::uint32_t address = play_.from + play_.offset;
  const auto byte = [&](std::uint32_t at) { return at < ram.size() ? ram[at] : std::uint8_t{0}; };
  int value = 0;
  int scale = 1;
  if ((registers_[kMode] & kSixteenBits) != 0) {
    value = static_cast<std::int16_t>(byte(address) << 8 | byte(address + 1));
    play_.offset += 2;
  } else {
    value = static_cast<std::int8_t>(byte(address));
    scale = 64;
    // in mono, both sides of a frame are the same byte
    if ((registers_[kMode] & kMono) == 0 || (play_position_ & 1) != 0) {
      ++play_.offset;
    }
  }
  if (handshake && play_paced_ && (registers_[kSource] >> 1 & 3) == 2) {
    // At the board's rate the words come two bits late (Hatari crossbar.c, "special undocumented transfer mode")
    const auto word = static_cast<std::uint16_t>(value);
    value = static_cast<std::int16_t>(static_cast<std::uint16_t>(play_last_ << 2 | word >> 14));
    play_last_ = word;
  }
  if (dma_source() == 0) {
    to_record(value, ram);
  }
  if (dac_source() == 0) {
    to_dac(value * scale, play_position_);
  }
  if (dsp_source() == 0) {
    to_dsp(static_cast<std::uint16_t>(value), play_position_ == 0, dsp);
  }
  if (++play_position_ >= words_a_frame()) {
    play_position_ = 0;
  }
  finish_buffer(play_, true);
}

void Crossbar::dsp_word(std::span<std::uint8_t> ram, devices::Dsp56001& dsp) {
  if ((registers_[kSource] & 0x80) == 0) {
    return; // the DSP's output is off the matrix
  }
  if ((registers_[kDestination] & 0x0f) == 0x02) { // the DMA records from the DSP, which paces it
    if (record_.running && dsp.transmit_ready()) {
      const auto value = static_cast<std::int16_t>(dsp.transmit());
      dsp.clear_transmit_ready();
      to_record(value, ram);
    }
    return;
  }
  if (dac_source() != 1 && dma_source() != 1 && dsp_source() != 1) {
    return;
  }
  const bool first = dsp_position_ == 0;
  dsp.transmit_frame_sync(first);
  const std::uint32_t value = dsp.transmit();
  if (dac_source() == 1) {
    to_dac(static_cast<std::int16_t>(value), dsp_position_);
  }
  if (dma_source() == 1) {
    to_record(static_cast<std::int16_t>(value), ram);
  }
  if (dsp_source() == 1) {
    to_dsp(value, first, dsp);
  }
  if (++dsp_position_ >= words_a_frame()) {
    dsp_position_ = 0;
  }
}

// The microphone's converter, which hears nothing.
void Crossbar::adc_word(std::span<std::uint8_t> ram, devices::Dsp56001& dsp) {
  adc_position_ ^= 1;
  if (dsp_source() == 3) {
    to_dsp(0, adc_position_ == 0, dsp);
  }
  if (dma_source() == 3) {
    to_record(0, ram);
  }
  if (dac_source() == 3) {
    to_dac(0, adc_position_);
  }
}

void Crossbar::to_dsp(std::uint32_t value, bool first, devices::Dsp56001& dsp) {
  if ((registers_[kDestination] & 0x80) == 0) {
    return; // the DSP's input is off the matrix
  }
  if (!play_wanted_) {
    dsp.receive_frame_sync(first);
  }
  play_wanted_ = false;
  dsp.receive(value);
}

void Crossbar::to_record(int value, std::span<std::uint8_t> ram) {
  if (!record_.running) {
    return;
  }
  const std::uint32_t address = record_.from + record_.offset;
  const auto put = [&](std::uint32_t at, int byte) {
    if (at < ram.size()) {
      ram[at] = static_cast<std::uint8_t>(byte);
    }
  };
  if ((registers_[kMode] & (kSixteenBits | kMono)) != kMono) {
    put(address, value >> 8);
    put(address + 1, value);
    record_.offset += 2;
  } else {
    put(address, value);
    ++record_.offset;
  }
  finish_buffer(record_, false);
}

// The converter hears one track of those that pass.
void Crossbar::to_dac(int value, int position) {
  const int track = (registers_[kTracks] >> 4 & 3) * 2;
  if (position == track) {
    next_left_ = value;
    return;
  }
  if (position != track + 1) {
    return;
  }
  std::shift_right(left_.begin(), left_.end(), 1);
  std::shift_right(right_.begin(), right_.end(), 1);
  left_[0] = static_cast<std::int16_t>(next_left_);
  right_[0] = static_cast<std::int16_t>(value);
  sample_period_ = std::min<std::int64_t>(time_ - sample_time_, 8192);
  sample_time_ = time_;
  steps_done_ = 0;
  emit(time_);
}

// Moves the output along the curve through the last samples, up to a time.
void Crossbar::emit(std::int64_t until) {
  while (steps_done_ < kSteps) {
    const std::int64_t at = sample_time_ + steps_done_ * sample_period_ / kSteps;
    if (at > until) {
      return;
    }
    const auto& taps = kFilter[static_cast<std::size_t>(steps_done_)];
    std::int64_t left = 0;
    std::int64_t right = 0;
    for (std::size_t i = 0; i < taps.size(); ++i) {
      left += taps[i] * left_[i];
      right += taps[i] * right_[i];
    }
    const int new_left = limit(left >> kFilterShift);
    const int new_right = limit(right >> kFilterShift);
    const std::int64_t board_time = std::max<std::int64_t>(at - frame_start_, 0) / kBoardTicks;
    synth_.add_delta(static_cast<std::uint32_t>(board_time), new_left - level_left_, new_right - level_right_);
    level_left_ = new_left;
    level_right_ = new_right;
    ++steps_done_;
  }
}

emu::AudioView Crossbar::finish(std::int64_t now, std::span<const std::int16_t> psg) {
  const auto dac = synth_.end_frame(static_cast<std::uint32_t>((now - frame_start_) / kBoardTicks));
  frame_start_ = now;
  const bool silent = muted();
  const bool hears_adc = (registers_[kCodecInput] & 1) != 0;
  const bool hears_matrix = (registers_[kCodecInput] & 2) != 0;
  const std::array<int, 2> gains = {kGains[static_cast<std::size_t>(registers_[kGain] >> 4)],
                                    kGains[static_cast<std::size_t>(registers_[kGain] & 15)]};
  const std::array<int, 2> attenuations = {kAttenuations[static_cast<std::size_t>(registers_[kAttenuationLeft] & 15)],
                                           kAttenuations[static_cast<std::size_t>(registers_[kAttenuationRight] >> 4)]};
  const std::size_t count = least(dac.size(), psg.size(), samples_.size());
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t side = i & 1;
    std::int64_t value = 0;
    // each side of the ADC takes the YM2149 or the microphone (FF8938: bit 1 the left, bit 0 the right)
    if (hears_adc && (registers_[kAdcInput] >> (1 - side) & 1) != 0) {
      value += static_cast<std::int64_t>(psg[i]) * gains[side] >> 14;
    }
    if (hears_matrix) {
      value += dac[i];
    }
    samples_[i] = silent ? std::int16_t{0} : static_cast<std::int16_t>(limit(value * attenuations[side] >> 16));
  }
  return {std::span(samples_).first(count)};
}

void Crossbar::sync_state(emu::StateArchive& archive) {
  archive.section("Crossbar", 1, [&] {
    archive.sync_array("Registers", std::span(registers_));
    for (Channel* channel : {&play_, &record_}) {
      archive.sync("Start", channel->start);
      archive.sync("End", channel->end);
      archive.sync("From", channel->from);
      archive.sync("To", channel->to);
      archive.sync("Offset", channel->offset);
      archive.sync("Running", channel->running);
      archive.sync("Looping", channel->looping);
    }
    archive.sync("CodecPhase", codec_clock_.phase);
    archive.sync("BoardPhase", board_clock_.phase);
    archive.sync("Time", time_);
    archive.sync("PlayPosition", play_position_);
    archive.sync("DspPosition", dsp_position_);
    archive.sync("AdcPosition", adc_position_);
    archive.sync("PlayPaced", play_paced_);
    archive.sync("PlayWanted", play_wanted_);
    archive.sync("PlayLast", play_last_);
    archive.sync("RepeatedGpip", repeated_gpip_);
    archive.sync("RepeatedTimer", repeated_timer_);
    archive.sync_array("Left", std::span(left_));
    archive.sync_array("Right", std::span(right_));
    archive.sync("NextLeft", next_left_);
    archive.sync("SampleTime", sample_time_);
    archive.sync("SamplePeriod", sample_period_);
    archive.sync("StepsDone", steps_done_);
    archive.sync("LevelLeft", level_left_);
    archive.sync("LevelRight", level_right_);
    archive.sync("FrameStart", frame_start_);
    synth_.sync_state(archive);
  });
  if (archive.is_reading()) {
    const std::int64_t codec = codec_clock_.phase;
    const std::int64_t board = board_clock_.phase;
    set_rates();
    codec_clock_.phase = codec;
    board_clock_.phase = board;
    steps_done_ = std::clamp(steps_done_, 0, kSteps);
  }
}

} // namespace vitrine::cores::falcon030
