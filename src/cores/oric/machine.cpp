// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Oric-1 and Atmos (see docs/oric.md): the 6502A at 1 MHz, the ULA's video and paging, the 6522 VIA, the
// AY-3-8912 behind the VIA's port A, the keyboard, the tape, the printer port and the disk interfaces on the
// expansion port.

#include "cores/oric/machine.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::oric {

namespace {

// the ULA's colours: bit 0 red, 1 green, 2 blue; 8 is the blanked black
constexpr std::array<std::uint32_t, 9> kPalette = {0xFF000000, 0xFFFF0000, 0xFF00FF00, 0xFFFFFF00, 0xFF0000FF,
                                                   0xFFFF00FF, 0xFF00FFFF, 0xFFFFFFFF, 0xFF000000};

// the Microdisc's control register (&314)
enum : std::uint8_t {
  kMdIrqEn = 0x01,
  kMdRomEnable = 0x02, // the Oric's ROM (ROMDIS is its inverse)
  kMdSingleDensity = 0x08,
  kMdSide = 0x10,
  kMdDrive = 0x60,
  kMdEpromOff = 0x80,
};

} // namespace

std::uint8_t Link::read(std::uint16_t a) {
  if (m->mem_access_hook && !m->cpu.sync()) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->read(a);
}
void Link::write(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write(a, v);
}

Machine::Machine(Config config) : link{this}, cpu(link, devices::M6502Variant::Nmos6502), config_(std::move(config)) {
  ram.assign(0x10000, 0);
  ram_mask_ = config_.model == Model::Oric1_16K ? 0x3FFF : 0xFFFF;
  read_key_pc_ = config_.model == Model::Oric1 || config_.model == Model::Oric1_16K ? 0xC5F8 : 0xC5E8;
  config_.rom.resize(0x4000, 0xFF);
  raw_picture.assign(static_cast<std::size_t>(Ula::kLinePixels) * Ula::kBufferLines, 8);
  ay.set_variant(devices::Ay3891x::Variant::AY_3_8912);
  ay.set_pan(devices::Ay3891x::Pan::Mono); // the Oric's one speaker
  ay.init_variable(1'000'000, kCpuHz);     // the AY on the 1 MHz clock
  synth.set_rates(kCpuHz, emu::kAudioSampleRate);
  // the drives: 3" (or 3.5") double-sided, 80 tracks
  for (auto& d : drives_) {
    d.set_profile(devices::FloppyDriveProfile::kFloppy35);
  }
  fdc.drives = {&drives_[0], &drives_[1]};
  if (microdisc_registers()) {
    fdc.set_1793(true); // an FD1793 at 1 MHz (8 MHz / 8)
  } else {
    fdc.set_1770(true); // the Jasmin's WD1770 at 8 MHz
  }
  fdc.configure_timing(kCpuHz);
  power_on();
}

// ---- power and reset ----

// DRAM's power-on pattern: runs of 128 bytes of &00 and &FF (Oricutron's default)
void Machine::fill_power_on_ram() {
  for (std::size_t i = 0; i < ram.size(); ++i) {
    ram[i] = (i & 0x80) != 0 ? 0xFF : 0x00;
  }
}

void Machine::power_on() {
  fill_power_on_ram();
  cpu.power_on();
  via.reset();
  ay.reset();
  ula.reset();
  ay_mode_ = 0;
  ay_data_ = 0;
  via_irq_ = false;
  if (motor_) {
    deck.stop(false);
  }
  motor_ = false;
  motor_settle_ = 0;
  tape_out_ = false;
  strobe_ = true;
  printer_busy_ = 0;
  fdc.reset();
  md_control_ = 0;
  jasmin_latch_ = 0;
  romdis_ = disk_rom_on_ = overlay_ = false;
  if (config_.disk == DiskInterface::Microdisc) {
    md_basic_ = config_.basic_without_disk && !drives_[0].disk;
    // at reset the Microdisc's EPROM is in, over the ROM: it boots (or, drive A empty, BASIC: basic_without_disk)
    microdisc_write(md_basic_ ? static_cast<std::uint8_t>(kMdEpromOff | kMdRomEnable) : 0);
  } else if (config_.disk == DiskInterface::Jasmin) {
    fdc.select(-1, 0, true);
  }
  if (telestrat()) {
    reset_telestrat();
  }
  for (auto& d : drives_) {
    d.motor_on = false;
  }
  frame_cycle_ = 0;
}

// The Telestrat's reset line: the second VIA's port A floats high, so bank 7 (Telemon) is in.
void Machine::reset_telestrat() {
  via2.reset();
  via2_irq_ = false;
  acia.reset();
  bank_ = 7;
  romdis_ = false;
  microdisc_write(0);
}

void Machine::set_nmi_button(bool down) {
  if (!telestrat()) {
    nmi_button_ = down;
    return;
  }
  if (down && !nmi_button_) {
    via.reset();
    fdc.reset();
    reset_telestrat();
    cpu.reset_now();
  }
  nmi_button_ = down;
}

void Machine::jasmin_boot() {
  if (config_.disk != DiskInterface::Jasmin) {
    return;
  }
  // the BOOT button sets the latch's ROMDIS (the Jasmin's ROM at F800) and resets the 6502
  jasmin_write(3, 1);
  cpu.reset_now();
}

// ---- the keyboard ----

void Machine::set_key(int code, bool down) {
  if (code < 0 || code >= 64) {
    return;
  }
  auto& row = key_rows_[static_cast<std::size_t>(code >> 3)];
  const auto bit = static_cast<std::uint8_t>(1 << (code & 7));
  row = down ? static_cast<std::uint8_t>(row | bit) : static_cast<std::uint8_t>(row & ~bit);
}

// PB3: high while a key is down in the row PB0-PB2 select, in a column the AY's port A selects (low)
void Machine::update_keyboard() {
  const auto& r = ay.registers();
  const std::uint8_t columns = (r[7] & 0x40) != 0 ? static_cast<std::uint8_t>(r[14]) : 0xFF;
  const std::uint8_t row = key_rows_[via.b.p & 7];
  if ((row & static_cast<std::uint8_t>(~columns)) == 0) {
    via.b.p &= static_cast<std::uint8_t>(~0x08);
  }
}

// ---- paging ----

const std::uint8_t* Machine::high_page(std::uint16_t a) const {
  if (!romdis_) {
    if (bank_ != 7) {
      // the Telestrat's cartridges: where there is none the bus floats, and Telemon tells an empty bank by its bytes
      // changing from one read to the next
      const auto& rom = config_.cartridge_banks[static_cast<std::size_t>(bank_)];
      return rom.empty() ? &ula.bus : &rom[(a & 0x3FFFu) % rom.size()]; // (an 8K ROM shows twice)
    }
    return &config_.rom[a & 0x3FFF];
  }
  if (disk_rom_on_ && !config_.disk_rom.empty()) {
    const auto size = static_cast<std::uint16_t>(config_.disk_rom.size());
    const auto base = static_cast<std::uint16_t>(0x10000 - size);
    if (a >= base) {
      return &config_.disk_rom[a - base];
    }
  }
  return &ram[a & ram_mask_]; // the overlay RAM (MAP)
}

std::uint8_t Machine::read(std::uint16_t a) {
  if ((a & 0xFF00) == 0x0300) {
    return read_io(a);
  }
  if (a >= 0xC000) {
    return *high_page(a);
  }
  return ram[a & ram_mask_];
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if ((a & 0xFF00) == 0x0300) {
    if (io_write_hook) {
      io_write_hook(a, v);
    }
    write_io(a, v);
    return;
  }
  if (a >= 0xC000) {
    if (!romdis_) {
      return; // the ROM
    }
    if (disk_rom_on_ && !config_.disk_rom.empty() && a >= 0x10000 - config_.disk_rom.size()) {
      return; // under the interface's EPROM (Oricutron's choice)
    }
  }
  ram[a & ram_mask_] = v;
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if ((a & 0xFF00) == 0x0300) {
    if (microdisc_registers() && a >= 0x310 && a < 0x314) {
      return fdc.peek(a & 3);
    }
    if (telestrat()) {
      return a >= 0x31C && a < 0x320 ? acia.peek(a & 3)
             : a >= 0x320 && a < 0x330 ? via2.peek(a & 0x0F)
             : a < 0x310               ? via.peek(a & 0x0F)
                                       : std::uint8_t{0xFF};
    }
    if (config_.disk == DiskInterface::Jasmin && a >= 0x3F4 && a < 0x3F8) {
      return fdc.peek(a & 3);
    }
    return via.peek(a & 0x0F);
  }
  if (a >= 0xC000) {
    return *high_page(a);
  }
  return ram[a & ram_mask_];
}

// ---- page 3: the VIA, and the expansion port's devices over it ----

std::uint8_t Machine::read_io(std::uint16_t a) {
  if (microdisc_registers()) {
    if (a >= 0x310 && a < 0x314) {
      return fdc.read(a & 3);
    }
    if (a == 0x314) {
      return fdc.intrq() ? 0x7F : 0xFF; // bit 7: INTRQ, active low
    }
    if (a == 0x318) {
      return fdc.drq() ? 0x7F : 0xFF; // bit 7: DRQ, active low
    }
  } else if (config_.disk == DiskInterface::Jasmin && a >= 0x3F4) {
    if (a < 0x3F8) {
      return fdc.read(a & 3);
    }
    // the latch, as Oricutron reads it back: the side, the overlay and ROMDIS bits
    switch (a & 7) {
    case 0:
      return jasmin_latch_ & 1;
    case 2:
      return (jasmin_latch_ >> 2) & 1;
    case 3:
      return (jasmin_latch_ >> 3) & 1;
    default:
      return 0;
    }
  }
  if (telestrat() && a >= 0x310) {
    if (a >= 0x31C && a < 0x320) {
      return acia.read(a & 3);
    }
    if (a >= 0x320 && a < 0x330) {
      if (a == 0x320) {
        input_read = true; // the joysticks
      }
      return via2.read(a & 0x0F);
    }
    return 0xFF;
  }
  const int reg = a & 0x0F;
  if (reg == 0 || ((reg == 1 || reg == 15) && config_.joystick != Joystick::None)) {
    input_read = true; // the keyboard (port B), or a joystick (port A)
  }
  return via.read(reg);
}

void Machine::write_io(std::uint16_t a, std::uint8_t v) {
  if (microdisc_registers()) {
    if (a >= 0x310 && a < 0x314) {
      fdc.write(a & 3, v);
      update_irq();
      return;
    }
    if (a == 0x314) {
      microdisc_write(v);
      return;
    }
    if (a == 0x318) {
      return;
    }
  } else if (config_.disk == DiskInterface::Jasmin && a >= 0x3F4) {
    if (a < 0x3F8) {
      fdc.write(a & 3, v);
      update_irq();
    } else {
      jasmin_write(a & 7, v);
    }
    return;
  }
  if (telestrat() && a >= 0x310) {
    if (a >= 0x31C && a < 0x320) {
      acia.write(a & 3, v);
    } else if (a >= 0x320 && a < 0x330) {
      via2.write(a & 0x0F, v);
    }
    return;
  }
  via.write(a & 0x0F, v);
}

// The Microdisc's control register: the drive, side and density, its interrupt's enable, and the paging (bit 1
// the Oric's ROM, bit 7 the EPROM, both active low): ROMDIS with the overlay RAM under it, the EPROM at E000.
void Machine::microdisc_write(std::uint8_t v) {
  md_control_ = v;
  if (!telestrat()) { // (the Telestrat pages with its second VIA)
    romdis_ = (v & kMdRomEnable) == 0;
    disk_rom_on_ = (v & kMdEpromOff) == 0;
  }
  fdc.select((v & kMdDrive) >> 5 < 2 ? (v & kMdDrive) >> 5 : -1, (v & kMdSide) != 0 ? 1 : 0,
             (v & kMdSingleDensity) == 0);
  update_irq();
}

// The Jasmin's 74LS259 latch at &3F8-&3FF (MAME's jasmin.cpp): bit 0 of the data to the latch bit the address
// picks: 0 the side, 1 the FDC's /MR, 2 the overlay RAM, 3 ROMDIS (its ROM at F800), 4-7 the drives.
void Machine::jasmin_write(int reg, std::uint8_t v) {
  const auto bit = static_cast<std::uint8_t>(1 << reg);
  const std::uint8_t old = jasmin_latch_;
  jasmin_latch_ =
      (v & 1) != 0 ? static_cast<std::uint8_t>(jasmin_latch_ | bit) : static_cast<std::uint8_t>(jasmin_latch_ & ~bit);
  if (reg == 1 && (jasmin_latch_ & 2) == 0 && (old & 2) != 0) {
    fdc.reset();
  }
  overlay_ = (jasmin_latch_ & 0x04) != 0;
  romdis_ = overlay_ || (jasmin_latch_ & 0x08) != 0;
  disk_rom_on_ = !overlay_ && (jasmin_latch_ & 0x08) != 0;
  int drive = -1;
  for (int d = 0; d < 4; ++d) {
    if ((jasmin_latch_ & (0x10 << d)) != 0) {
      drive = d;
      break;
    }
  }
  fdc.select(drive < 2 ? drive : -1, jasmin_latch_ & 1, true);
}

void Machine::update_irq() {
  bool ext = false;
  if (microdisc_registers()) {
    ext = fdc.intrq() && (md_control_ & kMdIrqEn) != 0;
  } else if (config_.disk == DiskInterface::Jasmin) {
    ext = fdc.drq(); // the Jasmin wires DRQ to IRQ (MAME)
  }
  cpu.set_irq(via_irq_ || via2_irq_ || ext);
}

// ---- the cycle ----

void Machine::execute_frame(bool render) {
  frame_cycle_ = 0;
  acia.sent.clear();
  chip_log.clear();
  printed.clear();
  for (;;) {
    const int h = ula.h(), v = ula.v();
    const bool hs = ula.hsync(), vs = ula.vsync();
    const bool field_end = ula.cycle(ram.data(), ram_mask_);
    const auto& px = ula.pixels();
    if (render) {
      auto* line = raw_picture.data() + static_cast<std::size_t>(v) * Ula::kLinePixels +
                   static_cast<std::size_t>(h) * Ula::kPixelsPerCycle;
      std::copy(px.begin(), px.end(), line);
    }
    if (monitor_on) {
      std::array<std::uint32_t, Ula::kPixelsPerCycle> colours;
      for (std::size_t i = 0; i < colours.size(); ++i) {
        colours[i] = kPalette[px[i]];
      }
      monitor->video_dots(colours.data(), Ula::kPixelsPerCycle, hs, vs, render);
    }
    cycle(render);
    if (field_end) {
      break;
    }
  }
  last_frame_cycles_ = static_cast<int>(frame_cycle_);
  if (monitor_on) {
    monitor->end_frame();
  }
  ++frame_count;
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  ay.end_frame(synth, last_frame_cycles_);
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_cycles_));
}

void Machine::cycle(bool /*render*/) {
  via_irq_ = via.phi2_leading();
  if (telestrat()) {
    via2_irq_ = via2.phi2_leading();
  }
  // the 6502's half of the cycle (the ULA had the first two thirds)
  const bool starting = cpu.sync();
  if (starting) {
    if (config_.accelerate_loaders && motor_ && deck.playing()) {
      accelerate_tape();
    }
    if (cpu.address() == read_key_pc_ && !romdis_) {
      basic_waiting = true;
    }
  }
  cpu.set_nmi(nmi_button_ && !telestrat());
  cpu.decode();
  if (starting && step_hook) {
    if (cpu.interrupting()) {
      interrupt_pending_ = true;
    } else {
      step_hook(cpu.instruction_pc(), interrupt_pending_);
      interrupt_pending_ = false;
    }
  }
  cpu.access();

  // CB1: the tape (or the ULA's VSYNC through the cable); CA1: the printer's ACK
  if (config_.vsync_cable) {
    via.b.c1 = ula.vsync() ? 0 : 1;
  } else if (deck.playing()) {
    via.b.c1 = deck.ear_bit(static_cast<std::int64_t>(cycles_)) ? 1 : 0;
  } else {
    via.b.c1 = 1;
  }
  if (printer_busy_ == 1) {
    via.a.c1 = 0;
  }
  via_irq_ = via.phi2_trailing() || via_irq_;
  after_via_trailing();
  if (telestrat()) {
    via2_irq_ = via2.phi2_trailing() || via2_irq_;
    after_via2_trailing();
  }

  if (has_disk_interface()) {
    fdc.clock(1);
    if (microdisc_registers()) {
      // HLD runs the drives' motors (all of them, as Clock Signal has it; MAME's microdisc: mon_w(!hld))
      for (auto& d : drives_) {
        d.motor_on = fdc.motor_on();
      }
    }
  }
  update_irq();
  ++frame_cycle_;
  ++cycles_;
}

void Machine::after_via_trailing() {
  ay_bus();
  update_keyboard();
  // PB6: the cassette motor's relay. A relay takes milliseconds to move: PB6 must hold its level for 2 ms
  // before the contacts follow (the ROM's CSAVE pulses it off for a few microseconds as it sets the VIA up,
  // which would otherwise stop a recording as it starts).
  const std::uint8_t pb = via.b.p;
  const bool pin = (pb & 0x40) != 0;
  if (pin == motor_) {
    motor_settle_ = 0;
  } else if (++motor_settle_ >= kRelayCycles) {
    motor_settle_ = 0;
    const bool motor = pin;
    motor_ = motor;
    // (recording, RECORD and PLAY stay down while the relay opens and closes, so the recording goes on: its
    // gaps are kept as silence, and it ends with Stop)
    if (config_.auto_tape && !deck.recording()) {
      if (motor) {
        deck.play();
      } else {
        deck.stop(false);
      }
    }
  }
  // PB7: the tape output (T1's, as the ROM writes)
  const bool out = via.pb7();
  if (out != tape_out_) {
    tape_out_ = out;
    if (deck.recording()) {
      deck.record_level(out, static_cast<std::int64_t>(cycles_));
    }
  }
  if (config_.printer) {
    printer_tick();
  }
  // the joysticks, on port A
  if (config_.joystick == Joystick::Ijk) {
    // IJK: enabled by the printer strobe (PB4, an output) low; PA5 low says it is there; PA6 and PA7 select
    if ((via.b.ddr & 0x10) != 0 && (pb & 0x10) == 0) {
      std::uint8_t mask = 0xDF;
      const std::uint8_t sel = via.a.p & 0xC0;
      if (sel != 0xC0) {
        for (int j = 0; j < 2; ++j) {
          if ((sel & (j == 0 ? 0x40 : 0x80)) == 0) {
            continue;
          }
          const auto s = joystick[static_cast<std::size_t>(j)];
          if ((s & 0x01) != 0)
            mask &= 0xEF; // up
          if ((s & 0x02) != 0)
            mask &= 0xF7; // down
          if ((s & 0x04) != 0)
            mask &= 0xFD; // left
          if ((s & 0x08) != 0)
            mask &= 0xFE; // right
          if ((s & 0x10) != 0)
            mask &= 0xFB; // fire
        }
      }
      via.a.p &= mask;
    }
  } else if (config_.joystick == Joystick::Pase) {
    // PASE (Oricutron's "Altai"): PA7 selects stick 1, PA6 stick 2
    std::uint8_t mask = 0xFF;
    for (int j = 0; j < 2; ++j) {
      if ((via.a.p & (j == 0 ? 0x80 : 0x40)) == 0) {
        continue;
      }
      const auto s = joystick[static_cast<std::size_t>(j)];
      if ((s & 0x01) != 0)
        mask &= 0xEF;
      if ((s & 0x02) != 0)
        mask &= 0xF7;
      if ((s & 0x04) != 0)
        mask &= 0xFE;
      if ((s & 0x08) != 0)
        mask &= 0xFD;
      if ((s & 0x10) != 0)
        mask &= 0xDF;
    }
    via.a.p &= mask;
  }
}

// The Telestrat's second VIA: port A's low three bits pick the bank at C000-FFFF (0 the RAM), port B's bits 6 and 7,
// low, put a joystick on its low five.
void Machine::after_via2_trailing() {
  bank_ = via2.a.p & 7;
  romdis_ = bank_ == 0;
  const std::uint8_t select = via2.b.p;
  for (int j = 0; j < 2; ++j) {
    if ((select & (0x40 << j)) != 0) {
      continue;
    }
    // (the sticks here: up, down, left, right, fire; on the port: right, left, fire, down, up)
    static constexpr std::array<std::uint8_t, 5> kBits{0x10, 0x08, 0x02, 0x01, 0x04};
    for (std::size_t i = 0; i < kBits.size(); ++i) {
      if ((joystick[static_cast<std::size_t>(j)] & (1 << i)) != 0) {
        via2.b.p &= static_cast<std::uint8_t>(~kBits[i]);
      }
    }
  }
}

// The AY's bus: BDIR on CB2, BC1 on CA2, the data on port A. BDIR and BC1 high latch the register's address,
// BDIR alone writes it, BC1 alone reads it onto port A.
void Machine::ay_bus() {
  const int mode = (via.b.c2 != 0 ? 2 : 0) | (via.a.c2 != 0 ? 1 : 0);
  const std::uint8_t data = via.a.p;
  switch (mode) {
  case 3:
    if (ay_mode_ != 3 || data != ay_data_) {
      ay.select_register(data);
    }
    break;
  case 2:
    if (ay_mode_ != 2 || data != ay_data_) {
      ay.update(synth, static_cast<int>(frame_cycle_));
      if (chip_logging && ay.selected_register() < 16) {
        chip_log.push_back(
            {frame_cycle_, emu::SoundChipLog::Kind::Ay, static_cast<std::uint8_t>(ay.selected_register()), data});
      }
      ay.write(data);
    }
    break;
  case 1:
    via.a.p &= static_cast<std::uint8_t>(ay.read());
    break;
  default:
    break;
  }
  ay_mode_ = mode;
  ay_data_ = data;
}

// A Centronics printer on the printer port: the strobe (PB4) falling takes port A's byte; ten microseconds on
// its ACK pulls CA1 low for one.
void Machine::printer_tick() {
  const bool strobe = (via.b.p & 0x10) != 0;
  if (printer_busy_ > 0) {
    --printer_busy_;
  }
  if (strobe_ && !strobe && printer_busy_ == 0) {
    if (printed.size() < kPrintedRoom) {
      printed.push_back(via.a.p);
    }
    printer_busy_ = 10;
  }
  strobe_ = strobe;
}

// Loader acceleration (docs/oric.md): the ROM's tape loader waits for each edge on CB1 in a loop
//     loop: LDA &030D : AND #&10 : BEQ loop
// nine cycles a pass, with interrupts disabled. While the tape plays and no edge has come, each pass changes
// nothing but the time. Those passes are cut short: the VIA (whose T2 times the pulses) runs through them as
// ever, the tape moves on, and the CPU is where it would be; the rest of the machine doesn't see the time go by.
// The edge itself is met in the ordinary way, a couple of passes on.
void Machine::accelerate_tape() {
  const std::uint16_t pc = cpu.address(); // the opcode just fetched
  // the bytes at the fetch: LDA &030D (any mirror of the VIA's IFR), AND #&10, BEQ -7
  const auto at = [&](int i) { return peek(static_cast<std::uint16_t>(pc + i)); };
  if (at(0) != 0xAD || (at(1) & 0x0F) != 0x0D || at(2) != 0x03 || at(3) != 0x29 || at(4) != 0x10 || at(5) != 0xF0 ||
      at(6) != 0xF9) {
    return;
  }
  if ((cpu.P & 0x04) == 0 || (via.ifr & devices::Via6522::kCb1) != 0 || config_.vsync_cable) {
    return;
  }
  const auto now = static_cast<std::int64_t>(cycles_);
  const std::int64_t to_edge = deck.cycles_to_next_edge(now);
  constexpr int kPass = 9;
  const std::int64_t passes = (to_edge - 4 * kPass) / kPass;
  if (passes <= 0) {
    return;
  }
  const auto skip = passes * kPass;
  const std::uint8_t level = deck.ear_bit(now) ? 1 : 0;
  if (level != via.b.old_c1) {
    return; // an edge the VIA hasn't seen yet: it comes in this cycle, in its own time
  }
  // this cycle's leading edge has been: each cycle skipped ends with its trailing edge, then the next begins
  for (std::int64_t i = 0; i < skip; ++i) {
    via.b.c1 = level;
    via.phi2_trailing();
    via.phi2_leading();
  }
  deck.advance(now, skip);
  accel_pc_ = pc;
}

void Machine::insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk) {
  drives_[static_cast<std::size_t>(drive & 3)].disk = std::move(disk);
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("oric_machine", 2, [&] {
    cpu.sync_state(ar);
    via.sync_state(ar);
    ay.sync_state(ar);
    ula.sync_state(ar);
    synth.sync_state(ar);
    deck.sync_state(ar);
    if (has_disk_interface()) {
      fdc.sync_state(ar);
      for (auto& d : drives_) {
        d.sync_state(ar);
      }
      ar.sync("md_control", md_control_);
      ar.sync("md_basic", md_basic_);
      ar.sync("jasmin_latch", jasmin_latch_);
    }
    if (telestrat()) {
      via2.sync_state(ar);
      acia.sync_state(ar);
      ar.sync("via2_irq", via2_irq_);
      ar.sync("bank", bank_);
      ar.sync("ula_bus", ula.bus);
    }
    if (monitor) {
      monitor->sync_state(ar);
    }
    ar.sync_vector("ram", ram);
    ar.sync("romdis", romdis_);
    ar.sync("disk_rom_on", disk_rom_on_);
    ar.sync("overlay", overlay_);
    ar.sync("ay_mode", ay_mode_);
    ar.sync("ay_data", ay_data_);
    ar.sync_array("key_rows", std::span(key_rows_));
    ar.sync("via_irq", via_irq_);
    ar.sync("nmi_button", nmi_button_);
    ar.sync("motor", motor_);
    ar.sync("motor_settle", motor_settle_);
    ar.sync("tape_out", tape_out_);
    ar.sync("strobe", strobe_);
    ar.sync("printer_busy", printer_busy_);
    ar.sync("cycles", cycles_);
    ar.sync("frame_cycle", frame_cycle_);
    ar.sync("frame_count", frame_count);
    ar.sync("last_frame_cycles", last_frame_cycles_);
  });
}

} // namespace vitrine::cores::oric
