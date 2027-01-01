// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nathan Woods, Dirk Best, tim lindner
// Derived from: MAME @ db241df3f0
//               src/mame/trs/mc10.cpp (the memory maps of the MC-10, Alice, Alice 32 and Alice 90, the
// &BFFF latch's MC6847 mode wiring and DAC, the keyboard matrix's port wiring and the Alice 90 single-column
// read, the Alice 32/90 EF9345 ports and the video RAM's INV/A/S bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//
// The TRS-80 MC-10 and Matra Alice: the MC6803 at 0.894886 MHz, its internal I/O at &0000-&001F and RAM at
// &0080-&00FF, 4K (or 20K with the 16K pack) from &4000, the 8K BASIC ROM at &E000, the keyboard latch at
// &BFFF, the MC6847 video chip reading the screen RAM and the 1-bit DAC. The Alice 32 and Alice 90 add the
// EF9345 video controller on &BF20-&BF29, the 16K ROM at &C000, the RAM at &3000 (8K, 24K or 32K), the 8K
// character generator ROM and the Alice 90's single-column &BFFF keyboard read. References: MAME's mc10 driver
// (Nathan Woods, Dirk Best, tim lindner; BSD-3-Clause) for the memory maps, the latch's mode wiring, the keyboard
// matrix, the Alice 32/90 EF9345 wiring and the video RAM's INV/A/S bits, and src/cores/{dragon,atom,vtech} for
// the MC6847 host and timing.

#include "cores/mc10/machine.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>

#include "common/least.h"

namespace vitrine::cores::mc10 {

using devices::Mc6847;
using devices::TapeHost;

namespace {

// The MC6847's twelve colours (the data sheet's video outputs), map-adjusted to sRGB: bright green, yellow,
// blue, red, white, cyan, magenta, orange, black and the three dark/bright oranges and dark green.
constexpr std::array<std::uint32_t, devices::kVdgColours> kColours = {
    0xFF00C000u, 0xFFFFFF00u, 0xFF0000FFu, 0xFFFF0000u, 0xFFFFFFFFu, 0xFF00FFFFu,
    0xFFFF00FFu, 0xFFFF8000u, 0xFF000000u, 0xFF008000u, 0xFF804000u, 0xFFFFC000u};

constexpr int kLinesPerRow[8] = {3, 3, 3, 2, 2, 1, 1, 1};

} // namespace

// ---- the links ----

std::uint8_t CpuLink::read(std::uint16_t a) {
  if (m->mem_access_hook && !m->cpu.opcode_fetch() && a >= 0x4000 &&
      a < 0x4000 + m->ram.size()) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->read(a);
}
void CpuLink::write(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook && a >= 0x4000 && a < 0x4000 + m->ram.size()) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write(a, v);
}
void CpuLink::instruction_start(std::uint16_t pc) { m->on_instruction(pc); }
void CpuLink::interrupt_taken(std::uint16_t) { m->on_interrupt(); }
std::uint8_t CpuLink::port_in(int port) { return m->port_in(port); }
void CpuLink::port_out(int port, std::uint8_t value, std::uint8_t ddr) { m->port_out(port, value, ddr); }
void CpuLink::io_write(std::uint16_t reg, std::uint8_t value) {
  if (m->io_write_hook) {
    m->io_write_hook(reg, value);
  }
}

void VdgLink::vdg_hs(bool level) { m->on_vdg_hs(level); }
void VdgLink::vdg_fs(bool level) { m->on_vdg_fs(level); }
void VdgLink::vdg_fetch(int nbytes, std::uint16_t* dest) { m->on_vdg_fetch(nbytes, dest); }
void VdgLink::vdg_render_line(unsigned, const std::uint8_t* colours) { m->on_vdg_render_line(colours); }

// ---- construction and reset ----

Machine::Machine(Config config)
    : deck(*this, static_cast<double>(kTickHz) / 3'500'000.0),
      config_(std::move(config)),
      cpu_link{this},
      cpu(cpu_link),
      vdg_link{this},
      vdg(vdg_link) {
  config_.rom.resize(mc10::rom_size(config_.model), 0xFF);
  ram.assign(static_cast<std::size_t>(config_.ram_kb) * 1024, 0);
  synth.set_rates(static_cast<double>(kTickHz), 48000.0);
  picture_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeightPal, 0xFF000000u);
  palette_.fill(0xFF000000u);
  if (mc10::uses_ef9345(config_.model)) {
    ef9345_ = std::make_unique<devices::Ef9345>(config_.charset, kTickHz, devices::Ef9345::Variant::Ef9345,
                                                kEf9345PictureHeight);
    const auto ef_palette = devices::Ef9345::default_palette();
    for (int i = 0; i < 8; ++i) {
      palette_[static_cast<std::size_t>(i)] = ef_palette[static_cast<std::size_t>(i)];
    }
  } else {
    for (int i = 0; i < devices::kVdgColours; ++i) {
      palette_[static_cast<std::size_t>(i)] = kColours[static_cast<std::size_t>(i)];
    }
  }
  printed.reserve(kPrintedRoom);
  if (config_.printer) {
    serial_printer_ = std::make_unique<devices::SerialPrinter>(static_cast<std::uint32_t>(kTickHz), 600);
  }
  columns_.fill(0xFF);
  power_on();
}

void Machine::fill_power_on_ram() { std::fill(ram.begin(), ram.end(), static_cast<std::uint8_t>(0)); }

void Machine::reset_chips() {
  keyboard_strobe_ = 0;  // MAME's machine_reset
  latch_ = 0;
  cassette_out_ = false;
  fetch_col_ = 0;
  out_line_ = 0;
  pal_scanline_ = 0;
  pal_count_ = 0;
  pal_rise_at_ = pal_fall_at_ = Vdg::kNever;
  if (serial_printer_) {
    serial_printer_->power_on();
  }
  if (ef9345_) {
    ef9345_->reset(now_);
    ef_row_ = 0;
  } else {
    vdg.reset(now_);
    update_vdg_mode();
  }
  reschedule();
}

void Machine::power_on() {
  fill_power_on_ram();
  now_ = 0;
  frame_start_ = 0;
  field_done_ = false;
  last_frame_ticks_ = frame_ticks();
  input_read = false;
  columns_.fill(0xFF);
  interrupt_pending_ = false;
  sound_level_ = 0;
  synth.clear();
  if (ef9345_) {
    ef9345_->power_on(0);
    ef_row_ = 0;
    ef_next_ = Vdg::kNever;
  } else {
    vdg.reset(0);
  }
  cpu.power_on();
  printed.clear();
  if (serial_printer_) {
    serial_printer_->power_on();
  }
  keyboard_strobe_ = 0;
  latch_ = 0;
  cassette_out_ = false;
  fetch_col_ = 0;
  out_line_ = 0;
  pal_scanline_ = 0;
  pal_count_ = 0;
  pal_rise_at_ = pal_fall_at_ = Vdg::kNever;
  if (!ef9345_) {
    update_vdg_mode();
  }
  sound_level_ = -((32767 / 3) * volume_ / 100);
  reschedule();
}

void Machine::reset_button() {
  keyboard_strobe_ = 0;
  latch_ = 0;
  cassette_out_ = false;
  if (serial_printer_) {
    serial_printer_->power_on();
  }
  cpu.reset();
  if (ef9345_) {
    ef9345_->reset(now_);
  } else {
    update_vdg_mode();
  }
  update_sound();
}

// ---- time ----

std::int64_t Machine::ef9345_row_time(int row) const {
  // The EF9345's 270 visible lines sit at lines 21-290 of the 312-line PAL field (as the VG-5000's monitor
  // places its 270-line picture); update_scanline is called every 10 lines with scanline 0, 10, ... 260.
  return frame_start_ + static_cast<std::int64_t>(kEf9345TopLine + row * 10) * frame_ticks() / kFrameLinesPal;
}

void Machine::reschedule() {
  if (ef9345_) {
    ef_next_ = ef_row_ < kEf9345Rows ? ef9345_row_time(ef_row_) : Vdg::kNever;
    next_event_ = ef_next_;
    return;
  }
  next_event_ = least(vdg.next_event(), pal_rise_at_, pal_fall_at_);
}

void Machine::run_events_at(std::int64_t at) {
  if (ef9345_) {
    if (ef_next_ == at) {
      ef9345_->update_scanline(ef_row_ * 10, at);
      ++ef_row_;
      reschedule();
    }
    return;
  }
  if (vdg.next_event() == at) {
    vdg.run_event(at);
  } else if (pal_rise_at_ == at) {
    pal_rise_at_ = Vdg::kNever;  // an inserted line's HS rising: the VDG is stopped
  } else if (pal_fall_at_ == at) {
    pal_fall_at_ = Vdg::kNever;
    pal_hs_fall(at);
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
}

void Machine::execute_frame(bool render) {
  render_ = render;
  printed.clear();
  if (serial_printer_) {
    serial_printer_->clear_printed();
  }
  field_done_ = false;
  frame_start_ = now_;
  if (ef9345_) {
    ef_row_ = 0;
    reschedule();
    const std::int64_t target = frame_start_ + frame_ticks();
    while (now_ < target) {
      const int cycles = cpu.step();
      advance(cycles * kCpuTicks);
    }
  } else {
    const std::int64_t guard = 2 * static_cast<std::int64_t>(frame_ticks());
    while (!field_done_ && now_ - frame_start_ < guard) {
      const int cycles = cpu.step();
      advance(cycles * kCpuTicks);
    }
  }
  last_frame_ticks_ = static_cast<int>(now_ - frame_start_);
  if (serial_printer_) {
    serial_printer_->advance(now_);
    const auto& received = serial_printer_->printed();
    const auto n = std::min(received.size(), kPrintedRoom - printed.size());
    printed.insert(printed.end(), received.begin(), received.begin() + static_cast<std::ptrdiff_t>(n));
  }
  if (ef9345_ && render_) {
    render_ef9345();
  }
  ++frame_count;
}

void Machine::render_ef9345() {
  const int width = ef9345_->width();
  const int height = kEf9345PictureHeight;
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* source = ef9345_->row(y);
    std::uint32_t* row = picture_.data() + static_cast<std::size_t>(y) * kPictureWidth;
    for (int x = 0; x < width; ++x) {
      row[x] = palette_[source[x] & 0x07];
    }
  }
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_ticks_));
}

// ---- the bus ----

std::uint8_t Machine::read(std::uint16_t a) {
  if (uses_ef9345() && a >= 0xBF20 && a <= 0xBF29) {
    return ef9345_->read(static_cast<int>(a - 0xBF20), now_);
  }
  if (a == 0xBFFF) {
    input_read = true;
    return read_keyboard();
  }
  const auto rom_start = mc10::rom_base(config_.model);
  if (a >= rom_start && static_cast<std::size_t>(a - rom_start) < config_.rom.size()) {
    return config_.rom[static_cast<std::size_t>(a - rom_start)];
  }
  const auto ram_start = mc10::ram_base(config_.model);
  if (a >= ram_start && static_cast<std::size_t>(a - ram_start) < ram.size()) {
    return ram[static_cast<std::size_t>(a - ram_start)];
  }
  return 0xFF;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if (uses_ef9345() && a >= 0xBF20 && a <= 0xBF29) {
    ef9345_->write(static_cast<int>(a - 0xBF20), v, now_);
    if (io_write_hook) {
      io_write_hook(a, v);
    }
    return;
  }
  if (a == 0xBFFF) {
    latch_write(v);
    if (io_write_hook) {
      io_write_hook(a, v);
    }
    return;
  }
  const auto ram_start = mc10::ram_base(config_.model);
  if (a >= ram_start && static_cast<std::size_t>(a - ram_start) < ram.size()) {
    ram[static_cast<std::size_t>(a - ram_start)] = v;
  }
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  std::uint8_t value = 0xFF;
  if (cpu.peek_internal(a, value)) {
    return value;
  }
  if (uses_ef9345() && a >= 0xBF20 && a <= 0xBF29) {
    const int offset = static_cast<int>(a - 0xBF20);
    if ((offset & 7) != 0) {
      return ef9345_->reg(offset & 7);
    }
    const std::uint8_t status = ef9345_->status();
    return static_cast<std::uint8_t>(ef9345_->busy() ? (status | 0x80) : (status & 0x7F));
  }
  if (a == 0xBFFF) {
    return keyboard_value();
  }
  const auto rom_start = mc10::rom_base(config_.model);
  if (a >= rom_start && static_cast<std::size_t>(a - rom_start) < config_.rom.size()) {
    return config_.rom[static_cast<std::size_t>(a - rom_start)];
  }
  const auto ram_start = mc10::ram_base(config_.model);
  if (a >= ram_start && static_cast<std::size_t>(a - ram_start) < ram.size()) {
    return ram[static_cast<std::size_t>(a - ram_start)];
  }
  return 0xFF;
}

void Machine::poke_ram(std::uint16_t a, std::uint8_t v) {
  if (cpu.poke_internal(a, v)) {
    return;
  }
  const auto ram_start = mc10::ram_base(config_.model);
  if (a >= ram_start && static_cast<std::size_t>(a - ram_start) < ram.size()) {
    ram[static_cast<std::size_t>(a - ram_start)] = v;
  }
}

// ---- the latch, video mode and sound ----

void Machine::latch_write(std::uint8_t v) {
  latch_ = v;
  if (!uses_ef9345()) {
    update_vdg_mode();
  }
  update_sound();
}

void Machine::update_vdg_mode() {
  if (uses_ef9345()) {
    return;
  }
  // MAME's mc10_bfff_w: bit 5 A/G, bits 2-4 GM2-GM0 (bit 2 also INT/EXT), bit 6 CSS.
  const unsigned ag = (latch_ >> 5) & 1u;
  const unsigned gm2 = (latch_ >> 2) & 1u;
  const unsigned gm1 = (latch_ >> 3) & 1u;
  const unsigned gm0 = (latch_ >> 4) & 1u;
  const unsigned css = (latch_ >> 6) & 1u;
  const unsigned mode = (ag << 7) | (gm2 << 6) | (gm1 << 5) | (gm0 << 4) | (css << 3);
  vdg.set_mode(mode, now_);
}

void Machine::update_sound() {
  // The 1-bit DAC is bit 7 of the latch at &BFFF (MAME routes it at 0.0625).
  const int amplitude = (32767 / 3) * volume_ / 100;
  const int level = (latch_ & 0x80) != 0 ? amplitude : -amplitude;
  if (level != sound_level_) {
    const auto t = static_cast<std::uint32_t>(now_ - frame_start_);
    const int delta = level - sound_level_;
    synth.add_delta(t, delta, delta);
    sound_level_ = level;
  }
}

void Machine::set_volume(int v) {
  volume_ = std::clamp(v, 0, 100);
  update_sound();
}

// ---- the keyboard and the 6803's ports ----

void Machine::clear_keys() { columns_.fill(0xFF); }

void Machine::set_key(int row, int column, bool down) {
  if (row < 0 || row > 7 || column < 0 || column > 7) {
    return;
  }
  const auto bit = static_cast<std::uint8_t>(1u << row);
  auto& c = columns_[static_cast<std::size_t>(column)];
  c = static_cast<std::uint8_t>(down ? (c & ~bit) : (c | bit));
}

std::uint8_t Machine::read_keyboard() { return keyboard_value(); }

std::uint8_t Machine::keyboard_value() const {
  if (config_.model == Model::Alice90) {
    // MAME's alice90_bfff_r: read_keyboard_strobe(true) reads only the highest-numbered selected column.
    for (int i = 7; i >= 0; --i) {
      if ((keyboard_strobe_ & (1u << i)) == 0) {
        return columns_[static_cast<std::size_t>(i)];
      }
    }
    return 0xFF;
  }
  std::uint8_t result = 0xFF;
  for (int i = 0; i < 8; ++i) {
    if ((keyboard_strobe_ & (1u << i)) == 0) {
      result = static_cast<std::uint8_t>(result & columns_[static_cast<std::size_t>(i)]);
    }
  }
  return result;
}

std::uint8_t Machine::port2_read() {
  input_read = true;
  // MAME's mc10_port2_r: the keyboard lines PA5/PA6 through columns 0, 2 and 7, serial in (bit 2, tied low),
  // printer OTS (bit 3, high with no printer) and the cassette input (bit 4).
  std::uint8_t result = 0xEB;
  if (serial_printer_) {
    result &= static_cast<std::uint8_t>(~0x08); // MAME's CTS: a fitted printer holds OTS ready low
  }
  if ((keyboard_strobe_ & 0x01) == 0) {
    result &= static_cast<std::uint8_t>(columns_[0] >> 5);
  }
  if ((keyboard_strobe_ & 0x04) == 0) {
    result &= static_cast<std::uint8_t>(columns_[2] >> 5);
  }
  if ((keyboard_strobe_ & 0x80) == 0) {
    result &= static_cast<std::uint8_t>(columns_[7] >> 5);
  }
  if (deck.playing() && deck.ear_bit(now_)) {
    result |= 0x10;
  }
  return result;
}

void Machine::port2_write(std::uint8_t value) {
  // Bit 0: the cassette output (and the printer's TXD). The ROM writes each bit as a level for CSAVE.
  cassette_out_ = (value & 0x01) != 0;
  if (serial_printer_) {
    serial_printer_->line(now_, cassette_out_);
  }
  if (deck.recording()) {
    deck.record_level(cassette_out_, now_);
  }
}

std::uint8_t Machine::port_in(int port) {
  if (port == 0) {
    return keyboard_strobe_;
  }
  if (port == 1) {
    return port2_read();
  }
  return 0xFF;
}

void Machine::port_out(int port, std::uint8_t value, std::uint8_t ddr) {
  (void)ddr;
  if (port == 0) {
    keyboard_strobe_ = value;  // MAME's mc10_port1_w
  } else if (port == 1) {
    port2_write(value);
  }
}

// ---- the VDG ----

void Machine::on_vdg_hs(bool level) {
  if (!level) {
    fetch_col_ = 0;
    if (alice()) {
      ++pal_scanline_;
      // Two blocks of 25 blank lines make the Alice's 312-line 50 Hz field (as the Dragon's and VTech's PAL
      // circuits): at 254 and as FS rises (262).
      if (pal_scanline_ == 254 || pal_scanline_ == 262) {
        pal_count_ = 25;
        vdg.pause();
        pal_rise_at_ = now_ + devices::vdg::kHsRisingEdge;
        pal_fall_at_ = now_ + kLineTicks;
      }
    }
  }
}

void Machine::pal_hs_fall(std::int64_t at) {
  static const std::array<std::uint8_t, kLineTicks + 8> kBlank = [] {
    std::array<std::uint8_t, kLineTicks + 8> line{};
    line.fill(static_cast<std::uint8_t>(devices::Vdg6847Colour::Black));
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
  if (level) {
    field_done_ = true;
    out_line_ = 0;
    pal_scanline_ = 0;
  }
}

void Machine::on_vdg_fetch(int nbytes, std::uint16_t* dest) {
  const unsigned line = vdg.scanline();
  if (line < static_cast<unsigned>(devices::vdg::kActiveAreaStart) ||
      line >= static_cast<unsigned>(devices::vdg::kActiveAreaEnd)) {
    for (int i = 0; i < nbytes; ++i) {
      dest[i] = 0x1FF;
    }
    return;
  }
  const unsigned active = line - devices::vdg::kActiveAreaStart;
  const unsigned ag = (latch_ >> 5) & 1u;
  const unsigned gm = (((latch_ >> 2) & 1u) << 2) | (((latch_ >> 3) & 1u) << 1) | ((latch_ >> 4) & 1u);
  const unsigned lpr = ag != 0 ? static_cast<unsigned>(kLinesPerRow[gm]) : 12u;
  const unsigned row = active / lpr;
  const bool gm0 = (gm & 1u) != 0;
  const bool is32 = ag == 0 || !(gm == 0 || (gm0 && gm != 7));
  const unsigned bpl = is32 ? 32u : 16u;
  const unsigned base = (row * bpl) & 0x0FFFu;  // the 6847 sees the first 4K of RAM
  const unsigned int_ext = (latch_ & 0x04) != 0 ? 0x0400u : 0u;
  for (int i = 0; i < nbytes; ++i) {
    const auto offset = static_cast<std::size_t>((base + fetch_col_ + static_cast<unsigned>(i)) & 0x0FFFu);
    const std::uint8_t v = offset < ram.size() ? ram[offset] : 0xFF;
    // Bits 6 and 7 of the video RAM are the VDG's INV and A/S inputs (MAME's mc6847_videoram_r).
    dest[i] = static_cast<std::uint16_t>(v | ((v & 0xC0u) << 2) | int_ext);
  }
  fetch_col_ += static_cast<std::uint32_t>(nbytes);
}

void Machine::on_vdg_render_line(const std::uint8_t* colours) {
  const int top = alice() ? kPictureTopPal : kPictureTopNtsc;
  const int height = picture_height();
  const int y = out_line_ - top;
  ++out_line_;
  if (!render_ || y < 0 || y >= height) {
    return;
  }
  std::uint32_t* row = picture_.data() + static_cast<std::size_t>(y) * kPictureWidth;
  const std::uint8_t* src = colours + kPictureLeft;
  for (int x = 0; x < kPictureWidth; ++x) {
    row[x] = palette_[src[x] & 0x0F];
  }
}

void Machine::on_instruction(std::uint16_t pc) {
  if (step_hook) {
    step_hook(pc, interrupt_pending_);
  }
  interrupt_pending_ = false;
  if (config_.accelerate_loaders && pc >= kTapeBitRead && pc <= kTapeWaitFall && deck.playing() && !deck.recording()) {
    if (pc == kTapeBitRead) {
      accelerate_tape();
    } else if (pc == kTapeWaitPeriod || pc == kTapeWaitRise || pc == kTapeWaitFall) {
      accelerate_leader(pc);
    }
  }
}

// ---- loader acceleration (docs/mc10.md) ----
//
// The BASIC ROM's bit reader (at &FF22, called for every bit of every block and by the sync search) waits for the
// cassette signal's edges by polling port 2 in a 25-cycle loop: BSR &FF3D (INC &427D : LDB $03 : ANDB #$10 : RTS),
// looping until the line is at the level it wants. Here the routine runs outside the CPU with the tape moved on by
// the polls it would have taken (the machine's clock doesn't move: to it the tape played faster), its counter
// &427D, B and flags left as the ROM leaves them, then the routine's RTS. Only where the ROM's bytes are the
// MC-10's (both models' BASICs have them identical), and only while the tape plays.
namespace {

constexpr std::uint8_t kBitReadBytesMc10[] = {0x8D, 0x08, 0xF6, 0x42, 0x7D, 0x5A, 0xF1, 0x42, 0x2C, 0x39};
constexpr std::uint8_t kBitWaitBytesMc10[] = {0x7F, 0x42, 0x7D, 0x7D, 0x42, 0x7E, 0x26, 0x11,
                                               0x8D, 0x07, 0x26, 0xFC, 0x8D, 0x03, 0x27, 0xFC, 0x39};
// The Alice 32/90's 16K ROM has the same routines at the same addresses (&FF22, wait loop &FF2C), with its
// variables at &327D/&327E/&322C.
constexpr std::uint8_t kBitReadBytesAlice32[] = {0x8D, 0x08, 0xF6, 0x32, 0x7D, 0x5A, 0xF1, 0x32, 0x2C, 0x39};
constexpr std::uint8_t kBitWaitBytesAlice32[] = {0x7F, 0x32, 0x7D, 0x7D, 0x32, 0x7E, 0x26, 0x11,
                                                  0x8D, 0x07, 0x26, 0xFC, 0x8D, 0x03, 0x27, 0xFC, 0x39};

} // namespace

void Machine::tape_advance(std::int64_t ticks) {
  while (ticks > 0 && !tape_gone_) {
    const auto edge = deck.cycles_to_next_edge(now_);
    if (edge < 0 || !deck.playing()) {
      tape_gone_ = true;
      break;
    }
    if (ticks < edge) {
      deck.advance(now_, ticks);
      ticks = 0;
    } else {
      deck.skip_edge(now_, 0);
      ticks -= edge;
    }
  }
  tape_level_ = deck.playing() && deck.ear_bit(now_);
}

void Machine::accelerate_tape() {
  const auto at = [&](std::uint16_t a) { return peek(a); };
  const bool ef9345 = uses_ef9345();
  constexpr std::uint16_t kBitRead = 0xFF22;
  constexpr std::uint16_t kWaitLoop = 0xFF2C;
  const std::uint16_t counter_addr = ef9345 ? 0x327D : 0x427D;
  const std::uint16_t invert_addr = ef9345 ? 0x327E : 0x427E;
  const std::uint16_t threshold_addr = ef9345 ? 0x322C : 0x422C;
  const auto read_bytes = ef9345 ? std::span<const std::uint8_t>(kBitReadBytesAlice32)
                                 : std::span<const std::uint8_t>(kBitReadBytesMc10);
  const auto wait_bytes = ef9345 ? std::span<const std::uint8_t>(kBitWaitBytesAlice32)
                                 : std::span<const std::uint8_t>(kBitWaitBytesMc10);
  for (std::size_t i = 0; i < read_bytes.size(); ++i) {
    if (at(static_cast<std::uint16_t>(kBitRead + i)) != read_bytes[i]) {
      return;
    }
  }
  for (std::size_t i = 0; i < wait_bytes.size(); ++i) {
    if (at(static_cast<std::uint16_t>(kWaitLoop + i)) != wait_bytes[i]) {
      return;
    }
  }
  // The poll loop's first sample is 33 CPU cycles into the routine (BSR + CLR + TST + BNE + BSR + INC), then one
  // every 25 cycles.
  constexpr std::int64_t kPollTicks = 25 * kCpuTicks;
  const bool inverted = at(invert_addr) != 0;
  int phase = 0;  // 0: wait for the first level, 1: wait for the other
  unsigned count = 0;
  tape_gone_ = false;
  std::int64_t pending = 33 * kCpuTicks;
  for (;;) {
    tape_advance(pending);
    pending = kPollTicks;
    ++count;
    const bool level = tape_level_;
    bool done;
    if (!inverted) {
      // &FF34: loop while high, then &FF38 loop while low
      done = phase == 0 ? !level : level;
    } else {
      // &FF45: loop while low, then &FF49 loop while high
      done = phase == 0 ? level : !level;
    }
    if (done) {
      if (phase == 0) {
        phase = 1;
      } else {
        break;
      }
    }
    if (tape_gone_ || count > 0xFFFF) {
      break;
    }
  }
  // the rest of the routine after the last poll's sample: the poll body's tail, its RTS, FF22's LDB/DECB/CMPB and
  // RTS (31 cycles), which the tape moves on by as it would have in real time
  tape_advance(33 * kCpuTicks);
  input_read = true;
  write(counter_addr, static_cast<std::uint8_t>(count));
  const auto b = static_cast<std::uint8_t>(count - 1);
  cpu.B = b;
  const auto threshold = at(threshold_addr);
  const std::uint32_t r = static_cast<std::uint32_t>(b) - threshold;
  cpu.CC = static_cast<std::uint8_t>(cpu.CC & ~(Cpu::CC_N | Cpu::CC_Z | Cpu::CC_V | Cpu::CC_C));
  if ((r & 0x80) != 0) { cpu.CC |= Cpu::CC_N; }
  if ((r & 0xFF) == 0) { cpu.CC |= Cpu::CC_Z; }
  if (((static_cast<unsigned>(b) ^ threshold ^ r ^ (r >> 1)) & 0x80) != 0) { cpu.CC |= Cpu::CC_V; }
  if ((r & 0x100) != 0) { cpu.CC |= Cpu::CC_C; }
  // the routine's RTS
  cpu.PC = static_cast<std::uint16_t>((at(static_cast<std::uint16_t>(cpu.S + 1)) << 8) |
                                      at(static_cast<std::uint16_t>(cpu.S + 2)));
  cpu.S = static_cast<std::uint16_t>(cpu.S + 2);
}

// The leader's detector (&FF4F) calls the same routine's loops one at a time: &FF34 (while high, then while low), &FF38
// (while low) and &FF49 (while high). It clears the counter itself and compares it afterwards.
void Machine::accelerate_leader(std::uint16_t pc) {
  const bool ef9345 = uses_ef9345();
  const std::uint16_t counter_addr = ef9345 ? 0x327D : 0x427D;
  const auto page = static_cast<std::uint8_t>(counter_addr >> 8);
  const std::uint8_t loops[] = {0x8D, 0x07, 0x26, 0xFC, 0x8D, 0x03, 0x27, 0xFC, 0x39, 0x7C, page, 0x7D, 0xD6,
                                0x03, 0xC4, 0x10, 0x39, 0x8D, 0xF6, 0x27, 0xFC, 0x8D, 0xF2, 0x26, 0xFC, 0x39};
  for (std::size_t i = 0; i < std::size(loops); ++i) {
    if (peek(static_cast<std::uint16_t>(kTapeWaitPeriod + i)) != loops[i]) {
      return;
    }
  }
  constexpr std::int64_t kPollTicks = 25 * kCpuTicks;
  constexpr std::int64_t kFirstPollTicks = 12 * kCpuTicks; // BSR and INC
  constexpr std::int64_t kReturnTicks = 15 * kCpuTicks;    // ANDB, RTS, the branch and the loop's own RTS
  constexpr int kLongest = 50'000;                         // a silent tape: the CPU goes round once more
  std::uint8_t count = peek(counter_addr);
  std::int64_t pending = kFirstPollTicks;
  std::uint16_t loop = pc;
  bool done = false;
  tape_gone_ = false;
  for (int poll = 0; poll < kLongest && !done; ++poll) {
    tape_advance(pending);
    if (tape_gone_) {
      break;
    }
    pending = kPollTicks;
    ++count;
    const bool waits_for = loop == kTapeWaitRise; // the level that ends this loop
    if (tape_level_ == waits_for) {
      done = loop != kTapeWaitPeriod;
      loop = kTapeWaitRise;
    }
  }
  input_read = true;
  write(counter_addr, count);
  if (!done) {
    cpu.PC = loop;
    return;
  }
  tape_advance(kReturnTicks);
  cpu.B = pc == kTapeWaitFall ? 0x00 : 0x10; // what ANDB left
  cpu.CC = static_cast<std::uint8_t>(cpu.CC & ~(Cpu::CC_N | Cpu::CC_Z | Cpu::CC_V));
  if (cpu.B == 0) {
    cpu.CC |= Cpu::CC_Z;
  }
  cpu.PC = static_cast<std::uint16_t>((peek(static_cast<std::uint16_t>(cpu.S + 1)) << 8) |
                                      peek(static_cast<std::uint16_t>(cpu.S + 2)));
  cpu.S = static_cast<std::uint16_t>(cpu.S + 2);
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("MC10Machine", 2, [&] {
    ar.sync("now", now_);
    ar.sync("frame_start", frame_start_);
    ar.sync("last_frame_ticks", last_frame_ticks_);
    ar.sync("field_done", field_done_);
    ar.sync("frame_count", frame_count);
    ar.sync("keyboard_strobe", keyboard_strobe_);
    ar.sync("latch", latch_);
    ar.sync("cassette_out", cassette_out_);
    ar.sync("fetch_col", fetch_col_);
    ar.sync("out_line", out_line_);
    ar.sync("pal_scanline", pal_scanline_);
    ar.sync("pal_count", pal_count_);
    ar.sync("pal_rise_at", pal_rise_at_);
    ar.sync("pal_fall_at", pal_fall_at_);
    ar.sync("sound_level", sound_level_);
    ar.sync("volume", volume_);
    ar.sync("input_read", input_read);
    ar.sync_array("columns", std::span(columns_));
    ar.sync_vector("ram", ram);
    cpu.sync_state(ar);
    if (ef9345_) {
      ar.sync("ef_row", ef_row_);
      ef9345_->sync_state(ar);
    } else {
      vdg.sync_state(ar);
    }
    deck.sync_state(ar);
    synth.sync_state(ar);
    if (serial_printer_ && ar.section_version() >= 2) {
      serial_printer_->sync_state(ar);
    }
    if (ar.is_reading()) {
      reschedule();
    }
  });
}

} // namespace vitrine::cores::mc10
