// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/vtech/vtech1.cpp (the models, memory maps, latch, keyboard read and video wiring)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The VTech Laser 110/200/210/310 and VZ-200/VZ-300: a Z80, an MC6847, the latch at &6800, 2K of video RAM at
// &7000, the keyboard matrix on the address lines, the cassette input and field sync on the same read, and the
// PAL circuit the VZ-300 manual describes (262-line 6847 field stretched to 312 lines with two blocks of 25 blank
// lines). Written from the VZ-200 and VZ-300 Technical Reference Manuals and MAME's vtech1 driver; see docs/vtech.md.

#include "cores/vtech/machine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vitrine::cores::vtech {

// ---- the links ----

std::uint8_t CpuLink::FetchMemory(std::uint16_t a) { return m->read(a); }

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
void CpuLink::OnExecFetch(std::uint16_t) {}

void VdgLink::vdg_hs(bool level) { m->on_vdg_hs(level); }
void VdgLink::vdg_fs(bool level) { m->on_vdg_fs(level); }
void VdgLink::vdg_fetch(int nbytes, std::uint16_t* dest) { m->on_vdg_fetch(nbytes, dest); }
void VdgLink::vdg_render_line(unsigned, const std::uint8_t* colours) { m->on_vdg_render_line(colours); }

namespace {

// The MC6847's twelve colours as the data sheet's typical luma and chroma voltages (the same values as the Dragon's
// "data sheet" palette): Y, the blanking level, the two reference levels and B-Y and R-Y.
struct VdgVoltage {
  double y, chb, b, a;
};
constexpr double kBlankY = 0.770, kWhiteY = 0.420;
constexpr VdgVoltage kVoltages[12] = {
    {0.540, 1.50, 1.00, 1.00}, {0.420, 1.50, 1.00, 1.50}, {0.650, 1.50, 2.00, 1.50},
    {0.650, 1.50, 1.50, 2.00}, {0.420, 1.50, 1.50, 1.50}, {0.540, 1.50, 1.50, 1.00},
    {0.540, 1.50, 2.00, 2.00}, {0.540, 1.50, 1.00, 2.00}, {0.720, 1.50, 1.50, 1.50},
    {0.720, 1.50, 1.00, 1.00}, {0.720, 1.50, 1.00, 2.00}, {0.420, 1.50, 1.00, 2.00}};

std::uint32_t rgb_of(const VdgVoltage& v) {
  const double y = (kBlankY - v.y) / (kBlankY - kWhiteY);
  const double b_y = (v.b - v.chb) * 0.6;
  const double r_y = (v.a - v.chb) * 0.6;
  const double r = y + r_y;
  const double b = y + b_y;
  const double g = (y - 0.299 * r - 0.114 * b) / 0.587;
  const auto to8 = [](double c) {
    c = std::clamp(c, 0.0, 1.0);
    c = std::pow(c, 2.8 / 2.2);  // the PAL CRT's gamma to sRGB's
    return static_cast<std::uint32_t>(std::lround(c * 255.0));
  };
  return 0xFF000000u | (to8(r) << 16) | (to8(g) << 8) | to8(b);
}

std::uint32_t grey_of(const VdgVoltage& v) {
  double y = (kBlankY - v.y) / (kBlankY - kWhiteY);
  y = std::clamp(y, 0.0, 1.0);
  y = std::pow(y, 2.8 / 2.2);
  const auto level = static_cast<std::uint32_t>(std::lround(y * 255.0));
  return 0xFF000000u | (level << 16) | (level << 8) | level;
}

constexpr std::uint8_t kBlack = static_cast<std::uint8_t>(devices::Vdg6847Colour::Black);

} // namespace

Machine::Machine(Config config)
    : deck(*this, static_cast<double>(cpu_hz_of(config.model)) / 3'500'000.0),
      cpu_link{this},
      cpu(cpu_link),
      vdg_link{this},
      vdg(vdg_link),
      config_(std::move(config)) {
  config_.rom.resize(0x4000, 0xFF);
  switch (config_.model) {
  case Model::Laser110:
  case Model::Laser200: base_ram_.assign(0x800, 0); break;
  case Model::Laser210:
  case Model::VZ200: base_ram_.assign(0x1800, 0); break;
  case Model::Laser310: base_ram_.assign(0x4000, 0); break;
  }
  if (config_.memexp == MemExp::K16) {
    exp_ram_.assign(0x4000, 0);
  } else if (config_.memexp == MemExp::K64) {
    exp_ram_.assign(0x10000, 0);
    bank_ = 1;
  }
  if (config_.disk) {
    config_.disk_rom.resize(0x2000, 0xFF);
    if (config_.disk_rom.size() >= Disk::kPatchAt2 + 1) {
      // MAME's driver patches the DOS ROM's two timed loops for its own Z80; keep the same bytes so the two match.
      config_.disk_rom[Disk::kPatchAt1] = 0x75;
      config_.disk_rom[Disk::kPatchAt2] = 0x85;
    }
  }
  disk.configure_clock(cpu_hz());
  synth.set_rates(static_cast<double>(cpu_hz()), 48000.0);
  picture_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, 0xFF000000u);
  picture_colours_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, kBlack);
  build_palette();
  power_on();
}

Machine::Ybr Machine::ybr(int colour) const {
  const VdgVoltage& v = kVoltages[colour & 0x0F];
  const double y = (kBlankY - v.y) / (kBlankY - kWhiteY);
  const double b_y = (v.b - v.chb) * 0.6;
  const double r_y = (v.a - v.chb) * 0.6;
  return {static_cast<float>(std::clamp(y, 0.0, 1.0)), static_cast<float>(b_y), static_cast<float>(r_y)};
}

void Machine::build_palette() {
  for (int i = 0; i < devices::kVdgColours; ++i) {
    palette_[static_cast<std::size_t>(i)] = monochrome() ? grey_of(kVoltages[i]) : rgb_of(kVoltages[i]);
  }
  for (std::size_t i = devices::kVdgColours; i < palette_.size(); ++i) {
    palette_[i] = 0xFF000000u;
  }
}

// ---- power and reset ----

void Machine::fill_power_on_ram() {
  std::fill(base_ram_.begin(), base_ram_.end(), std::uint8_t{0});
  std::fill(exp_ram_.begin(), exp_ram_.end(), std::uint8_t{0});
  std::fill(vram_.begin(), vram_.end(), std::uint8_t{0});
  bank_ = 1;
}

void Machine::reset_chips() {
  rows_.fill(0xFF);
  joy_ports_ = {{0xFF, 0xFF}};
  joy_arms_ = {{0xFF, 0xFF}};
  latch_ = 0;
  apply_latch(0);
  cpu.Reset();
  vdg.reset(vdg_time_);
  disk.reset(now_);
  pal_scanline_ = 0;
  pal_count_ = 0;
  pal_rise_at_ = pal_fall_at_ = Vdg::kNever;
  fs_level_ = true;
  update_irq();
  out_line_ = 0;
  fetch_count_ = 0;
  field_done_ = false;
  sound_level_ = 0;
  synth.clear();
}

void Machine::power_on() {
  fill_power_on_ram();
  reset_chips();
}

void Machine::reset_button() { reset_chips(); }

// ---- time ----

void Machine::run_events() {
  for (;;) {
    const std::int64_t vdg_event = vdg.next_event();
    const std::int64_t other = std::min(pal_rise_at_, pal_fall_at_);
    const std::int64_t at = std::min(vdg_event, other);
    if (at > vdg_time_) {
      break;
    }
    event_now_ = at;
    if (vdg_event == at) {
      vdg.run_event(at);
    } else if (pal_rise_at_ == at) {
      pal_rise_at_ = Vdg::kNever;  // an inserted line's HS rising: the VDG is stopped, so nothing to tell
    } else if (pal_fall_at_ == at) {
      pal_fall_at_ = Vdg::kNever;
      pal_hs_fall(at);
    } else {
      break;
    }
  }
}

void Machine::advance_video(int ticks) {
  vdg_time_ += ticks;
  run_events();
}

void Machine::execute_frame(bool render) {
  render_ = render;
  field_done_ = false;
  frame_start_ = now_;
  int cycles = 0;
  const int limit = 2 * kCpuCyclesPerFrame;
  while (!field_done_ && cycles < limit) {
    advance_video(4);
    cpu.ExecuteOne();
    ++now_;
    ++cycles;
  }
  last_frame_cycles_ = cycles;
  ++frame_count;
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_cycles_));
}

// ---- the bus ----

bool Machine::base_ram_contains(std::uint16_t a) const {
  return a >= 0x7800 && static_cast<std::size_t>(a - 0x7800) < base_ram_.size();
}

bool Machine::exp_ram_contains(std::uint16_t a) const {
  if (exp_ram_.empty()) return false;
  if (config_.memexp == MemExp::K64) {
    return a >= 0x8000;
  }
  switch (config_.model) {
  case Model::Laser110:
  case Model::Laser200: return a >= 0x8000 && a < 0xC000;
  case Model::Laser210:
  case Model::VZ200: return a >= 0x9000 && a < 0xD000;
  case Model::Laser310: return a >= 0xB800 && a < 0xF800;
  }
  return false;
}

std::uint8_t Machine::read(std::uint16_t a) {
  if (a < 0x4000) {
    return config_.rom[a];
  }
  if (config_.disk && a >= 0x4000 && a < 0x6000) {
    return config_.disk_rom[a - 0x4000];
  }
  if (a >= 0x6800 && a < 0x7000) {
    return keyboard_read(a);
  }
  if (a >= 0x7000 && a < 0x7800) {
    return vram_[a & 0x7FF];
  }
  if (base_ram_contains(a)) {
    return base_ram_[a - 0x7800];
  }
  if (exp_ram_contains(a)) {
    std::size_t offset;
    if (config_.memexp == MemExp::K64) {
      offset = a < 0xC000 ? static_cast<std::size_t>(a - 0x8000)
                          : static_cast<std::size_t>(bank_) * 0x4000 + (a - 0xC000);
    } else {
      offset = static_cast<std::size_t>(a) - ((config_.model == Model::Laser210 || config_.model == Model::VZ200) ? 0x9000
                                                  : config_.model == Model::Laser310 ? 0xB800
                                                                                     : 0x8000);
    }
    return offset < exp_ram_.size() ? exp_ram_[offset] : 0xFF;
  }
  return 0xFF;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if (a >= 0x6800 && a < 0x7000) {
    latch_write(v);
    return;
  }
  if (a >= 0x7000 && a < 0x7800) {
    vram_[a & 0x7FF] = v;
    return;
  }
  if (base_ram_contains(a)) {
    base_ram_[a - 0x7800] = v;
    return;
  }
  if (exp_ram_contains(a)) {
    std::size_t offset;
    if (config_.memexp == MemExp::K64) {
      offset = a < 0xC000 ? static_cast<std::size_t>(a - 0x8000)
                          : static_cast<std::size_t>(bank_) * 0x4000 + (a - 0xC000);
    } else {
      offset = static_cast<std::size_t>(a) - ((config_.model == Model::Laser210 || config_.model == Model::VZ200) ? 0x9000
                                                  : config_.model == Model::Laser310 ? 0xB800
                                                                                     : 0x8000);
    }
    if (offset < exp_ram_.size()) exp_ram_[offset] = v;
  }
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if (a < 0x4000) return config_.rom[a];
  if (config_.disk && a >= 0x4000 && a < 0x6000) return config_.disk_rom[a - 0x4000];
  if (a >= 0x6800 && a < 0x7000) {
    std::uint8_t result = 0x3F;
    for (int i = 0; i < 8; ++i) {
      if ((a & (1u << i)) == 0) result &= rows_[static_cast<std::size_t>(i)];
    }
    if (!deck.playing() || !deck.ear_level()) result |= 0x40;
    if (fs_level_) result |= 0x80;
    return result;
  }
  if (a >= 0x7000 && a < 0x7800) return vram_[a & 0x7FF];
  if (base_ram_contains(a)) return base_ram_[a - 0x7800];
  if (exp_ram_contains(a)) {
    std::size_t offset;
    if (config_.memexp == MemExp::K64) {
      offset = a < 0xC000 ? static_cast<std::size_t>(a - 0x8000)
                          : static_cast<std::size_t>(bank_) * 0x4000 + (a - 0xC000);
    } else {
      offset = static_cast<std::size_t>(a) - ((config_.model == Model::Laser210 || config_.model == Model::VZ200) ? 0x9000
                                                  : config_.model == Model::Laser310 ? 0xB800
                                                                                     : 0x8000);
    }
    return offset < exp_ram_.size() ? exp_ram_[offset] : 0xFF;
  }
  return 0xFF;
}

void Machine::poke_ram(std::uint16_t a, std::uint8_t v) {
  if (a >= 0x7000 && a < 0x7800) {
    vram_[a & 0x7FF] = v;
    return;
  }
  if (base_ram_contains(a)) {
    base_ram_[a - 0x7800] = v;
    return;
  }
  if (exp_ram_contains(a)) {
    std::size_t offset;
    if (config_.memexp == MemExp::K64) {
      offset = a < 0xC000 ? static_cast<std::size_t>(a - 0x8000)
                          : static_cast<std::size_t>(bank_) * 0x4000 + (a - 0xC000);
    } else {
      offset = static_cast<std::size_t>(a) - ((config_.model == Model::Laser210 || config_.model == Model::VZ200) ? 0x9000
                                                  : config_.model == Model::Laser310 ? 0xB800
                                                                                     : 0x8000);
    }
    if (offset < exp_ram_.size()) exp_ram_[offset] = v;
  }
}

std::uint8_t Machine::in(std::uint16_t port) {
  port = static_cast<std::uint16_t>(port & 0xFF);
  if (config_.disk) {
    switch (port) {
    case 0x11: return disk.read_shifter(now_);
    case 0x12: return disk.read_polling(now_);
    case 0x13: return disk.read_write_protect();
    default: break;
    }
  }
  if (config_.joystick && (port & 0xF0) == 0x20) {
    std::uint8_t data = 0xFF;
    if ((port & 0x01) == 0) data &= joy_ports_[0];
    if ((port & 0x02) == 0) data &= joy_arms_[0];
    if ((port & 0x04) == 0) data &= joy_ports_[1];
    if ((port & 0x08) == 0) data &= joy_arms_[1];
    return data;
  }
  return 0xFF;
}

void Machine::out(std::uint16_t port, std::uint8_t v) {
  port = static_cast<std::uint16_t>(port & 0xFF);
  if (config_.disk && port == 0x10) {
    disk.write_latch(v, now_);
  }
  if (config_.memexp == MemExp::K64 && (port & 0xF0) == 0x70) {
    bank_ = static_cast<std::uint8_t>(v & 0x03);
  }
  if (io_write_hook) io_write_hook(port, v);
}

// ---- input ----

void Machine::clear_keys() { rows_.fill(0xFF); }

void Machine::set_key(int row, int column, bool down) {
  if (row < 0 || row > 7 || column < 0 || column > 5) return;
  if (down) {
    rows_[static_cast<std::size_t>(row)] =
        static_cast<std::uint8_t>(rows_[static_cast<std::size_t>(row)] & ~(1u << column));
  } else {
    rows_[static_cast<std::size_t>(row)] =
        static_cast<std::uint8_t>(rows_[static_cast<std::size_t>(row)] | (1u << column));
  }
}

void Machine::set_joystick(int player, bool up, bool down, bool left, bool right, bool fire, bool fire2) {
  if (player < 0 || player > 1) return;
  std::uint8_t port = 0xFF;
  if (up) port &= ~0x01;
  if (down) port &= ~0x02;
  if (left) port &= ~0x04;
  if (right) port &= ~0x08;
  if (fire) port &= ~0x10;
  joy_ports_[static_cast<std::size_t>(player)] = port;
  joy_arms_[static_cast<std::size_t>(player)] = fire2 ? static_cast<std::uint8_t>(~0x10) : 0xFF;
}

std::uint8_t Machine::keyboard_read(std::uint16_t address) {
  std::uint8_t result = 0x3F;
  for (int i = 0; i < 8; ++i) {
    if ((address & (1u << i)) == 0) {
      result &= rows_[static_cast<std::size_t>(i)];
    }
  }
  // Bit 6 is the cassette comparator: low while the signal is high (MAME's vtech1 keyboard_r).
  if (!deck.playing() || !deck.ear_bit(now_)) {
    result |= 0x40;
  }
  // Bit 7 is the VDG's field sync.
  if (fs_level_) {
    result |= 0x80;
  }
  input_read = true;
  return result;
}

// ---- the latch and sound ----

void Machine::latch_write(std::uint8_t value) { apply_latch(value); }

void Machine::apply_latch(std::uint8_t value) {
  latch_ = value;
  // Bits 3 and 4 are the VDG's A/G and CSS; GM is wired to GM1 (MAME's set_fixed_mode) and INT/EXT is grounded.
  const unsigned mode = (value & 0x08) != 0 ? (0x80u | 0x10u | ((value & 0x10) != 0 ? 0x08u : 0u))
                                            : (0x10u | ((value & 0x10) != 0 ? 0x08u : 0u));
  vdg.set_mode(mode, vdg_time_);
  update_sound();
  if (deck.recording()) {
    deck.record_level((value & 0x04) != 0, now_);
  }
}

void Machine::update_sound() {
  // The speaker is driven in push-pull by bits 0 and 5: either alone gives the full swing, both together none.
  const int level = ((latch_ & 0x01) != 0 ? 1 : 0) - ((latch_ & 0x20) != 0 ? 1 : 0);
  const int sample = level * (32767 / 3) * volume_ / 100;
  if (sample != sound_level_) {
    const auto time = static_cast<std::uint32_t>(now_ - frame_start_);
    synth.add_delta(time, sample - sound_level_, sample - sound_level_);
    sound_level_ = sample;
  }
}

// ---- the VDG ----

void Machine::on_vdg_hs(bool level) {
  if (level) {
    return;
  }
  ++pal_scanline_;
  // Two blocks of 25 blank lines make the 312-line 50 Hz field (the VZ-300 manual's timing: 25 bottom-border
  // lines, 25 inserted, 8, 25 inserted, then the rest of the field).
  if (pal_scanline_ == 254 || pal_scanline_ == 262) {
    pal_count_ = 25;
    vdg.pause();
    pal_rise_at_ = event_now_ + devices::vdg::kHsRisingEdge;
    pal_fall_at_ = event_now_ + kLineTicks;
  }
  fetch_count_ = 0;
}

void Machine::pal_hs_fall(std::int64_t at) {
  static const std::array<std::uint8_t, kLineTicks + 8> kBlank = [] {
    std::array<std::uint8_t, kLineTicks + 8> line{};
    line.fill(kBlack);
    return line;
  }();
  on_vdg_render_line(kBlank.data());
  if (--pal_count_ == 0) {
    vdg.unpause(at);
  } else {
    pal_rise_at_ = at + devices::vdg::kHsRisingEdge;
    pal_fall_at_ = at + kLineTicks;
  }
}

void Machine::on_vdg_fs(bool level) {
  fs_level_ = level;
  update_irq();
  if (level) {
    field_done_ = true;
    out_line_ = 0;
    pal_scanline_ = 0;
  }
}

void Machine::update_irq() {
  // The field sync drives the Z80's /INT through an inverter (MAME's fsync_wr_callback().invert()): the interrupt
  // is asserted while FS is low (the bottom border and the vertical retrace).
  cpu.FlagI = !fs_level_;
}

void Machine::on_vdg_fetch(int nbytes, std::uint16_t* dest) {
  const unsigned line = vdg.scanline();
  if (line < static_cast<unsigned>(devices::vdg::kActiveAreaStart) ||
      line >= static_cast<unsigned>(devices::vdg::kActiveAreaEnd)) {
    for (int i = 0; i < nbytes; ++i) dest[i] = 0xFF;
    return;
  }
  const int active = static_cast<int>(line) - devices::vdg::kActiveAreaStart;
  const int lines_per_row = (latch_ & 0x08) != 0 ? 3 : 12;  // graphics: 3 lines a pixel row; text: 12 a character row
  const int row = active / lines_per_row;
  const int base = (row * 32) & 0x7FF;
  for (int i = 0; i < nbytes; ++i) {
    const std::uint8_t v = vram_[static_cast<std::size_t>((base + fetch_count_ + i) & 0x7FF)];
    // Bits 6 and 7 of the video RAM are the VDG's INV and A/S inputs (MAME's vram_r).
    dest[i] = static_cast<std::uint16_t>(v | ((v & 0xC0) << 2));
  }
  fetch_count_ += nbytes;
}

void Machine::on_vdg_render_line(const std::uint8_t* colours) {
  const int y = out_line_ - kPictureTop;
  ++out_line_;
  if (!render_ || y < 0 || y >= kPictureHeight) {
    return;
  }
  std::uint32_t* row = picture_.data() + static_cast<std::size_t>(y) * kPictureWidth;
  std::uint8_t* colour_row = picture_colours_.data() + static_cast<std::size_t>(y) * kPictureWidth;
  const std::uint8_t* src = colours + kPictureLeft;
  for (int x = 0; x < kPictureWidth; ++x) {
    const std::uint8_t colour = src[x] & 0x0F;
    row[x] = palette_[colour];
    colour_row[x] = colour;
  }
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("VTechMachine", 1, [&] {
    ar.sync("now", now_);
    ar.sync("vdg_time", vdg_time_);
    ar.sync("frame_start", frame_start_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    ar.sync("frame_count", frame_count);
    ar.sync("field_done", field_done_);
    ar.sync("latch", latch_);
    ar.sync("bank", bank_);
    ar.sync("fs_level", fs_level_);
    ar.sync("pal_scanline", pal_scanline_);
    ar.sync("pal_count", pal_count_);
    ar.sync("pal_rise_at", pal_rise_at_);
    ar.sync("pal_fall_at", pal_fall_at_);
    ar.sync("event_now", event_now_);
    ar.sync("fetch_count", fetch_count_);
    ar.sync("out_line", out_line_);
    ar.sync("sound_level", sound_level_);
    ar.sync("volume", volume_);
    ar.sync_array("vram", std::span(vram_));
    ar.sync_vector("base_ram", base_ram_);
    ar.sync_vector("exp_ram", exp_ram_);
    ar.sync_array("rows", std::span(rows_));
    ar.sync_array("joy_ports", std::span(joy_ports_));
    ar.sync_array("joy_arms", std::span(joy_arms_));
    cpu.sync_state(ar);
    vdg.sync_state(ar);
    disk.sync_state(ar);
    deck.sync_state(ar);
    synth.sync_state(ar);
    if (ar.is_reading()) {
      update_irq();
      update_sound();
      event_now_ = vdg_time_;
    }
  });
}

} // namespace vitrine::cores::vtech
