// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scsp/scsp_dsp.cpp, include/ymir/hw/scsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/sound/scsp/scsp_dsp.h"

#include "devices/sound/scsp/scsp_dsp_code.h"

#include <algorithm>
#include <bit>

namespace vitrine::devices {
namespace {

template <unsigned Bits>
constexpr std::int32_t extend(std::uint32_t value) {
  return static_cast<std::int32_t>(value << (32 - Bits)) >> (32 - Bits);
}

// Its memory holds numbers of 16 bits: a sign, four for the exponent and eleven, for 24.
std::uint32_t from_float(std::uint16_t value) {
  constexpr unsigned kMostShift = 11, kSpare = 8;
  const std::uint32_t sign = (value & 0x8000U) != 0 ? 0xC000'0000U : 0;
  const std::uint32_t exponent = value >> 11 & 15;
  std::uint32_t result = (value & 0x7FFU) | (exponent < 12 ? 0x800U : 0);
  result = result << (kMostShift + kSpare) ^ sign;
  return static_cast<std::uint32_t>(static_cast<std::int32_t>(result) >> (kSpare + std::min(kMostShift, exponent))) &
         0xFF'FFFF;
}

std::uint16_t to_float(std::uint32_t value) {
  constexpr std::uint32_t kStop = 1U << 19;
  const std::uint32_t shifted = value << 8;
  const std::uint32_t sign = (shifted & 0x8000'0000U) != 0 ? 0xFFFF'FFFFU : 0;
  const auto exponent = static_cast<std::uint32_t>(std::countl_zero((shifted ^ sign) << 1 | kStop));
  const std::uint32_t shift = exponent - (exponent == 12 ? 1 : 0);
  const auto result = static_cast<std::uint32_t>(static_cast<std::int32_t>(shifted) >> (19 - shift));
  return static_cast<std::uint16_t>((result & 0x87FF) | exponent << 11);
}

} // namespace

ScspDsp::ScspDsp() = default;
ScspDsp::~ScspDsp() = default;

void ScspDsp::reset() {
  // It is six slots ahead of the first one's end, at four steps a slot.
  constexpr std::uint8_t kStart = 0x68;
  codes_ = {};
  temp_ = {};
  sound_ = {};
  coefficients_ = {};
  addresses_ = {};
  mix_ = {};
  effects_ = {};
  inputs_ = {};
  ring_ = 0;
  length_ = 0;
  input_ = 0;
  shifter_ = y_ = 0;
  fraction_ = address_ = decrement_ = 0;
  half_ = 0;
  untouched_ = 0xFFFF;
  reads_ = reads_whole_ = writes_ = false;
  read_value_ = memory_address_ = 0;
  write_value_ = 0;
  program_.fill(decode(0));
  at_ = kStart;
  changed();
}

void ScspDsp::use_recompiler(bool on) {
  if (on && code_ == nullptr) {
    code_ = std::make_unique<ScspDspCode>();
  } else if (!on) {
    code_ = nullptr;
  }
  changed();
}

void ScspDsp::changed() {
  leaps_.fill(false);
  settles_ = kSettled;
}

ScspDsp::Instruction ScspDsp::decode(std::uint64_t code) {
  const auto bits = [code](unsigned at, unsigned count) {
    return static_cast<std::uint8_t>(code >> at & ((1U << count) - 1));
  };
  const auto bit = [code](unsigned at) { return (code >> at & 1) != 0; };
  return {.temp_read = bits(56, 7),
          .temp_write = bits(48, 7),
          .input_read = bits(38, 6),
          .input_write = bits(32, 5),
          .y_select = bits(45, 2),
          .coefficient = bits(9, 6),
          .effect = bits(24, 4),
          .address = bits(2, 5),
          .shift = bits(20, 2),
          .writes_temp = bit(55),
          .writes_input = bit(37),
          .x_input = bit(47),
          .table = bit(31),
          .writes_memory = bit(30),
          .reads_memory = bit(29),
          .writes_effect = bit(28),
          .latches_address = bit(23),
          .latches_fraction = bit(22),
          .latches_y = bit(19),
          .negates = bit(18),
          .zero = bit(17),
          .adds_shifter = bit(16),
          .whole = bit(8),
          .next_address = bit(0),
          .adds_address = bit(1)};
}

// One step past the last instruction, whose effects come a step later.
void ScspDsp::find_length() {
  length_ = static_cast<std::uint32_t>(codes_.size());
  while (length_ > 0 && codes_[length_ - 1] == 0) {
    --length_;
  }
  if (length_ > 0) {
    length_ = std::min(length_ + 1, static_cast<std::uint32_t>(codes_.size()));
  }
}

void ScspDsp::access_memory(Memory memory) {
  const std::size_t place = static_cast<std::size_t>(memory_address_) * 2;
  if (reads_) {
    const auto value =
        place < memory.size() ? static_cast<std::uint16_t>(memory[place] << 8 | memory[place + 1]) : std::uint16_t{0};
    read_value_ = reads_whole_ ? static_cast<std::uint32_t>(value) << 8 : from_float(value);
    reads_ = false;
  } else if (writes_) {
    if (place < memory.size()) {
      memory[place] = static_cast<std::uint8_t>(write_value_ >> 8);
      memory[place + 1] = static_cast<std::uint8_t>(write_value_);
    }
    writes_ = false;
  }
}

void ScspDsp::step(Memory memory) {
  if (at_ < length_) {
    const Instruction& now = program_[at_];
    if (now.input_read < 0x20) {
      input_ = sound_[now.input_read];
    } else if (now.input_read < 0x30) {
      input_ = static_cast<std::int32_t>(static_cast<std::uint32_t>(mix_[(now.input_read & 15U) | (half_ ^ 16U)]) << 4);
    } else if (now.input_read < 0x32) {
      input_ = inputs_[now.input_read & 1] * 256;
    }
    const std::int32_t input = input_;
    const std::int32_t temp = temp_[(now.temp_read + decrement_) & 0x7F];
    const std::uint8_t temp_write = (now.temp_write + decrement_) & 0x7F;
    std::uint32_t y = 0;
    switch (now.y_select) {
    case 0:
      y = fraction_;
      break;
    case 1:
      y = coefficients_[now.coefficient];
      break;
    case 2:
      y = y_ >> 11;
      break;
    default:
      y = y_ >> 4 & 0xFFF;
      break;
    }
    if (now.latches_y) {
      y_ = static_cast<std::uint32_t>(input) & 0xFF'FFFF;
    }
    const bool doubles = now.shift == 1 || now.shift == 2;
    std::int32_t shifted = extend<26>(shifter_) * (doubles ? 2 : 1);
    shifted = (now.shift & 2) == 0 ? std::clamp(shifted, -0x80'0000, 0x7F'FFFF)
                                   : extend<24>(static_cast<std::uint32_t>(shifted));
    const auto bits = static_cast<std::uint32_t>(shifted);
    if (now.latches_fraction) {
      fraction_ = static_cast<std::uint16_t>(now.shift == 3 ? bits & 0xFFF : bits >> 11 & 0x1FFF);
    }
    std::uint32_t sum = 0;
    if (!now.zero) {
      sum = now.adds_shifter ? shifter_ : static_cast<std::uint32_t>(temp);
      if (now.negates) {
        sum = 0U - sum;
      }
    }
    const std::int64_t product = static_cast<std::int64_t>(extend<13>(y)) * (now.x_input ? input : temp) >> 12;
    shifter_ = (static_cast<std::uint32_t>(product) + sum) & 0x3FF'FFFF;
    if (now.writes_effect) {
      effects_[now.effect] = static_cast<std::int16_t>(shifted >> 8);
    }
    if (now.writes_temp) {
      temp_[temp_write] = shifted;
    }
    if (now.writes_input) {
      sound_[now.input_write] = extend<24>(read_value_);
    }
    access_memory(memory);
    auto place = static_cast<std::uint16_t>(addresses_[now.address] + (now.next_address ? 1 : 0));
    if (now.adds_address) {
      place = static_cast<std::uint16_t>(place + extend<12>(address_));
    }
    if (!now.table) {
      place = static_cast<std::uint16_t>((place + decrement_) & ((0x2000U << (ring_ >> 7 & 3)) - 1));
    }
    memory_address_ = (place + ((ring_ & 0x7FU) << 12)) & 0x7'FFFF;
    if (now.reads_memory) {
      reads_ = true;
      reads_whole_ = now.whole;
    }
    if (now.writes_memory) {
      writes_ = true;
      write_value_ = now.whole ? static_cast<std::uint16_t>(bits >> 8) : to_float(bits);
    }
    if (now.latches_address) {
      address_ =
          static_cast<std::uint16_t>((now.shift == 3 ? bits >> 12 : static_cast<std::uint32_t>(input) >> 16) & 0xFFF);
    }
  } else if (writes_) {
    access_memory(memory);
  }
  count_step(1);
}

void ScspDsp::leap(Memory memory) {
  if (at_ < length_) {
    code_->at(at_)(this, memory.data());
  }
  count_step(4);
}

void ScspDsp::count_step(unsigned steps) {
  constexpr std::uint8_t kSteps = 128;
  at_ = static_cast<std::uint8_t>(at_ + steps);
  if (at_ != kSteps) {
    return;
  }
  at_ = 0;
  half_ ^= 16;
  untouched_ = 0xFFFF;
  --decrement_;
  if (settles_ != 0 && --settles_ == 0 && code_ != nullptr && code_->available()) {
    code_->make(*this);
    for (unsigned piece = 0; piece < leaps_.size(); ++piece) {
      leaps_[piece] = code_->at(piece * ScspDspCode::kSteps) != nullptr;
    }
  }
}

std::intptr_t ScspDsp::packed(std::intptr_t value) { return to_float(static_cast<std::uint32_t>(value)); }

void ScspDsp::mix(unsigned input, std::int32_t value) {
  std::int32_t& place = mix_[input | half_];
  const auto bit = static_cast<std::uint16_t>(1U << input);
  value = extend<20>(static_cast<std::uint32_t>(value));
  place = (untouched_ & bit) != 0 ? value : place + value;
  untouched_ = static_cast<std::uint16_t>(untouched_ & ~bit);
}

void ScspDsp::set_ring(std::uint16_t value) { ring_ = value & 0x1FF; }

std::uint16_t ScspDsp::read(std::uint32_t offset) const {
  const std::uint32_t word = offset / 2;
  const auto part = [word](std::int32_t value, unsigned low) {
    const auto bits = static_cast<std::uint32_t>(value);
    return static_cast<std::uint16_t>((word & 1) == 0 ? bits & ((1U << low) - 1) : bits >> low);
  };
  if (offset < 0x780) {
    return static_cast<std::uint16_t>(coefficients_[word & 63] << 3);
  }
  if (offset < 0x7C0) {
    return addresses_[word & 31];
  }
  if (offset < 0x800) {
    return 0;
  }
  if (offset < 0xC00) {
    return static_cast<std::uint16_t>(codes_[word >> 2 & 0x7F] >> (48 - 16 * (word & 3)));
  }
  if (offset < 0xE00) {
    return part(temp_[word >> 1 & 0x7F], 8);
  }
  if (offset < 0xE80) {
    return part(sound_[word >> 1 & 31], 8);
  }
  if (offset < 0xEC0) {
    return part(mix_[(word >> 1 & 15) | (half_ ^ 16U)], 4);
  }
  if (offset < 0xEE0) {
    return static_cast<std::uint16_t>(effects_[word & 15]);
  }
  return offset < 0xEE4 ? static_cast<std::uint16_t>(inputs_[word & 1]) : std::uint16_t{0};
}

void ScspDsp::write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  const std::uint32_t word = offset / 2;
  value = static_cast<std::uint16_t>((read(offset) & ~mask) | (value & mask));
  const auto put = [word, value](std::int32_t& place, unsigned low) {
    const std::uint32_t lower = (1U << low) - 1;
    const auto bits = static_cast<std::uint32_t>(place);
    place = static_cast<std::int32_t>((word & 1) == 0 ? (bits & ~lower) | (value & lower)
                                                      : (bits & lower) | static_cast<std::uint32_t>(value) << low);
  };
  if (offset < 0x780) {
    coefficients_[word & 63] = value >> 3;
  } else if (offset < 0x7C0) {
    addresses_[word & 31] = value;
  } else if (offset < 0x800) {
    return;
  } else if (offset < 0xC00) {
    const std::uint32_t index = word >> 2 & 0x7F;
    const unsigned shift = 48 - 16 * (word & 3);
    codes_[index] = (codes_[index] & ~(std::uint64_t{0xFFFF} << shift)) | static_cast<std::uint64_t>(value) << shift;
    program_[index] = decode(codes_[index]);
    find_length();
    changed();
  } else if (offset < 0xE00) {
    std::int32_t& place = temp_[word >> 1 & 0x7F];
    put(place, 8);
    place = extend<24>(static_cast<std::uint32_t>(place));
  } else if (offset < 0xE80) {
    std::int32_t& place = sound_[word >> 1 & 31];
    put(place, 8);
    place = extend<24>(static_cast<std::uint32_t>(place));
  } else if (offset < 0xEC0) {
    std::int32_t& place = mix_[(word >> 1 & 15) | (half_ ^ 16U)];
    put(place, 4);
    place = extend<20>(static_cast<std::uint32_t>(place));
  } else if (offset < 0xEE0) {
    effects_[word & 15] = static_cast<std::int16_t>(value);
  } else if (offset < 0xEE4) {
    inputs_[word & 1] = static_cast<std::int16_t>(value);
  }
}

void ScspDsp::sync_state(emu::StateArchive& archive) {
  archive.section("scsp_dsp", 1, [&] {
    archive.sync_array("codes", std::span(codes_));
    archive.sync_array("temp", std::span(temp_));
    archive.sync_array("sound", std::span(sound_));
    archive.sync_array("coefficients", std::span(coefficients_));
    archive.sync_array("addresses", std::span(addresses_));
    archive.sync_array("mix", std::span(mix_));
    archive.sync_array("effects", std::span(effects_));
    archive.sync_array("inputs", std::span(inputs_));
    archive.sync("ring", ring_);
    archive.sync("at", at_);
    archive.sync("input", input_);
    archive.sync("shifter", shifter_);
    archive.sync("y", y_);
    archive.sync("fraction", fraction_);
    archive.sync("address", address_);
    archive.sync("decrement", decrement_);
    archive.sync("half", half_);
    archive.sync("untouched", untouched_);
    archive.sync("reads", reads_);
    archive.sync("reads_whole", reads_whole_);
    archive.sync("writes", writes_);
    archive.sync("read_value", read_value_);
    archive.sync("memory_address", memory_address_);
    archive.sync("write_value", write_value_);
    if (archive.is_reading()) {
      half_ &= 16;
      at_ &= 0x7F;
      std::ranges::transform(codes_, program_.begin(), decode);
      find_length();
      changed();
    }
  });
}

} // namespace vitrine::devices
