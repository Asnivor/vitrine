// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0
//               src/mame/philips/vg5k.cpp (the memory map, I/O ports, keyboard and joystick wiring, the
//               EF9345, tape and sound wiring and the M1 wait state)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/vg5000/machine.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace vitrine::cores::vg5000 {

namespace {

// The monitor's signal. The EF9345's frame is 300 scanlines at 50 Hz; the monitor is fed a standard-looking
// 312-line PAL field at 50 Hz (15,600 lines a second, close to 15,625), 800 pixels a line at 12.48 MHz, with
// the EF9345's 492-wide (80-column) active picture scaled in the middle and its 270 visible lines at rows
// 21-290. RGB straight into the monitor: the machine was a SCART RGB machine, so the picture is sharp.
constexpr int kMonitorLinePixels = 800;
constexpr int kMonitorFieldLines = 312;
constexpr int kMonitorActiveStart = 154;  // (800 - 492) / 2
constexpr int kMonitorActiveWidth = 492;
constexpr int kMonitorActiveTop = 21;
constexpr int kMonitorVisibleLines = 270;
constexpr int kMonitorSyncPixels = 32;
constexpr double kMonitorRowsFromSync = 3.0;  // Profile::tv's triggered field begins at the sync pulse's end

devices::CrtMonitor::Profile make_monitor_profile() {
  devices::CrtMonitor::Profile::Signal signal;
  signal.pixel_hz = 12'480'000;  // 800 pixels x 15,600 lines a second
  signal.line_pixels = kMonitorLinePixels;
  signal.field_lines = kMonitorFieldLines;
  signal.sync_pixels = kMonitorSyncPixels;
  signal.pal = true;
  signal.active_start = kMonitorActiveStart;
  signal.active_width = kMonitorActiveWidth;
  signal.active_first_line = kMonitorActiveTop;
  signal.active_lines = kMonitorVisibleLines;
  auto profile = devices::CrtMonitor::Profile::tv(signal);
  // Show exactly the EF9345's active picture (its 492 or 336 columns and 270 rows, border included), not the
  // blanking the broadcast-standard scan would include beside it.
  const int left = signal.active_start - signal.sync_pixels / 2;
  profile.trim_left = left;
  profile.trim_right = profile.buffer_width - left - signal.active_width;
  profile.trim_top = static_cast<int>(2.0 * (static_cast<double>(signal.active_first_line) - kMonitorRowsFromSync));
  profile.trim_bottom = profile.buffer_lines - profile.trim_top - 2 * signal.active_lines;
  return profile;
}

} // namespace

// ---- the link ----

std::uint8_t CpuLink::FetchMemory(std::uint16_t a) {
  // The VG-5000 holds the Z80's /WAIT for one T-state on every M1 cycle. MAME's driver fakes this from the Z80's
  // refresh callback with adjust_icount(-1); here each opcode fetch (and interrupt acknowledge) costs the extra
  // machine T-state.
  ++m->cpu.TotalExecutedCycles;
  return m->read(a);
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

std::uint8_t CpuLink::ReadHardware(std::uint16_t port) { return m->in(port); }
void CpuLink::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void CpuLink::OnExecFetch(std::uint16_t a) { m->on_m1_fetch(a); }
void CpuLink::IRQACKCallback() { ++m->cpu.TotalExecutedCycles; }

Machine::Machine(Config config)
    : cpu_link{this},
      cpu(cpu_link),
      config_(std::move(config)),
      ef9345_(config_.charset, kCpuHz, devices::Ef9345::Variant::Ef9345, kScanlines),
      deck_(*this, static_cast<double>(kCpuHz) / 3'500'000.0),
      monitor_(make_monitor_profile()),
      ram_(0x4000, 0),
      exp_ram_(static_cast<std::size_t>(config_.expansion_kb) * 1024, 0) {
  config_.rom.resize(0x4000, 0xFF);
  accelerate_ = config_.accelerate_loaders;
  synth.set_rates(static_cast<double>(kCpuHz), 48'000.0);
  beeper_.set_volume(config_.volume);
  tape_beeper_.set_volume(config_.tape_volume);
  picture_width_ = monitor_.width();
  picture_height_ = monitor_.height() / 2;
  picture_.assign(static_cast<std::size_t>(picture_width_) * static_cast<std::size_t>(picture_height_), 0xFF000000u);
  power_on();
}

void Machine::fill_power_on_ram() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  std::fill(exp_ram_.begin(), exp_ram_.end(), std::uint8_t{0});
}

void Machine::reset_timers() {
  irq_active_ = false;
  cpu.FlagI = false;
  irq_next_assert_ = now() + kIrqPeriodCycles;
  irq_clear_at_ = 0;
  next_row_ = 0;
  motor_ = false;
}

void Machine::power_on() {
  fill_power_on_ram();
  cpu.Reset();
  // cpu.Reset() zeroes the relative cycle counter; the frame's base stays where it is.
  ef9345_.power_on(now());
  ef9345_offset_ = 0;
  printer_latch_ = 0;
  printer_signal_ = 0;
  key_rows_.fill(0);
  joysticks_ = {{0xFF, 0xFF}};
  deck_.stop(false);
  if (beeper_.level()) {
    beeper_.set_level(synth, 0, false);
  }
  synth.clear();
  monitor_.reset();
  reset_timers();
}

void Machine::reset_machine() {
  cpu.ResetLine();
  ef9345_.reset(now());
  ef9345_offset_ = 0;
  printer_latch_ = 0;
  printer_signal_ = 0;
  deck_.stop(false);
  if (beeper_.level()) {
    beeper_.set_level(synth, 0, false);
  }
  synth.clear();
  monitor_.reset();
  reset_timers();
}

void Machine::pulse_nmi() {
  cpu.SetNonMaskableInterrupt(true);
  cpu.SetNonMaskableInterrupt(false);
}

void Machine::set_volume(int volume) {
  config_.volume = volume;
  beeper_.set_volume(volume);
}

void Machine::set_tape_volume(int volume) {
  config_.tape_volume = volume;
  tape_beeper_.set_volume(volume);
}

void Machine::feed_beeper(bool level) {
  tape_beeper_.set_level(synth, static_cast<std::uint32_t>(std::max<std::int64_t>(cpu.TotalExecutedCycles, 0)), level);
}

// ---- time and the frame ----

std::int64_t Machine::row_time(int row) const {
  return static_cast<std::int64_t>(row) * kFrameCycles / 30;
}

void Machine::run_events() {
  for (;;) {
    const std::int64_t at = now();
    bool ran = false;
    if (next_row_ < 30 && frame_base_ + row_time(next_row_) <= at) {
      const int row = next_row_++;
      ef9345_.update_scanline(row * 10, at);
      ran = true;
    }
    if (!irq_active_ && irq_next_assert_ <= at) {
      irq_active_ = true;
      cpu.FlagI = true;
      irq_clear_at_ = irq_next_assert_ + kIrqHoldCycles;
      irq_next_assert_ += kIrqPeriodCycles;
      ran = true;
    }
    if (irq_active_ && irq_clear_at_ <= at) {
      irq_active_ = false;
      cpu.FlagI = false;
      ran = true;
    }
    if (!ran) {
      break;
    }
  }
}

void Machine::execute_frame(bool render) {
  render_ = render;
  input_read = false;
  frame_count_++;
  if (reset_held_) {
    cpu.TotalExecutedCycles = kFrameCycles;
    run_events();
  } else {
    while (cpu.TotalExecutedCycles < kFrameCycles) {
      run_events();
      cpu.ExecuteOne();
      deck_.tape_cycle();
    }
    run_events();
  }
  last_frame_cycles_ = kFrameCycles;
  cpu.TotalExecutedCycles -= kFrameCycles;
  frame_base_ += kFrameCycles;
  next_row_ = 0;
  if (render_) {
    render_picture();
  }
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_cycles_));
}

void Machine::render_picture() {
  const auto& palette = ef9345_.palette();
  const int source_width = ef9345_.width();
  constexpr std::uint32_t kBlack = 0xFF000000u;
  for (int line = 0; line < kMonitorFieldLines; ++line) {
    const bool v_sync = line < 3;
    const int sy = line - kMonitorActiveTop;
    const bool visible = sy >= 0 && sy < kMonitorVisibleLines;
    const std::uint8_t* source = visible ? ef9345_.row(sy) : nullptr;
    std::array<std::uint32_t, kMonitorLinePixels> dots;
    dots.fill(kBlack);
    if (visible) {
      for (int x = 0; x < kMonitorActiveWidth; ++x) {
        const int sx = source_width == devices::Ef9345::kWidth40 ? (x * 336) / 492 : x;
        dots[static_cast<std::size_t>(kMonitorActiveStart + x)] = palette[source[sx] & 0x07];
      }
    }
    monitor_.video_line(dots.data(), kMonitorLinePixels, 0, kMonitorSyncPixels, v_sync, true);
  }
  monitor_.end_frame();
  const auto& src = monitor_.picture();
  for (int y = 0; y < picture_height_; ++y) {
    std::copy_n(src.data() + static_cast<std::size_t>(2 * y) * picture_width_, picture_width_,
                picture_.data() + static_cast<std::size_t>(y) * picture_width_);
  }
}

// ---- the bus ----

std::uint8_t Machine::read(std::uint16_t a) const {
  if (a < 0x4000) {
    return config_.rom[a];
  }
  if (a < 0x8000) {
    return ram_[a - 0x4000];
  }
  const std::size_t offset = static_cast<std::size_t>(a - 0x8000);
  if (offset < exp_ram_.size()) {
    return exp_ram_[offset];
  }
  return 0xFF;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if (a >= 0x4000 && a < 0x8000) {
    ram_[a - 0x4000] = v;
    return;
  }
  if (a >= 0x8000) {
    const std::size_t offset = static_cast<std::size_t>(a - 0x8000);
    if (offset < exp_ram_.size()) {
      exp_ram_[offset] = v;
    }
  }
}

std::uint8_t Machine::peek(std::uint16_t a) const { return read(a); }

void Machine::poke_ram(std::uint16_t a, std::uint8_t v) { write(a, v); }

std::uint8_t Machine::in(std::uint16_t port) {
  const std::uint16_t p = static_cast<std::uint16_t>(port & 0xFF);
  switch (p) {
  case 0x07:
    return joysticks_[0];
  case 0x08:
    return joysticks_[1];
  case 0x10:
    return 0x00;  // the printer is ready
  case 0x8F:
    return 0xFF;
  case 0xAF:
    return cassette_read();
  case 0xCF:
    return ef9345_.read(ef9345_offset_, now());
  default:
    break;
  }
  if (p >= 0x80 && p <= 0x87) {
    input_read = true;
    return static_cast<std::uint8_t>(~key_rows_[p - 0x80]);
  }
  return 0xFF;
}

void Machine::out(std::uint16_t port, std::uint8_t v) {
  const std::uint16_t p = static_cast<std::uint16_t>(port & 0xFF);
  switch (p) {
  case 0x10: {
    // The printer's strobe: it takes the character on a rising edge of bit 0.
    printer_signal_ = v;
    printer.data(printer_latch_);
    printer.strobe((v & 0x01) != 0);
    break;
  }
  case 0x11:
    printer_latch_ = v;
    break;
  case 0x8F:
    ef9345_offset_ = v;
    break;
  case 0xCF:
    ef9345_.write(ef9345_offset_, v, now());
    break;
  case 0xAF: {
    update_sound_line((v & 0x08) != 0);
    const bool motor = (v & 0x02) != 0;
    if (motor != motor_) {
      motor_ = motor;
      if (motor) {
        if (deck_.loaded() && !deck_.playing() && !deck_.recording()) {
          deck_.play();
        }
      } else if (deck_.playing()) {
        deck_.stop(false);
      }
    }
    if (deck_.recording()) {
      deck_.record_level((v & 0x01) != 0 && motor, now());
    }
    break;
  }
  default:
    break;
  }
  if (io_write_hook) [[unlikely]] {
    io_write_hook(p, v);
  }
}

void Machine::update_sound_line(bool level) {
  const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(cpu.TotalExecutedCycles, 0));
  beeper_.set_level(synth, time, level);
}

// ---- input ----

void Machine::clear_keys() { key_rows_.fill(0); }

void Machine::set_key(int port, int bit, bool down) {
  if (port < 0x80 || port > 0x87 || bit < 0 || bit > 7) {
    return;
  }
  const auto mask = static_cast<std::uint8_t>(1u << bit);
  if (down) {
    key_rows_[port - 0x80] |= mask;
  } else {
    key_rows_[port - 0x80] &= static_cast<std::uint8_t>(~mask);
  }
}

void Machine::set_joystick(int player, bool up, bool down, bool left, bool right, bool fire) {
  if (player < 0 || player > 1) {
    return;
  }
  std::uint8_t v = 0xFF;
  if (up) v &= static_cast<std::uint8_t>(~0x01);
  if (right) v &= static_cast<std::uint8_t>(~0x02);
  if (down) v &= static_cast<std::uint8_t>(~0x04);
  if (left) v &= static_cast<std::uint8_t>(~0x08);
  if (fire) v &= static_cast<std::uint8_t>(~0x10);
  joysticks_[player] = v;
}

void Machine::on_m1_fetch(std::uint16_t address) { exec_pc_ = address; }

// The cassette input (port &AF bit 7, the level on all bits as MAME returns it). With loader acceleration on, the
// ROM's waiting loops are moved straight to the next edge of the signal, with the poll counters they would have
// reached, so the ROM reads the same bits and writes the same memory as in real time.
std::uint8_t Machine::cassette_read() {
  const std::int64_t t = now();
  if (!deck_.playing()) {
    return 0x00;
  }
  const bool level = deck_.ear_bit(t);
  if (!accelerate_) {
    return level ? 0xFF : 0x00;
  }
  // The polling loops' periods, in CPU cycles including the VG-5000's wait state on each M1 cycle:
  // 3BB0 INC C / 3BB1 JR Z / 3BB3 IN A,(AF) / 3BB5 XOR E / 3BB6 JP P = 41;
  // the 3C7D abort check's loop (3B4C/3B50, 3B55/3B59, 3BBF/3BC3) = 123.
  constexpr std::int64_t kPollPeriod = 41;
  constexpr std::int64_t kCheckPeriod = 123;
  const bool e_high = (cpu.Regs[Cpu::E] & 0x80) != 0;
  bool waiting = false;
  std::int64_t period = kPollPeriod;
  if (exec_pc_ == 0x3B50) {  // wait for a high level
    waiting = !level;
    period = kCheckPeriod;
  } else if (exec_pc_ == 0x3B59 || exec_pc_ == 0x3BC3) {  // wait for a low level
    waiting = level;
    period = kCheckPeriod;
  } else if (exec_pc_ == 0x3BB3) {  // 3BAE/3BB0: count the polls until the level leaves E
    waiting = level == e_high;
    period = kPollPeriod;
  } else if (exec_pc_ == 0x3B94 && accelerate_) {
    // 3B8E's sampler: B polls 62 T-states apart, toggling E and counting C on every mismatch. Sample the signal
    // at the B poll times here, then let the CPU run one matching pass to return C.
    constexpr std::int64_t kSamplePeriod = 62;
    const int polls = cpu.Regs[Cpu::B] == 0 ? 256 : cpu.Regs[Cpu::B];
    bool e = e_high;
    int count = 0;
    for (int i = 0; i < polls; ++i) {
      const bool sampled = i == 0 ? level : deck_.ear_bit(t + i * kSamplePeriod);
      if (sampled != e) {
        e = !e;
        ++count;
      }
    }
    if (polls > 1) {
      deck_.advance(t, (polls - 1) * kSamplePeriod);
    }
    cpu.Regs[Cpu::C] = static_cast<std::uint16_t>(count & 0xFF);
    cpu.Regs[Cpu::B] = 1;
    cpu.Regs[Cpu::E] = e ? 0xFF : 0x00;
    return e ? 0xFF : 0x00;  // matches E: no toggle, no increment; DJNZ exits
  }
  if (!waiting) {
    return level ? 0xFF : 0x00;
  }
  const std::int64_t to_edge = deck_.cycles_to_next_edge(t);
  if (to_edge <= 0) {
    return level ? 0xFF : 0x00;
  }
  const std::int64_t steps = (to_edge + period - 1) / period;
  const std::int64_t past = steps * period - to_edge;  // how far past the edge the real-time poll would be
  if (exec_pc_ == 0x3BB3) {
    const auto c = static_cast<std::uint8_t>(cpu.Regs[Cpu::C]);
    if (static_cast<int>(c) + static_cast<int>(steps) >= 256) {
      // The loop's 8-bit count wraps before the edge: it returns 255, the level unchanged. Move the tape on by
      // the iterations that passed before the wrap.
      const std::int64_t iterations = 255 - c;
      if (iterations > 0) {
        deck_.advance(t, iterations * period);
      }
      cpu.Regs[Cpu::C] = 255;
      return level ? 0xFF : 0x00;
    }
    deck_.skip_edge(t, past);
    cpu.Regs[Cpu::C] = static_cast<std::uint16_t>(c + steps);
    return deck_.ear_bit(t) ? 0xFF : 0x00;
  }
  deck_.skip_edge(t, past);
  return deck_.ear_bit(t) ? 0xFF : 0x00;
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("VG5000Machine", 3, [&] {
    ar.sync("frame_base", frame_base_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    ar.sync("frame_count", frame_count_);
    ar.sync("next_row", next_row_);
    ar.sync("ef9345_offset", ef9345_offset_);
    ar.sync("printer_latch", printer_latch_);
    ar.sync("printer_signal", printer_signal_);
    printer.sync_state(ar);
    ar.sync("motor", motor_);
    ar.sync("irq_next_assert", irq_next_assert_);
    ar.sync("irq_clear_at", irq_clear_at_);
    ar.sync("irq_active", irq_active_);
    ar.sync_array("key_rows", std::span(key_rows_));
    ar.sync_array("joysticks", std::span(joysticks_));
    ar.sync_vector("ram", ram_);
    ar.sync_vector("exp_ram", exp_ram_);
    cpu.sync_state(ar);
    ef9345_.sync_state(ar);
    deck_.sync_state(ar);
    synth.sync_state(ar);
    beeper_.sync_state(ar);
    if (ar.section_version() >= 3) {
      tape_beeper_.sync_state(ar);
    }
    monitor_.sync_state(ar);
    if (ar.section_version() >= 2) {
      ar.sync("exec_pc", exec_pc_);
    }
    if (ar.is_reading()) {
      cpu.FlagI = irq_active_;
      const auto& src = monitor_.picture();
      const int w = monitor_.width();
      const int h = monitor_.height() / 2;
      if (w == picture_width_ && h == picture_height_) {
        for (int y = 0; y < picture_height_; ++y) {
          std::copy_n(src.data() + static_cast<std::size_t>(2 * y) * picture_width_, picture_width_,
                      picture_.data() + static_cast<std::size_t>(y) * picture_width_);
        }
      }
    }
  });
}

} // namespace vitrine::cores::vg5000
