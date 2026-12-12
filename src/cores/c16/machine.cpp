// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2018 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) src/memory.cpp, src/ted_init.cpp and src/plus4vm.cpp (the
//   memory map, the ROM banking, the 7501's I/O port and its wiring to the serial bus and the datasette),
//   GPL-2.0-or-later.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "cores/c16/machine.h"

#include "emu/types.h"

#include <algorithm>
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
  if (!config_.drive_rom.empty()) {
    drive_ = std::make_unique<devices::Cbm1541>(devices::Cbm1541::Config{config_.drive_rom, 8});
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
  if (!drive_) {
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
  if (a < 0xFD10 && is_plus4(config_.model)) {
    acia_.write(a & 3, v);
    acia_.sent.clear();
  } else if (a >= 0xFD10 && a < 0xFD20) {
    user_port_ = v;
  } else if (a >= 0xFD30 && a < 0xFD40) {
    ted_.keyboard_select = v | 0xFF00;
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
  if (starting && config_.accelerate_loaders && accelerate()) {
    // (a KERNAL tape routine ran at once; the CPU goes on from its RTS)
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
  if (!drive_) {
    return;
  }
  drive_->set_bus({atn_out_, clk_out_, data_out_});
  // the drive's 1 MHz against the crystal (a half-cycle is half a single clock's crystal cycles)
  drive_acc_ += 1'000'000ULL * static_cast<std::uint64_t>(ted_.single_clock_length() / 2);
  const std::uint32_t crystal = crystal_hz();
  while (drive_acc_ >= crystal) {
    drive_acc_ -= crystal;
    drive_->tick();
  }
  clk_line_ = !(clk_out_ || drive_->pulls_clk());
  data_line_ = !(data_out_ || drive_->pulls_data());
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

bool Machine::accelerate() { return false; }

// ---- the frame ----

void Machine::execute_frame() {
  input_read = false;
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
    ar.sync("accelerated", accelerated_bytes_);
    ar.sync("sound_level", sound_level_);
    ar.sync("half_cycles", half_cycles_);
    ar.sync("frame_start", frame_start_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    cpu_.sync_state(ar);
    ted_.sync_state(ar);
    acia_.sync_state(ar);
    synth_.sync_state(ar);
    deck.sync_state(ar);
    if (drive_) {
      drive_->sync_state(ar);
    }
    if (ar.is_reading()) {
      port_changed();
      synth_clock_ = double_clock_hz();
      synth_.set_rates(synth_clock_, static_cast<double>(emu::kAudioSampleRate));
    }
  });
}

} // namespace vitrine::cores::c16
