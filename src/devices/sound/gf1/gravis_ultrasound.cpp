// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ports, registers and bits are those of Gravis' "UltraSound Software Development Kit", its chapter on the
// hardware.

#include "devices/sound/gf1/gravis_ultrasound.h"

#include <algorithm>
#include <array>
#include <span>

#include "common/least.h"

namespace vitrine::devices {
namespace {

enum Port {
  kMixControl = 0x00,
  kStatus = 0x06,
  kTimerControl = 0x08,
  kTimerData = 0x09,
  kLines = 0x0B,
  kMidiStatus = 0x100,
  kMidiData = 0x101,
  kVoiceSelect = 0x102,
  kRegisterSelect = 0x103,
  kDataLow = 0x104,
  kDataHigh = 0x105,
  kMemoryData = 0x107
};

enum Register {
  kControl = 0x00,
  kFrequency = 0x01,
  kStartHigh = 0x02,
  kStartLow = 0x03,
  kEndHigh = 0x04,
  kEndLow = 0x05,
  kRampRate = 0x06,
  kRampStart = 0x07,
  kRampEnd = 0x08,
  kVolume = 0x09,
  kCurrentHigh = 0x0A,
  kCurrentLow = 0x0B,
  kPan = 0x0C,
  kRampControl = 0x0D,
  kActiveVoices = 0x0E,
  kInterruptSource = 0x0F,
  kDmaControl = 0x41,
  kDmaAddress = 0x42,
  kMemoryLow = 0x43,
  kMemoryHigh = 0x44,
  kTimerInterrupts = 0x45,
  kTimerOne = 0x46,
  kTimerTwo = 0x47,
  kReset = 0x4C
};
constexpr int kRegisterReadBack = 0xC0; // read back, a register's number has its top bits set (README.md)
constexpr int kReadVoice = 0x80; // the voices' registers are read from here on

// The bits of a voice's control register, and of its ramp's.
constexpr int kStopped = 0x03;
constexpr int kStoppedItself = 0x01;
constexpr int kWide = 0x04;     // the voice's: 16-bit samples
constexpr int kRollOver = 0x04; // the ramp's: the voice goes on past its end
constexpr int kLoop = 0x08;
constexpr int kBothWays = 0x10;
constexpr int kInterrupts = 0x20;
constexpr int kBackwards = 0x40;
constexpr int kPending = 0x80;

// The mix control register.
constexpr int kLineOutOff = 0x02;
constexpr int kLinesOn = 0x08;
constexpr int kChooseInterrupts = 0x40;

// The reset register.
constexpr int kRunning = 0x01;
constexpr int kConverterOn = 0x02;
constexpr int kMasterInterrupt = 0x04;

// The DMA control register.
constexpr int kDmaOn = 0x01;
constexpr int kDmaWideChannel = 0x04;
constexpr int kDmaInterrupt = 0x20;
constexpr int kDmaWideData = 0x40; // read, it says that the transfer is over
constexpr int kDmaInvert = 0x80;

constexpr int kLeastVoices = 14;
constexpr std::uint32_t kAddressMask = 0x1FFFFFFF;
constexpr int kFractionBits = 9;
// A clock of 9.8784 MHz, and 16 of its cycles to a voice.
constexpr std::int64_t kChipClock = 9'878'400;
constexpr std::int64_t kClocksPerVoice = 16;
constexpr int kSamplesAtOnce = 4;
// "650 kHz" at the most, and a half, a third and a quarter of that. It takes the bus for this many bytes at a time.
constexpr std::int64_t kDmaRate = 650'000;
constexpr int kDmaBurst = 32;
constexpr std::array<int, 2> kTimerMicroseconds{80, 320};

constexpr int kFullScale = 16000;
constexpr int kPanSteps = 15;

} // namespace

GravisUltrasound::GravisUltrasound(const Config& config) : config_(config), memory_(kMemoryBytes) { reset(); }

void GravisUltrasound::reset() {
  voices_.fill({});
  mix_control_ = 0x03;
  interrupt_latch_ = 0;
  dma_latch_ = 0;
  interrupt_line_ = -1;
  dma_channel_ = -1;
  voice_ = 0;
  register_ = 0;
  active_ = kLeastVoices;
  reset_register_ = 0;
  memory_address_ = 0;
  dma_control_ = 0;
  dma_address_ = 0;
  dma_moved_ = 0;
  dma_left_ = 0;
  dma_done_ = false;
  dma_event_ = kNever;
  timer_control_ = 0;
  timer_index_ = 0;
  timer_mask_ = 0;
  timer_count_.fill(0);
  timer_event_.fill(kNever);
  timer_expired_.fill(false);
  timer_interrupt_.fill(false);
  midi_sent_ = false;
  sample_event_ = kNever;
}

// ---- time ----

std::int64_t GravisUltrasound::sample_ticks() const {
  return config_.clock_hz * kClocksPerVoice * active_ / kChipClock;
}

std::int64_t GravisUltrasound::timer_ticks(int timer) const {
  const auto index = static_cast<std::size_t>(timer);
  return config_.clock_hz / 1'000'000 * kTimerMicroseconds[index] * (256 - timer_count_[index]);
}

std::int64_t GravisUltrasound::next_event() const {
  const std::int64_t samples = sample_event_ == kNever ? kNever : sample_event_ + (kSamplesAtOnce - 1) * sample_ticks();
  return least(samples, timer_event_[0], timer_event_[1], dma_event_);
}

void GravisUltrasound::run_to(std::int64_t time) {
  while (sample_event_ <= time) {
    play(sample_event_);
    sample_event_ += sample_ticks();
  }
  for (int timer = 0; timer < 2; ++timer) {
    const auto index = static_cast<std::size_t>(timer);
    while (timer_event_[index] <= time) {
      timer_event_[index] += timer_ticks(timer);
      const int masked = 0x40 >> timer;
      timer_expired_[index] = timer_expired_[index] || (timer_mask_ & masked) == 0;
      timer_interrupt_[index] = timer_interrupt_[index] || (timer_control_ & 0x04 << timer) != 0;
    }
  }
  if (dma_event_ <= time) {
    dma_event_ = kNever;
    dma_left_ = kDmaBurst;
  }
}

// ---- the voices ----

namespace {

// Sixteen-bit samples are addressed by words, inside a quarter of the memory.
std::uint32_t wide_address(std::uint32_t address) {
  constexpr std::uint32_t kQuarter = 0xC0000;
  return (address & kQuarter) | (address & 0x1FFFF) << 1;
}

} // namespace

int GravisUltrasound::sample(const Voice& voice) const {
  constexpr std::uint32_t kPlaces = kMemoryBytes - 1;
  const std::uint32_t place = voice.current >> kFractionBits;
  const auto fraction = static_cast<int>(voice.current & ((1U << kFractionBits) - 1));
  int first = 0;
  int second = 0;
  if ((voice.control & kWide) != 0) {
    const auto read = [this](std::uint32_t address) {
      const std::uint32_t from = wide_address(address & kPlaces);
      return static_cast<int>(static_cast<std::int16_t>(memory_[from] | memory_[from + 1] << 8));
    };
    first = read(place);
    second = read(place + 1);
  } else {
    first = static_cast<std::int8_t>(memory_[place & kPlaces]) * 256;
    second = static_cast<std::int8_t>(memory_[(place + 1) & kPlaces]) * 256;
  }
  return first + (second - first) * fraction / (1 << kFractionBits);
}

// On to the next sample, and what happens at the end of the voice.
void GravisUltrasound::step(Voice& voice) {
  if ((voice.control & kStopped) != 0) {
    return;
  }
  const auto distance = static_cast<std::int64_t>(voice.frequency >> 1);
  const bool backwards = (voice.control & kBackwards) != 0;
  const std::int64_t before = voice.current;
  const std::int64_t limit = backwards ? voice.start : voice.end;
  std::int64_t now = before + (backwards ? -distance : distance);
  const std::int64_t past = backwards ? limit - now : now - limit;
  if (past >= 0) {
    const bool first = backwards ? before > limit : before < limit;
    if ((voice.control & kInterrupts) != 0 && (first || (voice.ramp_control & kRollOver) == 0)) {
      voice.control |= kPending;
    }
    if ((voice.control & kLoop) != 0) {
      if ((voice.control & kBothWays) != 0) {
        voice.control ^= kBackwards;
        now = backwards ? limit + past : limit - past;
      } else {
        now = backwards ? voice.end - past : voice.start + past;
      }
    } else if ((voice.ramp_control & kRollOver) == 0) {
      voice.control |= kStoppedItself;
      now = limit;
    }
  }
  voice.current = static_cast<std::uint32_t>(now) & kAddressMask;
}

void GravisUltrasound::step_ramp(Voice& voice) {
  constexpr std::array<int, 4> kPeriods{1, 8, 64, 512};
  if ((voice.ramp_control & kStopped) != 0) {
    return;
  }
  if (++voice.ramp_count < kPeriods[static_cast<std::size_t>(voice.ramp_rate >> 6)]) {
    return;
  }
  voice.ramp_count = 0;
  const bool down = (voice.ramp_control & kBackwards) != 0;
  const int distance = (voice.ramp_rate & 0x3F) << 4;
  const int start = voice.ramp_start << 8;
  const int end = voice.ramp_end << 8;
  int volume = voice.volume + (down ? -distance : distance);
  if (down ? volume <= start : volume >= end) {
    if ((voice.ramp_control & kInterrupts) != 0) {
      voice.ramp_control |= kPending;
    }
    const int reached = down ? start : end;
    if ((voice.ramp_control & kLoop) == 0) {
      voice.ramp_control |= kStoppedItself;
      volume = reached;
    } else if ((voice.ramp_control & kBothWays) != 0) {
      voice.ramp_control ^= kBackwards;
      volume = reached;
    } else {
      volume = down ? end : start;
    }
  }
  voice.volume = static_cast<std::uint16_t>(std::clamp(volume, 0, 0xFFFF));
}

void GravisUltrasound::play(std::int64_t time) {
  std::int64_t left = 0;
  std::int64_t right = 0;
  for (std::size_t index = 0; index < active_; ++index) {
    Voice& voice = voices_[index];
    // A stopped voice stays at the level where it is.
    if (voice.volume >= 0x100) {
      const std::int64_t gain = static_cast<std::int64_t>(0x100 | (voice.volume >> 4 & 0xFF)) << (voice.volume >> 12);
      const std::int64_t value = sample(voice) * gain >> 24;
      left += value * (kPanSteps - voice.pan) / kPanSteps;
      right += value * voice.pan / kPanSteps;
    }
    step(voice);
    step_ramp(voice);
  }
  const bool heard = (reset_register_ & kConverterOn) != 0 && (mix_control_ & kLineOutOff) == 0;
  const auto level = [heard](std::int64_t sum) {
    const std::int64_t clipped = std::clamp<std::int64_t>(sum, -32768, 32767);
    return heard ? static_cast<int>(clipped * kFullScale / 32768) : 0;
  };
  put_level(level(left), level(right), time);
}

void GravisUltrasound::put_level(int left, int right, std::int64_t time) {
  if (synth_ != nullptr && (left != left_out_ || right != right_out_)) {
    const std::int64_t place = std::max<std::int64_t>(time - frame_start_, 0) / config_.sound_ticks;
    synth_->add_delta(static_cast<std::uint32_t>(place), left - left_out_, right - right_out_);
  }
  left_out_ = left;
  right_out_ = right;
}

// ---- interrupts ----

std::uint8_t GravisUltrasound::status() const {
  int result = (timer_interrupt_[0] ? 0x04 : 0) | (timer_interrupt_[1] ? 0x08 : 0) | (dma_done_ ? 0x80 : 0);
  for (const Voice& voice : voices_) {
    result |= (voice.control & kPending) != 0 ? 0x20 : 0;
    result |= (voice.ramp_control & kPending) != 0 ? 0x40 : 0;
  }
  return static_cast<std::uint8_t>(result);
}

bool GravisUltrasound::interrupt() const {
  return (reset_register_ & kMasterInterrupt) != 0 && (mix_control_ & kLinesOn) != 0 && status() != 0;
}

// Which voice asks, one at a time. Reading it is the answer; the bits are low for what is asked.
std::uint16_t GravisUltrasound::take_interrupt_source() {
  constexpr int kNothing = 0xE0;
  for (std::size_t index = 0; index < voices_.size(); ++index) {
    Voice& voice = voices_[index];
    const bool wave = (voice.control & kPending) != 0;
    const bool ramp = (voice.ramp_control & kPending) != 0;
    if (wave || ramp) {
      voice.control &= static_cast<std::uint8_t>(~kPending);
      voice.ramp_control &= static_cast<std::uint8_t>(~kPending);
      const int source = (kNothing & ~(wave ? 0x80 : 0) & ~(ramp ? 0x40 : 0)) | static_cast<int>(index);
      return static_cast<std::uint16_t>(source << 8);
    }
  }
  return kNothing << 8;
}

void GravisUltrasound::write_lines(std::uint8_t value) {
  constexpr std::array<int, 8> kInterruptLines{-1, 9, 5, 3, 7, 11, 12, 15};
  constexpr std::array<int, 8> kDmaChannels{-1, 1, 3, 5, 6, 7, -1, -1};
  if ((mix_control_ & kChooseInterrupts) != 0) {
    interrupt_latch_ = value;
    interrupt_line_ = kInterruptLines[static_cast<std::size_t>(value & 7)];
  } else {
    dma_latch_ = value;
    dma_channel_ = kDmaChannels[static_cast<std::size_t>(value & 7)];
  }
}

// ---- the timers, which are where an AdLib's are ----

std::uint8_t GravisUltrasound::timer_status() const {
  const int expired = (timer_expired_[0] ? 0x40 : 0) | (timer_expired_[1] ? 0x20 : 0);
  return static_cast<std::uint8_t>((expired != 0 ? 0x80 : 0) | expired | (timer_interrupt_[0] ? 0x04 : 0) |
                                   (timer_interrupt_[1] ? 0x02 : 0));
}

void GravisUltrasound::write_timer_data(std::uint8_t value, std::int64_t time) {
  constexpr std::uint8_t kTimerRegister = 4;
  if (timer_index_ != kTimerRegister) {
    return;
  }
  if ((value & 0x80) != 0) {
    timer_expired_.fill(false);
    return;
  }
  timer_mask_ = value;
  for (int timer = 0; timer < 2; ++timer) {
    const auto index = static_cast<std::size_t>(timer);
    if ((value >> timer & 1) == 0) {
      timer_event_[index] = kNever;
    } else if (timer_event_[index] == kNever) {
      timer_event_[index] = time + timer_ticks(timer);
    }
  }
}

// ---- DMA ----

void GravisUltrasound::start_transfer(std::int64_t time) {
  const int divisor = (dma_control_ >> 3 & 3) + 1;
  dma_event_ = time + config_.clock_hz * divisor * kDmaBurst / kDmaRate;
}

std::uint32_t GravisUltrasound::transfer_address() const {
  const std::uint32_t start = static_cast<std::uint32_t>(dma_address_) << 4;
  const std::uint32_t from = (dma_control_ & kDmaWideChannel) != 0 ? wide_address(start) : start;
  return (from + dma_moved_) & (kMemoryBytes - 1);
}

void GravisUltrasound::count_transfer(std::int64_t time) {
  ++dma_moved_;
  --dma_left_;
  if (dma_left_ == 0) {
    start_transfer(time);
  }
}

// The board calls these for each byte of a word.
std::uint8_t GravisUltrasound::dma_read(std::int64_t time) {
  const std::uint8_t value = memory_[transfer_address()];
  count_transfer(time);
  return value;
}

void GravisUltrasound::dma_write(std::uint8_t value, std::int64_t time) {
  const bool top = (dma_control_ & kDmaWideData) == 0 || (dma_moved_ & 1) != 0;
  const int inverted = (dma_control_ & kDmaInvert) != 0 && top ? 0x80 : 0;
  memory_[transfer_address()] = static_cast<std::uint8_t>(value ^ inverted);
  count_transfer(time);
}

void GravisUltrasound::terminal_count() {
  if ((dma_control_ & kDmaOn) == 0) {
    return; // another card's, on the same channel
  }
  dma_control_ &= static_cast<std::uint8_t>(~kDmaOn);
  dma_left_ = 0;
  dma_event_ = kNever;
  dma_done_ = dma_done_ || (dma_control_ & kDmaInterrupt) != 0;
}

// ---- registers ----

std::uint16_t GravisUltrasound::read_register() const {
  const auto high = [](int value) { return static_cast<std::uint16_t>(value << 8); };
  if (register_ >= kReadVoice && register_ < kReadVoice + 16) {
    const Voice& voice = voices_[voice_];
    switch (register_ - kReadVoice) {
    case kControl:
      return high(voice.control);
    case kFrequency:
      return voice.frequency;
    case kStartHigh:
      return static_cast<std::uint16_t>(voice.start >> 16);
    case kStartLow:
      return static_cast<std::uint16_t>(voice.start);
    case kEndHigh:
      return static_cast<std::uint16_t>(voice.end >> 16);
    case kEndLow:
      return static_cast<std::uint16_t>(voice.end);
    case kRampRate:
      return high(voice.ramp_rate);
    case kRampStart:
      return high(voice.ramp_start);
    case kRampEnd:
      return high(voice.ramp_end);
    case kVolume:
      return voice.volume;
    case kCurrentHigh:
      return static_cast<std::uint16_t>(voice.current >> 16);
    case kCurrentLow:
      return static_cast<std::uint16_t>(voice.current);
    case kPan:
      return high(voice.pan);
    case kRampControl:
      return high(voice.ramp_control);
    case kActiveVoices:
      return high(0xC0 | (active_ - 1));
    default:
      return 0xFFFF;
    }
  }
  switch (register_) {
  case kDmaControl:
    return high((dma_control_ & ~kDmaWideData) | (dma_done_ ? kDmaWideData : 0));
  case kTimerInterrupts:
    return high(timer_control_);
  case kReset:
    return high(reset_register_);
  default:
    return 0; // a recording is silence
  }
}

namespace {

void change_part(std::uint32_t& address, std::uint16_t value, std::uint16_t mask, int shift) {
  address = (address & ~(static_cast<std::uint32_t>(mask) << shift)) | static_cast<std::uint32_t>(value & mask)
                                                                           << shift;
}

} // namespace

// `mask` says which half of the register a byte is for. The bits that have no meaning are kept as 0.
void GravisUltrasound::write_voice(int index, std::uint16_t value, std::uint16_t mask) {
  constexpr std::uint16_t kHighBits = 0x1FFF;
  constexpr std::uint16_t kLimitBits = 0xFFE0;
  const auto part = [mask](int bits) { return static_cast<std::uint16_t>(mask & bits); };
  Voice& voice = voices_[voice_];
  const auto upper = static_cast<std::uint8_t>(value >> 8);
  switch (index) {
  case kFrequency:
    voice.frequency = static_cast<std::uint16_t>((voice.frequency & ~mask) | (value & mask));
    return;
  case kStartHigh:
    change_part(voice.start, value, part(kHighBits), 16);
    return;
  case kStartLow:
    change_part(voice.start, value, part(kLimitBits), 0);
    return;
  case kEndHigh:
    change_part(voice.end, value, part(kHighBits), 16);
    return;
  case kEndLow:
    change_part(voice.end, value, part(kLimitBits), 0);
    return;
  case kVolume:
    voice.volume = static_cast<std::uint16_t>((voice.volume & ~mask) | (value & part(0xFFF0)));
    return;
  case kCurrentHigh:
    change_part(voice.current, value, part(kHighBits), 16);
    return;
  case kCurrentLow:
    change_part(voice.current, value, mask, 0);
    return;
  default:
    break;
  }
  if ((mask & 0xFF00) == 0) {
    return; // the others are at the upper port alone
  }
  // A program can ask for the interrupt itself.
  const auto control = static_cast<std::uint8_t>((upper & kInterrupts) != 0 ? upper : upper & ~kPending);
  switch (index) {
  case kControl:
    voice.control = control;
    break;
  case kRampRate:
    voice.ramp_rate = upper;
    break;
  case kRampStart:
    voice.ramp_start = upper;
    break;
  case kRampEnd:
    voice.ramp_end = upper;
    break;
  case kPan:
    voice.pan = upper & 15;
    break;
  case kRampControl:
    voice.ramp_control = control;
    break;
  case kActiveVoices:
    active_ = static_cast<std::uint8_t>(std::max((upper & 31) + 1, kLeastVoices));
    break;
  default:
    break;
  }
}

void GravisUltrasound::write_register(std::uint16_t value, std::uint16_t mask) {
  if (register_ < 16) {
    write_voice(register_, value, mask);
    return;
  }
  const auto upper = static_cast<std::uint8_t>(value >> 8);
  const bool whole = (mask & 0xFF00) != 0;
  switch (register_) {
  case kDmaAddress:
    dma_address_ = static_cast<std::uint16_t>((dma_address_ & ~mask) | (value & mask));
    return;
  case kMemoryLow:
    change_part(memory_address_, value, mask, 0);
    return;
  default:
    break;
  }
  if (!whole) {
    return;
  }
  switch (register_) {
  case kDmaControl:
    dma_control_ = upper;
    dma_left_ = 0;
    dma_event_ = kNever;
    dma_moved_ = 0;
    break;
  case kMemoryHigh:
    memory_address_ = (memory_address_ & 0xFFFF) | static_cast<std::uint32_t>(upper & 15) << 16;
    break;
  case kTimerInterrupts:
    timer_control_ = upper;
    timer_interrupt_[0] = timer_interrupt_[0] && (upper & 0x04) != 0;
    timer_interrupt_[1] = timer_interrupt_[1] && (upper & 0x08) != 0;
    break;
  case kTimerOne:
    timer_count_[0] = upper;
    break;
  case kTimerTwo:
    timer_count_[1] = upper;
    break;
  case kReset:
    reset_register_ = upper & 7;
    break;
  default:
    break; // recording, and the joysticks' trim
  }
}

// ---- ports ----

std::uint8_t GravisUltrasound::read(int port, std::int64_t time) {
  constexpr std::uint8_t kMidiReady = 0x02;
  run_to(time);
  switch (port) {
  case kStatus:
    return status();
  case kTimerControl:
    return timer_status();
  case kMidiStatus:
    return kMidiReady;
  case kVoiceSelect:
    return voice_;
  case kRegisterSelect:
    return static_cast<std::uint8_t>(register_ | kRegisterReadBack);
  case kDataLow:
    return static_cast<std::uint8_t>(read_register());
  case kDataHigh: {
    if (register_ == kReadVoice + kInterruptSource) {
      return static_cast<std::uint8_t>(take_interrupt_source() >> 8);
    }
    const auto value = static_cast<std::uint8_t>(read_register() >> 8);
    if (register_ == kDmaControl) {
      dma_done_ = false;
    }
    return value;
  }
  case kMemoryData:
    return memory_[memory_address_];
  default:
    return 0xFF; // the board's first revisions have nothing at 2XFh and 3X6h, which is how they are known
  }
}

void GravisUltrasound::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  switch (port) {
  case kMixControl:
    mix_control_ = value;
    break;
  case kTimerControl:
    timer_index_ = value;
    break;
  case kTimerData:
    write_timer_data(value, time);
    break;
  case kLines:
    write_lines(value);
    break;
  case kMidiData:
    midi_ = value;
    midi_sent_ = true;
    break;
  case kVoiceSelect:
    voice_ = value & 31;
    break;
  case kRegisterSelect:
    register_ = value;
    break;
  case kDataLow:
    write_register(value, 0x00FF);
    break;
  case kDataHigh: {
    write_register(static_cast<std::uint16_t>(value << 8), 0xFF00);
    if (register_ == kDmaControl && (value & kDmaOn) != 0) {
      start_transfer(time);
    } else if (register_ == kReset) {
      if ((value & kRunning) == 0) {
        voices_.fill({});
        active_ = kLeastVoices;
        dma_control_ = 0;
        dma_done_ = false;
        dma_left_ = 0;
        dma_event_ = kNever;
        timer_control_ = 0;
        timer_interrupt_.fill(false);
        sample_event_ = kNever;
        put_level(0, 0, time);
      } else if (sample_event_ == kNever) {
        sample_event_ = time + sample_ticks();
      }
    }
    break;
  }
  case kMemoryData:
    memory_[memory_address_] = value;
    break;
  default:
    break;
  }
}

bool GravisUltrasound::take_midi(std::uint8_t& value) {
  value = midi_;
  const bool result = midi_sent_;
  midi_sent_ = false;
  return result;
}

void GravisUltrasound::sync_state(emu::StateArchive& archive) {
  archive.section("GravisUltrasound", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    for (Voice& voice : voices_) {
      archive.sync("control", voice.control);
      archive.sync("frequency", voice.frequency);
      archive.sync("start", voice.start);
      archive.sync("end", voice.end);
      archive.sync("current", voice.current);
      archive.sync("ramp_rate", voice.ramp_rate);
      archive.sync("ramp_start", voice.ramp_start);
      archive.sync("ramp_end", voice.ramp_end);
      archive.sync("volume", voice.volume);
      archive.sync("pan", voice.pan);
      archive.sync("ramp_control", voice.ramp_control);
      archive.sync("ramp_count", voice.ramp_count);
    }
    archive.sync("frame_start", frame_start_);
    archive.sync("mix_control", mix_control_);
    archive.sync("interrupt_latch", interrupt_latch_);
    archive.sync("dma_latch", dma_latch_);
    archive.sync("interrupt_line", interrupt_line_);
    archive.sync("dma_channel", dma_channel_);
    archive.sync("voice", voice_);
    archive.sync("register", register_);
    archive.sync("active", active_);
    archive.sync("reset_register", reset_register_);
    archive.sync("memory_address", memory_address_);
    archive.sync("dma_control", dma_control_);
    archive.sync("dma_address", dma_address_);
    archive.sync("dma_moved", dma_moved_);
    archive.sync("dma_left", dma_left_);
    archive.sync("dma_done", dma_done_);
    archive.sync("dma_event", dma_event_);
    archive.sync("timer_control", timer_control_);
    archive.sync("timer_index", timer_index_);
    archive.sync("timer_mask", timer_mask_);
    archive.sync_array("timer_count", std::span(timer_count_));
    archive.sync_array("timer_event", std::span(timer_event_));
    for (std::size_t timer = 0; timer < timer_expired_.size(); ++timer) {
      archive.sync("timer_expired", timer_expired_[timer]);
      archive.sync("timer_interrupt", timer_interrupt_[timer]);
    }
    archive.sync("midi", midi_);
    archive.sync("midi_sent", midi_sent_);
    archive.sync("sample_event", sample_event_);
    archive.sync("left_out", left_out_);
    archive.sync("right_out", right_out_);
  });
}

} // namespace vitrine::devices
