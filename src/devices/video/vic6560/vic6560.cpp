// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright-holders: Curt Coder (MAME); Hannu Nuotio, Daniel Kahlin, Rami Rasanen, Ville-Matias Heikkila and the
//   VICE team (VICE)
// Derived from: MAME src/devices/sound/mos6560.cpp @ f1a198213088393146916fac90c1a6b90476ebfb (BSD-3-Clause:
//   licenses/MAME-mos6560-BSD-3-Clause.txt): the raster state machine, the video matrix counter, the fetch and
//   shifter pipeline, the light pen and the sound generators; and VICE src/vic20/vic20sound.c (GPL-2.0-or-later,
//   Rami Rasanen and Ville-Matias Heikkila): the DAC's measured curve.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/vic6560/vic6560.h"

#include "devices/sound/synth/band_limited_synth.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// The DAC: VICE's measured output for (voices on x 7 + 1) x volume, 0 to 435 (its voltagefunction, rounded).
constexpr std::array<std::int16_t, 436> kDac = {
        0,   148,   297,   736,   915,  1127,  1322,  1503,  1604,  1758,  1914,  2071,
     2220,  2343,  2488,  3189,  3286,  3383,  3479,  3576,  3673,  3770,  3866,  3963,
     4060,  4248,  4436,  4624,  4813,  5001,  5189,  5193,  5197,  5339,  5480,  5622,
     5763,  5905,  6046,  6188,  6329,  6609,  6889,  7170,  7450,  7730,  7809,  7889,
     7968,  8048,  8127,  8206,  8286,  8365,  8444,  8524,  8603,  8906,  9209,  9511,
     9814,  9833,  9852,  9871,  9889,  9908,  9927,  9946,  9965,  9984, 10002, 10021,
    10040, 10787, 11534, 12281, 12285, 12288, 12292, 12296, 12299, 12303, 12306, 12310,
    12313, 12317, 12320, 12324, 12327, 13113, 13899, 13911, 13922, 13934, 13946, 13958,
    13970, 13981, 13993, 14005, 14017, 14029, 14040, 14052, 14064, 16926, 16987, 17048,
    17108, 17169, 17230, 17291, 17351, 17412, 17473, 17534, 17594, 17655, 17716, 17777,
    17837, 18042, 18246, 18450, 18654, 18859, 19063, 19267, 19471, 19676, 19880, 20084,
    20288, 20418, 20547, 20677, 20774, 20872, 20970, 21067, 21165, 21262, 21360, 21458,
    21555, 21653, 21751, 21848, 21946, 22044, 22141, 22212, 22283, 22354, 22425, 22496,
    22567, 22638, 22709, 22780, 22851, 22922, 22993, 23064, 23135, 23206, 23255, 23305,
    23354, 23403, 23452, 23501, 23550, 23600, 23649, 23769, 23889, 24009, 24129, 24249,
    24370, 24452, 24534, 24617, 24699, 24781, 24864, 24946, 25028, 25111, 25193, 25275,
    25358, 25440, 25523, 25605, 25659, 25713, 25767, 25821, 25875, 25929, 25983, 26037,
    26091, 26144, 26198, 26252, 26306, 26360, 26414, 26501, 26588, 26675, 26762, 26849,
    26936, 27023, 27110, 27197, 27284, 27371, 27458, 27545, 27632, 27718, 27727, 27735,
    27744, 27752, 27761, 27769, 27778, 27786, 27794, 27803, 27811, 27820, 27828, 27837,
    27845, 27854, 27862, 27870, 27879, 27887, 27896, 27904, 27913, 27921, 27929, 27938,
    27946, 27955, 27963, 27972, 27980, 27989, 27997, 28005, 28014, 28022, 28031, 28039,
    28048, 28056, 28065, 28073, 28081, 28090, 28098, 28107, 28115, 28124, 28132, 28141,
    28149, 28157, 28166, 28174, 28183, 28191, 28200, 28208, 28217, 28225, 28233, 28242,
    28250, 28259, 28267, 28276, 28284, 28292, 28301, 28309, 28318, 28326, 28335, 28343,
    28352, 28360, 28368, 28377, 28385, 28394, 28402, 28411, 28419, 28428, 28436, 28444,
    28453, 28461, 28470, 28478, 28487, 28495, 28504, 28512, 28520, 28529, 28537, 28546,
    28554, 28563, 28571, 28580, 28588, 28596, 28605, 28613, 28622, 28630, 28639, 28647,
    28655, 28664, 28672, 28681, 28689, 28698, 28706, 28715, 28723, 28731, 28740, 28748,
    28757, 28765, 28774, 28782, 28791, 28799, 28807, 28816, 28824, 28833, 28841, 28850,
    28858, 28867, 28875, 28883, 28892, 28900, 28909, 28917, 28926, 28934, 28942, 28951,
    28959, 28968, 28976, 28985, 28993, 29002, 29010, 29018, 29027, 29035, 29044, 29052,
    29061, 29069, 29078, 29086, 29094, 29103, 29111, 29120, 29128, 29137, 29145, 29154,
    29162, 29170, 29179, 29187, 29196, 29204, 29213, 29221, 29230, 29238, 29246, 29255,
    29263, 29272, 29280, 29289, 29297, 29305, 29314, 29322, 29331, 29339, 29348, 29356,
    29365, 29373, 29381, 29390, 29398, 29407, 29415, 29424, 29432, 29441, 29449, 29457,
    29466, 29474, 29483, 29491,
};

// The synth's level for a DAC index: half the measured curve (four voices at full volume stay within 16 bits once
// the output's DC is taken off).
constexpr int level_of(int index) { return kDac[static_cast<std::size_t>(index)] / 2; }

constexpr int kRowsAllocated = 314;  // the most a frame has (312 PAL), and a spare

} // namespace

Vic6560::Vic6560(Chip chip, Blank)
    : chip_(chip), cycles_per_line_(chip == Chip::Pal6561 ? 71 : 65), lines_(chip == Chip::Pal6561 ? 312 : 261),
      raster_offset_(chip == Chip::Pal6561 ? 0 : 37), ntsc_(chip == Chip::Ntsc6560),
      interlace_capable_(chip == Chip::Ntsc6560), last_frame_lines_(lines_), frame_lines_(lines_),
      prev_frame_lines_(lines_), cyc_(kOutputDelay - 1) {}

Vic6560::Vic6560(Chip chip) : Vic6560(chip, Blank{}) {
  for (auto& b : buffer_) {
    b.assign(static_cast<std::size_t>(frame_width()) * kRowsAllocated, 0);
  }
}

// Power on: every register and counter cleared (the chip has no reset pin), the picture black.
void Vic6560::power_on() {
  const Bus bus = bus_;
  StereoSynth* synth = synth_;
  auto buffers = std::move(buffer_);
  *this = Vic6560(chip_, Blank{});
  bus_ = bus;
  synth_ = synth;
  buffer_ = std::move(buffers);
  for (auto& b : buffer_) {
    std::fill(b.begin(), b.end(), std::uint8_t{0});
  }
}

int Vic6560::dac_level(int voices_on, int volume) {
  return level_of((std::clamp(voices_on, 0, 4) * 7 + 1) * std::clamp(volume, 0, 15));
}

// ---- the raster line as the register reads it ----

int Vic6560::raster_line_at(std::uint64_t cycle, int* pos) const {
  auto rel = static_cast<std::int64_t>(cycle) + raster_offset_ - static_cast<std::int64_t>(frame_start_);
  const std::int64_t frame = static_cast<std::int64_t>(frame_lines_) * cycles_per_line_;
  int field = field_;
  int prev_lines = interlace_ ? (field_ != 0 ? lines_ + 2 : lines_ + 1) : lines_;
  if (rel >= frame) {
    rel -= frame;
    field = interlace_ ? (field_ ^ 1) : 0;
    prev_lines = frame_lines_;
  } else if (rel < 0) {
    rel += frame;
  }
  int line = static_cast<int>(rel / cycles_per_line_);
  int cyc = static_cast<int>(rel % cycles_per_line_);
  // the 6560's line 0 is 32 cycles: its first 33 are the last line's
  if (ntsc_ && field == 0 && line == 0) {
    if (cyc < 33) {
      line = prev_lines;
    } else {
      cyc -= 33;
    }
  }
  if (pos != nullptr) {
    *pos = cyc;
  }
  return line;
}

int Vic6560::last_line_cycles(int line) const { return ntsc_ && line == frame_lines_ ? 33 : cycles_per_line_; }

// ---- the raster state machine ----

void Vic6560::open_v() {
  area_ = kAreaPending;
  if (text_lines_ == 0) {
    close_v();
  }
}

void Vic6560::open_h() {
  fetch_state_ = kFetchStart;
  start_delay_ = 4;
  buf_offset_ = 0;
  if (area_ == kAreaPending) {
    area_ = kAreaDisplay;
  }
  text_cols_ = pending_text_cols_;
}

// The video matrix counter at the line's start: on to the next row once the character's lines are done (or
// twice them, after a switch to 16-line characters), else back to the row's start. A fetch that ran on past the
// line's end carried into the counter's upper digits (MAME's measured wrap).
void Vic6560::handle_vmc() {
  const int vmc = vmc_;
  if (ycounter_ == char_height_ || ycounter_ == 2 * char_height_) {
    ycounter_ = 0;
    if (!line_was_blank_) {
      vmb_ = vmc;
    }
    ++row_counter_;
    if (row_counter_ == text_lines_) {
      close_v();
    }
  }
  vmc_ = vmb_;
  if (vmc_wrap_inc_) {
    if ((vmc & 0x0F) == 0) {
      vmc_ += 0x10;
    }
    if ((vmc & 0xFF) == 0) {
      vmc_ += 0x100;
    }
    vmc_ &= 0xFFF;
  }
}

void Vic6560::count_vmc() {
  vmc_inc_ = vmc_left_ > 0;
  if (vmc_inc_) {
    vmc_ = (vmc_ + 1) & 0xFFF;
    --vmc_left_;
  }
}

void Vic6560::end_of_line() {
  line_was_blank_ = blank_this_line_;
  cyc_ = 0;
  if (area_ == kAreaDisplay) {
    ++ycounter_;
  }
  vmc_wrap_inc_ = vmc_inc_;
  vmc_inc_ = false;
  vmc_left_ = 0;
  fetch_state_ = kFetchIdle;
  blank_this_line_ = true;
  ++line_;
}

void Vic6560::end_of_frame() {
  row_counter_ = 0;
  line_ = 0;
  area_ = kAreaIdle;
  ycounter_ = 0;
  vmc_ = 0;
  vmb_ = 0;
  vmc_wrap_inc_ = false;
  frame_start_ = cycle_count_ + 1;
  draw_ ^= 1;
  prev_frame_lines_ = frame_lines_;
  // interlace (the 6560 only): $9000 bit 7 as a frame ends starts it, with a 263-line field then a 262-line one
  const bool lace = interlace_capable_ && (reg_[0] & 0x80) != 0;
  if (interlace_) {
    field_ ^= 1;
    if (!lace) {
      interlace_ = false;
      field_ = 0;
    }
  } else if (lace) {
    interlace_ = true;
    field_ = 0;
  }
  frame_lines_ = interlace_ ? (field_ != 0 ? lines_ + 1 : lines_ + 2) : lines_;
}

std::uint8_t Vic6560::fetch_byte(int addr) {
  const std::uint8_t* page = bus_.pages[static_cast<std::size_t>((addr >> 10) & 15)];
  const std::uint8_t high = bus_.colour != nullptr ? static_cast<std::uint8_t>(bus_.colour[addr & 0x3FF] & 0x0F) : 0;
  // nothing there: the bus keeps its last byte, but for what the colour RAM's nibble pulls (VICE's v-bus)
  vbus_ = page != nullptr ? page[addr & 0x3FF] : static_cast<std::uint8_t>(vbus_ & (0xF0 | vbus_high_));
  vbus_high_ = high;
  return vbus_;
}

void Vic6560::fetch() {
  switch (fetch_state_) {
    case kFetchStart:
      if (--start_delay_ == 0) {
        text_cols_ = pending_text_cols_;
        if (text_cols_ > 0) {
          blank_this_line_ = false;
          vmc_left_ = 2 * text_cols_;
          fetch_state_ = kFetchMatrix;
        } else {
          fetch_state_ = kFetchDone;
        }
      }
      break;
    case kFetchMatrix: {
      const int addr = (((reg_[5] & 0xF0) << 6) | ((reg_[2] & 0x80) << 2)) + (vmc_ >> 1);
      vbuf_ = fetch_byte(addr);
      cbuf_ = vbus_high_;
      fetch_state_ = kFetchChargen;
      break;
    }
    case kFetchChargen: {
      const int addr = ((reg_[5] & 0x0F) << 10) + vbuf_ * char_height_ + (ycounter_ & ((char_height_ >> 1) | 7));
      gload_[2] = fetch_byte(addr);
      cload_[2] = cbuf_;
      load_[2] = true;
      ++buf_offset_;
      fetch_state_ = buf_offset_ >= text_cols_ ? kFetchDone : kFetchMatrix;
      break;
    }
    default:
      break;
  }
}

// The four pixels of this cycle, seven cycles behind the fetch: the shifter loads two cycles after the character
// generator's byte. A write to $900E or $900F takes the colours from the second pixel (aux, background, border)
// and reverse from the fourth.
void Vic6560::output_pixels() {
  if (load_[0]) {
    gdata_ = gload_[0];
    cdata_ = cload_[0];
    shift_pos_ = 0;
  }
  load_[0] = load_[1];
  gload_[0] = gload_[1];
  cload_[0] = cload_[1];
  load_[1] = load_[2];
  gload_[1] = gload_[2];
  cload_[1] = cload_[2];
  load_[2] = false;

  int row = line_;
  int x = 4 * (cyc_ - kOutputDelay);
  std::vector<std::uint8_t>* bitmap = &buffer_[static_cast<std::size_t>(draw_)];
  if (cyc_ < kOutputDelay) {
    x += 4 * cycles_per_line_;
    if (row == 0) {
      bitmap = &buffer_[static_cast<std::size_t>(draw_ ^ 1)];
      row = prev_frame_lines_ - 1;
    } else {
      --row;
    }
  }

  std::uint8_t bg = out_bg_, border = out_border_, aux = out_aux_;
  bool reverse = out_reverse_;
  int pos = shift_pos_;
  const std::uint8_t gdata = gdata_, cdata = cdata_;
  const bool multicolour = (cdata & 0x08) != 0;
  const auto pixel = [&]() -> std::uint8_t {
    if (pos >= 8) {
      return border;
    }
    const int p = pos++;
    if (!multicolour) {
      return ((((gdata >> (7 - p)) & 1) != 0) != reverse) ? static_cast<std::uint8_t>(cdata & 0x07) : bg;
    }
    switch ((gdata >> (6 - (p & 6))) & 3) {
      case 0: return bg;
      case 1: return border;
      case 2: return static_cast<std::uint8_t>(cdata & 0x07);
      default: return aux;
    }
  };

  std::array<std::uint8_t, 4> colour{};
  if (pend_reg_ < 0) {
    colour[0] = pixel();
    colour[1] = pixel();
    colour[2] = pixel();
    colour[3] = pixel();
  } else {
    colour[0] = pixel();
    if (pend_reg_ == 0x0E) {
      aux = static_cast<std::uint8_t>(pend_data_ >> 4);
      pend_reg_ = -1;
    } else {
      bg = static_cast<std::uint8_t>(pend_data_ >> 4);
      border = static_cast<std::uint8_t>(pend_data_ & 0x07);
    }
    colour[1] = pixel();
    colour[2] = pixel();
    if (pend_reg_ >= 0) {
      reverse = (pend_data_ & 0x08) == 0;
      pend_reg_ = -1;
    }
    colour[3] = pixel();
    out_bg_ = bg;
    out_border_ = border;
    out_aux_ = aux;
    out_reverse_ = reverse;
  }
  shift_pos_ = pos;

  if (row >= 0 && row < kRowsAllocated && x >= 0 && x + 3 < frame_width()) {
    std::uint8_t* dest = bitmap->data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(frame_width()) +
                         static_cast<std::size_t>(x);
    dest[0] = colour[0];
    dest[1] = colour[1];
    dest[2] = colour[2];
    dest[3] = colour[3];
  }
}

void Vic6560::trigger_light_pen() {
  lp_trigger_ = ~std::uint64_t{0};
  if (lp_triggered_) {
    return;
  }
  lp_triggered_ = true;
  int pos = 0;
  const int line = raster_line_at(cycle_count_ + 1, &pos);
  const int last = ntsc_ ? frame_lines_ : frame_lines_ - 1;
  if (line == last && pos > 1) {
    return;  // (not on the last line but for its first cycle)
  }
  lp_x_ = static_cast<std::uint8_t>(2 * ((cyc_ + 1) % cycles_per_line_) + lp_extra_);
  lp_y_ = static_cast<std::uint8_t>(line >> 1);
  lp_extra_ = 1;
}

void Vic6560::set_light_pen(bool active) {
  if (active && !lp_state_) {
    lp_trigger_ = cycle_count_ + 1;
    int pos = 0;
    const int line = raster_line_at(cycle_count_, &pos);
    const int last = ntsc_ ? frame_lines_ : frame_lines_ - 1;
    if (line == last && pos == last_line_cycles(line) - 2) {
      lp_extra_ = 0;  // (the "magic 6" of the PAL chip's dumps: VICE's and MAME's)
    }
  }
  lp_state_ = active;
}

// ---- sound ----

// The voices' counters count up to 127 and reload with the register's low seven bits plus one; each overflow
// clocks the voice's shift register, which takes in its top bit inverted while the voice is on (an 8-bit Johnson
// counter: a square wave of 16 overflows). The noise voice's shift register moves on the LFSR's rising bit 0.
void Vic6560::sound_tick() {
  static constexpr std::array<std::uint8_t, 4> kPrescale = {0x0F, 0x07, 0x03, 0x01};
  for (std::size_t ch = 0; ch < 4; ++ch) {
    if ((snd_div_ & kPrescale[ch]) != 0) {
      continue;
    }
    const std::uint8_t reg = reg_[0x0A + ch];
    const bool enabled = (reg & 0x80) != 0;
    if (snd_cnt_[ch] != 0x7F) {
      ++snd_cnt_[ch];
      continue;
    }
    snd_cnt_[ch] = static_cast<std::uint8_t>((reg + 1) & 0x7F);
    const auto shift_in = [&] {
      snd_sreg_[ch] = static_cast<std::uint8_t>((snd_sreg_[ch] << 1) | (((snd_sreg_[ch] & 0x80) == 0 && enabled) ? 1 : 0));
    };
    if (ch == 3) {
      const bool edge = (noise_lfsr_ & 1) != 0 && !noise_lfsr0_;
      if (edge) {
        shift_in();
      }
      const int fb = ((noise_lfsr_ >> 3) ^ (noise_lfsr_ >> 12) ^ (noise_lfsr_ >> 14) ^ (noise_lfsr_ >> 15)) & 1;
      noise_lfsr0_ = (noise_lfsr_ & 1) != 0;
      noise_lfsr_ = static_cast<std::uint16_t>((noise_lfsr_ << 1) | ((fb == 0 && enabled) ? 0 : 1));
    } else {
      shift_in();
    }
  }
  ++snd_div_;
  int bits = (snd_sreg_[0] & 1) + (snd_sreg_[1] & 1) + (snd_sreg_[2] & 1);
  if ((reg_[0x0D] & 0x80) != 0) {
    bits += snd_sreg_[3] & 1;
  }
  const int index = (bits * 7 + 1) * (reg_[0x0E] & 0x0F);
  if (index != dac_index_) {
    if (synth_ != nullptr) {
      const int delta = level_of(index) - level_of(dac_index_);
      synth_->add_delta(audio_clock_, delta, delta);
    }
    dac_index_ = index;
  }
  ++audio_clock_;
}

std::uint8_t Vic6560::voice_outputs() const {
  return static_cast<std::uint8_t>((snd_sreg_[0] & 1) | (snd_sreg_[1] & 1) << 1 | (snd_sreg_[2] & 1) << 2 |
                                   ((reg_[0x0D] & 0x80) != 0 ? (snd_sreg_[3] & 1) << 3 : 0));
}

// ---- the cycle ----

void Vic6560::tick() {
  if (area_ == kAreaIdle && reg_[1] == (line_ >> 1)) {
    open_v();
  }
  ++cyc_;
  if (cyc_ == cycles_per_line_) {
    end_of_line();
    if (line_ >= frame_lines_) {
      end_of_frame();
    }
  }
  if (area_ == kAreaDisplay || area_ == kAreaPending) {
    if (fetch_state_ == kFetchIdle && (reg_[0] & 0x7F) == cyc_) {
      open_h();
    }
    if (area_ == kAreaDisplay && cyc_ == 0) {
      handle_vmc();
    }
  }
  if (cyc_ == 1) {
    pending_text_cols_ = std::min(reg_[2] & 0x7F, ntsc_ ? 31 : 32);
  } else if (cyc_ == 2 && line_ == 0) {
    text_lines_ = (reg_[3] & 0x7E) >> 1;
  }
  // the light pen's latch is freed as a frame begins, and taken again at once if the line is still low
  if (line_ == 0 || line_ >= frame_lines_ - 1) {
    int lp_pos = 0;
    if (raster_line_at(cycle_count_ + 1, &lp_pos) == 0 && lp_pos == 1) {
      lp_triggered_ = false;
      if (lp_state_) {
        lp_trigger_ = cycle_count_ + 2;
      }
    }
  }
  if (lp_trigger_ == cycle_count_ + 1) {
    trigger_light_pen();
  }
  if (fetch_state_ != kFetchIdle && fetch_state_ != kFetchDone) {
    fetch();
  }
  count_vmc();
  output_pixels();
  if (line_ == 0 && cyc_ == kOutputDelay - 1) {
    frame_done_ = true;  // the last frame's last pixels are out
    last_frame_lines_ = prev_frame_lines_;
  }
  // the pots, every 512 cycles
  if ((cycle_count_ & 511) == 0) {
    pot_x_ = pot_in_x_;
    pot_y_ = pot_in_y_;
  }
  sound_tick();
  ++cycle_count_;
}

// ---- the registers ----

std::uint8_t Vic6560::peek(int reg) const {
  reg &= 0x0F;
  switch (reg) {
    case 3: return static_cast<std::uint8_t>(((raster_line_at(cycle_count_, nullptr) & 1) << 7) | (reg_[3] & 0x7F));
    case 4: return static_cast<std::uint8_t>(raster_line_at(cycle_count_, nullptr) >> 1);
    case 6: return lp_x_;
    case 7: return lp_y_;
    case 8: return pot_x_;
    case 9: return pot_y_;
    default: return reg_[static_cast<std::size_t>(reg)];
  }
}

std::uint8_t Vic6560::read(int reg) { return peek(reg); }

void Vic6560::write(int reg, std::uint8_t value) {
  reg &= 0x0F;
  reg_[static_cast<std::size_t>(reg)] = value;
  switch (reg) {
    case 3:
      char_height_ = (value & 1) != 0 ? 16 : 8;
      break;
    case 0x0E:
    case 0x0F:
      pend_reg_ = reg;
      pend_data_ = value;
      break;
    default:
      break;
  }
}

void Vic6560::sync_state(emu::StateArchive& ar) {
  ar.section("Vic6560", 1, [&] {
    ar.sync_vector("buffer0", buffer_[0]);
    ar.sync_vector("buffer1", buffer_[1]);
    ar.sync("draw", draw_);
    ar.sync("frame_done", frame_done_);
    ar.sync("last_frame_lines", last_frame_lines_);
    ar.sync("cycle_count", cycle_count_);
    ar.sync("frame_start", frame_start_);
    ar.sync("frame_lines", frame_lines_);
    ar.sync("prev_frame_lines", prev_frame_lines_);
    ar.sync_array("reg", std::span(reg_));
    ar.sync("line", line_);
    ar.sync("cyc", cyc_);
    ar.sync("area", area_);
    ar.sync("fetch_state", fetch_state_);
    ar.sync("start_delay", start_delay_);
    ar.sync("buf_offset", buf_offset_);
    ar.sync("text_cols", text_cols_);
    ar.sync("pending_text_cols", pending_text_cols_);
    ar.sync("text_lines", text_lines_);
    ar.sync("char_height", char_height_);
    ar.sync("ycounter", ycounter_);
    ar.sync("row_counter", row_counter_);
    ar.sync("vmc", vmc_);
    ar.sync("vmb", vmb_);
    ar.sync("vmc_left", vmc_left_);
    ar.sync("vmc_inc", vmc_inc_);
    ar.sync("vmc_wrap_inc", vmc_wrap_inc_);
    ar.sync("blank_this_line", blank_this_line_);
    ar.sync("line_was_blank", line_was_blank_);
    ar.sync("interlace", interlace_);
    ar.sync("field", field_);
    ar.sync("vbuf", vbuf_);
    ar.sync("cbuf", cbuf_);
    ar.sync_array("gload", std::span(gload_));
    ar.sync_array("cload", std::span(cload_));
    for (std::size_t i = 0; i < load_.size(); ++i) {
      bool b = load_[i];
      ar.sync(i == 0 ? "load0" : i == 1 ? "load1" : "load2", b);
      load_[i] = b;
    }
    ar.sync("gdata", gdata_);
    ar.sync("cdata", cdata_);
    ar.sync("shift_pos", shift_pos_);
    ar.sync("vbus", vbus_);
    ar.sync("vbus_high", vbus_high_);
    ar.sync("out_bg", out_bg_);
    ar.sync("out_border", out_border_);
    ar.sync("out_aux", out_aux_);
    ar.sync("out_reverse", out_reverse_);
    ar.sync("pend_reg", pend_reg_);
    ar.sync("pend_data", pend_data_);
    ar.sync("lp_state", lp_state_);
    ar.sync("lp_triggered", lp_triggered_);
    ar.sync("lp_trigger", lp_trigger_);
    ar.sync("lp_x", lp_x_);
    ar.sync("lp_y", lp_y_);
    ar.sync("lp_extra", lp_extra_);
    ar.sync("pot_in_x", pot_in_x_);
    ar.sync("pot_in_y", pot_in_y_);
    ar.sync("pot_x", pot_x_);
    ar.sync("pot_y", pot_y_);
    ar.sync("snd_div", snd_div_);
    ar.sync_array("snd_cnt", std::span(snd_cnt_));
    ar.sync_array("snd_sreg", std::span(snd_sreg_));
    ar.sync("noise_lfsr", noise_lfsr_);
    ar.sync("noise_lfsr0", noise_lfsr0_);
    ar.sync("dac_index", dac_index_);
    ar.sync("audio_clock", audio_clock_);
  });
}

} // namespace vitrine::devices
