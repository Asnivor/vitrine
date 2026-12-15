// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Paul Daniels, Erwin Jansen, Curt Coder
// Derived from: MAME src/mame/philips/p2000t.cpp (the memory map, I/O ports, keyboard reads, video
//               wiring and interrupts), src/devices/machine/mdcr.cpp (the mini cassette) and
//               src/lib/formats/p2000t_cas.cpp (the .cas tape)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#include "cores/p2000t/machine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vitrine::cores::p2000t {

namespace {

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

// The teletext colours: bit 0 red, bit 1 green, bit 2 blue.
std::uint32_t teletext_rgb(int colour) {
  return 0xFF000000u | ((colour & 1) != 0 ? 0x00FF0000u : 0u) | ((colour & 2) != 0 ? 0x0000FF00u : 0u) |
         ((colour & 4) != 0 ? 0x000000FFu : 0u);
}

} // namespace

// ---- the CPU's bus ----

std::uint8_t CpuLink::FetchMemory(std::uint16_t a) {
  const std::uint8_t v = m->read(a);
  // RETI (ED 4D), seen on the bus by the daisy chain as the CPU fetches it.
  if (v == 0x4D && m->last_fetch_ == 0xED) {
    m->ctc_.run_to(m->now());
    m->ctc_.reti();
    m->cpu.FlagI = m->ctc_.interrupt_request();
  }
  m->last_fetch_ = v;
  return v;
}

std::uint8_t CpuLink::ReadMemory(std::uint16_t a) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->read(a);
}

void CpuLink::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write(a, v);
}

std::uint8_t CpuLink::FetchDB() { return m->ack_vector_; }
void CpuLink::OnExecFetch(std::uint16_t a) { m->exec_pc_ = a; }

std::uint8_t CpuLink::ReadHardware(std::uint16_t port) { return m->in(port); }
void CpuLink::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }

void CpuLink::IRQACKCallback() {
  m->ctc_.run_to(m->now());
  if (m->ctc_.interrupt_request()) {
    m->ack_vector_ = m->ctc_.acknowledge();
  } else {
    m->ack_vector_ = 0xFF;  // nothing answers: the bus floats
  }
  m->cpu.FlagI = m->ctc_.interrupt_request();
}

// ---- construction and reset ----

Machine::Machine(Config config)
    : config_(std::move(config)), cpu_link{this}, cpu(cpu_link), synth_(2048) {
  monitor_rom_ = config_.monitor_rom;
  monitor_rom_.resize(0x1000, 0xFF);
  cart_ = config_.basic_rom;
  charset_rom_ = config_.charset_rom;
  if (config_.model == Model::P2000M) {
    charset_rom_.resize((256 - 32) * 10, 0);
  }
  ram_.assign(config_.ram_bytes, 0);
  accelerate_ = config_.accelerate_loaders;
  synth_.set_rates(static_cast<double>(kCpuHz), 48'000.0);
  beeper_.set_volume(config_.volume);
  volume_ = config_.volume;
  if (config_.model == Model::P2000T) {
    picture_width_ = kTPictureWidth;
    picture_height_ = kTPictureHeight;
    virtual_width_ = kTPictureWidth;
    virtual_height_ = kTPictureHeight;
  } else {
    picture_width_ = kMPictureWidth;
    picture_height_ = kMPictureHeight;
    virtual_width_ = kMPictureWidth;
    virtual_height_ = kMPictureWidth * 3 / 4;
  }
  picture_.assign(static_cast<std::size_t>(picture_width_) * static_cast<std::size_t>(picture_height_), kBlack);
  power_on();
}

void Machine::fill_power_on_ram() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  vram_.fill(0);
  attr_.fill(0);
  key_rows_.fill(0);
}

void Machine::reset_timers() {
  scroll_ = 0;
  width80_ = false;
  disas_ = 0;
  bank_ = 0;
  keyboard_int_enable_ = false;
  port_10_ = 0;
  ack_vector_ = 0xFF;
  last_fetch_ = 0;
  exec_pc_ = 0;
}

void Machine::power_on() {
  fill_power_on_ram();
  cpu.Reset();
  ctc_.reset();
  reset_timers();
  // Rewind and stop the tape, keeping the medium in the deck.
  if (mdcr_.loaded()) {
    std::vector<devices::TapeBlock> blocks = mdcr_.blocks();
    mdcr_.load(std::move(blocks), now_tape_units());
  } else {
    mdcr_.eject(now_tape_units());
  }
  if (beeper_.level()) {
    beeper_.set_level(synth_, 0, false);
  }
  synth_.clear();
  prime_audio_clock();
  render_picture();
}

void Machine::reset_machine() {
  cpu.ResetLine();
  ctc_.reset();
  reset_timers();
  mdcr_.fwd(0, now_tape_units());
  mdcr_.rev(0, now_tape_units());
  if (beeper_.level()) {
    beeper_.set_level(synth_, 0, false);
  }
  synth_.clear();
  prime_audio_clock();
}

// 50,000 T-states at 2.5 MHz are exactly 960 samples at 48 kHz, but in double
// 50,000 * (48,000 / 2,500,000) rounds a hair below 960, so the first frame would emit
// 959 samples and 600 frames 575,999 instead of 576,000. Advancing the sample position by
// one T-state (less than one sample, so nothing is emitted yet) keeps every frame at 960.
void Machine::prime_audio_clock() { synth_.end_frame(1); }

void Machine::pulse_nmi() {
  cpu.SetNonMaskableInterrupt(true);
  cpu.SetNonMaskableInterrupt(false);
}

void Machine::set_volume(int volume) {
  volume_ = volume;
  config_.volume = volume;
  beeper_.set_volume(volume);
}

void Machine::set_cartridge(std::vector<std::uint8_t> cart) { cart_ = std::move(cart); }

void Machine::load_tape(std::vector<devices::TapeBlock> blocks) {
  mdcr_.load(std::move(blocks), now_tape_units());
}

void Machine::eject_tape() { mdcr_.eject(now_tape_units()); }

// ---- time and the frame ----

void Machine::vsync() {
  const std::int64_t t = now();
  ctc_.run_to(t);
  if (keyboard_int_enable_) {
    ctc_.pulse_trigger(3, t);
  }
  cpu.FlagI = ctc_.interrupt_request();
}

void Machine::run_events() {
  const std::int64_t t = now();
  if (ctc_.next_event() <= t) {
    ctc_.run_to(t);
  }
  mdcr_.advance_to(t * kUnitsPerCpuCycle);
  cpu.FlagI = ctc_.interrupt_request();
}

void Machine::execute_frame(bool render) {
  render_ = render;
  input_read = false;
  ++frame_count_;
  if (reset_held_) {
    cpu.TotalExecutedCycles = kFrameCycles;
    run_events();
  } else {
    vsync();
    while (cpu.TotalExecutedCycles < kFrameCycles) {
      run_events();
      if (cpu.TotalExecutedCycles >= kFrameCycles) {
        break;
      }
      cpu.ExecuteOne();
    }
    run_events();
  }
  last_frame_cycles_ = kFrameCycles;
  cpu.TotalExecutedCycles -= kFrameCycles;
  frame_base_ += kFrameCycles;
  if (render_) {
    render_picture();
  }
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  return synth_.end_frame(static_cast<std::uint32_t>(last_frame_cycles_));
}

// ---- memory ----

std::uint8_t Machine::read(std::uint16_t a) const {
  if (a < 0x1000) {
    return monitor_rom_[a];
  }
  if (a < 0x5000) {
    if (cart_.empty()) {
      return 0xFF;
    }
    const std::size_t offset = static_cast<std::size_t>(a - 0x1000);
    if ((cart_.size() & (cart_.size() - 1)) == 0) {
      return cart_[offset & (cart_.size() - 1)];
    }
    return offset < cart_.size() ? cart_[offset] : 0xFF;
  }
  if (a < 0x5800) {
    return vram_[a - 0x5000];
  }
  if (a < 0x6000) {
    if (config_.model == Model::P2000M) {
      return attr_[a - 0x5800];
    }
    return 0xFF;
  }
  if (a < 0xA000) {
    return ram_[a - 0x6000];
  }
  if (a < 0xE000) {
    const std::size_t at = 0x4000 + static_cast<std::size_t>(a - 0xA000);
    return at < ram_.size() ? ram_[at] : 0xFF;
  }
  if (ram_.size() > 0x8000) {
    const std::size_t entries = (ram_.size() - 0x8000) / 0x2000;
    if (static_cast<std::size_t>(bank_) < entries) {
      const std::size_t at = 0x8000 + static_cast<std::size_t>(bank_) * 0x2000 + static_cast<std::size_t>(a - 0xE000);
      if (at < ram_.size()) {
        return ram_[at];
      }
    }
  }
  return 0xFF;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if (a < 0x1000) {
    return;
  }
  if (a < 0x5000) {
    return;  // the cartridge slot is read-only
  }
  if (a < 0x5800) {
    vram_[a - 0x5000] = v;
    return;
  }
  if (a < 0x6000) {
    if (config_.model == Model::P2000M) {
      attr_[a - 0x5800] = v;
    }
    return;
  }
  if (a < 0xA000) {
    ram_[a - 0x6000] = v;
    return;
  }
  if (a < 0xE000) {
    const std::size_t at = 0x4000 + static_cast<std::size_t>(a - 0xA000);
    if (at < ram_.size()) {
      ram_[at] = v;
    }
    return;
  }
  if (ram_.size() > 0x8000) {
    const std::size_t entries = (ram_.size() - 0x8000) / 0x2000;
    if (static_cast<std::size_t>(bank_) < entries) {
      const std::size_t at = 0x8000 + static_cast<std::size_t>(bank_) * 0x2000 + static_cast<std::size_t>(a - 0xE000);
      if (at < ram_.size()) {
        ram_[at] = v;
      }
    }
  }
}

std::uint8_t Machine::peek(std::uint16_t a) const { return read(a); }

void Machine::poke_ram(std::uint16_t a, std::uint8_t v) { write(a, v); }

// ---- I/O ----

std::uint8_t Machine::keyboard_read(int offset) const {
  if (keyboard_int_enable_) {
    std::uint8_t result = 0xFF;
    for (const std::uint8_t row : key_rows_) {
      result = static_cast<std::uint8_t>(result & static_cast<std::uint8_t>(~row));
    }
    return result;
  }
  if (offset >= 0 && offset < 10) {
    return static_cast<std::uint8_t>(~key_rows_[static_cast<std::size_t>(offset)]);
  }
  return 0xFF;
}

std::uint8_t Machine::in(std::uint16_t port) {
  const std::uint8_t p = static_cast<std::uint8_t>(port & 0xFF);
  if (p <= 0x0F) {
    input_read = true;
    return keyboard_read(p);
  }
  if (p >= 0x20 && p <= 0x2F) {
    if (accelerate_ && (exec_pc_ == 0x096A || exec_pc_ == 0x09B4)) {
      std::uint8_t value = mdcr_.port_input(now_tape_units());
      const std::uint8_t expected = static_cast<std::uint8_t>(cpu.Regs[Cpu::H] & 0x70);
      if ((value & 0x70) != expected && (value & 0x30) == 0x20) {
        // Fast-forward only as far as the ROM's polling loop would have reached before its
        // counter expired: 127 T-states an iteration at 096A, 46 at 09B4.
        std::int64_t budget_cycles = 0;
        if (exec_pc_ == 0x096A) {
          const std::int64_t de = static_cast<std::int64_t>(cpu.reg16(Cpu::E, Cpu::D));
          budget_cycles = de * 127;
        } else {
          const int polls = cpu.Regs[Cpu::B] == 0 ? 256 : cpu.Regs[Cpu::B];
          budget_cycles = static_cast<std::int64_t>(polls) * 46;
        }
        if (mdcr_.fast_forward_until_rdc_change(now_tape_units(),
                                                budget_cycles * kUnitsPerCpuCycle)) {
          value = mdcr_.port_input(now_tape_units());
        }
      }
      return value;
    }
    return mdcr_.port_input(now_tape_units());
  }
  if (p >= 0x70 && p <= 0x7F && config_.model == Model::P2000T) {
    return width80_ ? 1 : 0;
  }
  if (p >= 0x88 && p <= 0x8B) {
    const std::int64_t t = now();
    ctc_.run_to(t);
    const std::uint8_t value = ctc_.read(p - 0x88, t);
    cpu.FlagI = ctc_.interrupt_request();
    return value;
  }
  return 0xFF;
}

void Machine::out(std::uint16_t port, std::uint8_t v) {
  const std::uint8_t p = static_cast<std::uint8_t>(port & 0xFF);
  if (p <= 0x0F) {
    if (config_.model == Model::P2000T) {
      width80_ = (v & 0x01) != 0;
    }
  } else if (p <= 0x1F) {
    port_10_ = v;
    keyboard_int_enable_ = (v & 0x40) != 0;
    const std::int64_t t = now_tape_units();
    mdcr_.wda((v & 0x01) != 0);
    mdcr_.wdc((v & 0x02) != 0 ? 1 : 0, t);
    mdcr_.rev((v & 0x04) != 0 ? 1 : 0, t);
    mdcr_.fwd((v & 0x08) != 0 ? 1 : 0, t);
  } else if (p >= 0x30 && p <= 0x3F) {
    scroll_ = v;
  } else if (p >= 0x50 && p <= 0x5F) {
    update_sound_line((v & 0x01) != 0);
  } else if (p >= 0x70 && p <= 0x7F) {
    if (config_.model == Model::P2000M) {
      disas_ = v;
    }
  } else if (p >= 0x88 && p <= 0x8B) {
    const std::int64_t t = now();
    ctc_.run_to(t);
    ctc_.write(p - 0x88, v, t);
    cpu.FlagI = ctc_.interrupt_request();
  } else if (p == 0x94) {
    if (ram_.size() > 0x8000) {
      const std::size_t entries = (ram_.size() - 0x8000) / 0x2000;
      if (static_cast<std::size_t>(v) < entries) {
        bank_ = v;
      }
    }
  }
  if (io_write_hook) [[unlikely]] {
    io_write_hook(p, v);
  }
}

void Machine::update_sound_line(bool level) {
  const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(cpu.TotalExecutedCycles, 0));
  beeper_.set_level(synth_, time, level);
}

// ---- input ----

void Machine::clear_keys() { key_rows_.fill(0); }

void Machine::set_key(int row, int bit, bool down) {
  if (row < 0 || row > 9 || bit < 0 || bit > 7) {
    return;
  }
  const auto mask = static_cast<std::uint8_t>(1u << bit);
  if (down) {
    key_rows_[static_cast<std::size_t>(row)] |= mask;
  } else {
    key_rows_[static_cast<std::size_t>(row)] &= static_cast<std::uint8_t>(~mask);
  }
}

// ---- video ----

std::uint8_t Machine::vram_read_for_video(int row, int col) const {
  const int offset = row * 80 + col;
  if (!width80_) {
    if ((scroll_ & 0x80) != 0) {
      return 0;
    }
    return vram_[static_cast<std::size_t>((offset + (scroll_ & 0x7F)) & 0x07FF)];
  }
  return vram_[static_cast<std::size_t>(offset & 0x07FF)];
}

void Machine::render_p2000t() {
  std::fill(picture_.begin(), picture_.end(), kBlack);
  // The SAA5050 is a combinational pipe over the video RAM: a fresh chip each frame, its flash phase
  // from the frame count.
  devices::Saa5050 saa;
  const int flash_frames = static_cast<int>(frame_count_ % 64);
  for (int i = 0; i < flash_frames; ++i) {
    saa.vsync();
  }
  const bool wide = width80_;
  const int columns = wide ? 80 : 40;
  // A double-height row (0x0D) fills the next display row with its lower half and skips the next
  // VRAM row (MAME's SAA5050 screen_update: ssy is the row above on the second row of the pair).
  int data_row = 0;
  bool bottom_half = false;
  for (int display_row = 0; display_row < 24; ++display_row) {
    const int row = data_row & 0x1F;
    bool double_height = false;
    if (!bottom_half) {
      for (int col = 0; col < columns; ++col) {
        if ((vram_read_for_video(row, col) & 0x7F) == 0x0D) {
          double_height = true;
          break;
        }
      }
    }
    for (int pair = 0; pair < 10; ++pair) {
      for (int variant = 0; variant < 2; ++variant) {
        saa.start_of_line();
        saa.byte(0x20, true);
        saa.byte(0x20, true);
        const int y = kTActiveY + display_row * 20 + pair * 2 + variant;
        std::uint32_t* out = picture_.data() + static_cast<std::size_t>(y) * kTPictureWidth + kTActiveX;
        for (int col = 0; col < columns; ++col) {
          const std::uint8_t code = vram_read_for_video(row, col);
          saa.byte(static_cast<std::uint8_t>(code & 0x7F), true);
          const auto d0 = saa.emit(variant != 0);
          const auto d1 = saa.emit(variant != 0);
          const std::uint16_t bits =
              static_cast<std::uint16_t>((d0.bits & 0x3F) | ((d1.bits & 0x3F) << 6));
          const std::uint8_t fg = static_cast<std::uint8_t>((code & 0x80) != 0 ? (d0.fg ^ 7) : d0.fg);
          const std::uint8_t bg = static_cast<std::uint8_t>((code & 0x80) != 0 ? (d0.bg ^ 7) : d0.bg);
          const std::uint32_t fg_colour = teletext_rgb(fg);
          const std::uint32_t bg_colour = teletext_rgb(bg);
          if (!wide) {
            std::uint32_t* px = out + col * 12;
            for (int i = 0; i < 12; ++i) {
              px[i] = ((bits >> i) & 1) != 0 ? fg_colour : bg_colour;
            }
          } else {
            // 80 columns: the chip's undoubled six dots, 80 x 6 = 480 pixels.
            std::uint32_t* px = out + col * 6;
            for (int i = 0; i < 6; ++i) {
              px[i] = ((bits >> (i * 2)) & 1) != 0 ? fg_colour : bg_colour;
            }
          }
        }
      }
      saa.end_of_line();
    }
    if (bottom_half) {
      bottom_half = false;
      data_row += 2;  // the VRAM row after a double-height pair is skipped
    } else if (double_height) {
      bottom_half = true;
    } else {
      ++data_row;
    }
  }
}

void Machine::render_p2000m() {
  std::fill(picture_.begin(), picture_.end(), kBlack);
  const bool flash_period = (frame_count_ % 50) > 25;
  for (int row = 0; row < 24; ++row) {
    for (int col = 0; col < 80; ++col) {
      const std::size_t index = static_cast<std::size_t>(row * 80 + col);
      const std::uint8_t raw = vram_[index];
      const std::uint8_t attr = attr_[index];
      std::uint8_t code = raw;
      if (flash_period && (attr & 0x04) != 0) {
        code = 0x20;
      } else {
        if ((attr & 0x01) != 0 && (code & 0x20) != 0) {
          code = static_cast<std::uint8_t>(code + ((code & 0x40) != 0 ? 64 : 96));
        } else {
          code = static_cast<std::uint8_t>(code & 0x7F);
        }
        if (code < 32) {
          code = 32;
        }
      }
      const bool reverse = (attr & 0x08) != 0;
      const std::uint32_t fg = reverse ? kBlack : kWhite;
      const std::uint32_t bg = reverse ? kWhite : kBlack;
      const int cell_x = kMActiveX + col * 8;
      const int cell_y = kMActiveY + row * 12;
      if (code >= 32) {
        const std::uint8_t* glyph = charset_rom_.data() + static_cast<std::size_t>(code - 32) * 10;
        for (int line = 0; line < 10; ++line) {
          const std::uint8_t bits = glyph[line];
          std::uint32_t* out = picture_.data() + static_cast<std::size_t>(cell_y + line) * kMPictureWidth + cell_x;
          for (int i = 0; i < 6; ++i) {
            // The character generator's bits run bit 5 (leftmost) down to bit 0.
            out[i] = ((bits >> (5 - i)) & 1) != 0 ? fg : bg;
          }
        }
      }
      if ((raw & 0x80) != 0) {
        // Cursor: a 7 x 12 white block.
        for (int line = 0; line < 12; ++line) {
          std::uint32_t* out =
              picture_.data() + static_cast<std::size_t>(cell_y + line) * kMPictureWidth + cell_x;
          for (int i = 0; i < 7; ++i) {
            out[i] = kWhite;
          }
        }
      }
      if ((attr & 0x02) != 0) {
        std::uint32_t* out =
            picture_.data() + static_cast<std::size_t>(cell_y + 10) * kMPictureWidth + cell_x;
        for (int i = 0; i < 7; ++i) {
          out[i] = kWhite;
        }
      }
    }
  }
}

void Machine::render_picture() {
  if (config_.model == Model::P2000T) {
    render_p2000t();
  } else {
    render_p2000m();
  }
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("P2000TMachine", 1, [&] {
    ar.sync("frame_base", frame_base_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    ar.sync("frame_count", frame_count_);
    ar.sync("keyboard_int_enable", keyboard_int_enable_);
    ar.sync("scroll", scroll_);
    ar.sync("width80", width80_);
    ar.sync("disas", disas_);
    ar.sync("bank", bank_);
    ar.sync("port_10", port_10_);
    ar.sync("volume", volume_);
    ar.sync_array("key_rows", std::span(key_rows_));
    ar.sync("ack_vector", ack_vector_);
    ar.sync("last_fetch", last_fetch_);
    ar.sync("exec_pc", exec_pc_);
    ar.sync_vector("ram", ram_);
    ar.sync_array("vram", std::span(vram_));
    ar.sync_array("attr", std::span(attr_));
    cpu.sync_state(ar);
    ctc_.sync_state(ar);
    mdcr_.sync_state(ar);
    synth_.sync_state(ar);
    beeper_.sync_state(ar);
    if (ar.is_reading()) {
      render_picture();
    }
  });
}

} // namespace vitrine::cores::p2000t
