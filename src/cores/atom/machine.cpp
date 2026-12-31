// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atom/machine.h"

#include "cores/atom/keyboard.h"
#include "devices/storage/program/atom_atm/atm.h"

#include <algorithm>
#include <span>
#include <cstring>

namespace vitrine::cores::atom {

namespace {

// The MC6847's twelve colours as the Atom's Colour Card shows them, and, for the black-and-white TV
// the machine was sold with, their luminance as greys (the green screen reads light grey).
constexpr std::array<std::uint32_t, devices::kVdgColours> kColours = {
    0xFF00C000u, 0xFFFFFF00u, 0xFF0000FFu, 0xFFFF0000u, 0xFFFFFFFFu, 0xFF00FFFFu,
    0xFFFF00FFu, 0xFFFF8000u, 0xFF000000u, 0xFF008000u, 0xFF804000u, 0xFFFFC000u};
constexpr std::array<std::uint32_t, devices::kVdgColours> kMono = {
    0xFFB4B4B4u, 0xFFDCDCDCu, 0xFF707070u, 0xFF787878u, 0xFFF0F0F0u, 0xFFC8C8C8u,
    0xFFA0A0A0u, 0xFFB8B8B8u, 0xFF000000u, 0xFF343434u, 0xFF444444u, 0xFFC4C4C4u};

} // namespace

// ---- the links ----

std::uint8_t CpuLink::read(std::uint16_t a) {
  if (m->mem_access_hook && !m->cpu.sync()) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->read(a);
}
void CpuLink::write(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write(a, v);
}

void VdgLink::vdg_hs(bool level) { m->on_vdg_hs(level); }
void VdgLink::vdg_fs(bool level) { m->on_vdg_fs(level); }
void VdgLink::vdg_fetch(int nbytes, std::uint16_t* dest) { m->on_vdg_fetch(nbytes, dest); }
void VdgLink::vdg_render_line(unsigned, const std::uint8_t* colours) { m->on_vdg_render_line(colours); }

// ---- construction ----

Machine::Machine(Config config)
    : deck(*this, 1.0 / 3.5),  // tape periods are 3.5 MHz T-states; the Atom counts 1 MHz cycles
      cpu(cpu_link, devices::M6502Variant::Nmos6502),
      ppi(*this),
      vdg(vdg_link),
      config_(std::move(config)) {
  cpu_link.m = this;
  vdg_link.m = this;
  switch (config_.ram_kb) {
  case 2: text_kb_ = 0; video_kb_ = 1; break;
  case 5: text_kb_ = 3; video_kb_ = 1; break;
  default: config_.ram_kb = 12; text_kb_ = 5; video_kb_ = 6; break;
  }
  lower_ram_.assign(0x400, 0);
  if (config_.disk_pack) {
    dos_ram_.assign(0x800, 0);
  }
  text_ram_.assign(static_cast<std::size_t>(text_kb_) * 1024, 0);
  video_ram_.assign(static_cast<std::size_t>(video_kb_) * 1024, 0);

  // the 8K BASIC/kernel ROM: the first 4K is BASIC at &C000, the next the kernel at &F000
  config_.basic_kernel.resize(0x2000, 0xFF);
  basic_.assign(config_.basic_kernel.begin(), config_.basic_kernel.begin() + 0x1000);
  kernel_.assign(config_.basic_kernel.begin() + 0x1000, config_.basic_kernel.end());
  config_.fp_rom = config_.fp_rom && config_.fp.size() == 0x1000;
  config_.disk_pack = config_.disk_pack && config_.dos.size() == 0x1000;

  if (config_.disk_pack) {
    i8271.drives = {&drives_[0], &drives_[1]};
    i8271.configure_timing(kCpuHz);
  }
  for (auto& d : drives_) {
    d.configure_timing(kCpuHz);
  }

  synth.set_rates(static_cast<double>(kMasterHz), 48000.0);
  picture_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, 0xFF000000u);
  colour_palette_ = kColours;
  mono_palette_ = kMono;
  palette_ = config_.colour_card ? colour_palette_ : mono_palette_;
  power_on();
}

void Machine::fill_power_on_ram() {
  std::fill(lower_ram_.begin(), lower_ram_.end(), static_cast<std::uint8_t>(0x00));
  std::fill(dos_ram_.begin(), dos_ram_.end(), static_cast<std::uint8_t>(0x00));
  std::fill(text_ram_.begin(), text_ram_.end(), static_cast<std::uint8_t>(0x00));
  std::fill(video_ram_.begin(), video_ram_.end(), static_cast<std::uint8_t>(0x00));
  // the kernel's random-number seed lives in &08-&0B; a fixed value keeps the machine deterministic
  const std::array<std::uint8_t, 4> seed = {0x35, 0xC7, 0x91, 0x2E};
  for (std::size_t i = 0; i < seed.size(); ++i) {
    lower_ram_[0x08 + i] = seed[i];
  }
}

void Machine::reset_chips() {
  ppi.reset();
  via.reset();
  if (config_.disk_pack) {
    i8271.power_on();
  }
  key_latch_ = port_a_out_ = pc_latch_ = 0;
  pc0_ = pc1_ = false;
  speaker_ = false;
  ctrl_ = shift_ = rept_ = false;
  key_columns_.fill(0x3F);
  css_ = false;
  vdg_mode_ = 0xFFFFFFFFu;
  fs_level_ = false;
  printer.begin_frame();
  printer.strobe(false);
  printer_data_ = 0;
  printer_ca2_ = false;
  printer_ack_ticks_ = 0;
  via.a.c1 = 1;
  via.a.p = static_cast<std::uint8_t>(via.a.p & ~0x80u);
  hz2400_ = false;
  hz_next_ = now_ + kHzPeriod;
  sound_level_ = 0;
  fetch_line_ = -1;
  fetch_col_ = 0;
  out_line_ = 0;
  interrupt_pending_ = false;
  synth.clear();
  update_vdg_mode();
  update_sound();
  cpu.reset();
  vdg.reset(now_);
}

void Machine::power_on() {
  fill_power_on_ram();
  cpu.power_on();
  break_held_ = false;
  reset_chips();
}

void Machine::reset_button() { reset_chips(); }

void Machine::set_break(bool down) {
  if (down == break_held_) {
    return;
  }
  break_held_ = down;
  if (down) {
    cpu.reset_now();  // BREAK pulls the 6502's reset line
  }
}

// ---- the picture ----

void Machine::set_colour_card(bool on) {
  config_.colour_card = on;
  palette_ = on ? colour_palette_ : mono_palette_;
}

// ---- the keyboard and the PPI ----

void Machine::clear_keys() {
  key_columns_.fill(0x3F);
  ctrl_ = shift_ = rept_ = false;
}

void Machine::set_key(int code, bool down) {
  if (code >= 0) {
    const int column = (code >> 3) & 0x0F;
    const int bit = code & 7;
    if (column > 9 || bit > 5) {
      return;
    }
    const auto mask = static_cast<std::uint8_t>(1u << bit);
    auto& c = key_columns_[static_cast<std::size_t>(column)];
    c = static_cast<std::uint8_t>(down ? (c & ~mask) : (c | mask));
    return;
  }
  switch (code) {
  case kKeyCtrl: ctrl_ = down; break;
  case kKeyShift: shift_ = down; break;
  case kKeyRept: rept_ = down; break;
  case kKeyBreak: set_break(down); break;
  default: break;
  }
}

void Machine::ppi_port_a_output(int value) {
  port_a_out_ = static_cast<std::uint8_t>(value);
  key_latch_ = static_cast<std::uint8_t>(value & 0x0F);
  update_vdg_mode();
}

int Machine::ppi_port_b_input() {
  input_read = true;
  int v = key_latch_ < 10 ? key_columns_[key_latch_] : 0x3F;
  if (!ctrl_) v |= 0x40;
  if (!shift_) v |= 0x80;
  return v;
}

void Machine::ppi_port_c_output(int latch, bool, bool) {
  pc_latch_ = static_cast<std::uint8_t>(latch);
  pc0_ = (latch & 0x01) != 0;
  pc1_ = (latch & 0x02) != 0;
  speaker_ = (latch & 0x04) != 0;
  const bool css = (latch & 0x08) != 0;
  if (css != css_) {
    css_ = css;
    update_vdg_mode();
  }
  update_sound();
  cassette_output();
}

int Machine::ppi_port_c_pins() {
  int v = 0;
  if (hz2400_) v |= 0x10;
  if (deck.playing() && deck.ear_bit(static_cast<std::int64_t>(cpu_cycles_))) v |= 0x20;
  if (!rept_) v |= 0x40;
  if (fs_level_) v |= 0x80;
  return v;
}

void Machine::update_vdg_mode() {
  const unsigned mode = ((port_a_out_ & 0x10u) << 3) | ((port_a_out_ & 0xE0u) >> 1) | (css_ ? 0x08u : 0u);
  if (mode != vdg_mode_) {
    vdg_mode_ = mode;
    vdg.set_mode(mode, now_);
  }
}

// ---- the sound ----

void Machine::set_volume(int v) {
  volume_ = std::clamp(v, 0, 100);
  update_sound();
}

void Machine::update_sound() {
  const int amplitude = (32767 / 4) * volume_ / 100;
  const int level = speaker_ ? amplitude : -amplitude;
  if (level != sound_level_) {
    const auto t = static_cast<std::uint32_t>(now_ - frame_start_);
    synth.add_delta(t, level - sound_level_, level - sound_level_);
    sound_level_ = level;
  }
}

// ---- loader acceleration ----
//
// The kernel reads a tape byte in its routine at &FBEE (OSBGET's cassette path): it waits for the start bit (eight
// long half-cycles in a row, each timed by counting passes of a loop until the input on port C bit 5 changes), then
// for each of eight bits counts the input's changes over 83 passes of a loop (12 or more: a 1, the 2400 Hz tone),
// rotating each bit into &C0. Here the routine runs outside the CPU, instruction by instruction with each one's
// cycles, port C read on the same cycle of each LDA and LDY as the CPU would read it, and the tape moved on by those
// cycles; it leaves memory (&EC, &C3, &C0, &C4, &C5, the checksum at &DC, the stack byte), the registers and the flags
// as the routine leaves them, then takes the routine's RTS. The machine's clock doesn't move: to it the tape played
// faster. Only where the kernel's bytes are the routine's; if the tape ends first, the CPU runs the routine itself.
bool Machine::accelerate_tape() {
  static constexpr std::uint8_t kEntry[] = {0x86, 0xEC, 0x84, 0xC3, 0x08, 0x78, 0xA9, 0x78, 0x85, 0xC0, 0x20, 0xBD, 0xFC};
  static constexpr std::uint8_t kTimer[] = {0xA2, 0x00, 0xAC, 0x02, 0xB0, 0xE8, 0xF0, 0x07, 0x20, 0xCD, 0xFC, 0xF0,
                                            0xF8, 0xE0, 0x08, 0x60, 0x84, 0xC5, 0xAD, 0x02, 0xB0, 0xA8, 0x45, 0xC5,
                                            0x29, 0x20, 0x60};
  static constexpr std::uint8_t kBits[] = {0xA9, 0x53, 0x85, 0xC4, 0xA2, 0x00, 0xAC, 0x02, 0xB0, 0x20, 0xCD, 0xFC,
                                           0xF0, 0x00, 0xF0, 0x01, 0xE8, 0xC6, 0xC4, 0xD0, 0xF4, 0xE0, 0x0C, 0x66,
                                           0xC0, 0x90, 0xE5, 0xA5, 0xC0, 0x28, 0xA4, 0xC3, 0xA6, 0xEC, 0x48, 0x18,
                                           0x65, 0xDC, 0x85, 0xDC, 0x68, 0x60};
  const auto matches = [&](std::uint16_t at, std::span<const std::uint8_t> bytes) {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      if (peek(static_cast<std::uint16_t>(at + i)) != bytes[i]) {
        return false;
      }
    }
    return true;
  };
  if (!matches(0xFBEE, kEntry) || !matches(0xFCBD, kTimer) || !matches(0xFC01, kBits)) {
    return false;
  }
  const auto now = static_cast<std::int64_t>(cpu_cycles_);
  std::int64_t pending = 0, total = 0;
  bool gone = false;
  const auto t = [&](int n) {
    pending += n;
    total += n;
  };
  // port C as the CPU reads it `before` cycles into the instruction (its last cycle), the tape moved on to there
  const auto rd = [&](int before, int after) {
    t(before);
    while (pending > 0 && !gone) {
      const auto edge = deck.cycles_to_next_edge(now);
      if (edge < 0 || !deck.playing()) {
        gone = true;
        break;
      }
      if (pending < edge) {
        deck.advance(now, pending);
        pending = 0;
      } else {
        deck.skip_edge(now, 0);
        pending -= edge;
      }
    }
    pending = 0;
    const auto v = static_cast<std::uint8_t>(ppi.read(2));
    t(after);
    return v;
  };
  constexpr std::int64_t kGiveUp = 60'000'000;  // a minute of tape with no byte (a leader is seconds): the tape has ended

  const std::uint8_t x0 = cpu.X, y0 = cpu.Y, p0 = cpu.P;
  bool c = (p0 & 0x01) != 0;
  std::uint8_t x = x0, y = y0, c0 = 0, c4 = peek(0xC4), c5 = peek(0xC5);
  t(3 + 3 + 3 + 2);  // STX &EC : STY &C3 : PHP : SEI
  // the start bit: eight long half-cycles in a row (C0 counts &78 up to &80)
  for (bool started = false; !started;) {
    t(2 + 3);  // LDA #&78 : STA &C0
    c0 = 0x78;
    for (;;) {
      t(6 + 2);  // JSR &FCBD : LDX #0
      x = 0;
      y = rd(3, 1);  // LDY &B002
      for (;;) {
        t(2);  // INX
        ++x;
        if (x == 0) {
          t(3);  // BEQ to the RTS: no edge in 255 passes (C as it was)
          break;
        }
        t(2 + 6 + 3);  // BEQ : JSR &FCCD : STY &C5
        c5 = y;
        auto a = rd(3, 1);  // LDA &B002
        y = a;
        t(2 + 3 + 2 + 6);  // TAY : EOR &C5 : AND #&20 : RTS
        a = static_cast<std::uint8_t>((a ^ c5) & 0x20);
        if (a == 0) {
          t(3);  // BEQ back to INX
          continue;
        }
        t(2 + 2);  // BEQ : CPX #8
        c = x >= 8;
        break;
      }
      t(6);  // RTS
      if (gone || total > kGiveUp) {
        return false;
      }
      if (!c) {
        t(3);  // BCC to LDA #&78: start counting again
        break;
      }
      t(2 + 5);  // BCC : INC &C0
      ++c0;
      if ((c0 & 0x80) == 0) {
        t(3);  // BPL back to the JSR
        continue;
      }
      t(2);
      started = true;
      break;
    }
  }
  // eight bits: the input's changes over 83 passes of the loop; 12 or more a 1
  for (;;) {
    t(2 + 3 + 2);  // LDA #&53 : STA &C4 : LDX #0
    c4 = 0x53;
    x = 0;
    y = rd(3, 1);  // LDY &B002
    for (;;) {
      t(6 + 3);  // JSR &FCCD : STY &C5
      c5 = y;
      auto a = rd(3, 1);  // LDA &B002
      y = a;
      t(2 + 3 + 2 + 6);  // TAY : EOR &C5 : AND #&20 : RTS
      a = static_cast<std::uint8_t>((a ^ c5) & 0x20);
      if (a == 0) {
        t(3 + 3);  // BEQ (+0) : BEQ (+1): over the INX
      } else {
        t(2 + 2 + 2);  // BEQ : BEQ : INX
        ++x;
      }
      t(5);  // DEC &C4
      --c4;
      if (c4 != 0) {
        t(3);  // BNE back
        continue;
      }
      t(2);
      break;
    }
    t(2 + 5);  // CPX #&0C : ROR &C0
    const bool in = x >= 0x0C;
    c = (c0 & 1) != 0;
    c0 = static_cast<std::uint8_t>((c0 >> 1) | (in ? 0x80 : 0));
    if (gone || total > kGiveUp) {
      return false;
    }
    if (!c) {
      t(3);  // BCC to the next bit
      continue;
    }
    t(2);
    break;
  }
  // LDA &C0 : PLP : LDY &C3 : LDX &EC : PHA : CLC : ADC &DC : STA &DC : PLA : RTS
  t(3 + 4 + 3 + 3 + 3 + 2 + 3 + 3 + 4 + 6);
  const std::uint8_t a = c0;
  const std::uint8_t dc = peek(0xDC);
  const unsigned sum = static_cast<unsigned>(a) + dc;
  const auto r = static_cast<std::uint8_t>(sum);
  std::uint8_t p = p0 & static_cast<std::uint8_t>(~(0x80 | 0x40 | 0x02 | 0x01));
  p |= sum > 0xFF ? 0x01 : 0;                                           // ADC's carry
  p |= (~(a ^ dc) & (a ^ r) & 0x80) != 0 ? 0x40 : 0;                    // and its overflow
  p |= a == 0 ? 0x02 : 0;                                               // PLA's Z and N
  p |= a & 0x80;
  poke_ram(0xEC, x0);
  poke_ram(0xC3, y0);
  poke_ram(0xC0, c0);
  poke_ram(0xC4, c4);
  poke_ram(0xC5, c5);
  poke_ram(0xDC, r);
  poke_ram(static_cast<std::uint16_t>(0x100 + cpu.S), a);  // PHP's byte, then PHA's, at the same place
  cpu.A = a;
  cpu.X = x0;
  cpu.Y = y0;
  cpu.P = p;
  const auto lo = peek(static_cast<std::uint16_t>(0x100 + static_cast<std::uint8_t>(cpu.S + 1)));
  const auto hi = peek(static_cast<std::uint16_t>(0x100 + static_cast<std::uint8_t>(cpu.S + 2)));
  cpu.S = static_cast<std::uint8_t>(cpu.S + 2);
  const auto ret = static_cast<std::uint16_t>(((hi << 8) | lo) + 1);
  // what is left of the last instructions' time after the last read
  rd(0, 0);
  cpu.jump(ret, peek(ret));
  ++accel_bytes_;
  return true;
}

// ---- the cassette output (saving) ----

void Machine::cassette_output() {
  if (!deck.recording()) {
    return;
  }
  // MAME's atom.cpp, cassette_output_tick.
  const bool level = pc0_ && !(pc1_ && !hz2400_);
  deck.record_level(level, static_cast<std::int64_t>(cpu_cycles_));
}

// ---- time ----

void Machine::advance_to(std::int64_t target) {
  for (;;) {
    std::int64_t next = vdg.next_event();
    if (hz_next_ < next) {
      next = hz_next_;
    }
    if (next > target) {
      break;
    }
    if (next < now_) {
      next = now_;
    }
    now_ = next;
    if (vdg.next_event() == next) {
      vdg.run_event(next);
    } else {
      hz2400_ = !hz2400_;
      hz_next_ += kHzPeriod;
      cassette_output();
    }
  }
  if (target > now_) {
    now_ = target;
  }
}

void Machine::cpu_tick() {
  if (config_.disk_pack) {
    i8271.clock(1);
    cpu.set_nmi(i8271.nmi());
  } else {
    cpu.set_nmi(false);
  }
  via.phi2_leading();
  via.phi2_trailing();
  // MAME drives PA7 from the Centronics BUSY line and CA1 from ACK: this printer is never busy.
  via.a.p = static_cast<std::uint8_t>(via.a.p & ~0x80u);
  if (printer_data_ != via.a.or_) {
    printer_data_ = via.a.or_;
    printer.data(printer_data_);
  }
  const bool ca2 = via.a.c2 != 0;
  if (ca2 != printer_ca2_) {
    printer_ca2_ = ca2;
    printer.strobe(!ca2); // STROBE is low while there is a character to take
    if (!ca2) {
      via.a.c1 = 0;
      printer_ack_ticks_ = 1;
    }
  }
  if (printer_ack_ticks_ > 0) {
    --printer_ack_ticks_;
    if (printer_ack_ticks_ == 0) {
      via.a.c1 = 1;
    }
  }
  cpu.set_irq(via.irq());

  const bool starting = cpu.sync();
  if (starting && config_.accelerate_loaders && cpu.address() == 0xFBEE && deck.playing()) [[unlikely]] {
    accelerate_tape();
  }
  cpu.decode();
  if (starting && step_hook) [[unlikely]] {
    if (cpu.interrupting()) {
      interrupt_pending_ = true;
    } else {
      step_hook(cpu.instruction_pc(), interrupt_pending_);
      interrupt_pending_ = false;
    }
  }
  const std::int64_t target = master_at_cpu_cycle(cpu_cycles_ + 1);
  advance_to(target);
  ++cpu_cycles_;
  cpu.access();
}

void Machine::execute_frame(bool render) {
  render_ = render;
  field_done_ = false;
  frame_start_ = now_;
  frame_cpu_start_ = cpu_cycles_;
  const std::int64_t guard = 2 * static_cast<std::int64_t>(kFrameTicks);
  while (!field_done_ && now_ - frame_start_ < guard) {
    cpu_tick();
  }
  if (now_ - frame_start_ >= guard) {
    vdg.reset(now_);  // the VDG stopped: restart it so the next frame has a sync
  }
  last_frame_ticks_ = static_cast<int>(now_ - frame_start_);
  ++frame_count;
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_ticks_));
}

// ---- the bus ----

int Machine::text_bytes() const { return static_cast<int>(text_ram_.size()); }
int Machine::video_bytes() const { return static_cast<int>(video_ram_.size()); }

std::uint8_t* Machine::ram_at(std::uint16_t a) {
  if (a < 0x0400) {
    return &lower_ram_[a];
  }
  if (config_.disk_pack && a >= 0x2000 && a < 0x2800) {
    return &dos_ram_[static_cast<std::size_t>(a - 0x2000)];
  }
  if (a >= 0x2800 && a < 0x2800 + text_bytes()) {
    return &text_ram_[static_cast<std::size_t>(a - 0x2800)];
  }
  if (a >= 0x8000 && a < 0x8000 + video_bytes()) {
    return &video_ram_[static_cast<std::size_t>(a - 0x8000)];
  }
  return nullptr;
}

const std::uint8_t* Machine::ram_at(std::uint16_t a) const {
  if (a < 0x0400) {
    return &lower_ram_[a];
  }
  if (config_.disk_pack && a >= 0x2000 && a < 0x2800) {
    return &dos_ram_[static_cast<std::size_t>(a - 0x2000)];
  }
  if (a >= 0x2800 && a < 0x2800 + text_bytes()) {
    return &text_ram_[static_cast<std::size_t>(a - 0x2800)];
  }
  if (a >= 0x8000 && a < 0x8000 + video_bytes()) {
    return &video_ram_[static_cast<std::size_t>(a - 0x8000)];
  }
  return nullptr;
}

std::uint8_t Machine::read(std::uint16_t a) {
  if (config_.disk_pack && a >= 0x0A00 && a < 0x0A08) {
    return i8271.read(a & 7);
  }
  if (auto* p = ram_at(a)) {
    return *p;
  }
  if (a >= 0xB000 && a < 0xB400) {
    return static_cast<std::uint8_t>(ppi.read(a & 3));
  }
  if (a >= 0xB800 && a < 0xC000) {
    return via.read(a & 0x0F);
  }
  if (a >= 0xC000 && a < 0xD000) {
    return basic_[static_cast<std::size_t>(a - 0xC000)];
  }
  if (a >= 0xD000 && a < 0xE000) {
    return config_.fp_rom ? config_.fp[static_cast<std::size_t>(a - 0xD000)] : 0xFF;
  }
  if (a >= 0xE000 && a < 0xF000) {
    return config_.disk_pack ? config_.dos[static_cast<std::size_t>(a - 0xE000)] : 0xFF;
  }
  if (a >= 0xF000) {
    return kernel_[static_cast<std::size_t>(a - 0xF000)];
  }
  return 0xFF;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if (config_.disk_pack && a >= 0x0A00 && a < 0x0A08) {
    i8271.write(a & 7, v);
    return;
  }
  if (auto* p = ram_at(a)) {
    *p = v;
    return;
  }
  if (a >= 0xB000 && a < 0xB400) {
    ppi.write(a & 3, v);
    if (io_write_hook) [[unlikely]] {
      io_write_hook(a, v);
    }
    return;
  }
  if (a >= 0xB800 && a < 0xC000) {
    via.write(a & 0x0F, v);
    if (io_write_hook) [[unlikely]] {
      io_write_hook(a, v);
    }
    return;
  }
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if (config_.disk_pack && a >= 0x0A00 && a < 0x0A08) {
    return i8271.peek(a & 7);
  }
  if (const auto* p = ram_at(a)) {
    return *p;
  }
  if (a >= 0xB000 && a < 0xB400) {
    return 0xFF;
  }
  if (a >= 0xB800 && a < 0xC000) {
    return via.peek(a & 0x0F);
  }
  if (a >= 0xC000 && a < 0xD000) {
    return basic_[static_cast<std::size_t>(a - 0xC000)];
  }
  if (a >= 0xD000 && a < 0xE000) {
    return config_.fp_rom ? config_.fp[static_cast<std::size_t>(a - 0xD000)] : 0xFF;
  }
  if (a >= 0xE000 && a < 0xF000) {
    return config_.disk_pack ? config_.dos[static_cast<std::size_t>(a - 0xE000)] : 0xFF;
  }
  if (a >= 0xF000) {
    return kernel_[static_cast<std::size_t>(a - 0xF000)];
  }
  return 0xFF;
}

void Machine::poke_ram(std::uint16_t a, std::uint8_t v) {
  if (auto* p = ram_at(a)) {
    *p = v;
  }
}

// ---- the VDG's host ----

void Machine::on_vdg_hs(bool) {}

void Machine::on_vdg_fs(bool level) {
  fs_level_ = level;
  if (level) {
    field_done_ = true;
    out_line_ = 0;
    fetch_line_ = -1;
    fetch_col_ = 0;
  }
}

void Machine::on_vdg_fetch(int nbytes, std::uint16_t* dest) {
  int line = static_cast<int>(vdg.scanline()) - devices::vdg::kActiveAreaStart;
  if (line < 0) line = 0;
  if (line > 191) line = 191;
  if (line != fetch_line_) {
    fetch_line_ = line;
    fetch_col_ = 0;
  }
  const bool text = (vdg_mode_ & 0x80u) == 0;
  const unsigned gm = (vdg_mode_ >> 4) & 7u;
  const bool gm0 = (gm & 1u) != 0;
  const bool is32 = text || !(gm == 0 || (gm0 && gm != 7));
  // the graphics modes of 64 and 96 rows show each row on three lines or two
  const int lines = text ? 12 : gm < 3 ? 3 : gm < 5 ? 2 : 1;
  const int base = (line / lines) * (is32 ? 32 : 16);
  const int vb = video_bytes();
  for (int i = 0; i < nbytes; ++i) {
    const int off = base + fetch_col_ + i;
    std::uint8_t b = 0;
    if (off >= 0 && off < vb) {
      b = video_ram_[static_cast<std::size_t>(off)];
    }
    std::uint16_t v = b;
    v |= static_cast<std::uint16_t>((b & 0x80) << 1);  // INV
    v |= static_cast<std::uint16_t>((b & 0x40) << 3);  // A/S
    v |= static_cast<std::uint16_t>((b & 0x40) << 4);  // INT/EXT (the Atom ties both to D6)
    dest[i] = v;
  }
  fetch_col_ += nbytes;
}

void Machine::on_vdg_render_line(const std::uint8_t* colours) {
  const int y = out_line_ - kPictureTop;
  ++out_line_;
  if (!render_ || y < 0 || y >= kPictureHeight) {
    return;
  }
  std::uint32_t* row = picture_.data() + static_cast<std::size_t>(y) * kPictureWidth;
  const std::uint8_t* src = colours + kPictureLeft;
  for (int x = 0; x < kPictureWidth; ++x) {
    row[x] = palette_[static_cast<std::size_t>(src[x]) % devices::kVdgColours];
  }
}

// ---- the disk pack ----

void Machine::insert_disk(int d, std::shared_ptr<devices::FluxDisk> disk) {
  drives_[static_cast<std::size_t>(d & 1)].disk = std::move(disk);
}

// ---- the quickload ----

bool Machine::quick_load(std::span<const std::uint8_t> image) {
  const auto program = devices::read_atm(image);
  if (!program) {
    return false;
  }
  const int start = program->load;
  const int run = program->run;
  const int size = static_cast<int>(program->data.size());
  for (int i = 0; i < size; ++i) {
    poke_ram(static_cast<std::uint16_t>(start + i), program->data[static_cast<std::size_t>(i)]);
  }
  if (run == devices::AtmProgram::kBasic) {
    // a BASIC program: its end pointer, as the ROM's LOAD leaves it; RUN then works
    const int end = start + size;
    poke_ram(0x0C, static_cast<std::uint8_t>(end & 0xFF));
    poke_ram(0x0D, static_cast<std::uint8_t>((end >> 8) & 0xFF));
  } else {
    cpu.jump(static_cast<std::uint16_t>(run), peek(static_cast<std::uint16_t>(run)));
  }
  return true;
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("AtomMachine", 3, [&] {
    ar.sync("now", now_);
    ar.sync("frame_start", frame_start_);
    ar.sync("cpu_cycles", cpu_cycles_);
    ar.sync("frame_cpu_start", frame_cpu_start_);
    ar.sync("last_frame_ticks", last_frame_ticks_);
    ar.sync("frame_count", frame_count);
    ar.sync_vector("lower_ram", lower_ram_);
    ar.sync_vector("dos_ram", dos_ram_);
    ar.sync_vector("text_ram", text_ram_);
    ar.sync_vector("video_ram", video_ram_);
    cpu.sync_state(ar);
    ppi.sync_state(ar);
    via.sync_state(ar);
    vdg.sync_state(ar);
    deck.sync_state(ar);
    ar.sync("hz_next", hz_next_);
    ar.sync("hz2400", hz2400_);
    ar.sync("key_latch", key_latch_);
    ar.sync("port_a", port_a_out_);
    ar.sync("pc_latch", pc_latch_);
    ar.sync("pc0", pc0_);
    ar.sync("pc1", pc1_);
    ar.sync("speaker", speaker_);
    ar.sync("ctrl", ctrl_);
    ar.sync("shift", shift_);
    ar.sync("rept", rept_);
    ar.sync("fs_level", fs_level_);
    ar.sync("css", css_);
    ar.sync("vdg_mode", vdg_mode_);
    ar.sync_array("keys", std::span(key_columns_));
    if (ar.section_version() >= 3) {
      ar.sync("printer_data", printer_data_);
      ar.sync("printer_ca2", printer_ca2_);
      ar.sync("printer_ack_ticks", printer_ack_ticks_);
      printer.sync_state(ar);
    }
    ar.sync("out_line", out_line_);
    ar.sync("fetch_line", fetch_line_);
    ar.sync("fetch_col", fetch_col_);
    ar.sync("sound_level", sound_level_);
    ar.sync("break_held", break_held_);
    ar.sync("field_done", field_done_);
    if (config_.disk_pack) {
      i8271.sync_state(ar);
      for (auto& d : drives_) {
        d.sync_state(ar);
      }
    }
    synth.sync_state(ar);
  });
}

} // namespace vitrine::cores::atom
