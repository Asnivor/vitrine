// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC-20's board (docs/vic20.md §3), from Commodore's schematics as VICE (src/vic20/vic20mem.c, vic20via1.c,
// vic20via2.c, vic20iec.c) and MAME (src/mame/commodore/vic20.cpp) describe them: the address decoding, the V-bus
// (what an empty address reads), the VIAs' wiring and the serial bus. Vitrine's own code.

#include "cores/vic20/machine.h"

#include "emu/types.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace vitrine::cores::vic20 {

namespace {

// The clocks: NTSC 14.31818 MHz / 14, PAL 4.433619 MHz / 4.
constexpr std::uint32_t kNtscHz = 1'022'727;
constexpr std::uint32_t kPalHz = 1'108'405;

devices::Vic6560::Chip chip_of(Model model) {
  return is_pal(model) ? devices::Vic6560::Chip::Pal6561 : devices::Vic6560::Chip::Ntsc6560;
}

} // namespace

bool is_pal(Model model) { return model == Model::VicPal; }

std::uint8_t Link::read(std::uint16_t address) { return m->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { m->write(address, value); }

Machine::Machine(Config config)
    : deck(*this, static_cast<double>(is_pal(config.model) ? kPalHz : kNtscHz) / 3'500'000.0),
      config_(std::move(config)), cpu_(link_, devices::M6502Variant::Nmos6502), vic_(chip_of(config_.model)),
      synth_(4096), ram_(0x10000, 0) {
  config_.kernal.resize(0x2000, 0xFF);
  config_.basic.resize(0x2000, 0xFF);
  config_.chargen.resize(0x1000, 0xFF);
  if (!config_.expansion_rom.empty()) {
    // a 4K ROM shows in both halves of BLK5 (its A12 isn't decoded)
    auto rom = config_.expansion_rom;
    rom.resize(0x2000, 0xFF);
    if (config_.expansion_rom.size() <= 0x1000) {
      std::copy_n(rom.begin(), 0x1000, rom.begin() + 0x1000);
    }
    config_.expansion_rom = std::move(rom);
  }
  // the VIC-20's VIAs shift, and set PB7 high as T1 takes it (VICE's via_sr and via_pb7 tests, measured on one)
  via1_.set_shift_register(true);
  via2_.set_shift_register(true);
  via1_.set_pb7_high_on_acr(true);
  via2_.set_pb7_high_on_acr(true);
  if (!config_.drive_rom.empty()) {
    drive_ = std::make_unique<devices::Cbm1541>(devices::Cbm1541::Config{config_.drive_rom, 8});
  }
  // the KERNAL's tape wait loop: LDA $02A0 : CMP $0315 : CLC : BEQ (at $F92F in every KERNAL known)
  static constexpr std::array<std::uint8_t, 8> kWaitLoop = {0xAD, 0xA0, 0x02, 0xCD, 0x15, 0x03, 0x18, 0xF0};
  const auto at = std::search(config_.kernal.begin(), config_.kernal.end(), kWaitLoop.begin(), kWaitLoop.end());
  if (at != config_.kernal.end()) {
    loop_pc_ = static_cast<std::uint16_t>(0xE000 + (at - config_.kernal.begin()));
  }
  synth_.set_rates(static_cast<double>(cpu_hz()), static_cast<double>(emu::kAudioSampleRate));
  vic_.set_synth(&synth_);
  bus_map();
  update_map();
  power_on();
}

std::uint32_t Machine::cpu_hz() const { return is_pal(config_.model) ? kPalHz : kNtscHz; }

void Machine::power_on() {
  // DRAM's runs of $00 and $FF (VICE's default pattern); the colour RAM's nibbles a fixed pattern
  for (std::size_t a = 0; a < ram_.size(); ++a) {
    ram_[a] = (a & 0x40) != 0 ? 0xFF : 0x00;
  }
  for (std::size_t a = 0; a < colour_ram_.size(); ++a) {
    colour_ram_[a] = static_cast<std::uint8_t>((a * 7 + 3) & 0x0F);
  }
  vic_.power_on();
  via1_.reset();
  via2_.reset();
  cpu_.power_on();
  if (cart_) {
    cart_->power_on();
  }
  synth_.clear();
  if (drive_) {
    drive_->power_on();
  }
  drive_acc_ = 0;
  cpu_data_ = 0;
  irq_ = nmi_ = false;
  reset_cycle_ = cycles_;
  update_tape();
}

void Machine::reset() {
  if (cart_) {
    cart_->reset();
  }
  via1_.reset();
  via2_.reset();
  if (drive_) {
    drive_->reset();
  }
  cpu_.reset_now();
  reset_cycle_ = cycles_;
}

// ---- the address decoding ----

// RAM at $0000-$03FF and $1000-$1FFF; the expansion's RAM where it has some, a cartridge's ROM over it; the
// character ROM at $8000, the I/O at $9000 (the VIC, VIA1 and VIA2), colour RAM at $9400, the port's I/O 2 and
// 3 at $9800 and $9C00; BASIC at $C000, the KERNAL at $E000.
void Machine::update_map() {
  const auto& mem = config_.memory;
  const std::uint8_t cart_areas = cart_ && cart_->on_bus() ? cart_->areas() : 0;
  const auto block = [&](int index) -> Source {
    if ((cart_areas & (1 << index)) != 0) {
      return Source::CartBus;
    }
    if (cart_ && cart_->has_block(index)) {
      return Source::Cart;
    }
    if (index == 5 && !config_.expansion_rom.empty()) {
      return Source::ExpRom;
    }
    const bool ram = index == 5 ? mem.blk[3] : mem.blk[static_cast<std::size_t>(index - 1)];
    return ram ? Source::Ram : Source::Open;
  };
  for (int p = 0; p < 64; ++p) {
    Source s = Source::Open;
    if (p == 0 || (p >= 4 && p < 8)) {
      s = Source::Ram;
    } else if (p < 4) {
      s = (cart_areas & Cartridge::kRam123) != 0 ? Source::CartBus : mem.ram123 ? Source::Ram : Source::Open;
    } else if (p < 32) {
      s = block(p >> 3);
    } else if (p < 36) {
      s = Source::CharRom;
    } else if (p == 36) {
      s = Source::Io0;
    } else if (p == 37) {
      s = Source::Colour;
    } else if (p == 38) {
      s = (cart_areas & Cartridge::kIo2) != 0 ? Source::CartBus : Source::Io2;
    } else if (p == 39) {
      s = (cart_areas & Cartridge::kIo3) != 0 ? Source::CartBus : Source::Io3;
    } else if (p < 48) {
      s = block(5);
    } else if (p < 56) {
      s = Source::Basic;
    } else {
      s = Source::Kernal;
    }
    map_[static_cast<std::size_t>(p)] = s;
  }
}

// The VIC's 16K: its $0000-$1FFF is the CPU's $8000-$9FFF (the character ROM, and colour RAM's nibbles at
// $9400), its $2000-$3FFF the CPU's $0000-$1FFF (the RAM there; not the 3K expansion's, which is on the port's
// side of the buffers: VICE's v-bus).
void Machine::bus_map() {
  devices::Vic6560::Bus bus;
  for (int p = 0; p < 4; ++p) {
    bus.pages[static_cast<std::size_t>(p)] = config_.chargen.data() + p * 0x400;
  }
  bus.pages[5] = colour_ram_.data();
  bus.pages[8] = ram_.data();
  for (int p = 12; p < 16; ++p) {
    bus.pages[static_cast<std::size_t>(p)] = ram_.data() + (p - 8) * 0x400;
  }
  bus.colour = colour_ram_.data();
  vic_.set_bus(bus);
}

bool Machine::is_ram(std::uint16_t a) const { return map_[a >> 10] == Source::Ram; }

std::uint8_t Machine::peek(std::uint16_t a) const {
  switch (map_[a >> 10]) {
    case Source::Ram: return ram_[a];
    case Source::CharRom: return config_.chargen[a & 0x0FFF];
    case Source::Io0: return io0_peek(a);
    case Source::Colour: return static_cast<std::uint8_t>((colour_ram_[a & 0x3FF] & 0x0F) | (vic_.vbus() & 0xF0));
    case Source::Basic: return config_.basic[a & 0x1FFF];
    case Source::Kernal: return config_.kernal[a & 0x1FFF];
    case Source::Cart: return cart_->block(a >> 13)[a & 0x1FFF];
    case Source::ExpRom: return config_.expansion_rom[a & 0x1FFF];
    case Source::CartBus: return cart_->peek(a, vic_.vbus());
    default: return vic_.vbus();  // nothing answers: the V-bus keeps its last byte
  }
}

std::uint8_t Machine::read(std::uint16_t a) {
  std::uint8_t v = 0;
  const auto source = map_[a >> 10];
  switch (source) {
    case Source::Ram:
      v = ram_[a];
      if (a < 0x2000) {
        vic_.cpu_bus(v, colour_ram_[a & 0x3FF]);  // (the board's RAM is on the V-bus)
      }
      if (ram_access_hook && !cpu_.sync()) {
        ram_access_hook(a, false);
      }
      break;
    case Source::CharRom:
      v = config_.chargen[a & 0x0FFF];
      vic_.cpu_bus(v, colour_ram_[a & 0x3FF]);
      break;
    case Source::Io0: v = io0_read(a); break;
    case Source::Colour:
      v = static_cast<std::uint8_t>((colour_ram_[a & 0x3FF] & 0x0F) | (vic_.vbus() & 0xF0));
      vic_.cpu_bus(v);
      break;
    case Source::Basic: v = config_.basic[a & 0x1FFF]; break;
    case Source::Kernal: v = config_.kernal[a & 0x1FFF]; break;
    case Source::Cart: v = cart_->block(a >> 13)[a & 0x1FFF]; break;
    case Source::ExpRom: v = config_.expansion_rom[a & 0x1FFF]; break;
    case Source::CartBus: v = cart_->read(a, vic_.vbus(), cycles_); break;
    default: v = vic_.vbus(); break;
  }
  cpu_data_ = v;
  return v;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  cpu_data_ = v;
  switch (map_[a >> 10]) {
    case Source::Ram:
      ram_[a] = v;
      if (a < 0x2000) {
        vic_.cpu_bus(v);
      }
      if (ram_access_hook) {
        ram_access_hook(a, true);
      }
      return;
    case Source::Io0:
      if (io_write_hook) {
        io_write_hook(a, v);
      }
      io0_write(a, v);
      return;
    case Source::Colour:
      colour_ram_[a & 0x3FF] = v & 0x0F;
      vic_.cpu_bus(v);
      return;
    case Source::CharRom:
    case Source::Open:
      vic_.cpu_bus(v);
      return;
    case Source::Io2:
    case Source::Io3:
      if (io_write_hook) {
        io_write_hook(a, v);
      }
      return;
    case Source::CartBus:
      if (a >= 0x9800 && io_write_hook) {
        io_write_hook(a, v);
      }
      cart_->write(a, v, cycles_);
      return;
    default:
      return;  // ROM
  }
}

void Machine::poke(std::uint16_t a, std::uint8_t v) {
  if (map_[a >> 10] == Source::Ram) {
    ram_[a] = v;
  } else if (map_[a >> 10] == Source::Colour) {
    colour_ram_[a & 0x3FF] = v & 0x0F;
  }
}

// $9000-$93FF: the VIC answers in $9000-$90FF (its 16 registers repeated); VIA1 wherever A4 is set and VIA2
// wherever A5 is, both together at $9030 (their outputs ANDed on the bus: VICE's vic20.c).
std::uint8_t Machine::io0_peek(std::uint16_t a) const {
  std::uint8_t v = (a & 0x0300) == 0 ? vic_.peek(a & 0x0F) : vic_.vbus();
  if ((a & 0x10) != 0) {
    v &= via1_.peek(a & 0x0F);
  }
  if ((a & 0x20) != 0) {
    v &= via2_.peek(a & 0x0F);
  }
  return v;
}

std::uint8_t Machine::io0_read(std::uint16_t a) {
  std::uint8_t v = (a & 0x0300) == 0 ? vic_.read(a & 0x0F) : static_cast<std::uint8_t>(0xFF);
  if ((a & 0x0300) == 0 && ((a & 0x0F) == 8 || (a & 0x0F) == 9)) {
    input_read = true;  // the paddles
  }
  if ((a & 0x10) != 0) {
    const int reg = a & 0x0F;
    if (reg == 1 || reg == 15) {
      input_read = true;  // the joystick (and the serial bus, the tape's sense)
    }
    v &= via1_.read(reg);
  }
  if ((a & 0x20) != 0) {
    const int reg = a & 0x0F;
    if (reg == 0 || reg == 1 || reg == 15) {
      input_read = true;  // the keyboard (and joystick right)
    }
    v &= via2_.read(reg);
  }
  if ((a & 0x0330) == 0x0100 || (a & 0x0330) == 0x0200 || (a & 0x0330) == 0x0300) {
    v = vic_.vbus();  // nothing selected
  }
  return v;
}

void Machine::io0_write(std::uint16_t a, std::uint8_t v) {
  if ((a & 0x0300) == 0) {
    vic_.write(a & 0x0F, v);
  }
  if (config_.debug_register && a == 0x910F) {
    debug_ = {1, v};  // (nothing else answers there)
  }
  if ((a & 0x10) != 0) {
    via1_.write(a & 0x0F, v);
  }
  if ((a & 0x20) != 0) {
    via2_.write(a & 0x0F, v);
  }
}

// ---- the expansion port ----

void Machine::insert_cartridge(Cartridge cart) {
  cart_ = std::move(cart);
  update_map();
  power_on();
}

void Machine::eject_cartridge() {
  cart_.reset();
  update_map();
  power_on();
}

// The Mega-Cart's and Behr Bonz's own resets reset the CPU (VICE's MACHINE_RESET_MODE_RESET_CPU: the VIAs and the
// drive keep going); the UltiMem's power cycle is the whole machine's.
void Machine::cartridge_reset() {
  switch (cart_->take_reset()) {
    case Cartridge::ResetRequest::Cpu:
      cart_->reset();
      cpu_.reset_now();
      reset_cycle_ = cycles_;
      break;
    case Cartridge::ResetRequest::Power: power_on(); break;
    default: break;
  }
}

// ---- input ----

void Machine::set_key(int column, int row, bool down) {
  if (column < 0 || column > 7 || row < 0 || row > 7) {
    return;
  }
  auto& m = matrix_[static_cast<std::size_t>(column)];
  m = down ? static_cast<std::uint8_t>(m | (1 << row)) : static_cast<std::uint8_t>(m & ~(1 << row));
}

// The VIAs' pins: each as its output drives it (an input pulled high), less what the outside pulls low.
void Machine::via_pins() { via_pins(via1_, via2_, tape_level_); }

void Machine::via_pins(devices::Via6522& v1, devices::Via6522& v2, bool tape_level) const {
  // VIA2: the keyboard between its ports (a key joins its column, port B, and its row, port A: a line driven low
  // either side pulls the other), joystick right on PB7; the tape's read line on CA1; SRQ on CB1 (no device
  // pulls it)
  std::array<std::uint8_t, 8> m = matrix_;
  if (shift_lock_) {
    m[3] |= 0x02;  // SHIFT LOCK holds the left SHIFT (PB3, PA1) down
  }
  const auto pa_out = static_cast<std::uint8_t>(v2.a.or_ | ~v2.a.ddr);
  auto pb_out = static_cast<std::uint8_t>(v2.b.or_ | ~v2.b.ddr);
  if ((joystick_ & 0x08) != 0) {
    pb_out &= 0x7F;
  }
  std::uint8_t pa_in = 0xFF, pb_in = 0xFF;
  const bool any_key = std::bit_cast<std::uint64_t>(m) != 0;
  for (int col = 0; any_key && col < 8; ++col) {
    const std::uint8_t rows = m[static_cast<std::size_t>(col)];
    if ((pb_out & (1 << col)) == 0) {
      pa_in &= static_cast<std::uint8_t>(~rows);
    }
    if ((rows & ~pa_out) != 0) {
      pb_in &= static_cast<std::uint8_t>(~(1 << col));
    }
  }
  v2.a.p = static_cast<std::uint8_t>(pa_out & pa_in);
  v2.b.p = static_cast<std::uint8_t>(pb_out & pb_in);
  v2.a.c1 = tape_level ? 1 : 0;

  // VIA1: the serial bus's CLK and DATA in (the lines' levels), the joystick, the tape's sense; RESTORE on CA1
  std::uint8_t in = 0xFF;
  if ((joystick_ & 0x01) != 0) in &= static_cast<std::uint8_t>(~0x04);
  if ((joystick_ & 0x02) != 0) in &= static_cast<std::uint8_t>(~0x08);
  if ((joystick_ & 0x04) != 0) in &= static_cast<std::uint8_t>(~0x10);
  if ((joystick_ & 0x10) != 0) in &= static_cast<std::uint8_t>(~0x20);
  if (play_down_) in &= static_cast<std::uint8_t>(~0x40);
  in &= static_cast<std::uint8_t>(0xFC | (iec_in_ & 3));
  v1.a.p = static_cast<std::uint8_t>((v1.a.or_ | ~v1.a.ddr) & in);
  v1.b.p = static_cast<std::uint8_t>(v1.b.or_ | ~v1.b.ddr);
  v1.a.c1 = restore_ ? 0 : 1;
}

// ---- the serial bus ----

// The VIC-20's pulls (through 7406 inverters: ATN from VIA1's PA7, CLK from VIA2's CA2, DATA from its CB2, each
// pulling its line low while high; a Cx2 that is an input floats high), the drive's cycles due, and the lines'
// levels back for VIA1's PA0 (CLK) and PA1 (DATA).
void Machine::serial_bus() {
  const bool atn = ((via1_.a.or_ | ~via1_.a.ddr) & 0x80) != 0;
  const bool clk = via2_.a.c2 != 0;
  const bool data = via2_.b.c2 != 0;
  bool drive_clk = false, drive_data = false;
  if (drive_) {
    drive_->set_bus({atn, clk, data});
    drive_acc_ += 1'000'000;
    const std::uint32_t hz = cpu_hz();
    while (drive_acc_ >= hz) {
      drive_acc_ -= hz;
      drive_->tick();
    }
    drive_clk = drive_->pulls_clk();
    drive_data = drive_->pulls_data();
  }
  iec_in_ = static_cast<std::uint8_t>(((clk || drive_clk) ? 0 : 1) | ((data || drive_data) ? 0 : 2));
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

// The motor follows VIA1's CA2 (on while low) after its run-up or run-down; the write line is VIA2's PB3.
void Machine::update_tape() {
  const bool line = via1_.a.c2 == 0 && (via1_.pcr() & 0x0C) == 0x0C;
  if (line != motor_line_) {
    motor_line_ = line;
    motor_due_ = line == motor_on_ ? ~0ULL : cycles_ + kMotorDelay;
  }
  // (as the tape takes it: a TAP pulse runs from one falling edge of the signal to the next, and the KERNAL starts
  // each pulse by setting the write line, so the tape's level is the line inverted; timed the other way, each pulse
  // took half of its neighbour's and no recording loaded)
  deck.record_level(((via2_.b.or_ | ~via2_.b.ddr) & 0x08) == 0, static_cast<std::int64_t>(cycles_));
  move_tape();
}

void Machine::move_tape() {
  if (deck.recording()) {
    return;
  }
  const bool moving = play_down_ && motor_on_;
  if (moving && !deck.playing()) {
    deck.play();
    next_tape_edge_ = cycles_;
  } else if (!moving && deck.playing()) {
    (void)deck.ear_bit(static_cast<std::int64_t>(cycles_));
    deck.stop(false);
  }
  if (!deck.playing() && play_down_ && !deck.loaded() && !deck.recording()) {
    play_down_ = false;
  }
}

void Machine::tape_edge() {
  const auto now = static_cast<std::int64_t>(cycles_);
  tape_level_ = deck.ear_bit(now);
  const auto wait = deck.cycles_to_next_edge(now);
  next_tape_edge_ = wait < 0 ? ~0ULL : cycles_ + static_cast<std::uint64_t>(std::max<std::int64_t>(wait, 1));
  if (!deck.playing()) {
    next_tape_edge_ = ~0ULL;
    play_down_ = false;  // the end of the tape: the keys come up
  }
}

// ---- the cycle ----

void Machine::execute_frame() {
  input_read = false;
  vic_.reset_audio_clock();
  const std::uint64_t start = cycles_;
  for (;;) {
    ++cycles_;
    if (cycles_ >= motor_due_) {
      motor_due_ = ~0ULL;
      motor_on_ = motor_line_;
      move_tape();
    }
    if (cycles_ >= next_tape_edge_ && deck.playing()) {
      tape_edge();
    }
    serial_bus();
    // the light pen's line, as the last cycle left it, before the VIC's half of this one (a CPU write that pulls it
    // latches in the next cycle: tlr's light pen tests, measured on a 6561E and a 6560-101): the joystick's fire,
    // VIA1's PA5 (an output driven low pulls it: those tests trigger it so), or the pen while it sees the beam (the
    // pixels this cycle puts out)
    bool lp = (joystick_ & 0x10) != 0 || ((via1_.a.or_ | ~via1_.a.ddr) & 0x20) == 0;
    if (pen_) {
      const int x = 4 * (vic_.cycle() + 1 - 7);
      lp = lp || (vic_.line() == pen_->second && pen_->first >= x && pen_->first < x + 4);
    }
    vic_.set_light_pen(lp);
    vic_.tick();
    via_pins();
    // VIA1's IRQ is the NMI, VIA2's the IRQ. The lines reach the CPU a cycle late: b2's VIA raises them for a CPU
    // that samples them as they stood the cycle before, and this 6502 samples them as they stand. VICE's irqnmi tests
    // on the VIC-20 (an IRQ and an NMI timed cycle by cycle against each other and a reference timer, the reference
    // taken on a real one) pass with both a cycle late, and with neither or only the NMI late they don't.
    cpu_.set_nmi(nmi_);
    cpu_.set_irq(irq_);
    nmi_ = via1_.phi2_leading();
    irq_ = via2_.phi2_leading();
    if (step_hook || config_.accelerate_loaders) {
      const bool starting = cpu_.sync();
      const std::uint16_t fetched = cpu_.address();
      if (starting && config_.accelerate_loaders && motor_on_ && deck.playing()) {
        accelerate_tape(fetched);
      }
      cpu_.decode();
      if (starting && step_hook) {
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
    if (cart_ && cart_->on_bus()) {
      cartridge_reset();
    }
    via_pins();
    via1_.phi2_trailing();
    via2_.phi2_trailing();
    update_tape();
    if (vic_.take_frame_done()) {
      break;
    }
  }
  audio_ = synth_.end_frame(vic_.audio_clock());
  last_frame_cycles_ = static_cast<std::int64_t>(cycles_ - start);
}

// ---- loader acceleration ----

// While the KERNAL waits for the tape (its loop at $F92F: the saved IRQ vector compared, STOP scanned, VIA2's T1
// flag polled for the clock; every bit comes from its CA1 interrupt), the wait is cut short: whole turns of the loop
// are skipped while nothing happens but time passing. The VIAs are clocked through them (their timers count, the
// tape's read line on CA1 as the tape will be), and the tape is wound on as far; a turn in which a VIA would raise
// a flag (a timer running out) is not skipped, nor one that reaches the tape's next falling edge. So the machine
// sees every pulse at the same point of its timers as it would have, its IRQ handler times it the same and reads the
// same bit: only the waiting goes. The VIC isn't clocked through the skipped turns (the screen is still while the
// KERNAL loads, and it blanks it). The loop's period is measured, not assumed: two turns of the same length first.
void Machine::accelerate_tape(std::uint16_t pc) {
  if (pc != loop_pc_ || loop_pc_ == 0) {
    return;
  }
  const std::uint64_t now = cycles_;
  const int measured = accel_last_ != 0 && now - accel_last_ < 256 ? static_cast<int>(now - accel_last_) : 0;
  // a turn's length is known once two in a row have been the same; the turn polling VIA2's T1 flag set (the clock's
  // branch) is another length, kept apart
  const std::size_t path = (via2_.ifr & 0x40) != 0 ? 1 : 0;
  if (measured > 0 && measured == accel_period_) {
    accel_known_[path] = static_cast<std::uint8_t>(measured);
  }
  accel_period_ = measured;
  accel_last_ = now;
  const int period = accel_known_[path];
  if (period == 0 || (via2_.pcr() & 0x01) != 0) {
    return;  // (CA1 set for rising edges: not the KERNAL's)
  }
  const auto inow = static_cast<std::int64_t>(now);
  std::int64_t skipped = 0;
  for (int turn = 0; turn < 8192; ++turn) {
    const std::int64_t edge = deck.cycles_to_next_edge(inow);
    if (edge < 0 || !deck.playing()) {
      break;
    }
    const bool level = deck.ear_bit(inow);
    if (level && edge <= period + 1) {
      break;  // the falling edge (CA1's) comes within the turn
    }
    // a turn on copies of the VIAs: the read line rises where the tape's next edge is, if it is low
    devices::Via6522 v1 = via1_, v2 = via2_;
    const std::uint8_t ifr1 = v1.ifr, ifr2 = v2.ifr;
    for (int k = 0; k < period; ++k) {
      const bool line = level || k >= edge;
      via_pins(v1, v2, line);
      (void)v1.phi2_leading();
      (void)v2.phi2_leading();
      via_pins(v1, v2, line);
      (void)v1.phi2_trailing();
      (void)v2.phi2_trailing();
    }
    if ((v1.ifr & ~ifr1) != 0 || (v2.ifr & ~ifr2) != 0 || v1.irq() || v2.irq()) {
      break;  // something happens in it: the machine runs it
    }
    via1_ = v1;
    via2_ = v2;
    deck.advance(inow, period);
    skipped += period;
  }
  if (skipped > 0) {
    tape_level_ = deck.ear_bit(inow);
    const auto wait = deck.cycles_to_next_edge(inow);
    next_tape_edge_ = wait < 0 ? ~0ULL : cycles_ + static_cast<std::uint64_t>(std::max<std::int64_t>(wait, 1));
    accel_skipped_ += static_cast<std::uint64_t>(skipped);
  }
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("Vic20Machine", 1, [&] {
    ar.sync_vector("ram", ram_);
    ar.sync_array("colour_ram", std::span(colour_ram_));
    ar.sync("cpu_data", cpu_data_);
    ar.sync_array("matrix", std::span(matrix_));
    ar.sync("shift_lock", shift_lock_);
    ar.sync("restore", restore_);
    ar.sync("joystick", joystick_);
    ar.sync("cycles", cycles_);
    ar.sync("reset_cycle", reset_cycle_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    ar.sync_array("debug", std::span(debug_));
    ar.sync("irq", irq_);
    ar.sync("nmi", nmi_);
    cpu_.sync_state(ar);
    vic_.sync_state(ar);
    ar.section("via1", 1, [&] { via1_.sync_state(ar); });
    ar.section("via2", 1, [&] { via2_.sync_state(ar); });
    synth_.sync_state(ar);
    ar.sync("iec_in", iec_in_);
    ar.sync("drive_acc", drive_acc_);
    if (drive_) {
      drive_->sync_state(ar);
    }
    ar.sync("play_down", play_down_);
    ar.sync("motor_on", motor_on_);
    ar.sync("motor_line", motor_line_);
    ar.sync("motor_due", motor_due_);
    ar.sync("tape_level", tape_level_);
    ar.sync("next_tape_edge", next_tape_edge_);
    ar.sync("accel_last", accel_last_);
    ar.sync("accel_period", accel_period_);
    ar.sync_array("accel_known", std::span(accel_known_));
    deck.sync_state(ar);
    bool has_cart = cart_.has_value();
    ar.sync("has_cart", has_cart);
    if (ar.is_reading() && has_cart != cart_.has_value()) {
      throw emu::StateError(has_cart ? "state: it was saved with a cartridge in, and none is in now"
                                     : "state: it was saved with no cartridge, and one is in now");
    }
    if (cart_) {
      cart_->sync_state(ar);
    }
  });
}

} // namespace vitrine::cores::vic20
