// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2018 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) @ 939e65233b
//               src/memory.cpp, src/ted_init.cpp and src/plus4vm.cpp (the
//   memory map, the ROM banking, the 7501's I/O port and its wiring to the serial bus and the datasette),
//   GPL-2.0-or-later.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "cores/c16/machine.h"

#include "emu/types.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace vitrine::cores::c16 {

namespace {

constexpr std::uint32_t kPalCrystal = 17'734'475;
constexpr std::uint32_t kNtscCrystal = 14'318'180;

} // namespace

bool is_ntsc(Model model) { return model == Model::C16Ntsc || model == Model::Plus4Ntsc || model == Model::C232; }

int ram_kb(Model model) {
  switch (model) {
    case Model::C16_64K:
    case Model::Plus4:
    case Model::Plus4Ntsc: return 64;
    case Model::C232: return 32;
    default: return 16;
  }
}

bool is_plus4(Model model) { return model == Model::Plus4 || model == Model::Plus4Ntsc || model == Model::C232; }

// ---- the buses ----

std::uint8_t Link::read(std::uint16_t address) { return m->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { m->write(address, value); }

void TedBus::ted_half(bool odd) { m->half_cycle(odd); }
void TedBus::cpu_cycle(bool rdy_low) { m->cpu_cycle(rdy_low); }
std::uint8_t TedBus::ted_fetch(std::uint16_t address, devices::TedFetch kind) { return m->ted_fetch(address, kind); }
void TedBus::ted_irq(bool level) {
  m->irq_ = level;
  m->cpu_.set_irq(level);
}
void TedBus::ted_sound(int level) { m->sound(level); }

// ---- the machine ----

Machine::Machine(Config config)
    : deck(*this, (is_ntsc(config.model) ? kNtscCrystal / 8.0 : kPalCrystal / 10.0) / 3'500'000.0),
      config_(std::move(config)), cpu_(link_, devices::M6502Variant::Nmos6502), ted_(ted_bus_), ram_(0x10000, 0),
      synth_(4096) {
  config_.basic.resize(0x4000, 0xFF);
  config_.kernal.resize(0x4000, 0xFF);
  ram_mask_ = config_.ram_kb >= 64 ? 0xFFFF : config_.ram_kb >= 32 ? 0x7FFF : 0x3FFF;
  const auto rom = [](std::vector<std::uint8_t>& v) -> const std::vector<std::uint8_t>* {
    if (v.empty()) {
      return nullptr;
    }
    v.resize(0x4000, 0xFF);
    return &v;
  };
  roms_[0] = {rom(config_.basic), rom(config_.kernal)};
  roms_[1] = {rom(config_.function_lo), rom(config_.function_hi)};
  roms_[2] = {rom(config_.cart_lo), rom(config_.cart_hi)};
  roms_[3] = {rom(config_.cart2_lo), rom(config_.cart2_hi)};
  if (!config_.drive1551_rom.empty()) {
    drive1551_ = std::make_unique<devices::Cbm1551>(devices::Cbm1551::Config{config_.drive1551_rom, 8});
  } else if (!config_.drive_rom.empty()) {
    drive_ = std::make_unique<devices::Cbm1541>(devices::Cbm1541::Config{config_.drive_rom, 8});
  }
  if (config_.printer) {
    printer_ = std::make_unique<devices::CbmSerialPrinter>(4);
  }
  power_on();
}

std::uint32_t Machine::crystal_hz() const { return is_ntsc(config_.model) ? kNtscCrystal : kPalCrystal; }

double Machine::double_clock_hz() const {
  return static_cast<double>(crystal_hz()) * 2.0 / static_cast<double>(ted_.single_clock_length());
}

void Machine::power_on() {
  // DRAM comes up as alternate bytes of $00 and $FF (plus4emu's default pattern)
  for (std::size_t a = 0; a < ram_.size(); ++a) {
    ram_[a] = (a & 1) != 0 ? 0xFF : 0x00;
  }
  ted_.power_on();
  if (is_ntsc(config_.model)) {
    // (the KERNAL sets $FF07 bit 6 on an NTSC machine; the TED starts in PAL)
  }
  rom_lo_ = rom_hi_ = 0;
  port_ddr_ = port_data_ = 0;
  user_port_ = 0xFF;
  acia_.reset();
  port_changed();
  cpu_.power_on();
  held_ = rdy_next_ = false;
  irq_ = false;
  if (drive_) {
    drive_->power_on();
  }
  if (drive1551_) {
    drive1551_->power_on();
  }
  if (printer_) {
    printer_->power_on();
  }
  drive_acc_ = 0;
  synth_.set_rates(double_clock_hz(), static_cast<double>(emu::kAudioSampleRate));
  synth_clock_ = double_clock_hz();
  synth_.clear();
  sound_level_ = 0;
  update_tape();
}

void Machine::reset() {
  // The reset button: the 7501's RESET (its port's direction cleared), the ROM banks back to BASIC and the
  // KERNAL and mapped in (else the CPU would take its reset vector from RAM), the serial bus's RESET.
  rom_lo_ = rom_hi_ = 0;
  ted_.set_rom_selected(true);
  port_ddr_ = port_data_ = 0;
  port_changed();
  cpu_.reset_now();
  if (drive_) {
    drive_->reset();
  }
  if (drive1551_) {
    drive1551_->reset();
  }
}

// ---- memory ----

const std::uint8_t* Machine::rom_page(std::uint16_t a) const {
  const std::vector<std::uint8_t>* rom = nullptr;
  if (a < 0xC000) {
    rom = roms_[static_cast<std::size_t>(rom_lo_)][0];
  } else if (a >= 0xFC00 && a < 0xFD00) {
    rom = roms_[0][1];  // the KERNAL's page at $FC00 is always bank 0's (the banking code is there)
  } else {
    rom = roms_[static_cast<std::size_t>(rom_hi_)][1];
  }
  return rom != nullptr ? rom->data() : nullptr;
}

std::uint8_t Machine::port_read() const {
  // bit 4 the cassette read line, bits 6 and 7 the serial bus's CLK and DATA (high: 1); bit 5 isn't there
  auto in = static_cast<std::uint8_t>(0xCF | (tape_level_ ? 0x10 : 0));
  if (!clk_line_) {
    in &= static_cast<std::uint8_t>(~0x40);
  }
  if (!data_line_) {
    in &= static_cast<std::uint8_t>(~0x80);
  }
  return static_cast<std::uint8_t>((in & ~port_ddr_) | (port_data_ & port_ddr_));
}

void Machine::port_changed() {
  // The port's outputs through the 7406 inverters onto the serial bus: a 1 pulls its line low. An input reads as
  // 1. A pin of bits 6-7 (the bus's inputs) made an output at 0 pulls the line too (plus4emu's model).
  auto out = static_cast<std::uint8_t>(port_data_ | ~port_ddr_);
  const auto low = static_cast<std::uint8_t>(~out);
  out = static_cast<std::uint8_t>(out | ((low & 0x80) >> 7) | ((low & 0x40) >> 5));
  data_out_ = (out & 0x01) != 0;
  clk_out_ = (out & 0x02) != 0;
  atn_out_ = (out & 0x04) != 0;
  if (!drive_ && !printer_) {
    clk_line_ = !clk_out_;
    data_line_ = !data_out_;
  }
  update_tape();
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if (a < 2) {
    return a == 0 ? static_cast<std::uint8_t>(port_ddr_ & 0xDF) : port_read();
  }
  if (a < 0x8000) {
    return ram_[a & ram_mask_];
  }
  if (a >= 0xFD00 && a < 0xFF00) {
    return io_peek(a);
  }
  if (a >= 0xFF00 && a < 0xFF20) {
    return ted_.peek(a & 0x1F);
  }
  if (ted_.rom_selected()) {
    const std::uint8_t* p = rom_page(a);
    return p != nullptr ? p[a & 0x3FFF] : ted_.data_bus;
  }
  if (a == 0xFF3E || a == 0xFF3F) {
    return 0xFF;
  }
  return ram_[a & ram_mask_];
}

std::uint8_t Machine::bus_read(std::uint16_t a) {
  if (a >= 0xFD00 && a < 0xFF20) {
    return a < 0xFF00 ? io_read(a) : ted_.read(a & 0x1F);
  }
  if (a >= 2 && (a < 0x8000 || (!ted_.rom_selected() && a != 0xFF3E && a != 0xFF3F))) {
    if (ram_access_hook && !cpu_.sync()) {
      ram_access_hook(a, false);
    }
    return ram_[a & ram_mask_];
  }
  return peek(a);
}

std::uint8_t Machine::read(std::uint16_t a) {
  // a read RDY holds is made again; those before the last have no effect
  const std::uint8_t v = held_ ? peek(a) : bus_read(a);
  ted_.data_bus = v;
  return v;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  ted_.data_bus = v;
  if (a < 2) {
    if (a == 0) {
      port_ddr_ = static_cast<std::uint8_t>(v & 0xDF);
    } else {
      port_data_ = v;
    }
    port_changed();
    return;
  }
  if (a >= 0xFD00 && a < 0xFF40 && (a < 0xFF20 || a >= 0xFF3E)) {
    if (io_write_hook) {
      io_write_hook(a, v);
    }
    if (a >= 0xFF00) {
      if (a < 0xFF20) {
        ted_.write(a & 0x1F, v);
        if ((a & 0x1F) == 0x08) {
          input_read = true;
        }
      } else {
        ted_.set_rom_selected(a == 0xFF3E);
      }
      return;
    }
    io_write(a, v);
    return;
  }
  ram_[a & ram_mask_] = v;  // (the ROMs are written through to the RAM beneath)
  if (ram_access_hook) {
    ram_access_hook(a, true);
  }
}

// ---- I/O ($FD00-$FEFF) ----

std::uint8_t Machine::io_peek(std::uint16_t a) const {
  if (a >= 0xFEC0 && drive1551_) {
    std::uint8_t v = 0;
    if (drive1551_->host_read(a, v)) {
      return v;  // the 1551's cable (TCBM): device 8 at $FEF0
    }
  }
  if (a < 0xFD10) {
    return is_plus4(config_.model) ? acia_.peek(a & 3) : ted_.data_bus;
  }
  if (a < 0xFD20) {
    // the 6529 on the user port (bit 2: the cassette's sense, low while a key is down)
    return static_cast<std::uint8_t>(user_port_ & (play_down_ ? 0xFB : 0xFF));
  }
  if (a >= 0xFD30 && a < 0xFD40) {
    return static_cast<std::uint8_t>(ted_.keyboard_select & 0xFF);  // the keyboard's 6529
  }
  return ted_.data_bus;
}

std::uint8_t Machine::io_read(std::uint16_t a) {
  if (a < 0xFD10 && is_plus4(config_.model)) {
    return acia_.read(a & 3);  // the Plus/4's 6551 (nothing on its serial port)
  }
  return io_peek(a);
}

void Machine::io_write(std::uint16_t a, std::uint8_t v) {
  if (a >= 0xFEC0 && drive1551_ && drive1551_->host_write(a, v)) {
    return;
  }
  if (a < 0xFD10 && is_plus4(config_.model)) {
    acia_.write(a & 3, v);
    acia_.sent.clear();
  } else if (a >= 0xFD10 && a < 0xFD20) {
    user_port_ = v;
  } else if (a >= 0xFD30 && a < 0xFD40) {
    ted_.keyboard_select = v | 0xFF00;
  } else if (a == 0xFDCF && config_.debug_register) {
    debug_ = {1, v};
  } else if (a >= 0xFDD0 && a < 0xFDE0) {
    // the ROM banks: A0-A1 the one at $8000, A2-A3 the one at $C000
    rom_lo_ = a & 0x03;
    rom_hi_ = (a >> 2) & 0x03;
  }
}

// ---- the TED's side ----

std::uint8_t Machine::ted_fetch(std::uint16_t a, devices::TedFetch kind) {
  switch (kind) {
    case devices::TedFetch::Dma: return peek(a);
    case devices::TedFetch::BitmapRam:
      if ((a & 0xFFE0) == 0xFF00) {
        return ted_.peek(a & 0x1F);
      }
      return ram_[a & ram_mask_];
    case devices::TedFetch::BitmapRom: {
      if (a < 0x8000 || (a >= 0xFD00 && a < 0xFF00)) {
        return ted_.data_bus;
      }
      if ((a & 0xFFE0) == 0xFF00) {
        return ted_.peek(a & 0x1F);
      }
      const std::uint8_t* p = rom_page(a);
      return p != nullptr ? p[a & 0x3FFF] : ted_.data_bus;
    }
  }
  return ted_.data_bus;
}

void Machine::half_cycle(bool /*odd*/) {
  ++half_cycles_;
  if (half_cycles_ >= next_tape_edge_ && deck.playing()) {
    tape_edge();
  }
  serial_bus();
}

void Machine::cpu_cycle(bool rdy_low) {
  // RDY: a cycle the TED holds the CPU in repeats the read before it (the 6502's RDY as floooh's core models it:
  // the hold takes effect in the cycle after the one RDY fell in, which is the 7501's own timing for a read)
  cpu_.set_rdy(rdy_next_);
  held_ = rdy_next_ && !cpu_.writing();
  rdy_next_ = rdy_low;
  const bool starting = cpu_.sync() && !cpu_.rdy_pin();
  if (starting && config_.accelerate_loaders) {
    (void)accelerate();  // (a KERNAL tape routine run at once: the CPU goes on from its RTS)
  }
  if (step_hook) {
    const std::uint16_t fetched = cpu_.address();
    cpu_.decode();
    if (starting) {
      if (cpu_.interrupting()) {
        hook_interrupt_ = true;
      } else {
        step_hook(fetched, hook_interrupt_);
        hook_interrupt_ = false;
      }
    }
  } else {
    cpu_.decode();
  }
  cpu_.access();
}

void Machine::sound(int level) {
  if (level != sound_level_) {
    const int delta = (level - sound_level_) * volume_ / 100;
    sound_level_ = level;
    if (delta != 0) {
      synth_.add_delta(static_cast<std::uint32_t>(half_cycles_ - frame_start_), delta, delta);
    }
  }
}

// ---- input ----

void Machine::clear_keys() {
  matrix_.fill(0);
  shift_lock_ = false;
}

void Machine::set_key(int row, int bit, bool down) {
  if (row < 0 || row > 7 || bit < 0 || bit > 7) {
    return;
  }
  auto& m = matrix_[static_cast<std::size_t>(row)];
  m = down ? static_cast<std::uint8_t>(m | (1 << bit)) : static_cast<std::uint8_t>(m & ~(1 << bit));
}

void Machine::set_joystick(int port, std::uint8_t bits) { joystick_[static_cast<std::size_t>(port & 1)] = bits; }

// ---- the serial bus ----

void Machine::serial_bus() {
  if (!drive1551_ && !drive_ && !printer_) {
    return;
  }
  // the devices' microseconds against the crystal (a half-cycle is half a single clock's crystal cycles)
  drive_acc_ += 1'000'000ULL * static_cast<std::uint64_t>(ted_.single_clock_length() / 2);
  const std::uint32_t crystal = crystal_hz();
  while (drive_acc_ >= crystal) {
    drive_acc_ -= crystal;
    if (drive1551_) {
      drive1551_->tick();
    }
    const bool printer_data = printer_ && printer_->pulls_data();
    bool drive_clk = false, drive_data = false;
    if (drive_) {
      drive_->set_bus({atn_out_, clk_out_, data_out_ || printer_data});
      drive_->tick();
      drive_clk = drive_->pulls_clk();
      drive_data = drive_->pulls_data();
    }
    if (printer_) {
      // the printer (device 4) sees the others' pulls, then adds its own
      printer_->tick(atn_out_, clk_out_ || drive_clk, data_out_ || drive_data);
    }
    clk_line_ = !(clk_out_ || drive_clk);
    data_line_ = !(data_out_ || drive_data || (printer_ && printer_->pulls_data()));
  }
}
// ---- the datasette ----

void Machine::tape_press_play() {
  if (!deck.loaded()) {
    return;
  }
  play_down_ = true;
  update_tape();
}

void Machine::tape_press_record() {
  play_down_ = true;
  deck.record();
  update_tape();
}

void Machine::tape_press_stop() {
  play_down_ = false;
  deck.stop();
  update_tape();
}

void Machine::update_tape() {
  const auto out = static_cast<std::uint8_t>(port_data_ | ~port_ddr_);
  motor_on_ = (out & 0x08) == 0;
  deck.record_level((out & 0x02) != 0, static_cast<std::int64_t>(half_cycles_));
  move_tape();
}

void Machine::move_tape() {
  if (deck.recording()) {
    return;
  }
  const bool moving = play_down_ && motor_on_;
  if (moving && !deck.playing()) {
    deck.play();
    next_tape_edge_ = half_cycles_;
  } else if (!moving && deck.playing()) {
    (void)deck.ear_bit(static_cast<std::int64_t>(half_cycles_));
    deck.stop(false);
  }
  if (!deck.playing() && play_down_ && !deck.loaded() && !deck.recording()) {
    play_down_ = false;
  }
}

void Machine::tape_edge() {
  const auto now = static_cast<std::int64_t>(half_cycles_);
  tape_level_ = deck.ear_bit(now);
  const auto wait = deck.cycles_to_next_edge(now);
  next_tape_edge_ = wait < 0 ? ~0ULL : half_cycles_ + static_cast<std::uint64_t>(std::max<std::int64_t>(wait, 1));
  if (!deck.playing()) {
    next_tape_edge_ = ~0ULL;
    play_down_ = false;  // the end of the tape: the keys come up
  }
}

// ---- loader acceleration (docs/c16.md) ----
//
// The KERNAL reads tape a wave at a time in one routine ($E5FD in every KERNAL revision: 318004 and 318005): it
// waits for the line to go high and then low, starts TED timers 2 and 3 on the thresholds the leader calibrated
// ($07B8-$07BD: T, 2T, and 2T again for the last stretch), and classifies the wave by how long its low half lasts:
// short (it ends before T: V set), medium (before 2T: N and V clear), long (before 2T, then the line high when a
// further 2T has run: N set), or an error (C set: still low). On entry the routine is run outside the CPU, the same
// comparisons made against the tape's next edges, the registers and flags left as its RTS leaves them, and the tape
// moved on by the time the routine would have taken; the machine's own clock doesn't move. Only where the bytes are
// the routine's, with the KERNAL mapped in, the tape moving, and RUN/STOP not held (the routine checks it); and not
// across a pause (a wait of more than a frame), which the routine and its watchdog take in real time.
bool Machine::accelerate() {
  static constexpr std::uint8_t kEntry[] = {0xAE, 0xB8, 0x07, 0xAC, 0xB9, 0x07, 0xAD, 0xBB, 0x07, 0x48};
  const std::uint16_t pc = cpu_.address();
  if (pc != 0xE5FD || !ted_.rom_selected() || rom_hi_ != 0 || !deck.playing() || deck.recording() || !motor_on_ ||
      (matrix_[7] & 0x80) != 0) {
    return false;
  }
  for (std::size_t i = 0; i < sizeof kEntry; ++i) {
    if (peek(static_cast<std::uint16_t>(pc + i)) != kEntry[i]) {
      return false;
    }
  }
  // only when the KERNAL's own tape code called it: a game's loader that borrows the routine may time the waves
  // around it with the TED's timers, which an accelerated call doesn't move
  {
    const auto lo = peek(static_cast<std::uint16_t>(0x0100 | static_cast<std::uint8_t>(cpu_.S + 1)));
    const auto hi = peek(static_cast<std::uint16_t>(0x0100 | static_cast<std::uint8_t>(cpu_.S + 2)));
    const auto caller = static_cast<std::uint16_t>(lo | hi << 8);
    if (caller < 0xE000 || caller >= 0xF000) {
      return false;
    }
  }
  // the tape's next half waves from now: the rest of the current one, then those after it
  const auto now = static_cast<std::int64_t>(half_cycles_);
  std::array<std::int64_t, 8> halves{};
  std::array<bool, 8> levels{};
  {
    const auto first = deck.cycles_to_next_edge(now);
    if (first < 0) {
      return false;
    }
    halves[0] = first;
    levels[0] = deck.ear_bit(now);
    const auto& blocks = deck.blocks();
    int b = deck.current_block();
    int p = deck.position();
    const double f = double_clock_hz() / 3'500'000.0;
    bool level = levels[0];
    for (std::size_t i = 1; i < halves.size(); ++i) {
      ++p;
      while (b >= 0 && b < static_cast<int>(blocks.size()) && p >= static_cast<int>(blocks[static_cast<std::size_t>(b)].periods.size())) {
        ++b;
        p = 0;
      }
      if (b < 0 || b >= static_cast<int>(blocks.size())) {
        return false;  // (the end of the tape: in real time)
      }
      const auto& blk = blocks[static_cast<std::size_t>(b)];
      halves[i] = static_cast<std::int64_t>(blk.periods[static_cast<std::size_t>(p)] * f);
      level = static_cast<std::size_t>(p) < blk.levels.size() ? blk.levels[static_cast<std::size_t>(p)] != 0 : !level;
      levels[i] = level;
    }
  }
  constexpr std::int64_t kFrameWait = 40'000;  // longer than this between edges: a pause, taken in real time
  const auto t2 = 2 * static_cast<std::int64_t>(peek(0x07B8) | peek(0x07B9) << 8);
  const auto t3 = 2 * static_cast<std::int64_t>(peek(0x07BA) | peek(0x07BB) << 8);
  const auto t2b = 2 * static_cast<std::int64_t>(peek(0x07BC) | peek(0x07BD) << 8);
  // the time each step takes, in double-clock cycles (the CPU in double clock: the screen is off while it loads)
  constexpr std::int64_t kEntryCycles = 24;    // LDX, LDY, LDA, PHA, LDA, PHA, LDA #
  constexpr std::int64_t kTimers = 12;         // STX $FF02, STY $FF03: timer 2 starts
  constexpr std::int64_t kTimer3 = 12;         // PLA, STA $FF04, PLA, STA $FF05: timer 3 starts
  constexpr std::int64_t kCheckGlitch = 20;    // STA $FF09, LDA $01, CMP $01, BNE, AND, BNE
  constexpr std::int64_t kStopCheck = 121;     // JSR $E3CE (the RUN/STOP key)
  constexpr std::int64_t kReload = 24;         // the line checked, timer 2 reloaded for the last stretch
  constexpr std::int64_t kReturn = 20;         // the result's BIT, CLC (or SEC), RTS
  std::int64_t t = kEntryCycles;
  std::size_t i = 0;
  std::int64_t into = 0;  // how far into halves[i] time t is
  const auto advance_to_edge = [&]() -> bool {
    // on to the start of the next half wave
    const std::int64_t left = halves[i] - into;
    if (left > kFrameWait || i + 1 >= halves.size()) {
      return false;
    }
    t += left;
    ++i;
    into = 0;
    return true;
  };
  const auto pass = [&](std::int64_t cycles) -> bool {
    // time passes within the waves
    into += cycles;
    t += cycles;
    while (into >= halves[i]) {
      into -= halves[i];
      if (++i >= halves.size()) {
        return false;
      }
    }
    return true;
  };
  bool c = false, n = false, v = false;
  std::uint8_t a = 0x10;
  for (int attempt = 0;; ++attempt) {
    if (attempt > 2) {
      return false;
    }
    // wait for the line high, then for it to fall
    if (!levels[i] && !advance_to_edge()) {
      return false;
    }
    if (!advance_to_edge()) {
      return false;
    }
    if (levels[i]) {
      return false;  // (two highs in a row: not a tape this routine reads)
    }
    const std::int64_t fall = t;
    if (!pass(kTimers)) {
      return false;
    }
    const std::int64_t timer2_start = t;
    if (!pass(kTimer3)) {
      return false;
    }
    const std::int64_t timer3_start = t;
    if (!pass(kCheckGlitch)) {
      return false;
    }
    if (levels[i]) {
      continue;  // the low half already over: a glitch, the routine starts again
    }
    const std::int64_t low = halves[i];  // the low half's length (its start is `fall`)
    const std::int64_t rise = fall + low;
    if (!pass(kStopCheck)) {
      return false;
    }
    const std::int64_t check = std::max(t, std::min(rise, timer2_start + t2));
    if (rise <= timer2_start + t2) {
      // short: the line high before timer 2 ran out
      t = std::max(t, rise);
      n = false;
      v = true;
    } else if (rise <= timer3_start + t3) {
      // medium: high when timer 3 runs out
      t = timer3_start + t3;
      n = false;
      v = false;
    } else {
      const std::int64_t last = timer3_start + t3 + kReload + t2b;
      // long if the line is high then (in this wave's high half), else an error: still low
      const std::int64_t high_end = rise + (i + 1 < halves.size() ? halves[i + 1] : 0);
      t = last;
      if (last >= rise && last < high_end && i + 1 < halves.size() && levels[i + 1]) {
        n = true;
        v = false;
      } else {
        c = true;
        a = 0x00;
        v = true;
      }
    }
    (void)check;
    break;
  }
  t += kReturn;
  // the tape moved on by that time (from now: `t` counts from the routine's entry)
  std::int64_t ticks = t;
  while (ticks > 0) {
    const auto to_edge = deck.cycles_to_next_edge(now);
    if (to_edge < 0 || !deck.playing()) {
      break;
    }
    if (ticks < to_edge) {
      deck.advance(now, ticks);
      break;
    }
    deck.skip_edge(now, 0);
    ticks -= to_edge;
  }
  tape_level_ = deck.ear_bit(now);
  const auto wait = deck.cycles_to_next_edge(now);
  next_tape_edge_ = wait < 0 ? ~0ULL : half_cycles_ + static_cast<std::uint64_t>(std::max<std::int64_t>(wait, 1));
  // the registers and flags as the routine's RTS leaves them (its two pushes pulled again)
  cpu_.A = a;
  cpu_.X = peek(0x07B8);
  cpu_.Y = peek(0x07B9);
  auto p = static_cast<std::uint8_t>(cpu_.P & ~(Cpu::M6502_NF | Cpu::M6502_VF | Cpu::M6502_ZF | Cpu::M6502_CF));
  p = static_cast<std::uint8_t>(p | Cpu::M6502_ZF | (n ? Cpu::M6502_NF : 0) | (v ? Cpu::M6502_VF : 0) |
                                (c ? Cpu::M6502_CF : 0));
  cpu_.P = p;
  const auto lo = peek(static_cast<std::uint16_t>(0x0100 | static_cast<std::uint8_t>(cpu_.S + 1)));
  const auto hi = peek(static_cast<std::uint16_t>(0x0100 | static_cast<std::uint8_t>(cpu_.S + 2)));
  cpu_.S = static_cast<std::uint8_t>(cpu_.S + 2);
  const auto ret = static_cast<std::uint16_t>((lo | hi << 8) + 1);
  cpu_.jump(ret, peek(ret));
  ++accelerated_waves_;
  return true;
}

// ---- the frame ----

void Machine::execute_frame() {
  input_read = false;
  if (printer_) {
    printer_->clear_printed();
  }
  // the keys and joysticks onto the matrix the TED's latch reads (0: pressed); joystick 1 is row 10 (selected by
  // $FF08 bit 2, fire on bit 6), joystick 2 row 9 (bit 1, fire on bit 7)
  for (std::size_t r = 0; r < 8; ++r) {
    auto m = matrix_[r];
    if (r == 1 && shift_lock_) {
      m |= 0x80;
    }
    ted_.keyboard[r] = static_cast<std::uint8_t>(~m);
  }
  const auto joy = [](std::uint8_t bits, std::uint8_t fire) {
    return static_cast<std::uint8_t>(~((bits & 0x0F) | ((bits & 0x10) != 0 ? fire : 0)));
  };
  ted_.keyboard[9] = joy(joystick_[1], 0x80);
  ted_.keyboard[10] = joy(joystick_[0], 0x40);
  ted_.keyboard[8] = 0xFF;
  if (synth_clock_ != double_clock_hz()) {
    synth_clock_ = double_clock_hz();
    synth_.set_rates(synth_clock_, static_cast<double>(emu::kAudioSampleRate));
  }
  frame_start_ = half_cycles_;
  // (a frame ends at the television's vertical sync; a TED whose counters never reach it still ends one, after
  // the most lines a frame can have)
  const std::uint64_t limit = static_cast<std::uint64_t>(Ted::kLineHalves + 16) * Ted::kFrameRows + 1024;
  for (;;) {
    ted_.clock();
    if (ted_.take_frame_done() || half_cycles_ - frame_start_ > limit) {
      break;
    }
  }
  last_frame_cycles_ = static_cast<std::int64_t>(half_cycles_ - frame_start_);
  audio_ = synth_.end_frame(static_cast<std::uint32_t>(last_frame_cycles_));
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("C16Machine", 1, [&] {
    ar.sync_vector("ram", ram_);
    ar.sync("rom_lo", rom_lo_);
    ar.sync("rom_hi", rom_hi_);
    ar.sync("port_ddr", port_ddr_);
    ar.sync("port_data", port_data_);
    ar.sync("clk_line", clk_line_);
    ar.sync("data_line", data_line_);
    ar.sync("user_port", user_port_);
    ar.sync("held", held_);
    ar.sync("rdy_next", rdy_next_);
    ar.sync("irq", irq_);
    ar.sync_array("matrix", std::span(matrix_));
    ar.sync_array("joystick", std::span(joystick_));
    ar.sync("shift_lock", shift_lock_);
    ar.sync("drive_acc", drive_acc_);
    ar.sync("play_down", play_down_);
    ar.sync("motor_on", motor_on_);
    ar.sync("tape_level", tape_level_);
    ar.sync("next_tape_edge", next_tape_edge_);
    ar.sync("accelerated", accelerated_waves_);
    ar.sync("sound_level", sound_level_);
    ar.sync("half_cycles", half_cycles_);
    ar.sync("frame_start", frame_start_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    cpu_.sync_state(ar);
    ted_.sync_state(ar);
    acia_.sync_state(ar);
    ar.sync_array("debug", std::span(debug_));
    synth_.sync_state(ar);
    deck.sync_state(ar);
    if (drive_) {
      drive_->sync_state(ar);
    }
    if (drive1551_) {
      drive1551_->sync_state(ar);
    }
    if (printer_) {
      printer_->sync_state(ar);
    }
    if (ar.is_reading()) {
      port_changed();
      synth_clock_ = double_clock_hz();
      synth_.set_rates(synth_clock_, static_cast<double>(emu::kAudioSampleRate));
    }
  });
}

} // namespace vitrine::cores::c16
