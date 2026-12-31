// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c128/machine.h"

namespace vitrine::cores::c128 {

Machine::Machine(Config config)
    : vic(config.pal ? devices::Vic2Revision::Pal8565 : devices::Vic2Revision::Ntsc8562), vdc(config.dcr, config.vdc64),
      tape(*this, (config.pal ? 985'248.0 : 1'022'727.0) / 3'500'000.0), config_(std::move(config)),
      cia1_(config_.dcr ? devices::Cia6526::Model::Mos8521 : devices::Cia6526::Model::Mos6526), cia2_(cia1_.model()),
      sid_({config_.dcr ? devices::Sid::Chip::Csg8580 : devices::Sid::Chip::Mos6581, static_cast<double>(clock_hz())}) {
  if (!config_.dos.empty()) {
    drive1571 = std::make_unique<devices::Cbm1571>(devices::Cbm1571::Config{std::move(config_.dos)});
  }
  if (!config_.dos1541.empty()) {
    drive1541 = std::make_unique<devices::Cbm1541>(devices::Cbm1541::Config{std::move(config_.dos1541)});
  }
  cpu.set_ane_magic(0xef);
  cpu.set_stall_credit(true);
  power_on();
}

void Machine::power_on() {
  for (unsigned i = 0; i < ram.size(); ++i) {
    ram[i] = (i & 64) ? 0xff : 0;
  }
  color_.fill(0);
  tape.rewind();
  if (cart) {
    cart->power_on();
  }
  std::ranges::fill(vdc.ram(), std::uint8_t{0});
  cycles = sid_cycle_ = 0;
  tod_clocks_ = drive_clocks_ = vdc_clocks_ = 0;
  pots_.reset(cycles);
  if (drive1571) {
    drive1571->power_on();
  }
  if (drive1541) {
    drive1541->power_on();
  }
  reset();
}

void Machine::reset() {
  boot80 = sense80;
  mmu_.fill(0);
  mmu_[9] = 1;
  mmu_page_latch_.fill(0);
  vic_keys_ = 7;
  vic_speed_ = bus_data_ = 0;
  iec_port_ = 0xff;
  srq_ = true;
  cpu.power_on();
  z80.Reset();
  port_.power_on();
  tape_play(false);
  tape_motor_ = false;
  tape_level_ = true;
  tape_edge_ = cycles;
  if (cart) {
    cart->reset();
  }
  cia1_.reset();
  cia2_.reset();
  irq_ = nmi_ = cpu_interrupt_ = z80_interrupt_ = false;
  vic.power_on();
  vdc.reset();
  sid_.reset();
  if (drive1571) {
    drive1571->reset();
  }
  if (drive1541) {
    drive1541->reset();
  }
  vic_bus();
  inputs_changed();
}

unsigned Machine::ram_address(std::uint16_t a) const {
  if (c64_mode()) {
    return a;
  }
  unsigned bank = (mmu_[0] >> 6) & 1;
  if (a < 0x200) {
    const int reg = (a < 0x100) ? 7 : 9;
    return (static_cast<unsigned>(mmu_[reg + 1]) << 16) | (mmu_[reg] << 8) | (a & 0xff);
  }
  const auto common_size = std::array{0x400, 0x1000, 0x2000, 0x4000}[mmu_[6] & 3];
  if (((mmu_[6] & 4) && a < common_size) || ((mmu_[6] & 8) && a >= 0x10000 - common_size)) {
    bank = 0;
  }
  for (unsigned page = 0; page < 2; ++page) {
    if ((a >> 8) == mmu_[7 + 2 * page] && bank == mmu_[8 + 2 * page]) {
      return (page << 8) | (a & 0xff);
    }
  }
  return (bank << 16) | a;
}

bool Machine::is_io(std::uint16_t a, Space space) const {
  if (a < 0xd000 || a >= 0xe000) {
    return false;
  }
  if (c64_mode()) {
    const auto port = port_.outputs();
    return (cart && cart->game() && !cart->exrom()) || ((port & 3) && (port & 4));
  }
  // The Z80 reaches the chips through its ports, whatever the MMU shows in memory.
  return space == Space::Z80Port || (!(mmu_[0] & 1) && space != Space::Z80);
}

Machine::Decode Machine::decode(std::uint16_t a, Space space, bool writing) const {
  if (space == Space::Cpu8502 && a < 2) {
    return {Target::Port, a};
  }
  if (is_io(a, space)) {
    if (!c64_mode() && a >= 0xd500 && a <= 0xd50b) {
      return {Target::Mmu, a & 15u};
    }
    return {Target::Io, a};
  }
  // The Z80's map, as in VICE's z80mem.c: every other port is the memory at its address; the lowest 4K of bank 0 is the
  // start-up ROM to read and plain RAM to write; and the colour RAM shows at 1000 while the I/O bit is clear.
  if (space != Space::Cpu8502 && !c64_mode() && !(mmu_[0] & 0x40)) {
    if (a < 0x1000) {
      return writing || space == Space::Z80Port ? Decode{Target::Ram, a} : Decode{Target::Kernal, 0x1000u + a};
    }
    if (a < 0x1400 && !(mmu_[0] & 1)) {
      return {Target::Io, 0xd800u + (a & 0x3ffu)};
    }
  }
  if (!c64_mode() && a >= 0xff00 && a <= 0xff04) {
    return {Target::Mmu, a & 15u};
  }
  if (c64_mode() && cart && cart->game() && !cart->exrom()) {
    if (a >= 0xe000) {
      return {Target::RomH, a & 0x1fffu};
    }
    if (a >= 0x8000 && a < 0xa000) {
      return {Target::RomL, a & 0x1fffu};
    }
    if (a >= 0x1000) {
      return {Target::Open, 0};
    }
  }
  if (!writing) {
    if (c64_mode()) {
      const auto port = port_.outputs();
      if (cart && cart->exrom()) {
        if (a >= 0x8000 && a < 0xa000 && (port & 3) == 3) {
          return {Target::RomL, a & 0x1fffu};
        }
        if (a >= 0xa000 && a < 0xc000 && cart->game() && (port & 2)) {
          return {Target::RomH, a & 0x1fffu};
        }
      }
      if (a >= 0xe000 && (port & 2)) {
        return {Target::Kernal64, a & 0x1fffu};
      }
      if (a >= 0xa000 && a < 0xc000 && (port & 3) == 3) {
        return {Target::Basic64, a & 0x1fffu};
      }
      if (a >= 0xd000 && a < 0xe000 && (port & 3)) {
        return {Target::Character, (a & 0xfffu) | (config_.national && caps ? 0x1000u : 0u)};
      }
    } else {
      if (a >= 0x4000 && a < 0x8000 && !(mmu_[0] & 2)) {
        return {Target::BasicLo, a & 0x3fffu};
      }
      if (a >= 0x8000) {
        const int visibility = (mmu_[0] >> (a >= 0xc000 ? 4 : 2)) & 3;
        if (visibility == 0) {
          if (a < 0xc000) {
            return {Target::BasicHi, a & 0x3fffu};
          }
          if (a >= 0xd000 && a < 0xe000 && space != Space::Cpu8502) {
            return {Target::Ram, ram_address(a)}; // the Z80 never sees the characters
          }
          if (a >= 0xd000 && a < 0xe000) {
            return {Target::Character, (a & 0xfffu) | (!config_.national || caps ? 0x1000u : 0u)};
          }
          return {Target::Kernal, a & 0x3fffu};
        }
        if (visibility == 2 && !function_rom.empty()) {
          return {Target::Function, a & 0x7fffu};
        }
        if (visibility != 3) {
          return {Target::Open, 0};
        }
      }
    }
  }
  return {Target::Ram, ram_address(a)};
}

std::uint8_t Machine::read(std::uint16_t a, Space space, bool peeking, bool data) {
  const auto [target, offset] = decode(a, space, false);
  switch (target) {
  case Target::Port:
    return port_.read(static_cast<int>(offset), cycles);
  case Target::Io:
    return io_read(static_cast<std::uint16_t>(offset), peeking);
  case Target::Mmu:
    return mmu_read(offset);
  case Target::BasicLo:
    return config_.basic_lo[offset];
  case Target::BasicHi:
    return config_.basic_hi[offset];
  case Target::Kernal:
    return config_.kernal[offset];
  case Target::Character:
    return config_.chargen[offset];
  case Target::Basic64:
    return config_.basic64[offset];
  case Target::Kernal64:
    return config_.kernal64[offset];
  case Target::Function:
    return function_rom[offset];
  case Target::RomL:
  case Target::RomH: {
    const bool high = target == Target::RomH;
    if (!peeking && !high) {
      cart->roml_read();
    }
    if (!peeking && cart->flash_status_reads()) {
      return cart->flash_read(high, a);
    }
    if (!high && cart->roml_shows_ram(a)) {
      return ram[a]; // (the Action Replay 2's last page)
    }
    const auto* bytes = high ? cart->romh() : cart->roml();
    return bytes ? bytes[offset] : vic.phi1_data();
  }
  case Target::Open:
    return vic.phi1_data();
  case Target::Ram:
    if (!peeking && data && ram_access) {
      ram_access(a, false);
    }
    return ram[offset];
  }
  return 0xff;
}

void Machine::write(std::uint16_t a, std::uint8_t value, Space space, bool hook) {
  const auto [target, offset] = decode(a, space, true);
  if (hook && port_write && (space == Space::Z80Port || target == Target::Io || target == Target::Mmu)) {
    port_write(a, value);
  }
  if (cart && c64_mode()) {
    const auto read_target = decode(a, space, false).target;
    if (read_target == Target::RomL) {
      cart->roml_write(a, value);
    }
    if (read_target == Target::RomH && cart->romh_write(a, value)) {
      return;
    }
  }
  switch (target) {
  case Target::Port:
    ram[ram_address(a)] = vic.phi1_data();
    port_.write(a, value, cycles);
    vic_bus();
    break;
  case Target::Io:
    io_write(static_cast<std::uint16_t>(offset), value);
    break;
  case Target::Mmu:
    if (a >= 0xff01) {
      mmu_[0] = mmu_[offset];
    } else {
      mmu_write(offset, value);
    }
    break;
  case Target::Ram:
    if (hook && ram_access) {
      ram_access(a, true);
    }
    ram[offset] = value;
    break;
  default:
    break;
  }
}

std::uint8_t Machine::peek(std::uint16_t a) { return read(a, z80_active() ? Space::Z80 : Space::Cpu8502, true, false); }

void Machine::poke(std::uint16_t a, std::uint8_t v) { write(a, v, z80_active() ? Space::Z80 : Space::Cpu8502, false); }

std::uint8_t Machine::mmu_read(unsigned reg) const {
  switch (reg) {
  case 5:
    return static_cast<std::uint8_t>((mmu_[5] & 0x49) | 6 | (sense80 ? 0 : 0x80) | (cart && cart->game() ? 0 : 0x10) |
                                     (cart && cart->exrom() ? 0 : 0x20));
  case 11:
    return 0x20;
  default:
    return mmu_[reg];
  }
}

void Machine::mmu_write(unsigned reg, std::uint8_t value) {
  switch (reg) {
  case 5:
    mmu_[5] = value & 0x49;
    break;
  case 6:
    mmu_[6] = value & 0x4f;
    break;
  case 7:
  case 9:
    mmu_[reg] = value;
    mmu_[reg + 1] = mmu_page_latch_[(reg - 7) / 2];
    break;
  case 8:
  case 10:
    mmu_page_latch_[(reg - 8) / 2] = value & 1;
    break;
  case 11:
    break;
  default:
    mmu_[reg] = value & 0x7f;
    break;
  }
  vic_bus();
}

std::uint8_t Machine::io_read(std::uint16_t a, bool peeking) {
  switch ((a >> 8) & 15) {
  case 0:
  case 1:
  case 2:
  case 3: {
    const int reg = a & 63;
    if (reg == 0x2f) {
      return c64_mode() ? 0xff : static_cast<std::uint8_t>(vic_keys_ | 0xf8);
    }
    if (reg == 0x30) {
      return static_cast<std::uint8_t>(vic_speed_ | 0xfc);
    }
    return peeking ? vic.peek(reg) : vic.read(reg);
  }
  case 4:
    if (peeking) {
      return sid_.peek(a & 31);
    }
    clock_sid();
    if ((a & 31) == 0x19 || (a & 31) == 0x1A) {
      advance_pots();
      sid_.set_paddles(pots_.latched()[0], pots_.latched()[1]);
      input_read = true;
    }
    return sid_.read(a & 31);
  case 6:
    return !(a & 1) ? vdc.status() : peeking ? vdc.peek() : vdc.read();
  case 8:
  case 9:
  case 10:
  case 11: {
    const auto bank = c64_mode() ? 0u : (port_.outputs() & 1u);
    return static_cast<std::uint8_t>((vic.phi1_data() & 0xf0) | color_[bank * 1024 + (a & 1023)]);
  }
  case 12:
    if (peeking) {
      return cia1_.peek(a & 15);
    }
    input_read |= (a & 15) < 2;
    return cia1_.read(a & 15);
  case 13:
    return peeking ? cia2_.peek(a & 15) : cia2_.read(a & 15);
  case 14:
    if (cart && c64_mode()) {
      return peeking ? cart->peek_io1(a, vic.phi1_data()) : cart->read_io1(a, vic.phi1_data());
    }
    return vic.phi1_data();
  case 15:
    if (cart && c64_mode()) {
      return peeking ? cart->peek_io2(a, vic.phi1_data()) : cart->read_io2(a, vic.phi1_data());
    }
    return vic.phi1_data();
  default:
    return vic.phi1_data();
  }
}

void Machine::io_write(std::uint16_t a, std::uint8_t v) {
  switch ((a >> 8) & 15) {
  case 0:
  case 1:
  case 2:
  case 3:
    if ((a & 63) == 0x2f && !c64_mode()) {
      vic_keys_ = v & 7;
      inputs_changed();
    } else if ((a & 63) == 0x30) {
      vic_speed_ = v & 3;
    } else {
      vic.write(a & 63, v);
    }
    break;
  case 4:
    clock_sid();
    sid_.write(a & 31, v);
    break;
  case 6:
    if (a & 1) {
      vdc.write(v);
    } else {
      vdc.select(v);
    }
    break;
  case 8:
  case 9:
  case 10:
  case 11: {
    const auto bank = c64_mode() ? 0u : (port_.outputs() & 1u);
    color_[bank * 1024 + (a & 1023)] = v & 15;
    break;
  }
  case 12:
    if ((a & 15) == 0 || (a & 15) == 2) {
      advance_pots(); // the switch before the SID's pots goes by port A
    }
    cia1_.write(a & 15, v);
    if ((a & 15) < 4) {
      inputs_changed();
    }
    break;
  case 13:
    cia2_.write(a & 15, v);
    if ((a & 15) == 0 || (a & 15) == 2) {
      vic.set_bank(~cia2_.port_a_driven() & 3, (a & 15) == 2);
      vic_bus();
    }
    break;
  case 14:
    if (cart && c64_mode()) {
      cart->write_io1(a, v);
    }
    break;
  case 15:
    if (cart && c64_mode()) {
      cart->write_io2(a, v);
    }
    break;
  default:
    break;
  }
}

void Machine::vic_bus() {
  const auto port = port_.outputs();
  const bool mode64 = c64_mode();
  const unsigned ram_bank = mode64 ? 0 : ((mmu_[6] >> 6) & 1);
  const unsigned color_bank = mode64 ? 0 : ((port >> 1) & 1);
  const unsigned char_bank = mode64 ? (config_.national && caps ? 1u : 0u) : (!config_.national || caps ? 1u : 0u);
  vic.set_ultimax(mode64 && cart && cart->vic_ultimax());
  vic.set_bus({ram.data() + ram_bank * 65536,
               // in C128 mode the VIC sees the character ROM while the port's bit 2 is low (VICE's
               // mem_update_config), RAM while it is high
               mode64 || !(port & 4) ? config_.chargen.data() + char_bank * 4096
                                    : ram.data() + ram_bank * 65536 + ((~cia2_.port_a_driven() & 2) << 14) + 4096,
               color_.data() + color_bank * 1024, mode64 && cart ? cart->romh() : nullptr, &bus_data_});
}

void Machine::set_pots(std::size_t port, std::uint8_t x, std::uint8_t y) {
  advance_pots(); // so far with the knobs as they were
  pots_.set(port, x, y);
}

void Machine::inputs_changed() {
  port_.set_input_low(0x40, caps);
  auto a = static_cast<std::uint8_t>(~joysticks[1]);
  auto b = static_cast<std::uint8_t>(~joysticks[0]);
  const auto pa = cia1_.port_a_driven();
  const auto pb = cia1_.port_b_driven();
  for (int col = 0; col < 8; ++col) {
    if (!(pa & (1 << col))) {
      b &= static_cast<std::uint8_t>(~keyboard[col]);
    }
    if (keyboard[col] & ~pb) {
      a &= static_cast<std::uint8_t>(~(1 << col));
    }
  }
  if (!c64_mode()) {
    for (int row = 0; row < 3; ++row) {
      if (!(vic_keys_ & (1 << row))) {
        b &= static_cast<std::uint8_t>(~keyboard[8 + row]);
      }
    }
  }
  cia1_.set_port_a_input(a);
  cia1_.set_port_b_input(b);
  vic.set_lp((b & pb & 16) != 0);
  vic_bus();
}

void Machine::set_disk(std::shared_ptr<devices::GcrDisk> disk) {
  if (drive1571) {
    drive1571->insert(disk);
  }
  if (drive1541) {
    drive1541->insert(std::move(disk));
  }
}

void Machine::tape_play(bool on) {
  tape_play_ = on && tape.loaded();
  port_.set_input_low(0x10, tape_play_);
  if (!tape_play_ && tape.playing()) {
    (void)tape.ear_bit(total_cycles());
    tape.stop(false);
  }
}

void Machine::tape_press_record() {
  tape_play_ = true;
  tape.record();
  port_.set_input_low(0x10, true);
}

void Machine::tape_press_stop() {
  tape_play_ = false;
  tape.stop();
  port_.set_input_low(0x10, false);
}

void Machine::tape_cycle() {
  tape_motor_ = (port_.outputs() & 0x20) == 0;
  if (tape.recording()) {
    // The write line as the tape takes it: a TAP pulse runs from one falling edge of the signal to the next, and the
    // kernal starts each pulse by setting bit 3, so the tape's level is the bit inverted (timed the other way, each
    // pulse took half of its neighbour's: 50/60/77 for 48/66/86).
    tape.record_level((port_.outputs() & 0x08) == 0, static_cast<std::int64_t>(cycles));
    return;
  }
  if (tape_play_ && tape_motor_ && !tape.playing()) {
    tape.play();
    tape_edge_ = cycles;
  } else if ((!tape_motor_ || !tape_play_) && tape.playing()) {
    (void)tape.ear_bit(total_cycles());
    tape.stop(false);
  }
  if (tape.playing() && cycles >= tape_edge_) {
    const bool next = tape.ear_bit(total_cycles());
    if (tape_level_ && !next) {
      cia1_.flag_falling_edge();
    }
    tape_level_ = next;
    const auto wait = tape.cycles_to_next_edge(total_cycles());
    if (wait < 0 || !tape.playing()) {
      tape_play(false);
    } else {
      tape_edge_ = cycles + static_cast<std::uint64_t>(std::max<std::int64_t>(1, wait));
    }
  }
}

void Machine::serial() {
  const auto pa = iec_port_;
  iec_port_ = cia2_.port_a_driven();
  devices::IecLines pins{(pa & 8) != 0, (pa & 16) != 0, (pa & 32) != 0};
  const bool host_sends = !c64_mode() && (mmu_[5] & 8);
  if (host_sends) {
    pins.data |= !cia1_.serial_sp();
  }
  auto tick = [&](auto& drive, unsigned speed) {
    drive.set_bus(pins);
    drive_clocks_ += speed;
    while (drive_clocks_ >= clock_hz()) {
      drive_clocks_ -= clock_hz();
      drive.tick();
    }
    const int pulls = (drive.pulls_clk() ? 0x40 : 0) | (drive.pulls_data() ? 0x80 : 0);
    return pulls;
  };
  int pulls = 0;
  if (drive1541 && c64_mode()) {
    pulls = tick(*drive1541, 1'000'000);
  } else if (drive1571) {
    drive1571->serial_input(!host_sends || cia1_.serial_cnt(), !pins.data);
    pulls = tick(*drive1571, devices::Cbm1571::kClockHz);
    if (!c64_mode() && !host_sends) {
      pins.data |= !drive1571->serial_sp();
      const bool cnt = drive1571->serial_cnt();
      if (srq_ && !cnt) {
        cia1_.flag_falling_edge();
      }
      cia1_.serial_input(cnt, !pins.data && !(pulls & 0x80));
      srq_ = cnt;
    }
  }
  cia2_.set_port_a_input(static_cast<std::uint8_t>(0xff & ~(pulls | (pins.clk ? 0x40 : 0) | (pins.data ? 0x80 : 0))));
}

void Machine::clock_sid() {
  if (cycles > sid_cycle_) {
    samples += sid_.clock(static_cast<unsigned>(cycles - sid_cycle_), mono.data() + samples);
    sid_cycle_ = cycles;
  }
}

void Machine::tick_8502() {
  const bool fetch = cpu.sync() && !cpu.rdy_pin();
  const auto address = cpu.address();
  cpu.decode();
  if (fetch) {
    if (cpu.interrupting()) {
      cpu_interrupt_ = true;
    } else {
      if (instruction) {
        instruction(address, cpu_interrupt_);
      }
      cpu_interrupt_ = false;
    }
  }
  cpu.access();
}

unsigned Machine::frame() {
  const auto start = cycles;
  samples = 0;
  input_read = false;
  inputs_changed();
  do {
    serial();
    if (tape_play_ || tape.recording()) {
      tape_cycle();
    }
    if (cart && c64_mode()) {
      cart->tick();
      if (cart->changed) {
        cart->changed = false;
        vic_bus();
      }
    }
    cia1_.tick();
    cia2_.tick();
    tod_clocks_ += config_.pal ? 50 : 60;
    if (tod_clocks_ >= clock_hz()) {
      tod_clocks_ -= clock_hz();
      cia1_.tod_pulse();
      cia2_.tod_pulse();
    }
    vdc_clocks_ += 16'000'000;
    vdc.tick(vdc_clocks_ / clock_hz());
    vdc_clocks_ %= clock_hz();
    vic.tick();
    if (z80_active()) {
      z80.FlagI = irq_;
      z80.SetNonMaskableInterrupt(nmi_);
      if (!vic.ba_low()) {
        z80.ExecuteOne();
        if (z80_active()) {
          z80.ExecuteOne();
        }
      }
    } else {
      cpu.set_irq(irq_);
      cpu.set_nmi(nmi_);
      tick_8502();
      cpu.set_rdy(vic.ba_low());
      if (!z80_active() && fast() && !vic.ba_low() && !is_io(cpu.address(), Space::Cpu8502)) {
        tick_8502();
      }
    }
    irq_ = vic.irq() || cia1_.irq();
    nmi_ = cia2_.irq() || restore || (cart && c64_mode() && cart->nmi());
    ++cycles;
  } while (!vic.take_frame_done());
  clock_sid();
  return static_cast<unsigned>(cycles - start);
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("Board", 2, [&] {
    ar.sync_array("RAM", std::span(ram));
    ar.sync_array("Colour RAM", std::span(color_));
    ar.sync_array("MMU", std::span(mmu_));
    ar.sync_array("MMU page latches", std::span(mmu_page_latch_));
    ar.sync_array("Keyboard", std::span(keyboard));
    ar.sync_array("Joysticks", std::span(joysticks));
    ar.sync("80 columns switch", sense80);
    ar.sync("80 columns boot", boot80);
    ar.sync("Caps lock", caps);
    ar.sync("Restore", restore);
    ar.sync("VIC keyboard", vic_keys_);
    ar.sync("VIC speed", vic_speed_);
    ar.sync("Data bus", bus_data_);
    ar.sync("IEC port", iec_port_);
    ar.sync("IEC SRQ", srq_);
    ar.sync("Tape play", tape_play_);
    ar.sync("Tape motor", tape_motor_);
    ar.sync("Tape edge", tape_edge_);
    ar.sync("Tape level", tape_level_);
    tape.sync_state(ar);
    if (cart) {
      cart->sync_state(ar);
    }
    ar.sync("Cycles", cycles);
    ar.sync("SID cycles", sid_cycle_);
    ar.sync("Drive clocks", drive_clocks_);
    ar.sync("TOD clocks", tod_clocks_);
    ar.sync("VDC clocks", vdc_clocks_);
    ar.sync("IRQ line", irq_);
    ar.sync("NMI line", nmi_);
    ar.sync("8502 interrupt trace", cpu_interrupt_);
    ar.sync("Z80 interrupt trace", z80_interrupt_);
    cpu.sync_state(ar);
    z80.sync_state(ar);
    port_.sync_state(ar);
    cia1_.sync_state(ar);
    cia2_.sync_state(ar);
    vic.sync_state(ar);
    vdc.sync_state(ar);
    sid_.sync_state(ar);
    if (ar.section_version() >= 2) {
      pots_.sync_state(ar);
    } else if (ar.is_reading()) {
      pots_.reset(cycles); // (saved before the ports took paddles and mice)
    }
    if (drive1571) {
      drive1571->sync_state(ar);
    }
    if (drive1541) {
      drive1541->sync_state(ar);
    }
  });
  if (ar.is_reading()) {
    vic_bus();
  }
}

std::uint8_t CpuLink::read(std::uint16_t address) {
  if (machine->vic.owns_phi2() && !machine->fast()) {
    return machine->vic.phi1_data();
  }
  machine->bus_data_ =
      machine->read(address, Machine::Space::Cpu8502, machine->vic.ba_low() && !machine->fast(), !machine->cpu.sync());
  return machine->bus_data_;
}

void CpuLink::write(std::uint16_t address, std::uint8_t value) {
  if (!machine->vic.owns_phi2() || machine->fast()) {
    machine->bus_data_ = value;
    machine->write(address, value, Machine::Space::Cpu8502, true);
  }
}

std::uint8_t Z80Link::FetchMemory(std::uint16_t address) {
  return machine->read(address, Machine::Space::Z80, false, false);
}
std::uint8_t Z80Link::ReadMemory(std::uint16_t address) {
  return machine->read(address, Machine::Space::Z80, false, true);
}
void Z80Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine->write(address, value, Machine::Space::Z80, true);
}
std::uint8_t Z80Link::ReadHardware(std::uint16_t port) {
  return machine->read(port, Machine::Space::Z80Port, false, false);
}
void Z80Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine->write(port, value, Machine::Space::Z80Port, true);
}
void Z80Link::OnExecFetch(std::uint16_t pc) {
  if (machine->instruction) {
    machine->instruction(pc, machine->z80_interrupt_);
  }
  machine->z80_interrupt_ = false;
}
void Z80Link::IRQCallback() { machine->z80_interrupt_ = true; }
void Z80Link::NMICallback() { machine->z80_interrupt_ = true; }

} // namespace vitrine::cores::c128
