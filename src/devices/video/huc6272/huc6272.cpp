// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol, Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/video/huc6272.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/huc6272/huc6272.h"

#include <algorithm>
#include <bit>
#include <string>

namespace vitrine::devices {
namespace {

// The bus's lines in the status, and in the control register where the processor drives them itself.
enum BusLine : std::uint8_t {
  kRst = 0x80,
  kBsy = 0x40,
  kReq = 0x20,
  kMsg = 0x10,
  kCd = 0x08,
  kIo = 0x04,
  kSel = 0x02,
};
constexpr std::uint8_t kControlReset = 0x80, kControlAck = 0x10, kControlSelect = 0x04, kControlAttention = 0x02,
                       kControlData = 0x01;
constexpr std::uint8_t kMovesBytes = 0x02; // the bus's mode
constexpr std::uint16_t kRegister = 0x7F; // the number of the chosen register

constexpr std::uint32_t kHalfBank = 0x20000; // an address counts round within it
constexpr std::uint32_t kInHalf = kHalfBank - 1;

// How many words eight dots take, by the mode.
constexpr std::array<std::uint8_t, 8> kWords{0, 1, 2, 4, 8, 8, 0, 0};

std::uint32_t next_in_half(std::uint32_t address, std::uint32_t step) {
  return (address & kHalfBank) | ((address + step) & kInHalf);
}
int signed_bits(std::uint32_t value, unsigned bits) {
  const std::uint32_t top = 1U << (bits - 1);
  return static_cast<int>((value & (2 * top - 1)) ^ top) - static_cast<int>(top);
}
void merge(std::uint16_t& what, std::uint32_t value, std::uint32_t mask) {
  what = static_cast<std::uint16_t>((what & ~mask) | (value & mask));
}
void merge(std::uint32_t& what, std::uint32_t value, std::uint32_t mask) { what = (what & ~mask) | (value & mask); }

// The other colour format of its dots: Y of 8 bits, U and V of 4.
std::uint32_t widen(std::uint32_t dot) { return (dot & 0xFF00) << 8 | (dot & 0xF0) << 8 | (dot & 0x0F) << 4; }

// A background's side, by four bits: 8 to 1024 dots as a power of two. Others are as the least, and stay at the
// bitmap's first line.
struct Side {
  unsigned shift = 3;
  bool valid = false;
  explicit Side(unsigned code) {
    constexpr unsigned kLeast = 3, kMost = 10;
    valid = code >= kLeast && code <= kMost;
    shift = valid ? code : kLeast;
  }
  [[nodiscard]] unsigned cells() const { return 1U << shift >> 3; }
  [[nodiscard]] unsigned mask() const { return (1U << shift) - 1; }
};

} // namespace

void HuC6272::reset() {
  selected_ = 0;
  reader_ = writer_ = {};
  banks_ = 0;
  memory_kind_ = 0;
  bus_out_ = bus_control_ = bus_mode_ = expected_phase_ = bus_data_ = byte_ = 0;
  acknowledge_ = wants_byte_ = receives_ = sends_ = bus_interrupt_ = request_seen_ = false;
  transfer_address_ = transfer_size_ = 0;
  transfer_control_ = transfer_low_ = 0;
  transfer_half_ = transfer_done_ = false;
  subcode_control_ = subcode_ = 0;
  subcode_interrupt_ = false;
  backgrounds_.fill({});
  modes_ = order_ = 0;
  endless_ = 0;
  sub_map_ = sub_characters_ = 0;
  turn_.fill(0);
  program_at_ = 0;
  program_runs_ = false;
  rainbow_control_ = 0;
  rainbow_address_ = rainbow_position_ = 0;
  rainbow_line_ = raster_line_ = 0;
  rainbow_blocks_ = rainbow_wait_ = rainbow_left_ = 0;
  raster_interrupt_ = false;
  voices_.fill({});
  sample_rate_ = sample_status_ = sample_wait_ = 0;
  sample_interrupt_ = false;
}

bool HuC6272::interrupt() const {
  return sample_interrupt_ || bus_interrupt_ || subcode_interrupt_ || raster_interrupt_ ||
         (transfer_done_ && (transfer_control_ & 2) != 0);
}

// ---- the processor's side ----

void HuC6272::Pointer::set(std::uint32_t value) {
  written = value;
  address = value & 0x3FFFF;
  step = value >> 18 & 0x3FF;
  bank = value >> 31;
}
void HuC6272::Pointer::advance() { address = next_in_half(address, static_cast<std::uint32_t>(signed_bits(step, 10))); }

std::uint16_t HuC6272::read(int address, std::int64_t clock) {
  switch (address & 6) {
  case 0: { // what asks for the interrupt; reading it takes the raster's back
    // SCSI's bit is held back while the transfer's is set, though the manual has the two apart: with both at once
    // "Anime Freak FX Vol. 4" loses its way (MAME).
    const bool transferred = transfer_done_ && (transfer_control_ & 2) != 0;
    const unsigned status = selected_ | (sample_interrupt_ ? 0x0400U : 0U) |
                            (raster_interrupt_ ? 0x0800U : 0U) | (subcode_interrupt_ ? 0x1000U : 0U) |
                            (transferred      ? 0x2000U
                             : bus_interrupt_ ? 0x4000U
                                              : 0U);
    raster_interrupt_ = false;
    return static_cast<std::uint16_t>(status);
  }
  case 2:
    subcode_interrupt_ = false;
    return static_cast<std::uint16_t>(subcode_ << 8 | bus_lines());
  default: {
    const unsigned half = address >> 1 & 1;
    return static_cast<std::uint16_t>(read_register(selected_, half, clock) >> (half * 16));
  }
  }
}

void HuC6272::write(int address, std::uint16_t value, std::uint16_t mask, std::int64_t clock) {
  switch (address & 6) {
  case 0:
    // An interrupt's program saves what it reads here, status bits too, and writes all of it back.
    merge(selected_, value & kRegister, mask);
    break;
  case 2:
    break;
  default: {
    const unsigned half = address >> 1 & 1;
    write_register(selected_, half, std::uint32_t{value} << (half * 16), std::uint32_t{mask} << (half * 16), clock);
    break;
  }
  }
}

// The whole register; what reading it does depends on the half that is read.
std::uint32_t HuC6272::read_register(unsigned index, unsigned half, std::int64_t clock) {
  switch (index) {
  case 0x00:
    return bus_out_ | drive_.data();
  case 0x01:
    return bus_control_;
  case 0x02:
    return bus_mode_;
  case 0x03:
    return expected_phase_;
  case 0x04:
    return bus_lines();
  case 0x05: {
    if ((bus_control_ & kControlReset) != 0) {
      return 0;
    }
    const std::uint32_t status = (acknowledge_ ? 0x01U : 0U) | ((bus_control_ & kControlAttention) != 0 ? 0x02U : 0U) |
                                 (phase_matches() ? 0x08U : 0U) | (bus_interrupt_ && !transfer_done_ ? 0x10U : 0U) |
                                 ((receives_ || sends_) && wants_byte_ ? 0x40U : 0U);
    const std::uint32_t value = std::uint32_t{byte_} << 16 | status;
    if (half == 1 && receives_) { // the byte is taken
      wants_byte_ = false;
      set_acknowledge(true, clock);
      move_bytes(clock);
    }
    return value;
  }
  case 0x06:
    return byte_;
  case 0x07:
    bus_interrupt_ = false;
    return 0xFF;
  case 0x08:
    subcode_interrupt_ = false;
    return subcode_;
  case 0x09:
    return transfer_address_;
  case 0x0A:
    return transfer_size_;
  case 0x0B: {
    const std::uint32_t done = transfer_done_ ? 1 : 0;
    if (half == 0) {
      transfer_done_ = false;
    }
    return done;
  }
  case 0x0C:
    return reader_.value();
  case 0x0D:
    return writer_.value();
  case 0x0E: { // each half is a word of its own
    const std::uint32_t value = memory_[reader_.bank * kBankWords + reader_.address];
    reader_.advance();
    return value << (half * 16);
  }
  case 0x0F:
    return banks_;
  case 0x10:
    return modes_;
  case 0x15:
    return program_runs_ ? 1 : 0;
  case 0x53: {
    const std::uint32_t status = sample_status_;
    sample_status_ = 0;
    sample_interrupt_ = false;
    return status;
  }
  case 0x61:
    return memory_kind_;
  default:
    return 0;
  }
}

void HuC6272::write_register(unsigned index, unsigned half, std::uint32_t value, std::uint32_t mask,
                             std::int64_t clock) {
  const auto low = static_cast<std::uint16_t>(value & 0xFFFF);
  const auto byte = static_cast<std::uint8_t>(value & 0xFF);
  switch (index) { // those of 32 bits, and those that tell the halves apart
  case 0x05:
    if ((bus_control_ & kControlReset) != 0) {
      return;
    }
    if (half == 0) { // to the drive, a byte whenever it asks
      receives_ = false;
      sends_ = true;
      wants_byte_ = true;
    } else if (sends_ && wants_byte_) {
      byte_ = static_cast<std::uint8_t>(value >> 16 & 0xFF);
      wants_byte_ = false;
    }
    move_bytes(clock);
    return;
  case 0x07:
    if ((bus_control_ & kControlReset) == 0 && (bus_mode_ & kMovesBytes) != 0) {
      receives_ = true;
      sends_ = false;
      move_bytes(clock);
    }
    return;
  case 0x09:
    merge(transfer_address_, value, mask);
    transfer_address_ &= 0x3FFFF;
    return;
  case 0x0A:
    merge(transfer_size_, value, mask);
    transfer_size_ &= 0x3FFFE;
    transfer_half_ = false;
    return;
  case 0x0C:
    merge(reader_.written, value, mask);
    reader_.set(reader_.written);
    return;
  case 0x0D:
    merge(writer_.written, value, mask);
    writer_.set(writer_.written);
    return;
  case 0x0E:
    merge(memory_[writer_.bank * kBankWords + writer_.address], value >> (half * 16), mask >> (half * 16));
    writer_.advance();
    return;
  case 0x41:
    merge(rainbow_address_, value, mask);
    rainbow_address_ &= 0x3FFFF;
    return;
  case 0x59:
  case 0x5D: {
    std::uint32_t& end = voices_[index == 0x5D ? 1 : 0].end;
    merge(end, value, mask);
    end &= 0x3FFFF;
    return;
  }
  default:
    break;
  }
  if (half != 0) {
    return;
  }

  if (index <= 0x03) {
    if ((mask & 0xFF) == 0 || (index != 0x01 && (bus_control_ & kControlReset) != 0)) {
      return;
    }
    if (index == 0x00) {
      bus_data_ = byte;
      drive_data();
      if ((bus_control_ & kControlSelect) != 0) {
        drive_.select(bus_out_, (bus_control_ & kControlAttention) != 0, clock);
      }
    } else if (index == 0x01) {
      write_bus_control(byte, clock);
    } else if (index == 0x02) {
      set_mode(byte, clock);
    } else {
      expected_phase_ = byte & 7;
    }
    return;
  }
  if (index >= 0x20 && index <= 0x2B) { // where the backgrounds' maps and characters are
    constexpr std::array<std::uint8_t, 6> kLayers{0, 4, 1, 4, 2, 3};
    const std::size_t which = kLayers[(index - 0x20) / 2];
    const bool characters = (index & 1) != 0;
    if (index == 0x22 || index == 0x23) {
      (characters ? sub_characters_ : sub_map_) = low;
    } else if (which < backgrounds_.size()) {
      (characters ? backgrounds_[which].characters : backgrounds_[which].map) = low;
    }
    return;
  }
  if (index >= 0x2C && index <= 0x2F) { // only the first has a second screen behind it
    backgrounds_[index - 0x2C].size = index == 0x2C ? low : low & 0xFF;
    return;
  }
  if (index >= 0x30 && index <= 0x37) {
    Background& background = backgrounds_[(index - 0x30) / 2];
    ((index & 1) != 0 ? background.y : background.x) = low & (index < 0x32 ? 0x7FF : 0x3FF);
    return;
  }
  if (index >= 0x38 && index <= 0x3D) {
    turn_[index - 0x38] = low;
    return;
  }
  switch (index) {
  case 0x08:
    subcode_control_ = byte & 3;
    subcode_interrupt_ = false;
    break;
  case 0x0B:
    transfer_control_ = byte & 3;
    transfer_done_ = false;
    transfer_half_ = false;
    move_bytes(clock);
    break;
  case 0x0F:
    merge(banks_, low, mask);
    break;
  case 0x10:
    merge(modes_, low, mask);
    break;
  case 0x12:
    order_ = low & 0x1FFF;
    break;
  case 0x13:
    program_at_ = byte & 15;
    break;
  case 0x14:
    program_[program_at_] = low;
    program_at_ = (program_at_ + 1) & 15;
    break;
  case 0x15:
    program_runs_ = (byte & 1) != 0;
    break;
  case 0x16:
    endless_ = byte & 15;
    break;
  case 0x40:
    rainbow_control_ = byte & 3;
    if ((byte & 1) == 0) {
      rainbow_left_ = 0;
    }
    if ((byte & 2) == 0) {
      raster_interrupt_ = false;
    }
    break;
  case 0x42:
    rainbow_line_ = low & 0x1FF;
    break;
  case 0x43:
    rainbow_blocks_ = byte & 0x1F;
    break;
  case 0x44:
    raster_line_ = low & 0x1FF;
    break;
  case 0x50:
    for (unsigned voice = 0; voice < voices_.size(); ++voice) {
      const bool plays = (byte >> voice & 1) != 0;
      if (plays && !voices_[voice].playing) {
        voices_[voice].address = voices_[voice].start;
      }
      voices_[voice].playing = plays;
    }
    sample_rate_ = byte >> 2 & 3;
    break;
  case 0x51:
  case 0x52:
    voices_[index - 0x51].control = byte & 7;
    break;
  case 0x58:
  case 0x5C:
    voices_[(index - 0x58) / 4].start = std::uint32_t{low & 0x3FFU} * 256;
    break;
  case 0x5A:
  case 0x5E:
    voices_[(index - 0x5A) / 4].middle = std::uint32_t{low & 0xFFFU} * 64;
    break;
  case 0x61: // which kind of memory chip it has: the BIOS says so before it uses any
    memory_kind_ = byte & 1;
    break;
  default:
    break;
  }
}

// ---- the SCSI bus ----

std::uint8_t HuC6272::bus_lines() const {
  unsigned lines = (bus_control_ & kControlReset) != 0 ? kRst : 0U;
  lines |= (bus_control_ & kControlSelect) != 0 ? kSel : 0U;
  if (drive_.busy()) {
    const unsigned phase = drive_.phase();
    lines |= kBsy | (drive_.request() ? kReq : 0U) | ((phase & 4) != 0 ? kMsg : 0U) | ((phase & 2) != 0 ? kCd : 0U) |
             ((phase & 1) != 0 ? kIo : 0U);
  }
  return static_cast<std::uint8_t>(lines);
}

bool HuC6272::phase_matches() const { return (drive_.busy() ? drive_.phase() : 0) == expected_phase_; }

void HuC6272::drive_data() { bus_out_ = sends_ ? byte_ : (bus_control_ & kControlData) != 0 ? bus_data_ : 0; }

void HuC6272::set_acknowledge(bool on, std::int64_t clock) {
  if (on == acknowledge_) {
    return;
  }
  acknowledge_ = on;
  if (on) {
    drive_.acknowledge(bus_out_);
  } else {
    drive_.release_acknowledge(clock);
  }
  request_seen_ = drive_.request();
}

void HuC6272::write_bus_control(std::uint8_t value, std::int64_t clock) {
  if ((value & kControlReset) != 0) { // it resets this side as well
    if ((bus_control_ & kControlReset) == 0) {
      bus_data_ = byte_ = expected_phase_ = 0;
      set_mode(0, clock);
      drive_.reset();
      request_seen_ = false;
    }
    bus_control_ = kControlReset;
    acknowledge_ = false;
    drive_data();
    return;
  }
  const std::uint8_t changed = bus_control_ ^ value;
  bus_control_ = value & 0x97;
  drive_data();
  const bool attention = (value & kControlAttention) != 0;
  if ((changed & kControlAttention) != 0) {
    drive_.set_attention(attention, clock);
  }
  if ((value & kControlSelect) != 0) {
    drive_.select(bus_out_, attention, clock);
  }
  set_acknowledge((value & kControlAck) != 0, clock);
  move_bytes(clock);
}

void HuC6272::set_mode(std::uint8_t value, std::int64_t clock) {
  const bool stops = (value & kMovesBytes) == 0 && (bus_mode_ & kMovesBytes) != 0;
  bus_mode_ = value;
  if (stops) {
    bus_interrupt_ = false;
    wants_byte_ = receives_ = sends_ = false;
    set_acknowledge(false, clock);
    drive_data();
  }
}

void HuC6272::serve_bus(std::int64_t clock) {
  const bool request = drive_.request();
  if (request && !request_seen_ && (bus_mode_ & kMovesBytes) != 0 && !phase_matches()) {
    bus_interrupt_ = true;
  }
  request_seen_ = request;
  move_bytes(clock);
}

// The handshakes, where the chip does them by itself: into its memory, or by the byte with the processor.
void HuC6272::move_bytes(std::int64_t clock) {
  if (!drive_.busy() || (!receives_ && !sends_)) {
    return;
  }
  const auto phase = drive_.phase();
  if (receives_ ? phase != NecCdFx::kDataIn : (phase & 1) != 0) {
    return;
  }
  if (drive_.request() && !acknowledge_ && !wants_byte_) {
    if (sends_) {
      drive_data();
      set_acknowledge(true, clock);
      wants_byte_ = true;
    } else {
      byte_ = drive_.data();
      if ((transfer_control_ & 1) != 0) {
        store_byte(byte_);
        set_acknowledge(true, clock);
      } else {
        wants_byte_ = true;
      }
    }
  }
  if (acknowledge_ && !drive_.request()) {
    set_acknowledge(false, clock);
  }
}

void HuC6272::store_byte(std::uint8_t value) {
  if (!transfer_half_) {
    transfer_low_ = value;
    transfer_half_ = true;
    return;
  }
  const std::size_t bank = (banks_ & 1) != 0 ? kBankWords : 0;
  memory_[bank + transfer_address_] = static_cast<std::uint16_t>(value << 8 | transfer_low_);
  transfer_address_ = next_in_half(transfer_address_, 1);
  transfer_size_ = (transfer_size_ - 2) & 0x3FFFF;
  transfer_half_ = false;
  if (transfer_size_ == 0) {
    transfer_done_ = true;
    transfer_control_ &= 2;
  }
}

void HuC6272::take_subcode(std::uint8_t symbol) {
  if ((subcode_control_ & 1) != 0) {
    subcode_ = symbol;
    subcode_interrupt_ = subcode_interrupt_ || (subcode_control_ & 2) != 0;
  }
}

// ---- the packed pictures ----

HuC6271::Format HuC6272::begin_line(int line, HuC6271& rainbow, HuC6271::Line& dots) {
  constexpr int kLastLine = 262;
  constexpr unsigned kBankBit = 12;
  if (line == raster_line_ && (rainbow_control_ & 2) != 0) {
    raster_interrupt_ = true;
  }
  const bool starts = line == rainbow_line_ && (rainbow_control_ & 1) != 0;
  if (line >= kLastLine) {
    dots.fill(0);
    return HuC6271::Format::None;
  }
  if (rainbow_wait_ != 0 && --rainbow_wait_ == 0) {
    rainbow.swap_buffers();
  }
  if (rainbow_wait_ == 0) {
    bool first = false;
    if (rainbow_left_ == 0 && starts && rainbow_blocks_ != 0) {
      rainbow_left_ = rainbow_blocks_;
      rainbow_position_ = rainbow_address_ << 1;
      first = true;
    }
    if (rainbow_left_ != 0) {
      --rainbow_left_;
      rainbow_wait_ = HuC6271::kBlockLines;
      const std::size_t bank = (banks_ >> kBankBit & 1) != 0 ? kBankWords : 0;
      HuC6271::Stream stream{std::span(memory_).subspan(bank, kBankWords), rainbow_position_};
      rainbow.decode_block(first, stream);
      rainbow_position_ = stream.position;
    }
  }
  return rainbow.fetch_line(dots);
}

// ---- the backgrounds ----

// A word of the bank they are in, round within the half that `base` is in.
std::uint16_t HuC6272::word(std::uint32_t base, std::uint32_t offset) const {
  constexpr std::uint16_t kBankBit = 0x10;
  const std::size_t bank = (banks_ & kBankBit) != 0 ? kBankWords : 0;
  return memory_[bank + next_in_half(base & (2 * kHalfBank - 1), offset)];
}

// Each cycle of eight dots reads eight words from either half of the memory, and the program says what each is for.
struct HuC6272::Fetches {
  struct Fetch {
    bool counts = false; // else it finds nothing
    bool by_map = false;
    std::uint8_t offset = 0;
  };
  std::array<Fetch, 8> characters{};
  bool map = false;
};

HuC6272::Fetches HuC6272::fetches(unsigned layer, bool turned, std::uint32_t characters, std::uint32_t map) const {
  constexpr unsigned kNothing = 0x100, kTurns = 0x20, kMap = 0x10, kByMap = 0x08;
  const auto half = [this](std::uint32_t base) {
    return std::span(program_).subspan((base & kHalfBank) != 0 ? 8 : 0, 8);
  };
  const auto mine = [layer](unsigned step) { return (step >> 6 & 3) == layer && (step & kNothing) == 0; };
  Fetches found;
  std::size_t count = 0;
  for (const unsigned step : half(characters)) {
    if (mine(step) && (step & kMap) == 0) {
      found.characters[count++] = {((step & kTurns) != 0) == turned, (step & kByMap) != 0,
                                   static_cast<std::uint8_t>(step & 7)};
    }
  }
  for (const unsigned step : half(map)) {
    found.map = found.map || (mine(step) && (step & kMap) != 0 && ((step & kTurns) != 0) == turned);
  }
  return found;
}

void HuC6272::put_dots(unsigned mode, std::span<const std::uint16_t, 8> words, std::uint32_t palette,
                       std::uint32_t layer, std::span<std::uint32_t, 8> out) {
  for (unsigned dot = 0; dot < 8; ++dot) {
    std::uint32_t value = 0;
    switch (mode) {
    case 1:
      value = words[0] >> (14 - dot * 2) & 3;
      value = value != 0 ? (palette * 4 + value) & 0xFF : 0;
      break;
    case 2:
      value = words[dot / 4] >> (12 - dot % 4 * 4) & 15;
      value = value != 0 ? (palette * 16 + value) & 0xFF : 0;
      break;
    case 3:
      value = words[dot / 2] >> ((dot & 1) != 0 ? 0 : 8) & 0xFF;
      break;
    case 4:
      value = (words[dot] & 0xFF00) != 0 ? kDirect | widen(words[dot]) : 0;
      break;
    default: { // two dots have a Y each, and U and V between them
      const std::uint32_t y = words[dot & 6] >> ((dot & 1) != 0 ? 0 : 8) & 0xFF;
      value = y != 0 ? kDirect | y << 16 | words[dot | 1] : 0;
      break;
    }
    }
    // A colour that comes out as the palette's first through its number's wrapping is still one.
    const bool shows =
        mode <= 2 ? (mode == 1 ? words[0] >> (14 - dot * 2) & 3 : words[dot / 4] >> (12 - dot % 4 * 4) & 15) != 0
                  : value != 0;
    if (shows) {
      out[dot] = layer | value;
    }
  }
}

// Layer 0 through a matrix: turned, larger, smaller.
void HuC6272::draw_turned(int row, std::span<std::uint32_t> line) const {
  const unsigned kind = modes_ & 15;
  const unsigned mode = kind & 7;
  const bool characters = (kind & 8) != 0;
  if (mode > 4) {
    return;
  }
  const Background& background = backgrounds_[0];
  const Side width(background.size >> 4 & 15);
  const Side height(background.size & 15);
  const bool endless = (endless_ & 1) != 0;
  const std::uint32_t map = background.map * 1024U;
  const std::uint32_t base = background.characters * 1024U;
  const auto part = [this](std::size_t index) { return std::int64_t{static_cast<std::int16_t>(turn_[index])}; };
  const std::int64_t centre_x = part(4), centre_y = part(5);
  const std::int64_t from_x = signed_bits(background.x, 11) - centre_x;
  const std::int64_t from_y = row + signed_bits(background.y, 11) - centre_y;
  std::int64_t x = from_x * part(0) + from_y * part(1) + centre_x * 256;
  std::int64_t y = from_y * part(3) + from_x * part(2) + centre_y * 256;
  const std::uint32_t words = kWords[mode];
  constexpr std::uint32_t kLayer = 1U << 28;
  for (std::uint32_t& out : line.subspan(8, kWidth)) {
    const auto at_x = static_cast<std::uint32_t>(x >> 8 & 0xFFFF);
    const auto at_y = static_cast<std::uint32_t>(y >> 8 & 0xFFFF);
    x += part(0);
    y += part(2);
    std::uint32_t column = at_x / 8;
    std::uint32_t cell_row = at_y / 8;
    if (endless) {
      column &= width.cells() - 1;
      cell_row &= height.cells() - 1;
    } else if (column >= width.cells() || cell_row >= height.cells()) {
      continue;
    }
    std::uint32_t palette = 0;
    std::uint32_t place = 0;
    if (characters) {
      const std::uint32_t cell = word(map, column + cell_row * width.cells());
      palette = cell >> 12;
      place = (cell & 0xFFF) * 8 * words + (at_y & 7) * words;
    } else {
      place = (column + (at_y & height.mask()) * width.cells()) * words;
    }
    const std::uint32_t dot = at_x & 7;
    switch (mode) {
    case 1:
      if (const std::uint32_t value = word(base, place) >> (14 - dot * 2) & 3; value != 0) {
        out = kLayer | ((palette * 4 + value) & 0xFF);
      }
      break;
    case 2:
      if (const std::uint32_t value = word(base, place + dot / 4) >> (12 - dot % 4 * 4) & 15; value != 0) {
        out = kLayer | ((palette * 16 + value) & 0xFF);
      }
      break;
    case 3:
      if (const std::uint32_t value = word(base, place + dot / 2) >> ((dot & 1) != 0 ? 0 : 8) & 0xFF; value != 0) {
        out = kLayer | value;
      }
      break;
    default:
      if (const std::uint32_t value = word(base, place + dot); (value & 0xFF00) != 0) {
        out = kLayer | kDirect | widen(value);
      }
      break;
    }
  }
}

void HuC6272::draw_layer(unsigned layer, int row, std::span<std::uint32_t> line) const {
  const unsigned kind = modes_ >> (layer * 4) & 15;
  const unsigned mode = kind & 7;
  const std::uint32_t words = kWords[mode];
  if (words == 0) {
    return;
  }
  if (layer == 0 && (order_ & 0x1000) != 0) {
    draw_turned(row, line);
    return;
  }
  // A layer is a screen, and layer 0 has another around it. An endless one comes round; the plane that all of it is
  // on has 2048 dots each way.
  struct Screen {
    std::uint32_t map, characters;
    Side width, height;
    Fetches fetches;
  };
  const Background& background = backgrounds_[layer];
  const std::uint32_t map = background.map * 1024U;
  const std::uint32_t base = background.characters * 1024U;
  const std::uint32_t outer_map = layer == 0 ? sub_map_ * 1024U : map;
  const std::uint32_t outer_base = layer == 0 ? sub_characters_ * 1024U : base;
  const unsigned outer_size = layer == 0 ? background.size >> 8 : background.size;
  const Screen inner{map, base, Side(background.size >> 4 & 15), Side(background.size & 15),
                     fetches(layer, false, base, map)};
  const Screen outer{outer_map, outer_base, Side(outer_size >> 4 & 15), Side(outer_size & 15),
                     fetches(layer, false, outer_base, outer_map)};
  constexpr unsigned kPlaneCells = 256;
  const bool endless = (endless_ >> layer & 1) != 0;
  const unsigned columns = endless ? kPlaneCells : std::max(inner.width.cells(), outer.width.cells());
  const unsigned rows = endless ? kPlaneCells : std::max(inner.height.cells(), outer.height.cells());

  const unsigned scroll_bits = layer == 0 ? 11 : 10;
  const auto scroll = static_cast<unsigned>(signed_bits(background.x, scroll_bits));
  const unsigned y = static_cast<unsigned>(signed_bits(background.y, scroll_bits) + row) & 0xFFFF;
  const unsigned cell_row = y / 8 % kPlaneCells;
  const bool by_cells = (kind & 8) != 0;
  const std::uint32_t tag = (layer + 1) << 28;
  unsigned column = scroll / 8 % kPlaneCells;
  std::size_t at = 8 - (scroll & 7);
  for (unsigned count = 0; count < unsigned{kWidth} / 8 + 1; ++count, at += 8, column = (column + 1) % kPlaneCells) {
    const bool inside = column < inner.width.cells() && cell_row < inner.height.cells();
    if (!inside && (column >= columns || cell_row >= rows)) {
      continue;
    }
    const Screen& screen = inside ? inner : outer;
    const unsigned x_cell = column & (screen.width.cells() - 1);
    const unsigned y_cell = cell_row & (screen.height.cells() - 1);
    std::uint32_t cell = 0;
    if (screen.fetches.map) {
      const std::uint32_t place = screen.width.valid ? y_cell * screen.width.cells() : 0;
      cell = word(screen.map, by_cells ? x_cell + place : 0);
    }
    const std::uint32_t line_of_bitmap = screen.width.valid ? y & screen.height.mask() : 0;
    const std::uint32_t linear = (x_cell + line_of_bitmap * screen.width.cells()) * words;
    const std::uint32_t mapped = ((cell & 0xFFF) * 8 + (y & 7)) * words;
    std::array<std::uint16_t, 8> data{};
    for (std::size_t index = 0; index < words; ++index) {
      const Fetches::Fetch& fetch = screen.fetches.characters[index];
      if (fetch.counts) {
        data[index] = word(screen.characters, (fetch.by_map ? mapped : linear) + fetch.offset);
      }
    }
    put_dots(mode, data, by_cells ? cell >> 12 : 0, tag, line.subspan(at).first<8>());
  }
}

void HuC6272::draw(int row, Line& line) const {
  std::array<std::uint32_t, kWidth + 16> wide{};
  if (program_runs_) {
    for (unsigned level = 1; level < 8; ++level) { // from the back; 0 is hidden
      for (unsigned layer = 0; layer < backgrounds_.size(); ++layer) {
        if ((order_ >> (layer * 3) & 7) == level) {
          draw_layer(layer, row, wide);
        }
      }
    }
  }
  std::copy_n(wide.begin() + 8, line.size(), line.begin());
}

// ---- samples ----

std::uint16_t HuC6272::fetch_sample(unsigned voice) {
  constexpr std::uint8_t kComesRound = 1, kTellsEnd = 2, kTellsMiddle = 4;
  constexpr std::uint16_t kBankBit = 0x100;
  Voice& now = voices_[voice];
  const std::uint16_t value = memory_[((banks_ & kBankBit) != 0 ? kBankWords : 0) + now.address];
  now.address = next_in_half(now.address, 1);
  const auto tell = [&](unsigned bit, std::uint8_t wanted) {
    sample_status_ = static_cast<std::uint8_t>(sample_status_ | bit << (voice * 2));
    sample_interrupt_ = sample_interrupt_ || (now.control & wanted) != 0;
  };
  if (now.address == next_in_half(now.end, 1)) {
    if ((now.control & kComesRound) != 0) {
      now.address = now.start;
    } else {
      now.playing = false;
    }
    tell(1, kTellsEnd);
  } else if (now.address == now.middle) {
    tell(2, kTellsMiddle);
  }
  return value;
}

std::array<int, 2> HuC6272::sample() {
  std::array<int, 2> out{-1, -1};
  if (sample_wait_ != 0) {
    --sample_wait_;
    return out;
  }
  sample_wait_ = static_cast<std::uint8_t>((1U << sample_rate_) - 1);
  for (unsigned voice = 0; voice < voices_.size(); ++voice) {
    Voice& now = voices_[voice];
    if (now.bits_taken == 0) {
      if (!now.playing) { // (a word that has begun is played to its end)
        continue;
      }
      now.word = fetch_sample(voice);
    }
    out[voice] = now.word >> now.bits_taken & 15;
    now.bits_taken = (now.bits_taken + 4) & 15;
  }
  return out;
}

void HuC6272::sync_state(emu::StateArchive& archive) {
  archive.section("huc6272", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("selected", selected_);
    for (auto [name, pointer] : {std::pair{"reader", &reader_}, std::pair{"writer", &writer_}}) {
      const std::string prefix = name;
      archive.sync(prefix + "_written", pointer->written);
      archive.sync(prefix + "_address", pointer->address);
      archive.sync(prefix + "_step", pointer->step);
      archive.sync(prefix + "_bank", pointer->bank);
      pointer->address &= 0x3FFFF;
      pointer->bank &= 1;
    }
    archive.sync("banks", banks_);
    archive.sync("memory_kind", memory_kind_);
    archive.sync("bus_out", bus_out_);
    archive.sync("bus_control", bus_control_);
    archive.sync("bus_mode", bus_mode_);
    archive.sync("expected_phase", expected_phase_);
    archive.sync("bus_data", bus_data_);
    archive.sync("byte", byte_);
    archive.sync("acknowledge", acknowledge_);
    archive.sync("wants_byte", wants_byte_);
    archive.sync("receives", receives_);
    archive.sync("sends", sends_);
    archive.sync("bus_interrupt", bus_interrupt_);
    archive.sync("request_seen", request_seen_);
    archive.sync("transfer_address", transfer_address_);
    archive.sync("transfer_size", transfer_size_);
    archive.sync("transfer_control", transfer_control_);
    archive.sync("transfer_low", transfer_low_);
    archive.sync("transfer_half", transfer_half_);
    archive.sync("transfer_done", transfer_done_);
    archive.sync("subcode_control", subcode_control_);
    archive.sync("subcode", subcode_);
    archive.sync("subcode_interrupt", subcode_interrupt_);
    for (std::size_t index = 0; index < backgrounds_.size(); ++index) {
      const std::string prefix = "background" + std::to_string(index);
      Background& background = backgrounds_[index];
      archive.sync(prefix + "_map", background.map);
      archive.sync(prefix + "_characters", background.characters);
      archive.sync(prefix + "_size", background.size);
      archive.sync(prefix + "_x", background.x);
      archive.sync(prefix + "_y", background.y);
    }
    archive.sync("modes", modes_);
    archive.sync("order", order_);
    archive.sync("endless", endless_);
    archive.sync("sub_map", sub_map_);
    archive.sync("sub_characters", sub_characters_);
    archive.sync_array("turn", std::span(turn_));
    archive.sync_array("program", std::span(program_));
    archive.sync("program_at", program_at_);
    archive.sync("program_runs", program_runs_);
    archive.sync("rainbow_control", rainbow_control_);
    archive.sync("rainbow_address", rainbow_address_);
    archive.sync("rainbow_line", rainbow_line_);
    archive.sync("rainbow_blocks", rainbow_blocks_);
    archive.sync("raster_line", raster_line_);
    archive.sync("rainbow_position", rainbow_position_);
    archive.sync("rainbow_wait", rainbow_wait_);
    archive.sync("rainbow_left", rainbow_left_);
    archive.sync("raster_interrupt", raster_interrupt_);
    for (std::size_t index = 0; index < voices_.size(); ++index) {
      const std::string prefix = "voice" + std::to_string(index);
      Voice& voice = voices_[index];
      archive.sync(prefix + "_playing", voice.playing);
      archive.sync(prefix + "_control", voice.control);
      archive.sync(prefix + "_start", voice.start);
      archive.sync(prefix + "_end", voice.end);
      archive.sync(prefix + "_middle", voice.middle);
      archive.sync(prefix + "_address", voice.address);
      archive.sync(prefix + "_word", voice.word);
      archive.sync(prefix + "_bits_taken", voice.bits_taken);
      voice.address &= 0x3FFFF;
    }
    archive.sync("sample_rate", sample_rate_);
    archive.sync("sample_status", sample_status_);
    archive.sync("sample_interrupt", sample_interrupt_);
    archive.sync("sample_wait", sample_wait_);
    transfer_address_ &= 0x3FFFF;
    program_at_ &= 15;
  });
}

} // namespace vitrine::devices
