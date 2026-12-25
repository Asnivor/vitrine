// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the .xz file format's specification 1.2.1 and the LZMA specification (both in the public domain).

#include "common/xz.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

[[noreturn]] void damaged() { throw std::runtime_error("This .xz file is damaged"); }

class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> data) : data_(data) {}
  std::uint8_t byte() {
    if (at_ >= data_.size()) {
      damaged();
    }
    return data_[at_++];
  }
  std::uint32_t big_endian_word() {
    const std::uint32_t high = byte();
    return (high << 8) | byte();
  }
  std::span<const std::uint8_t> take(std::size_t count) {
    if (count > data_.size() - at_) {
      damaged();
    }
    const auto part = data_.subspan(at_, count);
    at_ += count;
    return part;
  }

private:
  std::span<const std::uint8_t> data_;
  std::size_t at_ = 0;
};

// LZMA's binary range decoder, over one chunk of LZMA2.
class RangeDecoder {
public:
  using Probability = std::uint16_t;
  static constexpr Probability kHalf = 1024;

  explicit RangeDecoder(std::span<const std::uint8_t> chunk) : in_(chunk) {
    if (in_.byte() != 0) {
      damaged();
    }
    for (int index = 0; index < 4; ++index) {
      code_ = (code_ << 8) | in_.byte();
    }
  }

  std::uint32_t bit(Probability& probability) {
    constexpr int kModelBits = 11;
    constexpr int kMoveBits = 5;
    normalise();
    const std::uint32_t bound = (range_ >> kModelBits) * probability;
    if (code_ < bound) {
      range_ = bound;
      probability = static_cast<Probability>(probability + (((1u << kModelBits) - probability) >> kMoveBits));
      return 0;
    }
    range_ -= bound;
    code_ -= bound;
    probability = static_cast<Probability>(probability - (probability >> kMoveBits));
    return 1;
  }

  std::uint32_t direct(int count) {
    std::uint32_t value = 0;
    for (int index = 0; index < count; ++index) {
      normalise();
      range_ >>= 1;
      const bool one = code_ >= range_;
      if (one) {
        code_ -= range_;
      }
      value = (value << 1) | (one ? 1 : 0);
    }
    return value;
  }

  // `count` bits, the highest first.
  std::uint32_t tree(std::span<Probability> model, int count) {
    std::uint32_t at = 1;
    for (int index = 0; index < count; ++index) {
      at = (at << 1) | bit(model[at]);
    }
    return at - (1u << count);
  }

  // ...or the lowest first. The model's first entry is number 1.
  std::uint32_t reverse_tree(std::span<Probability> model, int count) {
    std::uint32_t at = 1;
    std::uint32_t value = 0;
    for (int index = 0; index < count; ++index) {
      const std::uint32_t one = bit(model[at - 1]);
      at = (at << 1) | one;
      value |= one << index;
    }
    return value;
  }

private:
  void normalise() {
    if (range_ < (1u << 24)) {
      range_ <<= 8;
      code_ = (code_ << 8) | in_.byte();
    }
  }

  Reader in_;
  std::uint32_t range_ = 0xFFFFFFFF;
  std::uint32_t code_ = 0;
};

class LzmaDecoder {
public:
  LzmaDecoder(Bytes& out, std::size_t most) : out_(out), most_(most) { reset_state(); }

  void set_properties(int value) {
    if (value >= 9 * 5 * 5) {
      damaged();
    }
    literal_context_ = value % 9;
    literal_position_ = value / 9 % 5;
    position_bits_ = value / 45;
    if (literal_context_ + literal_position_ > 4) {
      damaged();
    }
    literals_.resize(std::size_t{0x300} << (literal_context_ + literal_position_));
  }

  void reset_state() {
    state_ = 0;
    repeats_ = {};
    const auto clear = [](auto& model) { std::ranges::fill(model, RangeDecoder::kHalf); };
    clear(literals_);
    for (auto& row : is_match_) {
      clear(row);
    }
    for (auto& row : is_long_repeat_) {
      clear(row);
    }
    for (auto& row : slots_) {
      clear(row);
    }
    clear(is_repeat_);
    clear(is_repeat_0_);
    clear(is_repeat_1_);
    clear(is_repeat_2_);
    clear(near_);
    clear(align_);
    match_length_.clear();
    repeat_length_.clear();
  }

  void start_dictionary() { dictionary_ = out_.size(); }

  void copy(std::span<const std::uint8_t> bytes) {
    make_room(bytes.size());
    out_.insert(out_.end(), bytes.begin(), bytes.end());
  }

  void chunk(std::span<const std::uint8_t> packed, std::size_t size) {
    if (literals_.empty()) {
      damaged(); // no properties yet
    }
    make_room(size);
    RangeDecoder in(packed);
    const std::size_t end = out_.size() + size;
    while (out_.size() < end) {
      const std::size_t place = (out_.size() - dictionary_) & ((1u << position_bits_) - 1);
      if (in.bit(is_match_[state_][place]) == 0) {
        literal(in);
        continue;
      }
      std::size_t length = 0;
      if (in.bit(is_repeat_[state_]) == 0) {
        std::rotate(repeats_.begin(), repeats_.end() - 1, repeats_.end());
        length = match_length_.read(in, place);
        repeats_[0] = distance(in, length);
        state_ = state_ < 7 ? 7 : 10;
      } else if (!repeat(in, place, length)) {
        continue;
      }
      if (length > end - out_.size() || repeats_[0] >= out_.size() - dictionary_) {
        damaged();
      }
      for (std::size_t index = 0; index < length; ++index) {
        out_.push_back(out_[out_.size() - 1 - repeats_[0]]);
      }
    }
  }

private:
  using Probability = RangeDecoder::Probability;
  static constexpr std::size_t kStates = 12;
  static constexpr std::size_t kPlaces = 16;
  static constexpr std::size_t kShortest = 2;

  struct Length {
    std::uint32_t read(RangeDecoder& in, std::size_t place) {
      if (in.bit(choice) == 0) {
        return kShortest + in.tree(low[place], 3);
      }
      if (in.bit(choice_2) == 0) {
        return kShortest + 8 + in.tree(middle[place], 3);
      }
      return kShortest + 16 + in.tree(high, 8);
    }
    void clear() {
      choice = choice_2 = RangeDecoder::kHalf;
      for (std::size_t place = 0; place < kPlaces; ++place) {
        low[place].fill(RangeDecoder::kHalf);
        middle[place].fill(RangeDecoder::kHalf);
      }
      high.fill(RangeDecoder::kHalf);
    }
    Probability choice{};
    Probability choice_2{};
    std::array<std::array<Probability, 8>, kPlaces> low{};
    std::array<std::array<Probability, 8>, kPlaces> middle{};
    std::array<Probability, 256> high{};
  };

  void make_room(std::size_t size) const {
    if (size > most_ - out_.size()) {
      throw std::runtime_error("This .xz file unpacks to more than expected");
    }
  }

  void literal(RangeDecoder& in) {
    const std::size_t written = out_.size() - dictionary_;
    const std::uint32_t before = written == 0 ? 0 : out_.back();
    const std::size_t context =
        ((written & ((1u << literal_position_) - 1)) << literal_context_) | (before >> (8 - literal_context_));
    const auto model = std::span(literals_).subspan(context * 0x300, 0x300);
    std::uint32_t symbol = 1;
    if (state_ >= 7) { // after a match, the byte it would have gone on with is part of the context
      if (repeats_[0] >= written) {
        damaged();
      }
      std::uint32_t match = out_[out_.size() - 1 - repeats_[0]];
      while (symbol < 0x100) {
        const std::uint32_t match_bit = (match >> 7) & 1;
        match <<= 1;
        const std::uint32_t one = in.bit(model[((1 + match_bit) << 8) + symbol]);
        symbol = (symbol << 1) | one;
        if (one != match_bit) {
          break;
        }
      }
    }
    while (symbol < 0x100) {
      symbol = (symbol << 1) | in.bit(model[symbol]);
    }
    out_.push_back(static_cast<std::uint8_t>(symbol));
    state_ = state_ < 4 ? 0 : state_ < 10 ? state_ - 3 : state_ - 6;
  }

  // An earlier distance again. False if that was one byte, already written.
  bool repeat(RangeDecoder& in, std::size_t place, std::size_t& length) {
    if (in.bit(is_repeat_0_[state_]) == 0) {
      if (in.bit(is_long_repeat_[state_][place]) == 0) {
        if (repeats_[0] >= out_.size() - dictionary_) {
          damaged();
        }
        out_.push_back(out_[out_.size() - 1 - repeats_[0]]);
        state_ = state_ < 7 ? 9 : 11;
        return false;
      }
    } else {
      std::ptrdiff_t which = 1;
      if (in.bit(is_repeat_1_[state_]) != 0) {
        which = in.bit(is_repeat_2_[state_]) == 0 ? 2 : 3;
      }
      std::rotate(repeats_.begin(), repeats_.begin() + which, repeats_.begin() + which + 1);
    }
    length = repeat_length_.read(in, place);
    state_ = state_ < 7 ? 8 : 11;
    return true;
  }

  std::uint32_t distance(RangeDecoder& in, std::size_t length) {
    constexpr int kAlignBits = 4;
    const std::size_t kind = std::min<std::size_t>(length - kShortest, slots_.size() - 1);
    const std::uint32_t slot = in.tree(slots_[kind], 6);
    if (slot < 4) {
      return slot;
    }
    const int extra = static_cast<int>(slot >> 1) - 1;
    const std::uint32_t base = (2 | (slot & 1)) << extra;
    if (slot < 14) {
      return base + in.reverse_tree(std::span(near_).subspan(base - slot), extra);
    }
    const std::uint32_t high = in.direct(extra - kAlignBits) << kAlignBits;
    return base + high + in.reverse_tree(align_, kAlignBits);
  }

  Bytes& out_;
  std::size_t most_;
  std::size_t dictionary_ = 0; // where it began
  int literal_context_ = 0;
  int literal_position_ = 0;
  int position_bits_ = 0;
  std::size_t state_ = 0;
  std::array<std::uint32_t, 4> repeats_{};
  std::vector<Probability> literals_;
  std::array<std::array<Probability, kPlaces>, kStates> is_match_{};
  std::array<std::array<Probability, kPlaces>, kStates> is_long_repeat_{};
  std::array<Probability, kStates> is_repeat_{};
  std::array<Probability, kStates> is_repeat_0_{};
  std::array<Probability, kStates> is_repeat_1_{};
  std::array<Probability, kStates> is_repeat_2_{};
  std::array<std::array<Probability, 64>, 4> slots_{};
  std::array<Probability, 128> near_{};
  std::array<Probability, 16> align_{};
  Length match_length_;
  Length repeat_length_;
};

// LZMA2: chunks of LZMA or of plain bytes.
void unpack_lzma2(Reader& in, Bytes& out, std::size_t most) {
  LzmaDecoder decoder(out, most);
  while (const std::uint32_t control = in.byte()) {
    constexpr std::uint32_t kPlainNewDictionary = 1;
    constexpr std::uint32_t kPlain = 2;
    if (control < 0x80) {
      if (control > kPlain) {
        damaged();
      }
      if (control == kPlainNewDictionary) {
        decoder.start_dictionary();
      }
      decoder.copy(in.take(in.big_endian_word() + 1));
      continue;
    }
    const std::size_t size = (((control & 0x1F) << 16) | in.big_endian_word()) + 1;
    const std::size_t packed = in.big_endian_word() + 1;
    const std::uint32_t resets = (control >> 5) & 3; // 1: the state, 2: with new properties, 3: and the dictionary
    if (resets == 3) {
      decoder.start_dictionary();
    }
    if (resets >= 2) {
      decoder.set_properties(in.byte());
    }
    if (resets >= 1) {
      decoder.reset_state();
    }
    decoder.chunk(in.take(packed), size);
  }
}

} // namespace

std::vector<std::uint8_t> unpack_xz(std::span<const std::uint8_t> packed, std::size_t most) {
  static constexpr std::array<std::uint8_t, 6> kMagic = {0xFD, '7', 'z', 'X', 'Z', 0x00};
  constexpr std::size_t kStreamHeader = 12;
  constexpr std::uint8_t kLzma2 = 0x21;
  if (packed.size() < kStreamHeader || !std::ranges::equal(packed.first(kMagic.size()), kMagic)) {
    throw std::runtime_error("This isn't an .xz file");
  }
  Reader in(packed.subspan(kStreamHeader));
  const std::size_t header_size = in.byte() * std::size_t{4};
  if (header_size == 0) {
    return {}; // no blocks: an empty file
  }
  Reader header(in.take(header_size + 3)); // and its own checksum
  const std::uint8_t flags = header.byte();
  if ((flags & 0x3F) != 0) {
    throw std::runtime_error("This .xz file has more filters than LZMA2");
  }
  const auto skip_number = [&header] {
    while ((header.byte() & 0x80) != 0) {
    }
  };
  if ((flags & 0x40) != 0) {
    skip_number(); // the packed size
  }
  if ((flags & 0x80) != 0) {
    skip_number(); // the size
  }
  if (header.byte() != kLzma2) {
    throw std::runtime_error("This .xz file isn't packed with LZMA2");
  }
  Bytes out;
  unpack_lzma2(in, out, most);
  return out;
}

} // namespace vitrine
