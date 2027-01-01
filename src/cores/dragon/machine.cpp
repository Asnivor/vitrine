// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a src/dragon/dragon.c, dragon32.c, dragon64.c, dragonpro.c, coco.c, src/vdg_pal.c,
// src/sound.c, src/dragondos.c, src/rsdos.c,
// src/ram.c (the power-on pattern), src/vdg_palette.c (the Dragon 64's measured palette) and src/tape.c (its fast
// loading: the ROM's BITIN and CBIN run outside the CPU) (XRoar, a Dragon/Tandy
// CoCo emulator, GPL-3.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "cores/dragon/machine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/least.h"

namespace vitrine::cores::dragon {

using devices::Pia6821;

// ---- the links ----

std::uint8_t CpuLink::read(std::uint16_t a) {
  if (m->mem_access_hook && m->cpu.data_cycle()) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->cpu_cycle(true, a, 0);
}
void CpuLink::write(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  (void)m->cpu_cycle(false, a, v);
}
void CpuLink::instruction_start(std::uint16_t pc) { m->on_instruction(pc); }
void CpuLink::interrupt_taken(std::uint16_t) { m->on_interrupt(); }

void VdgLink::vdg_hs(bool level) { m->on_vdg_hs(level); }
void VdgLink::vdg_fs(bool level) { m->on_vdg_fs(level); }
void VdgLink::vdg_fetch(int nbytes, std::uint16_t* dest) { m->on_vdg_fetch(nbytes, dest); }
void VdgLink::vdg_render_line(unsigned, const std::uint8_t* colours) { m->on_vdg_render_line(colours); }

namespace {

// The VDG's colours as measured on a real Dragon 64 (XRoar's vdg_palette.c "dragon64": the luma and the two
// chroma voltages), and the data sheet's typical values.
struct VdgVoltages {
  double y, chb, b, a;
};
struct VdgPalette {
  double blank_y, white_y;
  std::array<VdgVoltages, 12> c;
};
constexpr VdgPalette kDragon64Palette = {0.725,
                                         0.430,
                                         {{{0.525, 1.42, 0.87, 0.94},
                                           {0.430, 1.40, 0.86, 1.41},
                                           {0.615, 1.38, 1.71, 1.38},
                                           {0.615, 1.34, 1.28, 1.83},
                                           {0.430, 1.35, 1.28, 1.35},
                                           {0.525, 1.36, 1.29, 0.96},
                                           {0.525, 1.37, 1.70, 1.77},
                                           {0.525, 1.40, 0.85, 1.86},
                                           {0.680, 1.35, 1.28, 1.35},
                                           {0.680, 1.42, 0.87, 0.94},
                                           {0.680, 1.40, 0.85, 1.86},
                                           {0.430, 1.40, 0.85, 1.86}}}};
constexpr VdgPalette kIdealPalette = {0.770,
                                      0.420,
                                      {{{0.540, 1.50, 1.00, 1.00},
                                        {0.420, 1.50, 1.00, 1.50},
                                        {0.650, 1.50, 2.00, 1.50},
                                        {0.650, 1.50, 1.50, 2.00},
                                        {0.420, 1.50, 1.50, 1.50},
                                        {0.540, 1.50, 1.50, 1.00},
                                        {0.540, 1.50, 2.00, 2.00},
                                        {0.540, 1.50, 1.00, 2.00},
                                        {0.720, 1.50, 1.50, 1.50},
                                        {0.720, 1.50, 1.00, 1.00},
                                        {0.720, 1.50, 1.00, 2.00},
                                        {0.420, 1.50, 1.00, 2.00}}}};

std::uint32_t rgb_of(const VdgPalette& p, const VdgVoltages& v) {
  // Y' from the luma voltage (blank black, the white level white); B'-Y' and R'-Y' from the chroma voltages
  // against the reference (the LM1889's conversion gain of 0.6), as XRoar does; then BT.601 to R'G'B' and the
  // PAL CRT's gamma (2.8) to sRGB's (2.2).
  const double y = (p.blank_y - v.y) / (p.blank_y - p.white_y);
  const double b_y = (v.b - v.chb) * 0.6;
  const double r_y = (v.a - v.chb) * 0.6;
  double r = y + r_y;
  double b = y + b_y;
  double g = (y - 0.299 * r - 0.114 * b) / 0.587;
  auto to8 = [](double c) {
    c = std::clamp(c, 0.0, 1.0);
    c = std::pow(c, 2.8 / 2.2);
    return static_cast<std::uint32_t>(std::lround(c * 255.0));
  };
  return 0xFF000000u | (to8(r) << 16) | (to8(g) << 8) | to8(b);
}

// The output's levels (XRoar's sound.c, measured on a real Dragon, in millivolts of 4.7 V full scale) by source
// (DAC, tape, cartridge, none) and the single-bit sound (disabled, enabled low, enabled high).
constexpr int kMaxMv = 4700;
constexpr int kSourceGain[4][3] = {{4500, 2840, 3400}, {500, 400, 500}, {4700, 2840, 3400}, {0, 0, 0}};
constexpr int kSourceOffset[4][3] = {{200, 180, 1300}, {2050, 1600, 2350}, {0, 180, 1300}, {0, 0, 0}};
constexpr int kSingleBitOffset[3] = {0, 0, 3900};

// The Professional's sound chip runs at 1 MHz (XRoar's dragonpro.c).
constexpr int kPsgHz = 1'000'000;

} // namespace

Machine::Machine(Config config)
    : deck(*this, static_cast<double>(tick_hz_of(config.model)) / 3'500'000.0),
      cpu(cpu_link),
      vdg(vdg_link),
      gime(config.model == Model::CoCo3PAL),
      config_(std::move(config)) {
  cpu_link.m = this;
  vdg_link.m = this;
  config_.rom0.resize(coco3() ? 0x8000 : 0x4000, 0xFF);
  if (dragon64()) {
    config_.rom1.resize(0x4000, 0xFF);
  }
  if (professional()) {
    // the boot ROM's 8K answers through the whole 16K
    config_.rom1.resize(0x2000, 0xFF);
    const std::vector<std::uint8_t> boot = config_.rom1;
    config_.rom1.insert(config_.rom1.end(), boot.begin(), boot.end());
    psg.set_variant(devices::Ay3891x::Variant::AY_3_8912);
    psg.set_pan(devices::Ay3891x::Pan::Mono);
    psg.init_variable(kPsgHz, static_cast<int>(tick_hz()));
  }
  if (config_.model == Model::Dragon200E) {
    config_.chargen.resize(0x1000, 0xFF);
  }
  if (!config_.upper_rom.empty()) {
    config_.upper_rom.resize(0x1000, 0xFF);
  }
  if (!config_.cart_rom.empty() && !coco3()) {
    // a cartridge smaller than its 16K window appears again through the rest (a 4K or 8K ROM sees only the low
    // address lines); one between sizes is padded to the next power of two first
    std::size_t size = 0x1000;
    while (size < config_.cart_rom.size() && size < 0x4000) size <<= 1;
    config_.cart_rom.resize(size, 0xFF);
    while (config_.cart_rom.size() < 0x4000) {
      const std::vector<std::uint8_t> copy = config_.cart_rom;
      config_.cart_rom.insert(config_.cart_rom.end(), copy.begin(), copy.end());
    }
  }
  if (coco3()) {
    // the CoCo 3's RAM: one flat 128K or 512K that the GIME's MMU maps in 8K blocks
    ram[0].assign(static_cast<std::size_t>(config_.ram_kb) * 1024, 0);
    gime.connect(ram[0].data(), ram[0].size(), config_.rom0.data(),
                 config_.cart_rom.empty() ? nullptr : config_.cart_rom.data(), config_.cart_rom.size());
  } else {
    // the RAM's organisation: the Dragon 32's 32K (4532s: 15 address bits, 8 row bits), the Dragon 64's 64K (4164s)
    const int addr_bits = config_.ram_kb >= 64 ? 16 : 15;
    const int row_bits = 8;
    ram_row_mask_ = (1u << row_bits) - 1;
    ram_col_mask_ = (1u << (addr_bits - row_bits)) - 1;
    ram_col_shift_ = static_cast<unsigned>(row_bits);
    ram[0].assign(static_cast<std::size_t>(1) << addr_bits, 0);
  }

  fdc.drives = {&drives_[0], &drives_[1], &drives_[2], &drives_[3]};
  if (config_.cart == CartKind::RsDos) {
    fdc.set_1793(true);
  } else {
    fdc.set_2797(true);
  }
  fdc.host = this;
  fdc.configure_timing(tick_hz());
  for (auto& d : drives_) {
    d.configure_timing(tick_hz());
  }

  synth.set_rates(static_cast<double>(tick_hz()), 48000.0);
  printed.reserve(kPrintedRoom);
  if (config_.printer && (coco() || coco3())) {
    serial_printer_ = std::make_unique<devices::SerialPrinter>(static_cast<std::uint32_t>(tick_hz()), 600);
  }
  picture_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, 0xFF000000u);
  colours_.assign(picture_.size(), static_cast<std::uint8_t>(devices::Vdg6847Colour::Black));
  set_palette(0);
  set_volume(volume_);
  power_on();
}

void Machine::set_palette(int which) {
  const auto& p = which == 1 ? kIdealPalette : kDragon64Palette;
  for (int i = 0; i < devices::kVdgColours; ++i) {
    const auto& v = p.c[static_cast<std::size_t>(i)];
    palette_[static_cast<std::size_t>(i)] = rgb_of(p, v);
    ybr_[static_cast<std::size_t>(i)] = {static_cast<float>((p.blank_y - v.y) / (p.blank_y - p.white_y)),
                                         static_cast<float>((v.b - v.chb) * 0.6), static_cast<float>((v.a - v.chb) * 0.6)};
  }
  ybr_[static_cast<std::size_t>(devices::kVdgColours)] = {};
  for (std::size_t i = devices::kVdgColours; i < palette_.size(); ++i) {
    palette_[i] = 0xFF000000u;
  }
}

// ---- power and reset ----

void Machine::fill_power_on_ram() {
  // XRoar's "pattern": blocks of four bytes alternating &00 and &FF, the pattern restarting each 256 bytes
  for (auto& bank : ram) {
    unsigned val = 0x00;
    for (std::size_t loc = 0; loc + 3 < bank.size(); loc += 4) {
      std::memset(bank.data() + loc, static_cast<int>(val), 4);
      if ((loc & 0xFF) != 0) {
        val ^= 0xFF;
      }
    }
  }
}

void Machine::reset_chips() {
  pia0.reset();
  pia1.reset();
  pia2.reset();
  // the PIAs' wiring: nothing driven from outside (inputs read high), then each machine's own
  pia0.b.in_source = pia1.b.in_source = 0;
  pia0.a.in_sink = pia0.b.in_sink = 0xFF;
  pia1.a.in_sink = pia1.b.in_sink = 0xFF;
  // the printer's BUSY (PB0): pulled up, so busy with no printer; a printer that is ready holds it low. The CoCo's
  // serial printer is on the same pin, and BASIC waits for it to go low as well
  pia1.b.in_source |= 0x01;
  if (config_.printer) {
    pia1.b.in_sink = static_cast<std::uint8_t>(pia1.b.in_sink & ~0x01);
  }
  pia1.set_cx1(pia1.a, true, now_);  // ACK idle (high)
  ack_clear_at_ = Pia6821::kNever;
  if (serial_printer_) {
    serial_printer_->power_on();
  }
  if (has_acia()) {
    pia1.b.in_source |= 0x04;  // PB2 pulled up: ROMSEL (32K BASIC until the program drives it low)
  } else if (coco() || coco3()) {
    // a 64K CoCo links PIA0 PB6 to PIA1 PB2 (keyboard_update and PIA1's reads follow it); no Centronics port (the
    // CoCo 3's RAM size strap reads the same line)
  } else {
    pia1.b.in_sink = static_cast<std::uint8_t>(pia1.b.in_sink & ~0x04);  // PB2 low: 64K-type RAM fitted
  }
  pia0.update_a();
  pia0.update_b();
  pia1.update_a();
  pia1.update_b();
  if (has_dos()) {
    fdc.reset();
    if (rsdos()) {
      rs_latch(0);
    } else if (dragondos()) {
      dos_latch(0);
    }
  }
  if (coco3()) {
    gime.reset(now_);
  } else {
    sam.reset();
    vdg.reset(now_);
  }
  cpu.reset();
  acia.reset();
  if (has_acia()) {
    const bool nobody = !config_.printer; // the lines are low when something answers
    acia.set_cts(nobody);
    acia.set_dsr(nobody);
    acia.set_dcd(nobody);
  }
  if (professional()) {
    psg.update(synth, psg_time());
    psg.reset();
    psg_bus_ = -1;
    psg_port_changed(true);
    pia2_changed();
  }
  pal_scanline_ = 0;
  pal_count_ = 0;
  pal_rise_at_ = pal_fall_at_ = Pia6821::kNever;
  pia0_changed();
  pia1_changed();
  reschedule();
}

void Machine::power_on() {
  fill_power_on_ram();
  cpu.power_on();
  bus_ = 0xFF;
  motor_ = false;
  cart_line_ = false;
  reset_chips();
}

void Machine::reset_button() { reset_chips(); }

// ---- time ----

void Machine::reschedule() {
  // the CoCo 3 has no VDG (the GIME makes its video, its HS and its field sync); the others have no GIME
  const std::int64_t video_event = coco3() ? gime.next_event() : vdg.next_event();
  next_event_ = least(video_event, pal_rise_at_, pal_fall_at_, ack_clear_at_, pia0.next_event(), pia1.next_event(),
                      pia2.next_event());
}

void Machine::run_events_at(std::int64_t t) {
  // the earliest first; at one time: the video chip, the PAL circuit, then the PIAs
  if (coco3() && gime.next_event() == t) {
    run_gime_event(t);
  } else if (!coco3() && vdg.next_event() == t) {
    vdg.run_event(t);
  } else if (pal_rise_at_ == t) {
    pal_rise_at_ = Pia6821::kNever;
    dragon_hs(true);  // (the PAL circuit's own HS: the VDG is stopped)
  } else if (pal_fall_at_ == t) {
    pal_fall_at_ = Pia6821::kNever;
    pal_hs_fall(t);
  } else if (ack_clear_at_ == t) {
    ack_clear_at_ = Pia6821::kNever;
    pia1.set_cx1(pia1.a, true, t);  // ACK (active low on CA1) over
  } else {
    if (pia0.next_event() == t) {
      pia0.run_events(t);
      pia0_changed();
    }
    if (pia1.next_event() == t) {
      pia1.run_events(t);
      pia1_changed();
    }
    if (pia2.next_event() == t) {
      pia2.run_events(t);
      pia2_changed();
    }
  }
  reschedule();
}

void Machine::advance(int ticks) {
  const std::int64_t target = now_ + ticks;
  while (next_event_ <= target) {
    now_ = next_event_;
    run_events_at(now_);
  }
  now_ = target;
  if (has_dos()) {
    // while a command runs (or a line is raised) it is clocked every cycle, its DRQs and INTRQ on time; idle, in
    // batches (only its index pulses and motor time-out go on), which saves a sixth of the machine's time
    fdc_pending_ += ticks;
    if (fdc.busy() || fdc.drq() || fdc.intrq() || fdc_pending_ >= 4096) {
      fdc_catch_up();
    }
  }
}

void Machine::execute_frame(bool render) {
  render_ = render;
  if (coco3()) {
    gime.set_render(render);
  }
  printed.clear();
  if (serial_printer_) {
    serial_printer_->clear_printed();
  }
  field_done_ = false;
  frame_start_ = now_;
  // a frame ends at the field sync; a machine whose VDG never syncs (it can't) is cut at two frames' time
  while (!field_done_ && now_ - frame_start_ < 2 * frame_ticks()) {
    cpu.step();
  }
  last_frame_ticks_ = static_cast<int>(now_ - frame_start_);
  if (serial_printer_) {
    serial_printer_->advance(now_);
    const auto& received = serial_printer_->printed();
    const auto n = std::min(received.size(), kPrintedRoom - printed.size());
    printed.insert(printed.end(), received.begin(), received.begin() + static_cast<std::ptrdiff_t>(n));
  }
  if (config_.printer && has_acia()) {
    const auto n = std::min(acia.sent.size(), kPrintedRoom - printed.size());
    printed.insert(printed.end(), acia.sent.begin(), acia.sent.begin() + static_cast<std::ptrdiff_t>(n));
  }
  acia.sent.clear();
  ++frame_count;
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  if (professional()) {
    psg.end_frame(synth, last_frame_ticks_);
    frame_start_ = now_;  // (a reset before the next frame starts is at its beginning)
  }
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_ticks_));
}

// ---- the bus ----

std::uint8_t* Machine::ram_at(int bank, unsigned row, unsigned col) {
  auto& b = ram[static_cast<std::size_t>(bank)];
  if (b.empty()) {
    return nullptr;
  }
  const unsigned i = (row & ram_row_mask_) | ((col & ram_col_mask_) << ram_col_shift_);
  return &b[i % b.size()];
}
const std::uint8_t* Machine::ram_at(int bank, unsigned row, unsigned col) const {
  const auto& b = ram[static_cast<std::size_t>(bank)];
  if (b.empty()) {
    return nullptr;
  }
  const unsigned i = (row & ram_row_mask_) | ((col & ram_col_mask_) << ram_col_shift_);
  return &b[i % b.size()];
}

std::uint8_t Machine::cpu_cycle(bool rnw, std::uint16_t a, std::uint8_t d) {
  if (coco3()) {
    return cpu_cycle_coco3(rnw, a, d);
  }
  if (devices::Mc6883::display_register(rnw, a)) {
    vdg.update(now_);  // the display so far, before its base or mode changes
  }
  const int ticks = sam.mem_cycle(rnw, a);
  advance(ticks);
  cpu.irq = pia0.irqa() || pia0.irqb();
  cpu.firq = pia1.irqa() || pia1.irqb() || pia2.irqa() || pia2.irqb();

  std::uint8_t dread = 0xFF;
  if (sam.nWE) {
    if (sam.RAS0) {
      if (const auto* p = ram_at(0, sam.Zrow, sam.Zcol)) dread = *p;
    }
    if (sam.RAS1) {
      if (const auto* p = ram_at(1, sam.Zrow, sam.Zcol)) dread = *p;
    }
  }
  if (!rnw) {
    bus_ = d;
  }
  // the Dragon 32's PIAs answer anywhere in their 32 bytes; the Dragon 64 decodes A2 (its ACIA sits there)
  const bool relaxed = !has_acia();  // (the Dragon 32 and the CoCo)
  const unsigned pia1_select = professional() ? 0x0C : 0x04;  // (the Professional's modem sits at &FF28)
  if (rnw) {
    switch (sam.S) {
    case 0: bus_ = dread; break;
    case 1:
    case 2: bus_ = (rom1_selected_ ? config_.rom1 : config_.rom0)[a & 0x3FFF]; break;
    case 3:
      if (a >= 0xF000 && !config_.upper_rom.empty()) {
        bus_ = config_.upper_rom[a & 0x0FFF];
      } else if (config_.cart != CartKind::None && !config_.cart_rom.empty()) {
        bus_ = config_.cart_rom[a & 0x3FFF];
      }
      break;
    case 4:
      if (relaxed || (a & 4) == 0) {
        const int reg = a & 3;
        if (reg == 0 && (pia0.a.control & 0x04) != 0) {
          keyboard_update();
          joystick_update();
          input_read = true;
        } else if (reg == 2 && (pia0.b.control & 0x04) != 0) {
          keyboard_update();
        }
        bus_ = pia0.read(reg, now_);
        pia0_changed();
      } else {
        bus_ = acia.read(a & 3);
      }
      break;
    case 5:
      if (relaxed || (a & pia1_select) == 0) {
        const int reg = a & 3;
        if (reg == 0 && (pia1.a.control & 0x04) != 0) {
          // the cassette's comparator (PA0): high in the signal's low half
          const bool level = deck.playing() && motor_ ? deck.ear_bit(now_) : false;
          pia1.a.in_sink = static_cast<std::uint8_t>(level ? (pia1.a.in_sink & ~0x01) : (pia1.a.in_sink | 0x01));
        }
        if (reg == 2 && coco() && (pia1.b.control & 0x04) != 0) {
          // PIA1 PB2 follows PIA0 PB6 (the 64K CoCo's link)
          const bool high = (pia0.b.out_source & pia0.b.out_sink & 0x40) != 0;
          pia1.b.in_source = static_cast<std::uint8_t>(high ? (pia1.b.in_source | 0x04) : (pia1.b.in_source & ~0x04));
          pia1.b.in_sink = static_cast<std::uint8_t>(high ? (pia1.b.in_sink | 0x04) : (pia1.b.in_sink & ~0x04));
        }
        bus_ = pia1.read(reg, now_);
        pia1_changed();
      } else if (professional()) {
        if ((a & 0x04) == 0) {
          bus_ = 0xFF;  // &FF28-&FF2B: the modem, not fitted
        } else if ((a & 0x08) != 0) {
          fdc_catch_up();
          bus_ = fdc.read(~a & 3);  // (its registers run the other way: &FF2C the data, &FF2F the command)
        } else {
          bus_ = pia2.read(a & 3, now_);
          pia2_changed();
          reschedule();
        }
      }
      break;
    case 6:
      if (rsdos()) {
        if ((a & 0x08) != 0) {
          fdc_catch_up();
          bus_ = fdc.read(a & 3);
        }
      } else if (dragondos() && (a & 0x0C) == 0) {
        fdc_catch_up();
        bus_ = fdc.read(a & 3);
        fdc_lines();
      }
      break;
    default: break;
    }
  } else {
    switch (sam.S) {
    case 4:
      if (relaxed || (a & 4) == 0) {
        pia0.write(a & 3, d, now_);
        pia0_changed();
      } else {
        acia.write(a & 3, d);
      }
      if (io_write_hook) io_write_hook(a, d);
      break;
    case 5:
      if (relaxed || (a & pia1_select) == 0) {
        pia1.write(a & 3, d, now_);
        pia1_changed();
      } else if (professional() && (a & 0x04) != 0) {
        if ((a & 0x08) != 0) {
          fdc_catch_up();
          fdc.write(~a & 3, d);
        } else {
          pia2.write(a & 3, d, now_);
          pia2_changed();
          reschedule();
        }
      }
      if (io_write_hook) io_write_hook(a, d);
      break;
    case 6:
      if (rsdos()) {
        if ((a & 0x08) != 0) {
          fdc_catch_up();
          fdc.write(a & 3, d);
        } else {
          fdc_catch_up();
          rs_latch(d);
        }
      } else if (dragondos()) {
        fdc_catch_up();
        if ((a & 0x0C) == 0) {
          fdc.write(a & 3, d);
          fdc_lines();
        } else if ((a & 0x08) != 0) {
          dos_latch(d);
        }
      }
      if (io_write_hook) io_write_hook(a, d);
      break;
    default: break;
    }
    if (!sam.nWE) {
      if (sam.RAS0) {
        if (auto* p = ram_at(0, sam.Zrow, sam.Zcol)) *p = d;
      }
      if (sam.RAS1) {
        if (auto* p = ram_at(1, sam.Zrow, sam.Zcol)) *p = d;
      }
    }
  }
  return bus_;
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if (coco3()) {
    return peek_coco3(a);
  }
  const unsigned s = sam.decode(true, a);
  switch (s) {
  case 0: {
    unsigned row, col;
    bool ras1;
    if (!sam.ram_address(a, row, col, ras1)) return 0xFF;
    const auto* p = ram_at(ras1 ? 1 : 0, row, col);
    return p != nullptr ? *p : 0xFF;
  }
  case 1:
  case 2: return (rom1_selected_ ? config_.rom1 : config_.rom0)[a & 0x3FFF];
  case 3:
    if (a >= 0xF000 && !config_.upper_rom.empty()) {
      return config_.upper_rom[a & 0x0FFF];
    }
    return config_.cart_rom.empty() ? 0xFF : config_.cart_rom[a & 0x3FFF];
  case 4: return pia0.peek(a & 3);
  case 5:
    if (professional() && (a & 0x0C) != 0) {
      return (a & 0x04) == 0 ? 0xFF : (a & 0x08) != 0 ? fdc.peek(~a & 3) : pia2.peek(a & 3);
    }
    return pia1.peek(a & 3);
  case 6: return (dragondos() || rsdos()) && (a & 0x0C) == 0 ? fdc.peek(a & 3) : 0xFF;
  default: return 0xFF;
  }
}

void Machine::poke_ram(std::uint16_t a, std::uint8_t v) {
  if (coco3()) {
    if (auto* p = gime.write_pointer(a)) {
      *p = v;
    }
    return;
  }
  unsigned row, col;
  bool ras1;
  if (sam.ram_address(a, row, col, ras1)) {
    if (auto* p = ram_at(ras1 ? 1 : 0, row, col)) *p = v;
  }
}

// ---- the PIAs' wiring ----

void Machine::clear_keys() {
  std::memset(matrix_.column, 0xFF, sizeof matrix_.column);
  std::memset(matrix_.row, 0xFF, sizeof matrix_.row);
}

void Machine::set_key(int row, int column, bool down) {
  if (row < 0 || row > 6 || column < 0 || column > 7) return;
  if (down) {
    matrix_.column[column] = static_cast<std::uint8_t>(matrix_.column[column] & ~(1u << row));
    matrix_.row[row] = static_cast<std::uint8_t>(matrix_.row[row] & ~(1u << column));
  } else {
    matrix_.column[column] = static_cast<std::uint8_t>(matrix_.column[column] | (1u << row));
    matrix_.row[row] = static_cast<std::uint8_t>(matrix_.row[row] | (1u << column));
  }
}

void Machine::keyboard_update() {
  // the fire buttons pull rows 0 and 1 low (the right joystick's PA0, the left's PA1)
  const unsigned buttons = ~((fire[0] ? 1u : 0u) | (fire[1] ? 2u : 0u)) & 0xFF;
  MatrixState s{pia0.a.out_sink, static_cast<std::uint8_t>(pia0.a.out_sink & buttons), pia0.b.out_source,
                pia0.b.out_sink};
  read_matrix(matrix_, s);
  pia0.a.in_sink = static_cast<std::uint8_t>((pia0.a.in_sink & 0x80) | (s.row_sink & 0x7F));
  pia0.b.in_source = s.col_source;
  pia0.b.in_sink = s.col_sink;
  if (coco() || coco3()) {
    // PIA0 PB6 follows PIA1 PB2 (the 64K CoCo's link; the CoCo 3's RAM size strap)
    const bool high = (pia1.b.out_source & pia1.b.out_sink & 0x04) != 0;
    pia0.b.in_source = static_cast<std::uint8_t>(high ? (pia0.b.in_source | 0x40) : (pia0.b.in_source & ~0x40));
    pia0.b.in_sink = static_cast<std::uint8_t>(high ? (pia0.b.in_sink | 0x40) : (pia0.b.in_sink & ~0x40));
  }
}

void Machine::joystick_update() {
  // The comparator: the joystick's pot against the DAC (PIA1 PA2-7), the port picked by PIA0 CB2 (0 right, 1
  // left) and the axis by CA2 (0 X, 1 Y).
  const int port = pia0.cb2() ? 1 : 0;
  const int axis = pia0.ca2() ? 1 : 0;
  const int dac = (((pia1.a.out_sink & 0xFC) | 2) << 8);
  const int pot = joystick[static_cast<std::size_t>(port)][static_cast<std::size_t>(axis)] * 257;
  if (pot >= dac) {
    pia0.a.in_sink |= 0x80;
  } else {
    pia0.a.in_sink &= 0x7F;
  }
}

void Machine::pia0_changed() { update_sound(); }

void Machine::pia1_changed() {
  // PA2-7 the DAC (sound, the joystick comparator, the cassette output), PA1 the printer's strobe (the CoCo's
  // RS-232 output) or the Dragon's Centronics strobe
  if (!coco() && !coco3()) {
    printer_strobe((pia1.value_a() & 0x02) != 0);
  }
  if (serial_printer_) {
    serial_printer_->line(now_, (pia1.value_a() & 0x02) != 0);
  }
  if (config_.auto_tape) {
    set_motor(pia1.ca2());
  } else {
    motor_ = pia1.ca2();
  }
  // Recording (decision 20): the cassette's output is the DAC's, through a filter; the ROM's CSAVE writes each cycle
  // as a sine from the DAC's steps, so the tape's level is the DAC above or below its middle.
  if (deck.recording()) {
    deck.record_level((pia1.value_a() & 0xFC) >= 0x80, now_);
  }
  // PB2: the Dragon 64's ROM select (low: the 64K-mode BASIC)
  if (dragon64()) {
    rom1_selected_ = (pia1.value_b() & 0x04) == 0;
  }
  update_vdg_mode();
  update_sound();
}

void Machine::update_vdg_mode() {
  unsigned vmode = (pia1.b.out_source & pia1.b.out_sink) & 0xF8u;
  if (vmode != vdg_mode_) {
    if (coco3()) {
      gime.set_vdg_mode(vmode);  // the CoCo 1/2's video, as the GIME makes it
    } else {
      vdg.set_mode(vmode, now_);  // (which draws the line so far in the old mode: vdg_mode_ still has it)
    }
    vdg_mode_ = vmode;
  }
}

void Machine::update_sound() {
  // the multiplexer: PIA0 CB2 and CA2 pick the source (DAC, tape, cartridge, none), PIA1 CB2 enables it; the
  // single-bit sound (PIA1 PB1) adds its own level when it is an output
  const unsigned source = (pia0.cb2() ? 2u : 0u) | (pia0.ca2() ? 1u : 0u);
  const bool mux_enabled = pia1.cb2();
  const bool sbs_enabled = (pia1.b.direction & 0x02) != 0;
  const bool sbs_level = (pia1.b.out_source & pia1.b.out_sink & 0x02) != 0;
  const unsigned sindex = sbs_enabled ? (sbs_level ? 2 : 1) : 0;
  if (professional()) {
    // the sound chip is the multiplexer's fourth input
    const bool heard = mux_enabled && source == 3;
    if (heard != psg_heard_) {
      psg.update(synth, psg_time());
      psg.set_output_connected(heard);
      psg_heard_ = heard;
    }
  }
  int mv;
  if (mux_enabled) {
    int raw = 0;  // 0-1000
    switch (source) {
    case 0: raw = ((pia1.value_a() & 0xFC) >> 2) * 1000 / 63; break;  // the DAC
    case 1: raw = tape_audio_ * 1000; break;
    default: raw = 0; break;  // (no cartridge sound; none)
    }
    mv = raw * kSourceGain[source][sindex] / 1000 + kSourceOffset[source][sindex];
  } else {
    mv = sbs_enabled ? kSingleBitOffset[sindex] : 0;
  }
  // into the synth: full scale a third of the 16-bit range at volume 100, as the other cores' sources
  const int level = mv * ((32767 / 3) / 100) * volume_ / kMaxMv;
  if (level != sound_level_) {
    const auto t = static_cast<std::uint32_t>(now_ - frame_start_);
    synth.add_delta(t, level - sound_level_, level - sound_level_);
    sound_level_ = level;
  }
}

void Machine::set_motor(bool on) {
  if (on == motor_) return;
  motor_ = on;
  if (deck.recording()) {
    return;  // RECORD held down: the deck records until STOP (the motor's gaps as silence)
  }
  if (on) {
    deck.play();
  } else {
    deck.stop(false);  // (the gap between blocks is kept for when it starts again)
  }
}

void Machine::printer_strobe(bool level) {
  // A Centronics printer takes the byte on PIA0's port B (the keyboard's columns) as the strobe (PIA1 PA1) rises,
  // and acknowledges it with a 7 us pulse on ACK (PIA1 CA1), as XRoar's printer does.
  if (level == printer_strobe_) return;
  printer_strobe_ = level;
  if (!level || !config_.printer) return;
  if (printed.size() < kPrintedRoom) {
    printed.push_back(pia0.value_b());
  }
  pia1.set_cx1(pia1.a, false, now_);
  ack_clear_at_ = now_ + 100;  // 7 us
  reschedule();
}

// ---- the VDG and the PAL circuit ----

void Machine::line_chores() {
  // the cassette's signal into the sound mux, and an autorunning cartridge's CART, once a line
  if (deck.playing() && motor_) {
    const int t = deck.ear_bit(now_) ? 1 : 0;
    if (t != tape_audio_) {
      tape_audio_ = t;
      update_sound();
    }
  }
  if (config_.cart_autorun) {
    cart_line_ = !cart_line_;
    pia1.set_cx1(pia1.b, cart_line_, now_);
  }
}

void Machine::dragon_hs(bool level) {
  pia0.set_cx1(pia0.a, level, now_);
  sam.vdg_hsync(level);
}

void Machine::on_vdg_hs(bool level) {
  dragon_hs(level);
  if (!level) {
    line_chores();
    // the PAL circuit counts lines from FS and stops the VDG twice a frame for 25 lines (the Dragons')
    if (!pal_circuit()) {
      reschedule();
      return;
    }
    ++pal_scanline_;
    if (pal_scanline_ == 262 || pal_scanline_ == 254) {
      pal_count_ = 25;
    }
    if (pal_count_ > 0) {
      vdg.pause();
      pal_rise_at_ = now_ + devices::vdg::kHsRisingEdge;
      pal_fall_at_ = now_ + kLineTicks;
    }
  }
  reschedule();
}

void Machine::pal_hs_fall(std::int64_t at) {
  // an inserted line: black, with HS (the Dragon 64's circuit inhibits it)
  static const std::array<std::uint8_t, kLineTicks + 8> kBlank = [] {
    std::array<std::uint8_t, kLineTicks + 8> b{};
    b.fill(static_cast<std::uint8_t>(devices::Vdg6847Colour::Black));
    return b;
  }();
  on_vdg_render_line(kBlank.data());
  if (!has_acia()) {
    dragon_hs(false);
  }
  line_chores();
  if (--pal_count_ == 0) {
    vdg.unpause(at);
  } else {
    pal_rise_at_ = has_acia() ? Pia6821::kNever : at + devices::vdg::kHsRisingEdge;
    pal_fall_at_ = at + kLineTicks;
  }
  reschedule();
}

void Machine::on_vdg_fs(bool level) {
  pia0.set_cx1(pia0.b, level, now_);
  sam.vdg_fsync(level);
  if (level) {
    pal_scanline_ = 0;
    out_line_ = 0;
    field_done_ = true;
  }
  reschedule();
}

void Machine::on_vdg_fetch(int nbytes, std::uint16_t* dest) {
  // GM0 drives INT/EXT; D7 and D6 drive A/S and INV
  const auto attr = static_cast<std::uint16_t>((pia1.value_b() & 0x10) << 6);
  const bool spanish_text = config_.model == Model::Dragon200E && (vdg_mode_ & 0x80) == 0;
  while (nbytes > 0) {
    const int n = sam.vdg_bytes(nbytes);
    for (int i = 0; i < n; ++i) {
      // consecutive bytes from the SAM's address: its column advances with the low bits
      const unsigned off = static_cast<unsigned>(i);
      const unsigned row = sam.Vrow + off;
      const auto* p = ram_at(0, row, sam.Vcol);
      const std::uint8_t byte = p != nullptr ? *p : 0xFF;
      if (spanish_text) {
        // D7 is semigraphics as ever; the other 128 codes are looked up in the character ROM, by GM0's half of it and
        // the row, and reach the VDG as external characters, INV tied high (the board's link LK1)
        const unsigned glyph = (vdg.row << 8) | ((vdg_mode_ & 0x10) << 3) | (byte & 0x7Fu);
        *dest++ = (byte & 0x80) != 0 ? static_cast<std::uint16_t>(0x200 | byte)
                                     : static_cast<std::uint16_t>(0x500 | config_.chargen[glyph & 0x0FFF]);
        continue;
      }
      std::uint16_t v = static_cast<std::uint16_t>(byte | attr);
      v = static_cast<std::uint16_t>(v | ((v & 0xC0) << 2));
      *dest++ = v;
    }
    nbytes -= n;
  }
}

void Machine::on_vdg_render_line(const std::uint8_t* colours) {
  const int y = out_line_ - (pal_circuit() ? kPictureTop : kNtscPictureTop);
  ++out_line_;
  if (!render_ || y < 0 || y >= picture_height()) {
    return;
  }
  std::uint32_t* row = picture_.data() + static_cast<std::size_t>(y) * kPictureWidth;
  const std::uint8_t* src = colours + kPictureLeft;
  std::memcpy(colours_.data() + static_cast<std::size_t>(y) * kPictureWidth, src, kPictureWidth);
  for (int x = 0; x < kPictureWidth; ++x) {
    row[x] = palette_[src[x] & 15];
  }
}

void Machine::on_instruction(std::uint16_t pc) {
  if (step_hook) {
    step_hook(pc, interrupt_pending_);
  }
  interrupt_pending_ = false;
  // the ROM reads tape with interrupts masked (ORCC #&50)
  if (config_.accelerate_loaders && motor_ && deck.playing() && !deck.recording() && (cpu.CC & 0x50) == 0x50) {
    accelerate_tape(pc);
  }
}

// ---- loader acceleration (docs/dragon.md) ----
//
// XRoar's fast loading: on entry to BASIC's BITIN (a bit) or CBIN (a byte) the routine is run outside the CPU, as
// the ROM would run it: its pulse-width count kept in the same direct-page bytes, its flags and A left as the ROM
// leaves them, and the tape moved on by the CPU cycles the routine would have taken. Then the ROM's RTS. The
// machine's own clock doesn't move: to it the tape played faster. Only where the bytes are BITIN's and CBIN's
// (the Dragon 32's and both of the Dragon 64's BASICs, Color BASIC 1.0-1.2), and only with interrupts masked.

namespace {

struct TapeRom {
  std::uint8_t pwcount, bcount, bphase, minpw1200, maxpw1200, mincw1200;
};
constexpr TapeRom kDragonTapeRom{0x82, 0x83, 0x84, 0x93, 0x94, 0x92};
constexpr TapeRom kCocoTapeRom{0x83, 0x82, 0x84, 0x91, 0x90, 0x8F};

constexpr std::uint8_t kC = 0x01, kV = 0x02, kZ = 0x04, kN = 0x08;
constexpr std::int64_t kTicksPerCycle = 16;  // a CPU cycle at the SAM's slow rate, at which the ROM reads tape
constexpr std::int64_t kGiveUpTicks = 14'000'000;  // a routine still waiting after a second of tape: no tape there

// The routines are known by their bytes wherever they are (the Dragon 64's 64K-mode BASIC has them at &BCAA and
// &BCB2, the Dragon 32's and the 32K mode's at &BDA5 and &BDAD, Color BASIC's at &A755 and &A749), and the
// direct-page addresses in them say whose layout it is.
const TapeRom* tape_rom_at(const Machine& m, std::uint16_t pc, bool& cbin) {
  const auto at = [&](int i) { return m.peek(static_cast<std::uint16_t>(pc + i)); };
  const std::uint8_t op = at(0);
  if (op != 0x8D && op != 0x86) {
    return nullptr;  // (the common case, cheaply)
  }
  for (const TapeRom* r : {&kDragonTapeRom, &kCocoTapeRom}) {
    // BITIN: BSR wait_2p : LDB <pwcount : DECB : CMPB <mincw1200 : RTS
    if (op == 0x8D && at(2) == 0xD6 && at(3) == r->pwcount && at(4) == 0x5A && at(5) == 0xD1 && at(6) == r->mincw1200 &&
        at(7) == 0x39) {
      cbin = false;
      return r;
    }
    // CBIN: LDA #8 : STA <bcount : loop: BSR BITIN : RORA : DEC <bcount : BNE loop
    if (op == 0x86 && at(1) == 0x08 && at(2) == 0x97 && at(3) == r->bcount && at(4) == 0x8D && at(6) == 0x46 &&
        at(7) == 0x0A && at(8) == r->bcount && at(9) == 0x26) {
      cbin = true;
      return r;
    }
  }
  return nullptr;
}

const TapeRom* g_rom = nullptr;  // (only during accelerate_tape, on the one thread that runs a machine)

} // namespace

void Machine::tape_sync() {
  std::int64_t ticks = tape_skip_ * kTicksPerCycle;
  tape_skip_ = 0;
  while (ticks > 0 && !tape_gone_) {
    const auto to_edge = deck.cycles_to_next_edge(now_);
    if (to_edge < 0 || !deck.playing()) {
      tape_gone_ = true;
      break;
    }
    if (ticks < to_edge) {
      deck.advance(now_, ticks);
      break;
    }
    deck.skip_edge(now_, 0);
    ticks -= to_edge;
  }
  tape_level_ = deck.playing() && deck.ear_bit(now_);
}

// INC <pwcount : LDB >&FF20 (the tape read here) : RORB : RTS, called by BSR
void Machine::tape_sample() {
  tape_skip(7);  // BSR
  tape_skip(6);
  poke_ram(g_rom->pwcount, static_cast<std::uint8_t>(peek(g_rom->pwcount) + 1));
  tape_skip(5);
  tape_sync();
  tape_skip(2 + 5);
}

void Machine::tape_wait(bool level) {
  std::int64_t waited = 0;
  do {
    tape_sample();
    tape_skip(3);  // BCS/BCC back
    waited += 26 * kTicksPerCycle;
  } while (tape_level_ != level && !tape_gone_ && waited < kGiveUpTicks);
  tape_gone_ = tape_gone_ || waited >= kGiveUpTicks;
  tape_skip(5);  // RTS
}

// CLR <pwcount : TST <bphase : BNE: the two half-pulses in the phase the leader set
void Machine::tape_wait_2p() {
  tape_skip(7);  // BSR
  tape_skip(6);
  poke_ram(g_rom->pwcount, 0);
  tape_skip(6 + 3);
  const bool inverted = peek(g_rom->bphase) != 0;
  tape_skip(7);
  tape_wait(!inverted);  // tape_wait_p0 or tape_wait_p1 first...
  if (!tape_gone_) {
    tape_wait(inverted);  // ...then the other
  }
}

std::uint8_t Machine::tape_flags(std::uint8_t v1, std::uint8_t v2, bool add) {
  const unsigned r = add ? v1 + v2 : static_cast<unsigned>(v1 - v2);
  std::uint8_t cc = cpu.CC & static_cast<std::uint8_t>(~(kN | kZ | kV | kC));
  cc |= (r & 0x80) != 0 ? kN : 0;
  cc |= (r & 0xFF) == 0 ? kZ : 0;
  cc |= (((v1 ^ v2 ^ r ^ (r >> 1)) >> 6) & 1) != 0 ? kV : 0;
  cc |= (r & 0x100) != 0 ? kC : 0;
  cpu.CC = cc;
  return static_cast<std::uint8_t>(r);
}

// BITIN: BSR wait_2p : LDB <pwcount : DECB : CMPB <mincw1200 (C set: a short cycle, a 1) : RTS
bool Machine::tape_bitin() {
  tape_wait_2p();
  tape_skip(4 + 2 + 4);
  const auto b = static_cast<std::uint8_t>(peek(g_rom->pwcount) - 1);
  cpu.B = b;
  tape_flags(b, peek(g_rom->mincw1200), false);
  tape_skip(5);
  return (cpu.CC & kC) != 0;
}

void Machine::accelerate_tape(std::uint16_t pc) {
  bool cbin = false;
  g_rom = tape_rom_at(*this, pc, cbin);
  if (g_rom == nullptr) {
    return;
  }
  tape_skip_ = 0;
  tape_gone_ = false;
  tape_level_ = deck.ear_bit(now_);
  if (!cbin) {
    tape_bitin();
  } else {
    // LDA #8 : STA <bcount : 8 x (BSR BITIN : RORA : DEC <bcount : BNE) : RTS
    tape_skip(2 + 4);
    std::uint8_t a = cpu.A;
    bool carry = false;
    for (int i = 0; i < 8 && !tape_gone_; ++i) {
      tape_skip(7);
      const bool c = tape_bitin();
      carry = (a & 1) != 0;  // RORA: the bit in at the top, bit 0 out to C
      a = static_cast<std::uint8_t>((a >> 1) | (c ? 0x80 : 0));
      tape_skip(2 + 6 + 3);
    }
    tape_skip(5);
    cpu.A = a;
    poke_ram(g_rom->bcount, 0);
    // as the last DEC <bcount (to 0) and RORA leave them
    cpu.CC = static_cast<std::uint8_t>((cpu.CC & ~(kN | kZ | kV | kC)) | kZ | (carry ? kC : 0));
  }
  tape_sync();
  // the ROM's RTS
  cpu.PC = static_cast<std::uint16_t>(peek(cpu.S) << 8 | peek(static_cast<std::uint16_t>(cpu.S + 1)));
  cpu.S = static_cast<std::uint16_t>(cpu.S + 2);
  g_rom = nullptr;
}

// ---- the DOS cartridge (DragonDOS: a WD2797 at &FF40, its latch at &FF48) ----

void Machine::dos_latch(std::uint8_t v) {
  dos_latch_ = v;
  // bits 0-1 the drive, 2 the motor, 3 single density, 4 precompensation, 5 NMI enable
  dos_motor_ = (v & 0x04) != 0;
  dos_nmi_enable_ = (v & 0x20) != 0;
  for (auto& d : drives_) {
    d.motor_on = dos_motor_;
  }
  const int drive = v & 3;
  fdc.select(drive < config_.drives ? drive : -1, fdc.selected_side(), (v & 0x08) == 0);
  fdc_lines();
}

void Machine::fdc_lines() {}

// INTRQ is the NMI when the latch enables it (and its fall releases it); DRQ is CART (PIA1 CB1: FIRQ)
void Machine::on_fdc_interrupt(bool on) {
  if (rsdos()) {
    // INTRQ ends the HALT and is the NMI in double density
    fdc_intrq_ = on;
    if (on) {
      rs_halt_enable_ = false;
      if (!rs_density_) {
        cpu.nmi = true;
      }
    } else {
      cpu.nmi = false;
    }
    rs_halt();
    return;
  }
  if (on && dos_nmi_enable_) {
    cpu.nmi = true;
  } else if (!on) {
    cpu.nmi = false;
  }
  fdc_intrq_ = on;
}

void Machine::on_fdc_data_request(bool on) {
  fdc_drq_ = on;
  if (rsdos()) {
    rs_halt();
    return;
  }
  if (professional()) {
    pia2.set_cx1(pia2.b, on, now_);
  } else {
    pia1.set_cx1(pia1.b, on, now_);
  }
  reschedule();
}

// ---- the Dragon Professional (XRoar's dragonpro.c, from Phill Harvey-Smith's tracing of a real one) ----

void Machine::set_volume(int v) {
  volume_ = v;
  if (professional()) {
    // the multiplexer gives the sound chip 4.7 V full scale, as much as the DAC's 4.5: in the chip's own scale
    psg.set_volume(v * 85 / 100);
  }
}

// PIA2: PA0 the sound chip's BDIR, PA1 its BC1, PA2 the ROM at &8000 (high: the boot ROM), port B the chip's data, CA2
// the disk controller's NMI enable, CB1 its DRQ.
void Machine::pia2_changed() {
  const unsigned out = pia2.value_a();
  rom1_selected_ = (out & 0x04) != 0;
  dos_nmi_enable_ = pia2.ca2();
  const bool bdir = (out & 0x01) != 0;
  const bool bc1 = (out & 0x02) != 0;
  if (!bdir) {
    // reading a register, or the chip off the bus (nothing drives it)
    const std::uint8_t data = bc1 ? static_cast<std::uint8_t>(psg.read()) : 0xFF;
    pia2.b.in_sink = pia2.b.in_source = data;
    psg_bus_ = -1;
    return;
  }
  pia2.b.in_sink = pia2.b.in_source = 0xFF;
  const std::uint8_t data = pia2.value_b();
  const int bus = (bc1 ? 0x100 : 0) | data;
  if (bus == psg_bus_) {
    return;
  }
  psg_bus_ = bus;
  if (bc1) {
    psg.select_register(data);
    return;
  }
  psg.update(synth, psg_time());
  psg.write(data);
  psg_port_changed(false);
}

// The sound chip's port A: bits 0-3 the drive, 4 the motors, 5 single density, 6 write precompensation, 7 an 8-inch
// drive. As inputs its pins are pulled high.
void Machine::psg_port_changed(bool force) {
  const auto& regs = psg.registers();
  const auto v = static_cast<std::uint8_t>((regs[7] & 0x40) != 0 ? regs[14] : 0xFF);
  if (v == dos_latch_ && !force) {
    return;
  }
  fdc_catch_up();
  dos_latch_ = v;
  dos_motor_ = (v & 0x10) != 0;
  for (auto& d : drives_) {
    d.motor_on = dos_motor_;
  }
  int drive = -1;
  if ((v & 0x01) != 0) {
    drive = 0;
  } else if ((v & 0x02) != 0) {
    drive = 1;
  } else if ((v & 0x04) != 0) {
    drive = 2;
  } else if ((v & 0x08) != 0) {
    drive = 3;
  }
  fdc.select(drive < config_.drives ? drive : -1, fdc.selected_side(), (v & 0x20) == 0);
}

// RS-DOS's latch (XRoar's rsdos.c): bits 0-2 and 6 the drive (1, 2, 3; bit 6 also drive 4), 3 the motor, 5
// double density (inverted here: set is double), 6 the side, 7 HALT enable (DRQ low halts the CPU, so each byte's
// LDA waits for it).
void Machine::rs_latch(std::uint8_t v) {
  dos_latch_ = v;
  v = static_cast<std::uint8_t>(v ^ 0x20);
  int drive = 0;
  if (v & 0x01) drive = 0;
  else if (v & 0x02) drive = 1;
  else if (v & 0x04) drive = 2;
  else if (v & 0x40) drive = 3;
  dos_motor_ = (v & 0x08) != 0;
  for (auto& d : drives_) d.motor_on = dos_motor_;
  rs_density_ = (v & 0x20) != 0;
  fdc.select(drive < config_.drives ? drive : -1, (v & 0x40) != 0 && drive != 3 ? 1 : 0, !rs_density_);
  if (!rs_density_ && fdc_intrq_) {
    cpu.nmi = true;
  }
  rs_halt_enable_ = (v & 0x80) != 0 && !fdc_intrq_;
  rs_halt();
}

void Machine::rs_halt() { cpu.halt = rs_halt_enable_ && !fdc_drq_; }

void Machine::insert_disk(int d, std::shared_ptr<devices::FluxDisk> disk) {
  drives_[static_cast<std::size_t>(d & 3)].disk = std::move(disk);
}

// ---- the CoCo 3: the GIME ----

void Machine::run_gime_event(std::int64_t t) {
  const bool hs_before = gime.hs();
  const bool fs_before = gime.field_sync();
  const auto event = gime.run_event(t);
  if (gime.hs() != hs_before) {
    // HS is PIA0's CA1, as on a CoCo 1/2 (the VDG's own HS)
    pia0.set_cx1(pia0.a, gime.hs(), t);
  }
  if (gime.field_sync() != fs_before) {
    pia0.set_cx1(pia0.b, gime.field_sync(), t);
    if (gime.field_sync()) {
      field_done_ = true;
    }
  }
  if (event == devices::Gime::Event::LineStart) {
    line_chores();
  }
  reschedule();
}

// One CPU cycle as the CoCo 3's bus answers it: the GIME grants and times it, the memory it maps answers, and the
// PIAs, the disk cartridge and the GIME's own registers are the I/O page.
std::uint8_t Machine::cpu_cycle_coco3(bool rnw, std::uint16_t a, std::uint8_t d) {
  const int ticks = gime.mem_cycle(rnw, a);
  advance(ticks);
  cpu.irq = pia0.irqa() || pia0.irqb() || gime.irq();
  cpu.firq = pia1.irqa() || pia1.irqb() || gime.firq();
  if (!rnw) {
    bus_ = d;
  }
  const bool io_page = (a & 0xFF00) == 0xFF00;
  if (rnw) {
    if (!io_page) {
      const std::uint8_t* p = gime.read_pointer(a);
      bus_ = p != nullptr ? *p : 0xFF;  // (a cartridge's missing ROM reads &FF)
    } else if (a < 0xFF10) {
      const int reg = a & 3;
      if (reg == 0 && (pia0.a.control & 0x04) != 0) {
        keyboard_update();
        joystick_update();
        input_read = true;
      } else if (reg == 2 && (pia0.b.control & 0x04) != 0) {
        keyboard_update();
      }
      bus_ = pia0.read(reg, now_);
      pia0_changed();
    } else if (a >= 0xFF20 && a < 0xFF30) {
      const int reg = a & 3;
      if (reg == 0 && (pia1.a.control & 0x04) != 0) {
        // the cassette's comparator (PA0): high in the signal's low half
        const bool level = deck.playing() && motor_ ? deck.ear_bit(now_) : false;
        pia1.a.in_sink = static_cast<std::uint8_t>(level ? (pia1.a.in_sink & ~0x01) : (pia1.a.in_sink | 0x01));
      }
      if (reg == 2 && (pia1.b.control & 0x04) != 0) {
        // PIA1 PB2 follows PIA0 PB6 (the RAM size strap)
        const bool high = (pia0.b.out_source & pia0.b.out_sink & 0x40) != 0;
        pia1.b.in_source = static_cast<std::uint8_t>(high ? (pia1.b.in_source | 0x04) : (pia1.b.in_source & ~0x04));
        pia1.b.in_sink = static_cast<std::uint8_t>(high ? (pia1.b.in_sink | 0x04) : (pia1.b.in_sink & ~0x04));
      }
      bus_ = pia1.read(reg, now_);
      pia1_changed();
    } else if (a >= 0xFF40 && a < 0xFF60) {
      // the spare chip select: the disk cartridge's controller at &FF48 and its latch at &FF40
      if (rsdos() && gime.scs_enabled() && (a & 0x08) != 0) {
        fdc_catch_up();
        bus_ = fdc.read(a & 3);
      }
    } else if (a >= 0xFF90 && a < 0xFFE0) {
      bus_ = gime.read(a - 0xFF90, bus_);
    } else if (a >= 0xFFE0) {
      // the 6809's vectors are the ROM's last thirty-two bytes, whatever the MMU says (William Astle's finding)
      bus_ = config_.rom0[0x7FE0 + (a & 0x1F)];
    }
  } else {
    if (!io_page) {
      if (std::uint8_t* p = gime.write_pointer(a)) {
        *p = d;
      }
      return bus_;
    }
    if (a < 0xFF10) {
      pia0.write(a & 3, d, now_);
      pia0_changed();
    } else if (a >= 0xFF20 && a < 0xFF30) {
      pia1.write(a & 3, d, now_);
      pia1_changed();
    } else if (a >= 0xFF40 && a < 0xFF60) {
      if (rsdos() && gime.scs_enabled()) {
        fdc_catch_up();
        if ((a & 0x08) != 0) {
          fdc.write(a & 3, d);
          fdc_lines();
        } else {
          rs_latch(d);
        }
      }
    } else if (a >= 0xFF90 && a < 0xFFE0) {
      gime.write(a - 0xFF90, d, now_);
    }
    if (io_write_hook) {
      io_write_hook(a, d);
    }
  }
  return bus_;
}

std::uint8_t Machine::peek_coco3(std::uint16_t a) const {
  if ((a & 0xFF00) != 0xFF00) {
    const std::uint8_t* p = gime.read_pointer(a);
    return p != nullptr ? *p : 0xFF;
  }
  if (a < 0xFF10) {
    return pia0.peek(a & 3);
  }
  if (a >= 0xFF20 && a < 0xFF30) {
    return pia1.peek(a & 3);
  }
  if (a >= 0xFF40 && a < 0xFF60) {
    return rsdos() && gime.scs_enabled() && (a & 0x08) != 0 ? fdc.peek(a & 3) : 0xFF;
  }
  if (a >= 0xFF90 && a < 0xFFE0) {
    return gime.peek_register(a - 0xFF90);
  }
  if (a >= 0xFFE0) {
    return config_.rom0[0x7FE0 + (a & 0x1F)];
  }
  return 0xFF;
}

// ---- state ----


void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("DragonMachine", 2, [&] {
    ar.sync("now", now_);
    ar.sync("frame_start", frame_start_);
    ar.sync("last_frame_ticks", last_frame_ticks_);
    ar.sync("frame_count", frame_count);
    ar.sync_vector("ram0", ram[0]);
    ar.sync_vector("ram1", ram[1]);
    cpu.sync_state(ar);
    sam.sync_state(ar);
    pia0.sync_state(ar);
    pia1.sync_state(ar);
    vdg.sync_state(ar);
    gime.sync_state(ar);
    acia.sync_state(ar);
    ar.sync("pal_scanline", pal_scanline_);
    ar.sync("pal_count", pal_count_);
    ar.sync("pal_rise_at", pal_rise_at_);
    ar.sync("pal_fall_at", pal_fall_at_);
    ar.sync("ack_clear_at", ack_clear_at_);
    ar.sync("bus", bus_);
    ar.sync("rom1", rom1_selected_);
    ar.sync("vdg_mode", vdg_mode_);
    ar.sync("motor", motor_);
    ar.sync("cart_line", cart_line_);
    ar.sync("strobe", printer_strobe_);
    ar.sync("sound_level", sound_level_);
    ar.sync("tape_audio", tape_audio_);
    ar.sync("out_line", out_line_);
    ar.sync_array("matrix_col", std::span(matrix_.column));
    ar.sync_array("matrix_row", std::span(matrix_.row));
    for (auto& j : joystick) {
      ar.sync_array("joystick", std::span(j));
    }
    ar.sync("fire0", fire[0]);
    ar.sync("fire1", fire[1]);
    deck.sync_state(ar);
    if (has_dos()) {
      fdc.sync_state(ar);
      for (auto& d : drives_) {
        d.sync_state(ar);
      }
      ar.sync("dos_latch", dos_latch_);
      ar.sync("dos_motor", dos_motor_);
      ar.sync("dos_nmi", dos_nmi_enable_);
      ar.sync("fdc_drq", fdc_drq_);
      ar.sync("fdc_intrq", fdc_intrq_);
      ar.sync("rs_halt", rs_halt_enable_);
      ar.sync("rs_density", rs_density_);
      ar.sync("fdc_pending", fdc_pending_);
    }
    if (professional()) {
      pia2.sync_state(ar);
      psg.sync_state(ar);
      ar.sync("psg_bus", psg_bus_);
      ar.sync("psg_heard", psg_heard_);
      psg.set_output_connected(psg_heard_);
    }
    synth.sync_state(ar);
    if (serial_printer_ && ar.section_version() >= 2) {
      serial_printer_->sync_state(ar);
    }
    if (ar.is_reading()) {
      reschedule();
    }
  });
}

} // namespace vitrine::cores::dragon
