// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c65/machine.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::cores::c65 {

namespace {

constexpr std::uint32_t kRamEnd = 0x20000, kRomEnd = 0x40000, kExpansionStart = 0x80000;
constexpr std::uint32_t kColourRam = 0x1F800;
constexpr std::size_t kExpansionBank = 0x80000;

// the processor port's bits, as the C64's PLA has them
constexpr std::uint8_t kLoram = 1, kHiram = 2, kCharen = 4;

// the RAM expansion's register
constexpr std::uint8_t kRecVic = 0x01, kRecVicHigh = 0x02, kRecVicBank = 0x04, kRecCpuBank = 0x08;

constexpr int kClocksPer1Mhz = 14;
constexpr int kUartPeriodsPer1Mhz = 7;

constexpr std::uint8_t kFastSerialOut = 0x40;  // $D609: the fast serial port sends
constexpr std::uint8_t kKeyColumn8 = 0x02, kCapsLockKey = 0x01;  // $D607

} // namespace

// ---- the processor's cycles ----

std::uint8_t CpuLink::cpu_read(std::uint16_t address, bool opcode) {
  machine->wait_for_bus(machine->vic.fast());
  return machine->bus_read(address, opcode);
}

void CpuLink::cpu_write(std::uint16_t address, std::uint8_t value) {
  machine->wait_for_bus(machine->vic.fast());
  machine->bus_write(address, value, true);
}

void CpuLink::cpu_idle() { machine->wait_for_bus(machine->vic.fast()); }

bool CpuLink::cpu_slow() const { return !machine->vic.fast(); }

void CpuLink::cpu_map_changed() { machine->rebuild_map(); }

void CpuLink::cpu_instruction(std::uint16_t pc, bool interrupt) {
  if (machine->instruction) {
    machine->instruction(pc, interrupt);
  }
}

// ---- power ----

Machine::Machine(Config config)
    : vic(config.pal), config_(std::move(config)),
      sid_right_({devices::Sid::Chip::Csg8580, static_cast<double>(clock_hz())}),
      sid_left_({devices::Sid::Chip::Csg8580, static_cast<double>(clock_hz())}) {
  config_.rom.resize(kRomEnd - config_.layout.base, 0xFF);
  expansion.resize(config_.expansion);
  if (!config_.dos1541.empty()) {
    drive1541 = std::make_unique<devices::Cbm1541>(
        devices::Cbm1541::Config{std::move(config_.dos1541), config_.drive_unit});
  }
  if (!config_.dos1581.empty()) {
    drive1581 = std::make_unique<devices::Cbm1581>(
        devices::Cbm1581::Config{std::move(config_.dos1581), config_.drive_unit});
  }
  dma_.set_revision(config_.dma);
  fdc.configure_timing(clock_hz());
  power_on();
}

void Machine::power_on() {
  for (std::size_t i = 0; i < ram.size(); ++i) {
    ram[i] = (i & 0x40) != 0 ? 0xFF : 0x00;
  }
  std::ranges::fill(expansion, std::uint8_t{0});
  cycles = 0;
  cpu_cycles = 0;
  sid_cycles_ = 0;
  samples = 0;
  clocks_ = 0;
  mains_ = 0;
  drive_clocks_ = 0;
  if (cart) {
    cart->power_on();
  }
  if (drive1541) {
    drive1541->power_on();
  }
  if (drive1581) {
    drive1581->power_on();
  }
  vic.power_on();
  fdc.power_on();
  cpu.A = cpu.X = cpu.Y = 0;
  cpu.SP = 0x01FF;
  reset();
}

void Machine::reset() {
  port_ = 0;
  port_direction_ = 0;
  expansion_control_ = 0;
  extra_port_ = 0;
  extra_direction_ = 0;
  fast_serial_ = 0;
  iec_port_ = 0xFF;
  nmi_line_ = false;
  vic.reset();
  cia1_.reset();
  cia2_.reset();
  uart_.reset();
  dma_.reset();
  fdc.reset();
  sid_right_.reset();
  sid_left_.reset();
  if (cart) {
    cart->reset();
  }
  if (drive1541) {
    drive1541->reset();
  }
  if (drive1581) {
    drive1581->reset();
  }
  cpu.reset();
  rebuild_map();
  inputs_changed();
}

// ---- time ----

unsigned Machine::frame() {
  const std::uint64_t start = cycles;
  samples = 0;
  input_read = false;
  inputs_changed();
  while (!vic.take_frame_done()) {
    if (dma_.active()) {
      wait_for_bus(true);
      dma_.cycle(*this);
    } else {
      cpu.step();
    }
  }
  clock_sids();
  return static_cast<unsigned>(cycles - start);
}

void Machine::wait_for_bus(bool fast) {
  do {
    tick();
  } while (!vic.cpu_cycle(fast));
  ++cpu_cycles;
}

void Machine::tick() {
  vic.tick();
  clocks_ += devices::Vic3::kClocksPerCycle;
  if (clocks_ >= kClocksPer1Mhz) {
    clocks_ -= kClocksPer1Mhz;
    cycle_1mhz();
  }
  const bool irq = vic.irq() || cia1_.irq() || fdc.irq() || uart_.irq();
  const bool nmi = cia2_.irq() || restore || uart_.nmi() || (cart && cart->nmi());
  cpu.set_irq(irq);
  if (nmi && !nmi_line_) {
    cpu.nmi_edge();
  }
  nmi_line_ = nmi;
  if (dma_.active()) {
    dma_.set_interrupt(irq || nmi);
  }
}

void Machine::cycle_1mhz() {
  serial();
  if (cart) {
    cart->tick();
    if (cart->changed) {
      cart->changed = false;
      rebuild_map();
    }
  }
  cia1_.tick();
  cia2_.tick();
  mains_ += config_.pal ? 50u : 60u;
  if (mains_ >= clock_hz()) {
    mains_ -= clock_hz();
    cia1_.tod_pulse();
    cia2_.tod_pulse();
  }
  uart_.clock(kUartPeriodsPer1Mhz);
  fdc.clock();
  ++cycles;
}

void Machine::clock_sids() {
  if (cycles <= sid_cycles_) {
    return;
  }
  const auto count = static_cast<unsigned>(cycles - sid_cycles_);
  sid_cycles_ = cycles;
  (void)sid_left_.clock(count, left.data() + samples);
  samples += sid_right_.clock(count, right.data() + samples);
}

// The serial bus, as the C64 has it. The fast serial port (CIA 1's) drives DATA while $D609 says so.
void Machine::serial() {
  const std::uint8_t port = iec_port_;
  iec_port_ = cia2_.port_a_driven();
  devices::IecLines lines{(port & 0x08) != 0, (port & 0x10) != 0, (port & 0x20) != 0};
  if ((fast_serial_ & kFastSerialOut) != 0) {
    lines.data = lines.data || !cia1_.serial_sp();
  }
  bool clock_low = lines.clk, data_low = lines.data;
  const auto run = [&](auto& unit, std::uint32_t hz) {
    unit.set_bus(lines);
    drive_clocks_ += hz;
    while (drive_clocks_ >= clock_hz()) {
      drive_clocks_ -= clock_hz();
      unit.tick();
    }
    clock_low = clock_low || unit.pulls_clk();
    data_low = data_low || unit.pulls_data();
  };
  if (drive1541) {
    run(*drive1541, 1'000'000);
  } else if (drive1581) {
    run(*drive1581, devices::Cbm1581::kClockHz);
  }
  cia2_.set_port_a_input(static_cast<std::uint8_t>(0xFF & ~((clock_low ? 0x40 : 0) | (data_low ? 0x80 : 0))));
}

// ---- the memory map ----

void Machine::rebuild_map() {
  const RomLayout& rom = config_.layout;
  const std::uint8_t port = port_lines();
  const std::uint8_t control = vic.control_a();
  const bool exrom = cart && cart->exrom();
  const bool game = cart && cart->game();
  const bool ultimax = game && !exrom;
  for (unsigned number = 0; number < pages_.size(); ++number) {
    const auto address = static_cast<std::uint16_t>(number << 12);
    PageMap page;
    page.read = address;
    page.write = address;
    // the C65's own ROMs come first, whatever the map says
    const std::uint32_t c65_rom = number >= 0xE                     ? (control & kRomE000 ? 0x30000u : 0u)
                                  : number == 0xC                   ? (control & kRomC000 ? rom.editor - 0xC000u : 0u)
                                  : number == 0xA || number == 0xB ? (control & kRomA000 ? 0x30000u : 0u)
                                  : number == 0x8 || number == 0x9 ? (control & kRom8000 ? 0x30000u : 0u)
                                                                   : 0u;
    const bool mapped = cpu.mapped(address);
    if (mapped) {
      page.read = cpu.translate(address);
      page.write = page.read;
    }
    if (c65_rom != 0) {
      page.read = c65_rom + address;
    } else if (!mapped) {
      const bool basic = (port & (kLoram | kHiram)) == (kLoram | kHiram);
      const bool any_rom = (port & (kLoram | kHiram)) != 0;
      if (ultimax) {
        if (number >= 0xE) {
          page.kind = Page::RomH;
        } else if (number == 0xD) {
          page.kind = Page::Io;
        } else if (number == 0x8 || number == 0x9) {
          page.kind = Page::RomL;
        } else if (number != 0) {
          page.kind = Page::Open;
          page.ram_under = false;
        }
      } else if (number >= 0xE && (port & kHiram) != 0) {
        page.read = rom.kernal64 + (address & 0x1FFF);
      } else if (number == 0xD && any_rom) {
        if ((port & kCharen) != 0) {
          page.kind = Page::Io;
        } else {
          page.read = rom.characters64;
        }
      } else if (number == 0xA || number == 0xB) {
        if (game && exrom && (port & kHiram) != 0) {
          page.kind = Page::RomH;
        } else if (basic) {
          page.read = rom.basic64 + (address & 0x1FFF);
        }
      } else if ((number == 0x8 || number == 0x9) && exrom && basic) {
        page.kind = Page::RomL;
      }
    }
    pages_[number] = page;
  }
  update_vic_bus();
}

void Machine::update_vic_bus() {
  devices::Vic3::Bus bus;
  bus.bank0 = ram.data();
  bus.bank1 = ram.data() + 0x10000;
  if ((expansion_control_ & kRecVic) != 0 && !expansion.empty()) {
    const std::size_t bank = (expansion_control_ & kRecVicBank) != 0 ? kExpansionBank : 0;
    const std::size_t start = bank + ((expansion_control_ & kRecVicHigh) != 0 ? 0x60000 : 0x40000);
    if (start + 0x20000 <= expansion.size()) {
      bus.bank0 = expansion.data() + start;
      bus.bank1 = bus.bank0 + 0x10000;
    }
  }
  const RomLayout& rom = config_.layout;
  const std::uint32_t characters = (vic.control_a() & kC65Characters) != 0 ? rom.characters65 : rom.characters64;
  bus.characters = config_.rom.data() + (characters - rom.base);
  bus.cartridge = cart && cart->vic_ultimax() ? cart->romh() : nullptr;
  vic.set_bus(bus);
  vic.set_bank(~cia2_.port_a_driven() & 3);
}

std::uint32_t Machine::physical(std::uint16_t address) const { return pages_[address >> 12].at(address); }

std::size_t Machine::expansion_address(std::uint32_t address) const {
  return (address - kExpansionStart) + ((expansion_control_ & kRecCpuBank) != 0 ? kExpansionBank : 0);
}

std::uint8_t Machine::physical_read(std::uint32_t address) const {
  if (address < kRamEnd) {
    return ram[address];
  }
  if (address < kRomEnd) {
    return address >= config_.layout.base ? config_.rom[address - config_.layout.base] : 0xFF;
  }
  if (address >= kExpansionStart) {
    const std::size_t at = expansion_address(address);
    return at < expansion.size() ? expansion[at] : 0xFF;
  }
  return 0xFF;
}

void Machine::physical_write(std::uint32_t address, std::uint8_t value) {
  if (address < kRamEnd) {
    ram[address] = value;
  } else if (address >= kExpansionStart) {
    const std::size_t at = expansion_address(address);
    if (at < expansion.size()) {
      expansion[at] = value;
    }
  }
}

std::uint8_t Machine::peek(std::uint16_t address) const {
  const PageMap& page = pages_[address >> 12];
  switch (page.kind) {
  case Page::Io: return io_peek(address);
  case Page::Open: return 0xFF;
  case Page::RomL: return cartridge_byte(cart->roml(), address);
  case Page::RomH: return cartridge_byte(cart->romh(), address);
  case Page::Memory: break;
  }
  const std::uint32_t full = page.at(address);
  if (full < 2) {
    return full == 0 ? port_direction_
                     : static_cast<std::uint8_t>((port_ & port_direction_) | (~port_direction_ & 0x17));
  }
  return physical_read(full);
}

std::uint8_t Machine::bus_read(std::uint16_t address, bool opcode) {
  const PageMap& page = pages_[address >> 12];
  if (page.kind == Page::Memory) {
    const std::uint32_t full = page.at(address);
    if (!opcode && ram_access && full < kRamEnd) {
      ram_access(address, false);
    }
    return full >= 2 ? physical_read(full) : peek(address);
  }
  if (page.kind == Page::Io) {
    return io_read(address);
  }
  if (page.kind == Page::RomL || page.kind == Page::RomH) {
    const bool high = page.kind == Page::RomH;
    if (!high) {
      cart->roml_read();
    }
    if (cart->flash_status_reads()) {
      return cart->flash_read(high, address);
    }
  }
  return peek(address);
}

void Machine::poke(std::uint16_t address, std::uint8_t value) { bus_write(address, value, false); }

void Machine::bus_write(std::uint16_t address, std::uint8_t value, bool hooks) {
  const PageMap page = pages_[address >> 12];
  if (page.kind == Page::Io) {
    if (hooks && port_write) {
      port_write(address, value);
    }
    io_write(address, value);
    return;
  }
  if (page.kind == Page::RomL) {
    cart->roml_write(address, value);
  } else if (page.kind == Page::RomH && cart->romh_write(address, value)) {
    return;
  }
  if (!page.ram_under) {
    return;
  }
  const std::uint32_t full = (page.write + (address & 0xFFF)) & 0xFFFFF;
  if (full < 2) {
    if (full == 0) {
      port_direction_ = value;
    } else {
      port_ = value;
    }
    rebuild_map();
    return;
  }
  if (hooks && ram_access && full < kRamEnd) {
    ram_access(address, true);
  }
  physical_write(full, value);
}

// The DMA controller's I/O bit shows it what a processor sees with the I/O switched in: the registers at $D000-$DFFF,
// and memory everywhere else. BASIC 10's BLOAD counts on it, storing each byte with the bit set (its bank 128).
static bool in_io_area(std::uint32_t address) {
  return (address & 0xF000) == 0xD000;
}

std::uint8_t Machine::dma_read(std::uint32_t address, bool io) {
  if (io && in_io_area(address)) {
    return io_read(static_cast<std::uint16_t>(0xD000 | (address & 0xFFF)));
  }
  return physical_read(address & 0xFFFFF);
}

void Machine::dma_write(std::uint32_t address, bool io, std::uint8_t value) {
  if (io && in_io_area(address)) {
    const auto port = static_cast<std::uint16_t>(0xD000 | (address & 0xFFF));
    if (port_write) {
      port_write(port, value);
    }
    io_write(port, value);
  } else {
    physical_write(address & 0xFFFFF, value);
  }
}

// ---- input and output: $D000 to $DFFF ----

std::uint8_t Machine::extra_port_pins() const {
  std::uint8_t pins = 0xFF;
  if (caps_lock) {
    pins &= static_cast<std::uint8_t>(~kCapsLockKey);
  }
  return static_cast<std::uint8_t>((extra_port_ & extra_direction_) | (pins & ~extra_direction_));
}

std::uint8_t Machine::uart_peek(int reg) const {
  switch (reg) {
  case 7: return extra_port_pins();
  case 8: return extra_direction_;
  case 9: return fast_serial_;
  default: return uart_.peek(reg);
  }
}

std::uint8_t Machine::io_peek(std::uint16_t address) const {
  const int page = address >> 8 & 0x0F;
  const int reg = address & 0xFF;
  if (page >= 0x8 && page <= ((vic.control_a() & kColourRam2K) != 0 ? 0xF : 0xB)) {
    return ram[kColourRam | (address & 0x7FF)];
  }
  const bool extended = vic.new_mode();
  switch (page) {
  case 0x0:
  case 0x1:
  case 0x2:
  case 0x3:
    if (!extended) {
      return vic.peek(reg & 0x3F);
    }
    if (page != 0) {
      return 0xFF;  // the palettes can't be read
    }
    if (reg >= 0x40 && reg < 0x48) {
      return ram[vic.translated_address(reg & 7)];
    }
    if (reg < 0x80) {
      return vic.peek(reg);
    }
    return reg < 0xA0 ? fdc.peek(reg & 0x1F) : 0xFF;
  case 0x4: return (reg & 0x40) != 0 ? sid_left_.peek(reg & 0x1F) : sid_right_.peek(reg & 0x1F);
  case 0x5: return extended ? 0xFF : sid_right_.peek(reg & 0x1F);
  case 0x6: return extended ? uart_peek(reg & 0x0F) : sid_right_.peek(reg & 0x1F);
  case 0x7: return extended ? dma_.peek(reg & 3) : sid_right_.peek(reg & 0x1F);
  case 0xC: return cia1_.peek(reg & 0x0F);
  case 0xD: return cia2_.peek(reg & 0x0F);
  case 0xE: return cart ? cart->peek_io1(address, 0xFF) : 0xFF;
  case 0xF: return cart ? cart->peek_io2(address, 0xFF) : 0xFF;
  default: return 0xFF;
  }
}

std::uint8_t Machine::io_read(std::uint16_t address) {
  const int page = address >> 8 & 0x0F;
  const int reg = address & 0xFF;
  const bool extended = vic.new_mode();
  if (page >= 0x8 && page <= ((vic.control_a() & kColourRam2K) != 0 ? 0xF : 0xB)) {
    return ram[kColourRam | (address & 0x7FF)];
  }
  switch (page) {
  case 0x0:
  case 0x1:
  case 0x2:
  case 0x3:
    if (!extended) {
      return vic.read(reg & 0x3F);
    }
    if (page == 0 && (reg < 0x40 || (reg >= 0x48 && reg < 0x80))) {
      return vic.read(reg);
    }
    if (page == 0 && reg >= 0x80 && reg < 0xA0) {
      return fdc.read(reg & 0x1F);
    }
    return io_peek(address);
  case 0x4:
    clock_sids();
    return (reg & 0x40) != 0 ? sid_left_.read(reg & 0x1F) : sid_right_.read(reg & 0x1F);
  case 0x5:
  case 0x6:
  case 0x7:
    if (!extended) {
      clock_sids();
      return sid_right_.read(reg & 0x1F);
    }
    if (page == 0x6 && (reg & 0x0F) < 7) {
      return uart_.read(reg & 0x0F);
    }
    if (page == 0x7) {
      return dma_.read(reg & 3);
    }
    return io_peek(address);
  case 0xC:
    input_read = input_read || (reg & 0x0F) < 2;
    return cia1_.read(reg & 0x0F);
  case 0xD: return cia2_.read(reg & 0x0F);
  case 0xE: return cart ? cart->read_io1(address, 0xFF) : 0xFF;
  case 0xF: return cart ? cart->read_io2(address, 0xFF) : 0xFF;
  default: return 0xFF;
  }
}

void Machine::write_vic(int reg, std::uint8_t value) {
  constexpr int kKeyRegister = 0x2F, kControlA = 0x30;
  vic.write(reg, value);
  if (reg == kKeyRegister || reg == kControlA) {
    rebuild_map();
  }
}

void Machine::io_write(std::uint16_t address, std::uint8_t value) {
  const int page = address >> 8 & 0x0F;
  const int reg = address & 0xFF;
  const bool extended = vic.new_mode();
  if (page >= 0x8 && page <= ((vic.control_a() & kColourRam2K) != 0 ? 0xF : 0xB)) {
    ram[kColourRam | (address & 0x7FF)] = value;
    return;
  }
  switch (page) {
  case 0x0:
    if (extended && reg >= 0x80) {
      if (reg < 0xA0) {
        fdc.write(reg & 0x1F, value);
      } else if (!expansion.empty()) {
        expansion_control_ = value & 0x0F;
        update_vic_bus();
      }
      return;
    }
    if (extended && reg >= 0x40 && reg < 0x48) {
      ram[vic.translated_address(reg & 7)] = value;
      return;
    }
    write_vic(extended ? reg : reg & 0x3F, value);
    return;
  case 0x1:
  case 0x2:
  case 0x3:
    if (extended) {
      vic.write_palette(page - 1, reg, value);
    } else {
      write_vic(reg & 0x3F, value);
    }
    return;
  case 0x4:
    clock_sids();
    ((reg & 0x40) != 0 ? sid_left_ : sid_right_).write(reg & 0x1F, value);
    return;
  case 0x5:
  case 0x6:
  case 0x7:
    if (!extended) {
      clock_sids();
      sid_right_.write(reg & 0x1F, value);
    } else if (page == 0x7) {
      dma_.write(reg & 3, value);
    } else if (page == 0x6) {
      switch (reg & 0x0F) {
      case 7:
        extra_port_ = value;
        inputs_changed();
        break;
      case 8:
        extra_direction_ = value;
        inputs_changed();
        break;
      case 9: fast_serial_ = value & 0xC0; break;
      default: uart_.write(reg & 0x0F, value); break;
      }
    }
    return;
  case 0xC:
    cia1_.write(reg & 0x0F, value);
    if ((reg & 0x0F) < 4) {
      inputs_changed();
    }
    return;
  case 0xD:
    cia2_.write(reg & 0x0F, value);
    if ((reg & 0x0F) == 0 || (reg & 0x0F) == 2) {
      vic.set_bank(~cia2_.port_a_driven() & 3);
    }
    return;
  case 0xE:
    if (cart) {
      cart->write_io1(address, value);
    }
    return;
  case 0xF:
    if (cart) {
      cart->write_io2(address, value);
    }
    return;
  default: return;
  }
}

void Machine::inputs_changed() {
  auto a = static_cast<std::uint8_t>(~joysticks[1]);
  auto b = static_cast<std::uint8_t>(~joysticks[0]);
  const std::uint8_t driven_a = cia1_.port_a_driven();
  const std::uint8_t driven_b = cia1_.port_b_driven();
  for (unsigned column = 0; column < 8; ++column) {
    if ((driven_a & (1 << column)) == 0) {
      b &= static_cast<std::uint8_t>(~keyboard[column]);
    }
    if ((keyboard[column] & ~driven_b) != 0) {
      a &= static_cast<std::uint8_t>(~(1 << column));
    }
  }
  if ((extra_port_pins() & kKeyColumn8) == 0) {
    b &= static_cast<std::uint8_t>(~keyboard[8]);
  }
  cia1_.set_port_a_input(a);
  cia1_.set_port_b_input(b);
  vic.set_light_pen((b & driven_b & 0x10) != 0);
}

void Machine::set_disk(std::shared_ptr<devices::FluxDisk> disk) {
  drive.disk = std::move(disk);
  fdc.disk_changed();
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("Board", 1, [&] {
    ar.sync_array("RAM", std::span(ram));
    if (!expansion.empty()) {
      ar.sync_array("Expansion RAM", std::span(expansion));
    }
    ar.sync_array("Keyboard", std::span(keyboard));
    ar.sync_array("Joysticks", std::span(joysticks));
    ar.sync("Caps Lock", caps_lock);
    ar.sync("Restore", restore);
    ar.sync("Port", port_);
    ar.sync("Port direction", port_direction_);
    ar.sync("Expansion control", expansion_control_);
    ar.sync("Extra port", extra_port_);
    ar.sync("Extra port direction", extra_direction_);
    ar.sync("Fast serial", fast_serial_);
    ar.sync("IEC port", iec_port_);
    ar.sync("Clocks", clocks_);
    ar.sync("Mains", mains_);
    ar.sync("Drive clocks", drive_clocks_);
    ar.sync("SID cycles", sid_cycles_);
    ar.sync("Cycles", cycles);
    ar.sync("CPU cycles", cpu_cycles);
    ar.sync("NMI line", nmi_line_);
    vic.sync_state(ar);
    cia1_.sync_state(ar);
    cia2_.sync_state(ar);
    uart_.sync_state(ar);
    dma_.sync_state(ar);
    sid_right_.sync_state(ar);
    sid_left_.sync_state(ar);
    drive.sync_state(ar);
    fdc.sync_state(ar);
    if (drive1541) {
      drive1541->sync_state(ar);
    }
    if (drive1581) {
      drive1581->sync_state(ar);
    }
    if (cart) {
      cart->sync_state(ar);
    }
    cpu.sync_state(ar);
  });
  if (ar.is_reading()) {
    rebuild_map();
  }
}

} // namespace vitrine::cores::c65
