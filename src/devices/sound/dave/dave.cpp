// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder (MAME)
// Derived from: MAME src/mame/enterprise/dave.cpp (Curt Coder), BSD-3-Clause: the interrupt controller, the
// paging and the ports
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/dave/dave.h"

#include <algorithm>

namespace vitrine::devices {

namespace {
constexpr std::int64_t k1HzToggle = Dave::kCpuHz / 2;  // the 1 Hz divider flips twice a second
constexpr int kCyclesPerSoundTick = 16;                 // the tone counters' 250 kHz (8 MHz / 32)
constexpr int kOutputScale = 96;                        // a 6-bit volume step to the synth's units
} // namespace

void Dave::configure(int ram_bytes) {
  ram_bytes_ = std::clamp(ram_bytes, 64 * 1024, 4 * 1024 * 1024);
  ram_.assign(4 * 1024 * 1024, 0xFF);
  present_.fill(false);
  // RAM occupies the top pages of the 4 MB space, so the video pages (FC-FF) are always there
  for (int i = 0; i < ram_bytes_ / kPageSize; ++i) {
    present_[static_cast<std::size_t>(kPages - 1 - i)] = true;
  }
  reset();
}

void Dave::reset() {
  page_.fill(0);
  irq_status_ = irq_enable_ = 0;
  one_hz_count_ = sel_count_ = 0;
  sound_sub_ = 0;
  keys_.fill(0xFF);
  b5_ = b7_ = bf_ = 0;
  joy_ = 0;
  tape_ear_ = false;
  regs_.fill(0);
  tone_count_.fill(0);
  tone_level_.fill(0);
  noise_count_ = 0;
  noise_lfsr_ = 1;
  noise_level_ = 0;
}

std::uint8_t Dave::read_physical(std::uint32_t address) const {
  address &= 0x3FFFFF;
  return present(static_cast<int>(address >> 14)) ? ram_[address] : 0xFF;
}

void Dave::write_physical(std::uint32_t address, std::uint8_t value) {
  address &= 0x3FFFFF;
  if (present(static_cast<int>(address >> 14))) {
    ram_[address] = value;
  }
}

std::uint8_t Dave::read(std::uint16_t address) const {
  return read_physical((static_cast<std::uint32_t>(page_[address >> 14]) << 14) | (address & (kPageSize - 1)));
}

void Dave::write(std::uint16_t address, std::uint8_t value) {
  write_physical((static_cast<std::uint32_t>(page_[address >> 14]) << 14) | (address & (kPageSize - 1)), value);
}

std::uint8_t* Dave::video_ram() {
  return present(0xFC) ? ram_.data() + (0xFCu << 14) : nullptr;
}

const std::uint8_t* Dave::video_ram() const { return const_cast<Dave*>(this)->video_ram(); }

int Dave::wait_states(std::uint16_t address) const {
  // BF bits 2-3: 00 a wait on every memory access, 01 on opcode fetches only, 1x none; the video pages are
  // Nick's and always cost a slot (the core times those)
  return page_[address >> 14] >= 0xFC ? 2 : 0;
}

void Dave::set_int1(bool level) {
  if (level && (irq_status_ & kInt1Level) == 0) {
    irq_status_ |= kInt1Latch;
  }
  irq_status_ = static_cast<std::uint8_t>(level ? irq_status_ | kInt1Level : irq_status_ & ~kInt1Level);
}

void Dave::set_int2(bool level) {
  if (level && (irq_status_ & kInt2Level) == 0) {
    irq_status_ |= kInt2Latch;
  }
  irq_status_ = static_cast<std::uint8_t>(level ? irq_status_ | kInt2Level : irq_status_ & ~kInt2Level);
}

void Dave::selectable_edge() {
  irq_status_ ^= kSelLevel;
  if ((irq_status_ & kSelLevel) != 0) {
    irq_status_ |= kSelLatch;
  }
}

int Dave::tone_period(int channel) const {
  return (regs_[static_cast<std::size_t>(channel * 2)] | ((regs_[static_cast<std::size_t>(channel * 2 + 1)] & 0x0F) << 8)) + 1;
}

void Dave::tick(int tstates, std::uint32_t now) {
  if (tstates <= 0) {
    return;
  }
  // the 1 Hz divider
  one_hz_count_ += tstates;
  while (one_hz_count_ >= k1HzToggle) {
    one_hz_count_ -= k1HzToggle;
    irq_status_ ^= k1HzLevel;
    if ((irq_status_ & k1HzLevel) != 0) {
      irq_status_ |= k1HzLatch;
    }
  }
  // the selectable source: 1 kHz or 50 Hz (a tone channel's edges are counted in sound_tick)
  const int sel = (regs_[7] >> 5) & 3;
  if (sel < 2) {
    const std::int64_t toggle = sel == 0 ? kCpuHz / 2000 : kCpuHz / 100;
    sel_count_ += tstates;
    while (sel_count_ >= toggle) {
      sel_count_ -= toggle;
      selectable_edge();
    }
  }
  // the sound's 250 kHz
  sound_sub_ += tstates;
  const auto start = static_cast<std::int64_t>(now) - tstates;
  int done = 0;
  while (sound_sub_ >= kCyclesPerSoundTick) {
    sound_sub_ -= kCyclesPerSoundTick;
    done += kCyclesPerSoundTick;
    const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(0, start + std::min(done, tstates)));
    sound_tick(at);
  }
}

void Dave::sound_tick(std::uint32_t at) {
  bool tone_edge[3] = {false, false, false};
  for (int ch = 0; ch < 3; ++ch) {
    auto& count = tone_count_[static_cast<std::size_t>(ch)];
    if ((regs_[7] & (1 << ch)) != 0) {  // held in sync: low and stopped
      tone_level_[static_cast<std::size_t>(ch)] = 0;
      count = 0;
      continue;
    }
    if (++count >= tone_period(ch)) {
      count = 0;
      tone_level_[static_cast<std::size_t>(ch)] ^= 1;
      tone_edge[ch] = true;
      const int sel = (regs_[7] >> 5) & 3;
      if (sel == ch + 2) {
        selectable_edge();  // a tone channel clocks the selectable interrupt, on every edge
      }
    }
  }
  // the noise: a 17-bit polynomial counter clocked at 31.25 kHz or by a tone channel
  const int src = regs_[6] & 3;
  bool clock = false;
  if (src == 0) {
    clock = ++noise_count_ >= 8;
    if (clock) {
      noise_count_ = 0;
    }
  } else {
    clock = tone_edge[src - 1];
  }
  if (clock) {
    const auto feedback = ((noise_lfsr_ >> 0) ^ (noise_lfsr_ >> 3)) & 1;  // x^17 + x^14 + 1
    noise_lfsr_ = (noise_lfsr_ >> 1) | (feedback << 16);
    noise_level_ = static_cast<int>(noise_lfsr_ & 1);
  }
  output(at);
}

void Dave::output(std::uint32_t at) {
  int side[2] = {0, 0};
  for (int s = 0; s < 2; ++s) {
    const int base = s == 0 ? 8 : 12;
    const bool da = (regs_[7] & (s == 0 ? 0x08 : 0x10)) != 0;
    if (da) {
      side[s] = regs_[static_cast<std::size_t>(base)] & 0x3F;  // the D/A: the register's value, nothing else
      continue;
    }
    for (int ch = 0; ch < 3; ++ch) {
      if (tone_level_[static_cast<std::size_t>(ch)] != 0) {
        side[s] += regs_[static_cast<std::size_t>(base + ch)] & 0x3F;
      }
    }
    if (noise_level_ != 0) {
      side[s] += regs_[static_cast<std::size_t>(base + 3)] & 0x3F;
    }
  }
  const int l = side[0] * kOutputScale, r = side[1] * kOutputScale;
  if ((l != out_[0] || r != out_[1]) && synth_ != nullptr) {
    synth_->add_delta(at, l - out_[0], r - out_[1]);
  }
  out_[0] = l;
  out_[1] = r;
}

void Dave::set_key(int row, int column, bool down) {
  if (row < 0 || row >= 10 || column < 0 || column >= 8) {
    return;
  }
  auto& bits = keys_[static_cast<std::size_t>(row)];
  const auto mask = static_cast<std::uint8_t>(1u << column);
  bits = static_cast<std::uint8_t>(down ? bits & ~mask : bits | mask);
}

void Dave::set_joystick(int port, int bit, bool down) {
  if (port != 0 || bit < 0 || bit > 2) {
    return;
  }
  const auto mask = static_cast<std::uint8_t>(1u << bit);
  joy_ = static_cast<std::uint8_t>(down ? joy_ | mask : joy_ & ~mask);
}

std::uint8_t Dave::read_port(std::uint8_t port) {
  switch (port) {
  case 0xB0:
  case 0xB1:
  case 0xB2:
  case 0xB3:
    return page_[port & 3];
  case 0xB4:
    return irq_status_;
  case 0xB5: {
    const auto row = static_cast<std::size_t>(b5_ & 0x0F);
    return row < keys_.size() ? keys_[row] : 0xFF;
  }
  case 0xB6: {
    // the external joystick's three lines (active low), the tape input on bits 6 and 7
    auto v = static_cast<std::uint8_t>(~joy_ & 0x07);
    if (tape_ear_) {
      v |= 0xC0;
    }
    return v;
  }
  default:
    return 0xFF;  // A0-AF and B8-BF read back nothing
  }
}

void Dave::write_port(std::uint8_t port, std::uint8_t value) {
  if (port >= 0xA0 && port <= 0xAF) {
    regs_[port & 0x0F] = value;
    if (port == 0xA7) {
      // a change of interrupt source restarts its count
      sel_count_ = 0;
    }
    return;
  }
  switch (port) {
  case 0xB0:
  case 0xB1:
  case 0xB2:
  case 0xB3:
    page_[port & 3] = value;
    break;
  case 0xB4:
    irq_enable_ = value;
    irq_status_ &= static_cast<std::uint8_t>(~(value & kLatches));
    break;
  case 0xB5:
    b5_ = value;
    break;
  case 0xB7:
    b7_ = value;
    break;
  case 0xBF:
    bf_ = value;
    break;
  default:
    break;
  }
}

void Dave::sync_state(emu::StateArchive& ar) {
  ar.section("Dave", 2, [&] {
    ar.sync_array("Page", std::span(page_));
    ar.sync("IrqStatus", irq_status_);
    ar.sync("IrqEnable", irq_enable_);
    ar.sync("OneHzCount", one_hz_count_);
    ar.sync("SelCount", sel_count_);
    ar.sync("SoundSub", sound_sub_);
    ar.sync_array("Keys", std::span(keys_));
    ar.sync("B5", b5_);
    ar.sync("B7", b7_);
    ar.sync("BF", bf_);
    ar.sync("Joy", joy_);
    ar.sync("TapeEar", tape_ear_);
    ar.sync_array("Regs", std::span(regs_));
    ar.sync_array("ToneCount", std::span(tone_count_));
    ar.sync_array("ToneLevel", std::span(tone_level_));
    ar.sync("NoiseCount", noise_count_);
    ar.sync("NoiseLfsr", noise_lfsr_);
    ar.sync("NoiseLevel", noise_level_);
    ar.sync_array("Out", std::span(out_));
  });
}

} // namespace vitrine::devices
