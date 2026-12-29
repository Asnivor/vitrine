// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) superctr, Valley Bell
// Derived from: MAME @ db241df3f0 src/devices/sound/qsoundhle.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/qsound/qsound.h"

#include <algorithm>
#include <cstdlib>
#include <string>

namespace vitrine::devices {
namespace {

// Places in the DSP's tables.
constexpr unsigned kPanTable = 0x110;
constexpr unsigned kPanWet = 98; // after the dry one
constexpr unsigned kPanOtherSide = 196;
constexpr unsigned kAdpcmTable = 0x9DC;
constexpr unsigned kFilterTable = 0xD53;
constexpr unsigned kSecondFilters = 0xF73;
constexpr unsigned kSecondFiltersRight = 0xFA4;
constexpr unsigned kEchoBase = 0x554; // in the DSP's RAM
constexpr unsigned kSecondEchoBase = 0x53C;
constexpr std::uint16_t kNoBank = 0x8000;

template <class To, class From>
constexpr To low(From value) {
  return static_cast<To>(value);
}

// A product of two 16-bit numbers, which the DSP keeps two bits to the left.
std::uint32_t product(std::int16_t a, std::int16_t b) { return low<std::uint32_t>(a * b) << 2; }

} // namespace

QSound::QSound() : tables_(0x1000) { reset(); }

void QSound::set_rom(std::span<const std::uint8_t> rom) {
  std::ranges::fill(tables_, std::int16_t{0});
  for (std::size_t at = 0; at < std::min(tables_.size(), rom.size() / 2); ++at) {
    tables_[at] = low<std::int16_t>(rom[at * 2] | rom[at * 2 + 1] << 8);
  }
}

void QSound::reset() {
  ready_ = false;
  out_.fill(0);
  state_ = kBoot;
  counter_ = 0;
}

void QSound::write(unsigned offset, std::uint8_t value) {
  switch (offset) {
  case 0:
    latch_ = low<std::uint16_t>((latch_ & 0x00FF) | value << 8);
    break;
  case 1:
    latch_ = low<std::uint16_t>((latch_ & 0xFF00) | value);
    break;
  case 2:
    write_register(value, latch_);
    ready_ = false;
    break;
  default:
    break;
  }
}

void QSound::write_register(unsigned number, std::uint16_t value) {
  const auto number16 = low<std::int16_t>(value);
  if (number < 0x80) {
    Voice& voice = voices_[number >> 3];
    switch (number & 7) {
    case 0: // is the next voice's
      voices_[((number >> 3) + 1) % kVoices].bank = value;
      break;
    case 1:
      voice.address = number16;
      break;
    case 2:
      voice.rate = value;
      break;
    case 3:
      voice.phase = value;
      break;
    case 4:
      voice.loop_length = number16;
      break;
    case 5:
      voice.end = number16;
      break;
    case 6:
      voice.volume = number16;
      break;
    default:
      break;
    }
  } else if (number < 0x93) {
    pan_[number - 0x80] = value;
  } else if (number == 0x93) {
    echo_.feedback = number16;
  } else if (number >= 0xBA && number < 0xCA) {
    voices_[number - 0xBA].echo = number16;
  } else if (number >= 0xCA && number < 0xD6) {
    AdpcmVoice& voice = adpcm_[(number - 0xCA) >> 2];
    switch ((number - 0xCA) & 3) {
    case 0:
      voice.start = value;
      break;
    case 1:
      voice.end = value;
      break;
    case 2:
      voice.bank = value;
      break;
    default:
      voice.volume = number16;
      break;
    }
  } else if (number >= 0xD6 && number < 0xD9) {
    adpcm_[number - 0xD6].flag = value;
  } else {
    switch (number) {
    case 0xD9:
      echo_.end = value;
      break;
    case 0xDA:
    case 0xDC:
      filters_[(number - 0xDA) >> 1].table = value;
      break;
    case 0xDB:
    case 0xDD:
      dry_filters_[(number - 0xDB) >> 1].table = value;
      break;
    case 0xDE:
    case 0xE0:
      wet_[(number - 0xDE) >> 1].delay = number16;
      break;
    case 0xDF:
    case 0xE1:
      dry_[(number - 0xDF) >> 1].delay = number16;
      break;
    case 0xE2:
      place_delays_ = value;
      break;
    case 0xE3:
      next_state_ = value;
      break;
    case 0xE4:
    case 0xE6:
      wet_[(number - 0xE4) >> 1].volume = number16;
      break;
    case 0xE5:
    case 0xE7:
      dry_[(number - 0xE5) >> 1].volume = number16;
      break;
    default:
      break;
    }
  }
}

std::int16_t QSound::read_sample(std::uint16_t bank, std::uint16_t address) const {
  const std::size_t at = static_cast<std::size_t>(bank & 0x7FFF) << 16 | address;
  return low<std::int16_t>((at < samples_.size() ? samples_[at] : 0) << 8);
}

void QSound::run_sample() {
  switch (state_) {
  case kRefresh1:
  case kRefresh2:
    refresh_filters(state_ == kRefresh2);
    break;
  case kNormal1:
  case kNormal2:
    play();
    break;
  default:
    initialise();
    break;
  }
}

// The program begins: busy for four samples, with the filters.
void QSound::initialise() {
  if (counter_ >= 2) {
    counter_ = 0;
    state_ = next_state_;
    return;
  }
  if (counter_ == 1) {
    ++counter_;
    return;
  }
  voices_.fill({});
  adpcm_.fill({});
  filters_.fill({});
  dry_filters_.fill({});
  wet_.fill({});
  dry_.fill({});
  echo_ = {};
  pan_.fill(kPanTable + 0x10); // in the middle
  output_.fill(0);
  for (Voice& voice : voices_) {
    voice.bank = kNoBank;
  }
  for (AdpcmVoice& voice : adpcm_) {
    voice.bank = kNoBank;
  }
  if (state_ != kInit2) {
    dry_[0].delay = 46;
    dry_[1].delay = 48;
    filters_[0].table = kFilterTable + kTaps;
    filters_[1].table = kFilterTable + 2 * kTaps;
    echo_.end = kEchoBase + 6;
    next_state_ = kRefresh1;
  } else {
    wet_[0].delay = 1;
    filters_[0].table = dry_filters_[0].table = kSecondFilters;
    filters_[1].table = dry_filters_[1].table = kSecondFiltersRight;
    echo_.end = kSecondEchoBase + 6;
    next_state_ = kRefresh2;
  }
  constexpr std::int16_t kFull = 0x3FFF;
  for (std::size_t side = 0; side < 2; ++side) {
    wet_[side].volume = kFull;
    dry_[side].volume = kFull;
  }
  place_delays_ = 1;
  ready_ = false;
  counter_ = 1;
}

void QSound::refresh_filters(bool second) {
  const auto load = [this](Filter& filter, std::uint16_t taps) {
    filter.position = 0;
    filter.taps = taps;
    for (unsigned tap = 0; tap < taps; ++tap) {
      filter.factors[tap] = table(filter.table + tap);
    }
  };
  for (std::size_t side = 0; side < 2; ++side) {
    load(filters_[side], second ? 45 : low<std::uint16_t>(kTaps));
    if (second) {
      load(dry_filters_[side], 44);
    }
  }
  state_ = next_state_ = second ? kNormal2 : kNormal1;
}

std::int16_t QSound::play_voice(Voice& voice, std::uint32_t& echo) const {
  const auto output =
      low<std::int16_t>(voice.volume * read_sample(voice.bank, low<std::uint16_t>(voice.address)) >> 14);
  echo += product(output, voice.echo);

  std::int32_t place = voice.rate + (voice.address * 0x1000 + (voice.phase >> 4));
  if (place >> 12 >= voice.end) {
    place -= voice.loop_length * 0x1000;
  }
  place = std::clamp(place, -0x8000000, 0x7FFFFFF);
  voice.address = low<std::int16_t>(place >> 12);
  voice.phase = low<std::uint16_t>(low<std::uint32_t>(place) << 4);
  return output;
}

// One of the three each sample, so that they have a third of the rate; the volume is taken at the start only. Capcom's
// games don't seem to use them.
std::int16_t QSound::play_adpcm(AdpcmVoice& voice, std::int16_t current, bool second) const {
  if (!second) {
    if (voice.address == voice.end) {
      voice.current_volume = 0;
    }
    if (voice.flag != 0) {
      current = 0;
      voice.flag = 0;
      voice.step = 10;
      voice.current_volume = voice.volume;
      voice.address = voice.start;
    }
  }
  const int byte = read_sample(voice.bank, voice.address) >> 8;
  const int value = second ? low<std::int8_t>(byte << 4) >> 4 : byte >> 4;
  if (second) {
    ++voice.address;
  }
  int change = (1 + std::abs(value * 2)) * voice.step >> 1;
  if (value <= 0) {
    change = -change;
  }
  const int level = std::clamp(current + change, -32768, 32767);
  const int step = table(low<unsigned>(static_cast<int>(kAdpcmTable) + 8 + value)) * voice.step >> 6;
  voice.step = low<std::int16_t>(std::clamp<int>(low<std::int16_t>(step), 1, 2000));
  return low<std::int16_t>(level * voice.current_volume >> 16);
}

// A sample comes back as the mean of itself and the one before it.
std::int16_t QSound::Echo::apply(std::int32_t input) {
  const std::int16_t old = line[position];
  const auto smooth = low<std::int16_t>((old + last) >> 1);
  last = old;
  line[position] = low<std::int16_t>(low<std::int32_t>(low<std::uint32_t>(input) + product(smooth, feedback)) >> 16);
  if (++position >= length) {
    position = 0;
  }
  return smooth;
}

void QSound::play() {
  ready_ = true;
  const bool second = state_ == kNormal2;
  echo_.length = std::clamp<std::int16_t>(low<std::int16_t>(echo_.end - (second ? kSecondEchoBase : kEchoBase)), 0,
                                          low<std::int16_t>(kEcho));

  std::uint32_t to_echo = 0;
  for (std::size_t index = 0; index < kVoices; ++index) {
    output_[index] = play_voice(voices_[index], to_echo);
  }
  const auto adpcm = low<std::size_t>(counter_ % 3);
  std::int16_t& level = output_[kVoices + adpcm];
  level = play_adpcm(adpcm_[adpcm], level, counter_ >= 3);
  const std::int16_t echo = echo_.apply(low<std::int32_t>(to_echo));

  for (std::size_t side = 0; side < 2; ++side) {
    // The echo comes out unfiltered on the left and filtered on the right.
    std::int64_t dry = side == 0 ? echo * 0x4000 : 0;
    std::int64_t wet = side == 1 ? echo * 0x4000 : 0;
    for (std::size_t index = 0; index < output_.size(); ++index) {
      const unsigned pan = pan_[index] + low<unsigned>(side) * kPanOtherSide;
      dry -= output_[index] * table(pan);
      wet -= output_[index] * table(pan + kPanWet);
    }
    constexpr std::int64_t kLimit = 0x1FFFFFFF;
    auto dry_sum = low<std::int32_t>(std::clamp(dry, -kLimit, kLimit) * 4);
    auto wet_sum = low<std::int32_t>(std::clamp(wet, -kLimit, kLimit) * 4);
    wet_sum = filters_[side].apply(low<std::int16_t>(wet_sum >> 16));
    if (second) {
      dry_sum = dry_filters_[side].apply(low<std::int16_t>(dry_sum >> 16));
    }
    const std::int64_t sum = std::int64_t{wet_[side].apply(wet_sum)} + dry_[side].apply(dry_sum);
    out_[side] = low<std::int16_t>(std::clamp<std::int64_t>((sum + 0x2000) >> 14, -0x7FFF, 0x7FFF));
    if (place_delays_ != 0) {
      wet_[side].place();
      dry_[side].place();
    }
  }
  place_delays_ = 0;

  // The program looks at where to go on once in six samples.
  if (++counter_ > 5) {
    counter_ = 0;
    state_ = next_state_;
  }
}

std::int32_t QSound::Filter::apply(std::int16_t input) {
  if (taps == 0) {
    return 0;
  }
  const unsigned kept = taps - 1U;
  std::uint32_t sum = 0;
  for (unsigned tap = 0; tap < kept; ++tap) {
    sum -= product(factors[tap], line[position]);
    if (++position >= kept) {
      position = 0;
    }
  }
  sum -= product(factors[kept], input);
  line[position] = input;
  if (++position >= kept) {
    position = 0;
  }
  return low<std::int32_t>(sum);
}

std::int32_t QSound::Delay::apply(std::int32_t input) {
  line[write_at] = low<std::int16_t>(input >> 16);
  write_at = low<std::uint16_t>((write_at + 1U) % kDelay);
  const std::int32_t output = line[read_at] * volume;
  read_at = low<std::uint16_t>((read_at + 1U) % kDelay);
  return output;
}

void QSound::Delay::place() {
  constexpr int kLength = kDelay;
  const int at = (write_at - delay) % kLength;
  read_at = low<std::uint16_t>(at < 0 ? at + kLength : at);
}

void QSound::sync_state(emu::StateArchive& archive) {
  const auto sync_filter = [&](const std::string& name, Filter& filter) {
    archive.section(name, 1, [&] {
      archive.sync("table", filter.table);
      archive.sync("taps", filter.taps);
      archive.sync("position", filter.position);
      archive.sync_array("factors", std::span(filter.factors));
      archive.sync_array("line", std::span(filter.line));
    });
  };
  const auto sync_delay = [&](const std::string& name, Delay& delay) {
    archive.section(name, 1, [&] {
      archive.sync("delay", delay.delay);
      archive.sync("volume", delay.volume);
      archive.sync("write_at", delay.write_at);
      archive.sync("read_at", delay.read_at);
      archive.sync_array("line", std::span(delay.line));
    });
  };
  archive.section("QSound", 1, [&] {
    for (std::size_t index = 0; index < voices_.size(); ++index) {
      Voice& voice = voices_[index];
      archive.section("voice" + std::to_string(index), 1, [&] {
        archive.sync("bank", voice.bank);
        archive.sync("address", voice.address);
        archive.sync("phase", voice.phase);
        archive.sync("rate", voice.rate);
        archive.sync("loop_length", voice.loop_length);
        archive.sync("end", voice.end);
        archive.sync("volume", voice.volume);
        archive.sync("echo", voice.echo);
      });
    }
    for (std::size_t index = 0; index < adpcm_.size(); ++index) {
      AdpcmVoice& voice = adpcm_[index];
      archive.section("adpcm" + std::to_string(index), 1, [&] {
        archive.sync("start", voice.start);
        archive.sync("end", voice.end);
        archive.sync("bank", voice.bank);
        archive.sync("volume", voice.volume);
        archive.sync("flag", voice.flag);
        archive.sync("current_volume", voice.current_volume);
        archive.sync("step", voice.step);
        archive.sync("address", voice.address);
      });
    }
    for (std::size_t side = 0; side < 2; ++side) {
      const std::string number = std::to_string(side);
      sync_filter("filter" + number, filters_[side]);
      sync_filter("dry_filter" + number, dry_filters_[side]);
      sync_delay("wet" + number, wet_[side]);
      sync_delay("dry" + number, dry_[side]);
    }
    archive.section("echo", 1, [&] {
      archive.sync("end", echo_.end);
      archive.sync("feedback", echo_.feedback);
      archive.sync("length", echo_.length);
      archive.sync("last", echo_.last);
      archive.sync("position", echo_.position);
      archive.sync_array("line", std::span(echo_.line));
    });
    archive.sync_array("pan", std::span(pan_));
    archive.sync_array("output", std::span(output_));
    archive.sync_array("out", std::span(out_));
    archive.sync("latch", latch_);
    archive.sync("state", state_);
    archive.sync("next_state", next_state_);
    archive.sync("place_delays", place_delays_);
    archive.sync("counter", counter_);
    archive.sync("ready", ready_);
  });
}

} // namespace vitrine::devices
