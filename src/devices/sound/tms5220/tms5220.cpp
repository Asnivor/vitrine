// SPDX-License-Identifier: BSD-3-Clause
// Copyright-holders: Frank Palazzolo, Aaron Giles, Jonathan Gevaryahu, Raphael Nabet, Couriersud, Michael Zapf
// Derived from: MAME src/devices/sound/tms5220.cpp @ d0f1c15a0f6df2dd51a754cb46e6175b7079c8f2,
//   and the TMS5220's and TMS5200/CD2501E's tables in tms5110r.hxx @ 2d5bb2dc20176f765a5fb7f1e59ff4e27a41e34e
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The TMS5220 and TMS5200/CD2501E only (MAME's other variants left out), with MAME's defaults: the analog
// output, the fast start (TALK set with SPEN) and the patent's stepwise interpolation. The TMS5200/CD2501E
// differs from the TMS5220 only in its pitch and K tables; both use a 6-bit pitch, the same energy and chirp
// tables, the same interpolation (reload 0, no rate control) and the same 52xx host interface. MAME's comments
// on the chip's behaviour are kept where they explain a choice.

#include "devices/sound/tms5220/tms5220.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::devices {

namespace {

// The ROM tables (tms5110r.hxx: TI_028X_LATER_ENERGY, TI_5220_PITCH, TI_5110_5220_LPC for the TMS5220;
// TI_2501E_PITCH and TI_2801_2501E_LPC for the TMS5200/CD2501E; TI_LATER_CHIRP and TI_INTERP shared).
constexpr int kNumK = 10;
constexpr int kEnergyBits = 4;
constexpr int kPitchBits = 6;
constexpr std::array<int, kNumK> kKBits = {5, 5, 4, 4, 4, 4, 4, 3, 3, 3};

constexpr std::array<std::int16_t, 16> kEnergy = {0, 1, 2, 3, 4, 6, 8, 11, 16, 23, 33, 47, 63, 85, 114, 0};

constexpr std::array<std::int16_t, 64> kPitch5220 = {
    0,  15, 16, 17, 18, 19, 20, 21, 22, 23, 24,  25,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,
    36, 37, 38, 39, 40, 41, 42, 44, 46, 48, 50,  52,  53,  56,  58,  60,  62,  65,  68,  70,  72,  76,
    78, 80, 84, 86, 91, 94, 98, 101, 105, 109, 114, 118, 122, 127, 132, 137, 142, 148, 153, 159};

// TI_2501E_PITCH: the TMS5200/CD2501E pitch table.
constexpr std::array<std::int16_t, 64> kPitch5200 = {
    0,  14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,  28,  29,  30,  31,  32,  34,  36,
    38, 40, 41, 43, 45, 48, 49, 51, 54, 55, 57, 60, 62, 64, 68,  72,  74,  76,  81,  85,  87,  90,
    96, 99, 103, 107, 112, 117, 122, 127, 133, 139, 145, 151, 157, 164, 171, 178, 186, 194, 202, 211};

constexpr std::array<std::array<std::int16_t, 32>, kNumK> kK5220 = {{
    {-501, -498, -497, -495, -493, -491, -488, -482, -478, -474, -469, -464, -459, -452, -445, -437,
     -412, -380, -339, -288, -227, -158, -81,  -1,   80,   157,  226,  287,  337,  379,  411,  436},
    {-328, -303, -274, -244, -211, -175, -138, -99, -59, -18, 24,  64,  105, 143, 180, 215,
     248,  278,  306,  331,  354,  374,  392,  408, 422, 435, 445, 455, 463, 470, 476, 506},
    {-441, -387, -333, -279, -225, -171, -117, -63, -9, 45, 98, 152, 206, 260, 314, 368},
    {-328, -273, -217, -161, -106, -50, 5, 61, 116, 172, 228, 283, 339, 394, 450, 506},
    {-328, -282, -235, -189, -142, -96, -50, -3, 43, 90, 136, 182, 229, 275, 322, 368},
    {-256, -212, -168, -123, -79, -35, 10, 54, 98, 143, 187, 232, 276, 320, 365, 409},
    {-308, -260, -212, -164, -117, -69, -21, 27, 75, 122, 170, 218, 266, 314, 361, 409},
    {-256, -161, -66, 29, 124, 219, 314, 409},
    {-256, -176, -96, -15, 65, 146, 226, 307},
    {-205, -132, -59, 14, 87, 160, 234, 307},
}};

// TI_2801_2501E_LPC: the TMS5200/CD2501E reflection coefficients (K8-K10 have eight entries, K3-K7 sixteen).
constexpr std::array<std::array<std::int16_t, 32>, kNumK> kK5200 = {{
    {-501, -498, -495, -490, -485, -478, -469, -459, -446, -431, -412, -389, -362, -331, -295, -253,
     -207, -156, -102, -45,  13,   70,   126,  179,  228,  272,  311,  345,  374,  399,  420,  437},
    {-376, -357, -335, -312, -286, -258, -227, -195, -161, -124, -87, -49, -10, 29, 68, 106,
     143,  178,  212,  243,  272,  299,  324,  346,  366,  384,  400, 414, 427, 438, 448, 506},
    {-407, -381, -349, -311, -268, -218, -162, -102, -39, 25, 89, 149, 206, 257, 302, 341},
    {-290, -252, -209, -163, -114, -62, -9, 44, 97, 147, 194, 238, 278, 313, 344, 371},
    {-318, -283, -245, -202, -156, -107, -56, -3, 49, 101, 150, 196, 239, 278, 313, 344},
    {-193, -152, -109, -65, -20, 26, 71, 115, 158, 198, 235, 270, 301, 330, 355, 377},
    {-254, -218, -180, -140, -97, -53, -8, 36, 81, 124, 165, 204, 240, 274, 304, 332},
    {-205, -112, -10, 92, 187, 269, 336, 387},
    {-249, -183, -110, -32, 48, 126, 198, 261},
    {-190, -133, -73, -10, 53, 115, 173, 227},
}};

constexpr std::array<std::uint8_t, 52> kChirp = {
    0x00, 0x03, 0x0f, 0x28, 0x4c, 0x6c, 0x71, 0x50, 0x25, 0x26, 0x4c, 0x44, 0x1a, 0x32, 0x3b, 0x13, 0x37, 0x1a,
    0x25, 0x1f, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// interpolation shift per interpolation period (IP counts 1..7 then 0: divide by 8,8,8,4,4,2,2,1)
constexpr std::array<int, 8> kInterpShift = {0, 3, 3, 3, 2, 2, 1, 1};

// The TMS5220 reloads its interpolation counter with 0 (the 5220C's rate control is not this chip's).
constexpr std::uint8_t kReload = 0;

const std::array<std::int16_t, 64>& pitch_table(Tms5220::Variant variant) {
  return variant == Tms5220::Variant::kTms5200 ? kPitch5200 : kPitch5220;
}

const std::array<std::array<std::int16_t, 32>, kNumK>& k_table(Tms5220::Variant variant) {
  return variant == Tms5220::Variant::kTms5200 ? kK5200 : kK5220;
}

} // namespace

Tms5220::Tms5220(std::vector<std::uint8_t> vsm_rom, Variant variant)
    : vsm_(std::move(vsm_rom)), variant_(variant) {
  reset();
}

Tms5220::DecodedFrame Tms5220::decoded_frame() const {
  DecodedFrame frame;
  frame.energy = kEnergy[new_energy_];
  frame.pitch = pitch_table(variant_)[new_pitch_];
  const auto& table = k_table(variant_);
  for (std::size_t i = 0; i < frame.k.size(); ++i) {
    frame.k[i] = table[i][new_k_[i]];
  }
  return frame;
}

void Tms5220::reset() {
  vsm_.reset();
  fifo_.fill(0);
  fifo_head_ = fifo_tail_ = fifo_count_ = fifo_bits_taken_ = 0;
  // The interrupt isn't cleared at start-up: it is raised as soon as BE or BL is seen to go active.
  spen_ = ddis_ = talk_ = talkd_ = previous_talk_status_ = irq_pin_ = false;
  buffer_empty_ = buffer_low_ = true;
  command_register_ = kNoCommand;
  data_latched_ = false;
  rdb_flag_ = false;
  new_energy_ = 0;
  current_energy_ = 0;
  previous_energy_ = 0;
  new_pitch_ = 0;
  current_pitch_ = 0;
  zpar_ = uv_zpar_ = false;
  new_k_.fill(0);
  current_k_.fill(0);
  inhibit_ = true;
  subcycle_ = pc_ = 0;
  pitch_count_ = 0;
  subc_reload_ = 1;
  olde_ = oldp_ = true;
  ip_ = kReload;
  rng_ = 0x1FFF;
  u_.fill(0);
  x_.fill(0);
  pitch_zero_ = false;
  excitation_ = 0;
  perform_dummy_read();
}

// --- The speech ROM -------------------------------------------------------------------------------------------

void Tms5220::vsm_write(bool rc, bool m0, bool m1, std::uint8_t addr) {
  vsm_.m0(m0);
  vsm_.m1(m1);
  vsm_.add(addr);
  vsm_.clk(rc);
}

void Tms5220::vsm_write_addr(std::uint8_t addr) {
  vsm_write(true, false, true, addr);
  vsm_write(false, false, true, addr);
  vsm_write(true, false, false, addr);
  vsm_write(false, false, false, addr);
}

bool Tms5220::vsm_read() {
  vsm_write(true, true, false, 0);
  vsm_write(false, true, false, 0);
  vsm_write(true, false, false, 0);
  vsm_write(false, false, false, 0);
  return vsm_.data_line();
}

void Tms5220::vsm_read_and_branch() {
  vsm_write(false, true, true, 0);
  vsm_write(true, true, true, 0);
  vsm_write(false, true, true, 0);
  vsm_write(false, false, false, 0);
  vsm_write(true, false, false, 0);
  vsm_write(false, false, false, 0);
}

void Tms5220::perform_dummy_read() {
  schedule_dummy_read_ = false;
  vsm_write_addr(0);
  (void)vsm_read();
}

// --- The host interface -----------------------------------------------------------------------------------------

void Tms5220::clear_new_frame() {
  // 'silence/zpar' frames: zero energy and pitch, and the idle state observed on the chip
  zpar_ = true;
  uv_zpar_ = true;
  olde_ = true;
  oldp_ = true;
  new_energy_ = 0;
  new_pitch_ = 0;
  for (int i = 0; i < 4; ++i) {
    new_k_[static_cast<std::size_t>(i)] = 0;
  }
  for (int i = 4; i < 7; ++i) {
    new_k_[static_cast<std::size_t>(i)] = 0xF;
  }
  for (int i = 7; i < kNumK; ++i) {
    new_k_[static_cast<std::size_t>(i)] = 0x7;
  }
}

void Tms5220::data_write(std::uint8_t data) {
  const bool old_buffer_low = buffer_low_;
  if (ddis_) {
    // Speak External: into the FIFO
    if (fifo_count_ < kFifoSize) {
      fifo_[fifo_tail_] = data;
      fifo_tail_ = static_cast<std::uint8_t>((fifo_tail_ + 1) % kFifoSize);
      ++fifo_count_;
      update_fifo_status_and_ints();
      // BL going inactive with SPEN clear starts the talking (circuit 251, sheet 12: an edge)
      if (!spen_ && old_buffer_low && !buffer_low_) {
        clear_new_frame();
        spen_ = true;
        talk_ = true;  // MAME's fast start
      }
    }
    data_latched_ = false;
  } else {
    // commands are parsed at once (needed for Read Byte)
    process_command(data);
  }
  if (!data_latched_) {
    io_ready_ = true;
  }
}

void Tms5220::update_fifo_status_and_ints() {
  // BL: neither byte 9 nor 8 of the FIFO in use, so 8 bytes or fewer
  if (fifo_count_ <= 8) {
    if (!buffer_low_) {
      buffer_low_ = true;
      set_interrupt_state(true);
    }
  } else {
    buffer_low_ = false;
  }
  // BE: the FIFO empty
  if (fifo_count_ == 0) {
    if (!buffer_empty_) {
      buffer_empty_ = true;
      set_interrupt_state(true);
    }
    if (ddis_) {
      talk_ = spen_ = false;  // BE clears TALK via TCON, then SPEN, but only while DDIS (patent p16, gate 232b)
    }
  } else {
    buffer_empty_ = false;
  }
  // talk status falling: an interrupt, and DDIS cleared
  if (previous_talk_status_ && !talk_status()) {
    set_interrupt_state(true);
    ddis_ = false;
    previous_talk_status_ = false;
    // a command held in the command register while the chip spoke now runs
    if (command_register_ != kNoCommand) {
      process_command(command_register_);
      if (data_latched_) {
        io_timer_ = 16;  // a byte write still pending: resume it
      } else {
        io_ready_ = true;
      }
    }
  }
  previous_talk_status_ = talk_status();
  // the status follows while /RS is held low
  if (rs_ws_ == 0x01 && !rdb_flag_) {
    read_latch_ = status_read(false);
  }
}

int Tms5220::read_bits(int count) {
  int val = 0;
  if (ddis_) {
    while (count-- > 0) {
      val = (val << 1) | ((fifo_[fifo_head_] >> fifo_bits_taken_) & 1);
      ++fifo_bits_taken_;
      if (fifo_bits_taken_ >= 8) {
        --fifo_count_;
        fifo_[fifo_head_] = 0;
        fifo_head_ = static_cast<std::uint8_t>((fifo_head_ + 1) % kFifoSize);
        fifo_bits_taken_ = 0;
        update_fifo_status_and_ints();
      }
    }
  } else {
    while (count-- > 0) {
      val = (val << 1) | (vsm_read() ? 1 : 0);
    }
  }
  return val;
}

std::uint8_t Tms5220::status_read(bool clear_int) {
  if (rdb_flag_) {
    // after Read Byte, the data register
    rdb_flag_ = false;
    return read_byte_register_;
  }
  if (clear_int) {
    set_interrupt_state(false);
  }
  return static_cast<std::uint8_t>((talk_status() ? 0x80 : 0) | (buffer_low_ ? 0x40 : 0) | (buffer_empty_ ? 0x20 : 0));
}

bool Tms5220::ready_read() const {
  if (!true_timing_) {
    return (fifo_count_ < kFifoSize || !ddis_) && io_ready_;
  }
  return io_ready_;
}

void Tms5220::set_interrupt_state(bool state) { irq_pin_ = state; }

void Tms5220::io_ready_fired() {
  switch (rs_ws_) {
  case 0x02:  // a write
    if (fifo_count_ >= kFifoSize && ddis_) {
      io_timer_ = 16;  // the FIFO is full: try again
      return;
    }
    if (command_register_ == kNoCommand) {
      data_latched_ = false;
      data_write(write_latch_);
    }
    // (otherwise the command register is still busy: /READY stays low and the byte stays latched)
    return;
  case 0x01:  // a read
    read_latch_ = status_read(true);
    io_ready_ = true;
    return;
  default:  // high impedance, or both (illegal on the 5220)
    io_ready_ = true;
    return;
  }
}

void Tms5220::set_lines(std::uint8_t rs_ws) {
  true_timing_ = true;
  const auto new_val = static_cast<std::uint8_t>(rs_ws & 0x03);
  if (new_val == rs_ws_) {
    return;
  }
  const auto falling = static_cast<std::uint8_t>((rs_ws_ ^ new_val) & ~new_val);
  rs_ws_ = new_val;
  switch (new_val) {
  case 0:  // both low: illegal on the 5220 (the 5220C resets)
    return;
  case 3:  // high impedance
    read_latch_ = 0xFF;
    return;
  case 2:  // /WS low
    if ((falling & 0x01) == 0) {
      return;
    }
    // /READY falls at once and rises when the byte is taken, about 16 clocks later (MAME: the time differs by
    // command, which isn't modelled)
    io_ready_ = false;
    io_timer_ = 16;
    return;
  case 1:  // /RS low
    if ((falling & 0x02) == 0) {
      return;
    }
    io_ready_ = false;
    io_timer_ = 16;
    return;
  default:
    return;
  }
}

void Tms5220::data_w(std::uint8_t data) {
  write_latch_ = data;
  data_latched_ = true;
  if (!true_timing_) {
    data_write(write_latch_);
  }
}

std::uint8_t Tms5220::status_r() const {
  if (rs_ws_ == 0x01) {
    return read_latch_;
  }
  return 0xFF;
}

// --- Commands and frames ----------------------------------------------------------------------------------------

void Tms5220::process_command(std::uint8_t cmd) {
  command_register_ = cmd;
  switch (cmd & 0x70) {
  case 0x10:  // Read Byte: only with talk status clear
    if (!talk_status()) {
      if (schedule_dummy_read_) {
        perform_dummy_read();
      }
      read_byte_register_ = static_cast<std::uint8_t>(read_bits(8));
      rdb_flag_ = true;
      command_register_ = kNoCommand;
    }
    break;
  case 0x00:
  case 0x20:  // a no-op on the 5220 (Set Rate on the 5220C)
    command_register_ = kNoCommand;
    break;
  case 0x30:  // Read and Branch
    if (!talk_status()) {
      rdb_flag_ = false;
      if (schedule_dummy_read_) {
        perform_dummy_read();
      }
      vsm_read_and_branch();
      command_register_ = kNoCommand;
    }
    break;
  case 0x40:  // Load Address: held (not dropped) while the chip talks, and run when it stops
    if (!talk_status()) {
      vsm_write_addr(static_cast<std::uint8_t>(cmd & 0x0F));
      schedule_dummy_read_ = true;
      command_register_ = kNoCommand;
    }
    break;
  case 0x50:  // Speak, from the speech ROM
    if (schedule_dummy_read_) {
      perform_dummy_read();
    }
    spen_ = true;
    talk_ = true;  // MAME's fast start
    ddis_ = false;
    clear_new_frame();
    command_register_ = kNoCommand;
    break;
  case 0x60:  // Speak External: SPKEXT clears the FIFO; SPEN follows when the FIFO passes half full
    fifo_.fill(0);
    fifo_head_ = fifo_tail_ = fifo_count_ = fifo_bits_taken_ = 0;
    ddis_ = true;
    clear_new_frame();
    rdb_flag_ = false;
    command_register_ = kNoCommand;
    break;
  case 0x70:  // Reset
    if (schedule_dummy_read_) {
      perform_dummy_read();
    }
    reset();
    command_register_ = kNoCommand;
    break;
  default:
    break;
  }
  update_fifo_status_and_ints();
}

void Tms5220::parse_frame() {
  // parsing a frame means talking: zpar cleared, and uv_zpar (reset by RESETL4 before)
  uv_zpar_ = zpar_ = false;
  // Bits read past the end of the FIFO read as zeros; BE going active then halts speech as a stop frame
  // would (the same circuit, patent 4335277 sheet 16, gates 232a and 232b).
  ip_ = kReload;
  update_fifo_status_and_ints();
  if (ddis_ && buffer_empty_) {
    return;
  }
  new_energy_ = static_cast<std::uint8_t>(read_bits(kEnergyBits));
  update_fifo_status_and_ints();
  if (ddis_ && buffer_empty_) {
    return;
  }
  if (new_energy_ == 0 || new_energy_ == 15) {
    return;  // silence or stop: nothing more in the frame
  }
  const int repeat = read_bits(1);
  new_pitch_ = static_cast<std::uint8_t>(read_bits(kPitchBits));
  uv_zpar_ = new_frame_unvoiced_flag();  // unvoiced: k5-k10 zeroed
  update_fifo_status_and_ints();
  if (ddis_ && buffer_empty_) {
    return;
  }
  if (repeat != 0) {
    return;  // the old coefficients again
  }
  for (int i = 0; i < 4; ++i) {
    new_k_[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(read_bits(kKBits[static_cast<std::size_t>(i)]));
    update_fifo_status_and_ints();
    if (ddis_ && buffer_empty_) {
      return;
    }
  }
  if (new_pitch_ == 0) {
    return;  // unvoiced: only four
  }
  for (int i = 4; i < kNumK; ++i) {
    new_k_[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(read_bits(kKBits[static_cast<std::size_t>(i)]));
    update_fifo_status_and_ints();
    if (ddis_ && buffer_empty_) {
      return;
    }
  }
}

// --- Synthesis ------------------------------------------------------------------------------------------------

std::int16_t Tms5220::clip_analog(std::int16_t clip) {
  // The patent's clipping: the top 10 of the 14 bits are the digital output; the analog pin takes 8 of them,
  // forced to the extreme when the top three bits differ.
  int c = clip;
  c = std::clamp(c, -2048, 2047);
  c &= ~0xF;
  return static_cast<std::int16_t>((c << 4) | ((c & 0x7F0) >> 3) | ((c & 0x400) >> 10));
}

std::int32_t Tms5220::matrix_multiply(std::int32_t a, std::int32_t b) {
  while (a > 511) {
    a -= 1024;
  }
  while (a < -512) {
    a += 1024;
  }
  while (b > 16383) {
    b -= 32768;
  }
  while (b < -16384) {
    b += 32768;
  }
  return (a * b) >> 9;  // (the chip truncates the lowest bit; MAME doesn't, as it glitches otherwise)
}

std::int32_t Tms5220::lattice_filter() {
  // US patent 4,209,804 table I, in the chip's order. Yn(i) is u_[n-1], Kn current_k_[n-1], bn x_[n-1].
  auto k = [this](int i) { return static_cast<std::int32_t>(current_k_[static_cast<std::size_t>(i)]); };
  u_[10] = matrix_multiply(previous_energy_, excitation_ * 64);
  for (int i = 9; i >= 0; --i) {
    u_[static_cast<std::size_t>(i)] = u_[static_cast<std::size_t>(i + 1)] - matrix_multiply(k(i), x_[static_cast<std::size_t>(i)]);
  }
  for (int i = 9; i >= 1; --i) {
    x_[static_cast<std::size_t>(i)] = x_[static_cast<std::size_t>(i - 1)] + matrix_multiply(k(i - 1), u_[static_cast<std::size_t>(i - 1)]);
  }
  x_[0] = u_[0];
  previous_energy_ = static_cast<std::uint16_t>(current_energy_);
  return u_[0];
}

std::int16_t Tms5220::sample() {
  std::int16_t out = -1;  // the chip outputs -1 while idle (datasheet p10, table 4)
  if (talkd_) {
    if (ip_ == 0 && pc_ == 12 && subcycle_ == 1) {
      // a new frame applies at IP=0, PC=12, sub=1 (loaded during the IP=0 period)
      ip_ = kReload;
      parse_frame();
      if (new_frame_stop_flag()) {
        talk_ = spen_ = false;  // TALKD stays while the energy ramps to 0
        update_fifo_status_and_ints();
      }
      // interpolation inhibited: voiced to unvoiced, unvoiced to voiced, silence to sound, unvoiced to silence
      inhibit_ = (!oldp_ && new_frame_unvoiced_flag()) || (oldp_ && !new_frame_unvoiced_flag()) ||
                 (olde_ && !new_frame_silence_flag()) || (oldp_ && new_frame_silence_flag());
    } else {
      // interpolate: each parameter is updated on its PC's B cycle (subcycle 2)
      const int keep = (inhibit_ && ip_ != 0) ? 0 : 1;
      if (subcycle_ == 2) {
        const int shift = kInterpShift[ip_];
        if (pc_ == 0) {
          if (ip_ == 0) {
            pitch_zero_ = false;
          }
          current_energy_ = static_cast<std::int16_t>(
              (current_energy_ + (((kEnergy[new_energy_] - current_energy_) * keep) >> shift)) * (zpar_ ? 0 : 1));
        } else if (pc_ == 1) {
          current_pitch_ = static_cast<std::int16_t>(
              (current_pitch_ + (((pitch_table(variant_)[new_pitch_] - current_pitch_) * keep) >> shift)) *
              (zpar_ ? 0 : 1));
        } else if (pc_ >= 2 && pc_ <= 11) {
          const auto i = static_cast<std::size_t>(pc_ - 2);
          const bool zero = i < 4 ? zpar_ : uv_zpar_;
          const auto& table = k_table(variant_);
          current_k_[i] = static_cast<std::int16_t>(
              (current_k_[i] + (((table[i][new_k_[i]] - current_k_[i]) * keep) >> shift)) * (zero ? 0 : 1));
        }
      }
    }
    // the excitation
    if (oldp_) {
      // unvoiced: + or - half the chirp table's peak
      excitation_ = (rng_ & 1) != 0 ? static_cast<std::int16_t>(~0x3F) : static_cast<std::int16_t>(0x40);
    } else {
      // voiced: the chirp, held at its last entry (51) past the end
      excitation_ = static_cast<std::int16_t>(static_cast<std::int8_t>(kChirp[std::min<std::size_t>(pitch_count_, 51)]));
    }
    // the LFSR steps 20 times a sample (once a T cycle)
    for (int i = 0; i < 20; ++i) {
      const int bit = ((rng_ >> 12) & 1) ^ ((rng_ >> 3) & 1) ^ ((rng_ >> 2) & 1) ^ (rng_ & 1);
      rng_ = static_cast<std::uint16_t>((rng_ << 1) | bit);
    }
    std::int32_t s = lattice_filter();
    // 14 bits (the k1 stage's addition can overflow)
    while (s > 16383) {
      s -= 32768;
    }
    while (s < -16384) {
      s += 32768;
    }
    out = clip_analog(static_cast<std::int16_t>(s));
    ++subcycle_;
    if (subcycle_ == 2 && pc_ == 12) {  // RESETF3
      // circuit 412: the pitch counter held at 0 for about two samples if INHIBIT was set at the frame change
      if (ip_ == 7 && inhibit_) {
        pitch_zero_ = true;
      }
      if (ip_ == 7) {  // RESETL4
        olde_ = new_frame_silence_flag();
        oldp_ = new_frame_unvoiced_flag();
        talkd_ = talk_;
        update_fifo_status_and_ints();
        if (!talk_ && spen_) {
          talk_ = true;
        }
      }
      subcycle_ = subc_reload_;
      pc_ = 0;
      ip_ = static_cast<std::uint8_t>((ip_ + 1) & 7);
    } else if (subcycle_ == 3) {
      subcycle_ = subc_reload_;
      ++pc_;
    }
    ++pitch_count_;
    if (pitch_count_ >= current_pitch_ || pitch_zero_) {
      pitch_count_ = 0;
    }
    pitch_count_ &= 0x1FF;
  } else {
    ++subcycle_;
    if (subcycle_ == 2 && pc_ == 12) {
      if (ip_ == 7) {
        talkd_ = talk_;
        update_fifo_status_and_ints();
        if (!talk_ && spen_) {
          talk_ = true;
        }
      }
      subcycle_ = subc_reload_;
      pc_ = 0;
      ip_ = static_cast<std::uint8_t>((ip_ + 1) & 7);
    } else if (subcycle_ == 3) {
      subcycle_ = subc_reload_;
      ++pc_;
    }
  }
  return out;
}

void Tms5220::sync_state(emu::StateArchive& ar) {
  vsm_.sync_state(ar);
  ar.sync("schedule_dummy_read", schedule_dummy_read_);
  ar.sync("read_byte_register", read_byte_register_);
  ar.sync("rdb_flag", rdb_flag_);
  ar.sync_array("fifo", std::span(fifo_));
  ar.sync("fifo_head", fifo_head_);
  ar.sync("fifo_tail", fifo_tail_);
  ar.sync("fifo_count", fifo_count_);
  ar.sync("fifo_bits_taken", fifo_bits_taken_);
  ar.sync("previous_talk_status", previous_talk_status_);
  ar.sync("spen", spen_);
  ar.sync("ddis", ddis_);
  ar.sync("talk", talk_);
  ar.sync("talkd", talkd_);
  ar.sync("buffer_low", buffer_low_);
  ar.sync("buffer_empty", buffer_empty_);
  ar.sync("irq_pin", irq_pin_);
  ar.sync("command_register", command_register_);
  ar.sync("data_latched", data_latched_);
  ar.sync("olde", olde_);
  ar.sync("oldp", oldp_);
  ar.sync("new_energy", new_energy_);
  ar.sync("new_pitch", new_pitch_);
  ar.sync_array("new_k", std::span(new_k_));
  ar.sync_array("current_k", std::span(current_k_));
  ar.sync_array("x", std::span(x_));
  ar.sync_array("u", std::span(u_));
  ar.sync("current_energy", current_energy_);
  ar.sync("current_pitch", current_pitch_);
  ar.sync("previous_energy", previous_energy_);
  ar.sync("subcycle", subcycle_);
  ar.sync("subc_reload", subc_reload_);
  ar.sync("pc", pc_);
  ar.sync("ip", ip_);
  ar.sync("inhibit", inhibit_);
  ar.sync("uv_zpar", uv_zpar_);
  ar.sync("zpar", zpar_);
  ar.sync("pitch_zero", pitch_zero_);
  ar.sync("pitch_count", pitch_count_);
  ar.sync("rng", rng_);
  ar.sync("excitation", excitation_);
  ar.sync("io_ready", io_ready_);
  ar.sync("true_timing", true_timing_);
  ar.sync("rs_ws", rs_ws_);
  ar.sync("read_latch", read_latch_);
  ar.sync("write_latch", write_latch_);
  ar.sync("io_timer", io_timer_);
}

} // namespace vitrine::devices
