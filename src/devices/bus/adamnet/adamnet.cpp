// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/coleco/adam.cpp, adam.h and src/devices/bus/adamnet/{adamnet,kb,ddp,fdc,printer}.cpp
// (the ADAMnet bus, the master 6801's DMA into the Z80's RAM, the keyboard matrix, the Digital Data Pack, the
// floppy controller and the printer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/bus/adamnet/adamnet.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

namespace {
// The mode pins' values the device firmware reads on port 2 (MAME's M6801_MODE_n).
constexpr std::uint8_t kMode2 = 2;
constexpr std::uint8_t kMode6 = 6;
constexpr std::uint8_t kMode7 = 7;
constexpr std::uint8_t kPort2Rxd = 0x08;
constexpr std::uint8_t kPort2Txd = 0x10;
// DDP image ticks per 1 MHz cycle: 20 ips is 32 ticks (a 2240-tick cell every 70 us), 80 ips 128.
constexpr std::int64_t kDdpRate20 = 32;
constexpr std::int64_t kDdpRate80 = 128;
} // namespace

// ---- 6801 links ----

std::uint8_t MasterLink::read(std::uint16_t address) {
  if (address >= 0xF800) {
    const auto& rom = net->master_rom();
    return rom.empty() ? std::uint8_t{0xFF} : rom[(address & 0x7FF) % rom.size()];
  }
  return 0;
}
void MasterLink::write(std::uint16_t, std::uint8_t) {}
std::uint8_t MasterLink::port_in(int port) { return net->master_port_in(port); }
void MasterLink::port_out(int port, std::uint8_t value, std::uint8_t) { net->master_port_out(port, value); }
void MasterLink::os3(bool level) { net->master_os3(level); }
void MasterLink::serial_tx_event(bool high, std::int64_t time) { net->serial_tx_event(0, high, time); }
std::uint8_t MasterLink::serial_rx_at(std::int64_t time) const { return net->serial_rx_at(time); }

std::uint8_t KeyboardLink::read(std::uint16_t address) {
  if (address >= 0xF800) {
    const auto& rom = net->keyboard_rom();
    return rom.empty() ? std::uint8_t{0xFF} : rom[(address & 0x7FF) % rom.size()];
  }
  return 0;
}
std::uint8_t KeyboardLink::port_in(int port) { return net->keyboard_port_in(port); }
void KeyboardLink::port_out(int port, std::uint8_t value, std::uint8_t) { net->keyboard_port_out(port, value); }
void KeyboardLink::serial_tx_event(bool high, std::int64_t time) { net->serial_tx_event(1, high, time); }
std::uint8_t KeyboardLink::serial_rx_at(std::int64_t time) const { return net->serial_rx_at(time); }

std::uint8_t DdpLink::read(std::uint16_t address) {
  if (address >= 0x0400 && address <= 0x07FF) {
    return net->ddp_mem_read(address);
  }
  if (address >= 0xF800) {
    const auto& rom = net->ddp_rom();
    return rom.empty() ? std::uint8_t{0xFF} : rom[(address & 0x7FF) % rom.size()];
  }
  return 0;
}
void DdpLink::write(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x0400 && address <= 0x07FF) {
    net->ddp_mem_write(address, value);
  }
}
std::uint8_t DdpLink::port_in(int port) { return net->ddp_port_in(port); }
void DdpLink::port_out(int port, std::uint8_t value, std::uint8_t) { net->ddp_port_out(port, value); }
void DdpLink::serial_tx_event(bool high, std::int64_t time) { net->serial_tx_event(2, high, time); }
std::uint8_t DdpLink::serial_rx_at(std::int64_t time) const { return net->serial_rx_at(time); }

std::uint8_t FdcLink::read(std::uint16_t address) { return net ? net->fdc(unit).read(address) : 0; }
void FdcLink::write(std::uint16_t address, std::uint8_t value) {
  if (net) {
    net->fdc(unit).write(address, value);
  }
}
std::uint8_t FdcLink::port_in(int port) { return net ? net->fdc(unit).port_in(port) : 0; }
void FdcLink::port_out(int port, std::uint8_t value, std::uint8_t) {
  if (net) {
    net->fdc(unit).port_out(port, value);
  }
}
void FdcLink::serial_tx_event(bool high, std::int64_t time) {
  net->serial_tx_event(3 + unit, high, net->fdc(unit).net_time(time));
}
std::uint8_t FdcLink::serial_rx_at(std::int64_t time) const { return net->serial_rx_at(net->fdc(unit).net_time(time)); }
int FdcLink::external_serial_divisor() const { return net->fdc(unit).speed == 2 ? 32 : 0; }

std::uint8_t PrinterLink::read(std::uint16_t address) {
  if (address >= 0xF800) {
    const auto& rom = net->printer_rom();
    return rom.empty() ? std::uint8_t{0xFF} : rom[(address & 0x7FF) % rom.size()];
  }
  return 0;
}
std::uint8_t PrinterLink::port_in(int port) { return net->printer_port_in(port); }
void PrinterLink::port_out(int port, std::uint8_t value, std::uint8_t) { net->printer_port_out(port, value); }
void PrinterLink::serial_tx_event(bool high, std::int64_t time) { net->serial_tx_event(5, high, time); }
std::uint8_t PrinterLink::serial_rx_at(std::int64_t time) const { return net->serial_rx_at(time); }

// ---- the floppy controller's 6801/6803 ----

void AdamFdc::Host::on_fdc_interrupt(bool on) { unit->cpu.set_nmi(on); }

AdamFdc::AdamFdc(AdamNet* net, int index) : link{net, index}, cpu(link), unit(index) {
  host.unit = this;
  fdc.host = &host;
  fdc.drives = {&drive, nullptr, nullptr, nullptr};
  fdc.configure_timing(1'000'000); // the WD2793's clock is the 4 MHz crystal / 4
  drive.motor_on = false;
  fdc.reset();
}

std::uint8_t AdamFdc::read(std::uint16_t address) {
  if (address >= 0x8000) {
    // The 4K ROM is mirrored through 0x8000-0xFFFF (MAME's mirror(0x7000)).
    const auto& rom = link.net->fdc_rom();
    return rom.empty() ? std::uint8_t{0xFF} : rom[address & 0xFFF];
  }
  if (address >= 0x1400 && address <= 0x17FF) {
    return ram[address & 0x3FF]; // the buffer RAM's read side
  }
  const auto block = static_cast<std::uint16_t>(address & 0xFC00);
  if (block == 0x0800) {
    return fdc.read_status();
  }
  if (block == 0x2800) {
    return fdc.read_track();
  }
  if (block == 0x4800) {
    return fdc.read_sector();
  }
  if (block == 0x6800) {
    return fdc.read_data(); // the data register, 0x6800-0x6BFF
  }
  if (address >= 0x6C00 && address <= 0x6FFF) {
    const std::uint8_t data = fdc.read_data();
    ram[address & 0x3FF] = data; // a read copies the byte into the buffer
    return data;
  }
  if (address >= 0x7C00 && address <= 0x7FFF) {
    const std::uint8_t data = ram[address & 0x3FF];
    fdc.write_data(data); // a read copies the buffer byte to the chip
    return data;
  }
  return 0;
}

void AdamFdc::write(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x8000) {
    return;
  }
  if (address >= 0x0400 && address <= 0x07FF) {
    ram[address & 0x3FF] = value; // the buffer RAM's write side
    return;
  }
  switch (static_cast<std::uint16_t>(address & 0xFC00)) {
  case 0x1800:
    fdc.write_command(value);
    break;
  case 0x3800:
    fdc.write_track(value);
    break;
  case 0x5800:
    fdc.write_sector(value);
    break;
  case 0x7800:
    fdc.write_data(value);
    break;
  default:
    break;
  }
}

std::uint8_t AdamFdc::port_in(int port) {
  switch (port) {
  case 0: { // P1: disk in place, FDC DRQ, SW3
    std::uint8_t data = 0;
    data |= drive.disk ? 0x00 : 0x01; // disk in place (active low)
    if (a720dipi) {
      data ^= 0x01; // the A720DIPI drives this line inverted (MAME)
    }
    data |= fdc.data_request() ? 0x04 : 0x00;
    data |= static_cast<std::uint8_t>(unit << 7); // SW3: 0 = DS1, 1 = DS2
    return data;
  }
  case 1: { // P2: mode bits and the network's RXD on bit 3
    return static_cast<std::uint8_t>(kMode2 | (link.net->rxd() << 3));
  }
  default:
    return 0;
  }
}

void AdamFdc::port_out(int port, std::uint8_t value) {
  switch (port) {
  case 0: { // P1: density, side, drive select, motor
    p1 = value;
    const bool dden = (value & 0x08) != 0;
    // MAME's ss_w(!BIT(data, 4)): bit 4 set selects side 0.
    const int side = (value & 0x10) != 0 ? 0 : 1;
    const bool selected = (value & 0x20) != 0;
    const bool motor = (value & 0x40) != 0;
    fdc.set_system(0, side, dden);
    drive.motor_on = selected && motor;
    break;
  }
  case 1: // P2: NET TXD on bit 4
    link.net->set_fdc_txd(unit, (value & kPort2Txd) != 0 ? 1 : 0);
    break;
  default:
    break;
  }
}

void AdamFdc::clock(int cycles) {
  fdc.clock(cycles);
  half += cycles;
  executed += half / speed;
  half %= speed;
}

void AdamFdc::set_high_density() {
  speed = 2;
  fdc.configure_timing(2'000'000);
  fdc.set_rates(true, true);
}

void AdamFdc::sync_state(emu::StateArchive& ar) {
  ar.section("adamfdc", 2, [&] {
    ar.sync("unit", unit);
    ar.sync("executed", executed);
    if (ar.section_version() >= 2) {
      ar.sync("half", half);
    }
    ar.sync("p1", p1);
    ar.sync_array("ram", std::span(ram));
    fdc.sync_state(ar);
    drive.sync_state(ar);
  });
  // cpu's state is synced by AdamNet (it owns the 6801).
}

// ---- the network ----

AdamNet::AdamNet(std::span<std::uint8_t> main_ram)
    : main_ram_(main_ram), master_link_{this}, master_(master_link_), keyboard_link_{this}, keyboard_(keyboard_link_),
      ddp_link_{this}, ddp_(ddp_link_), fdc1_(this, 0), fdc2_(this, 1), printer_link_{this}, printer_(printer_link_) {
  key_rows_.fill(0xFF);
  for (auto& link : {&fdc1_.link, &fdc2_.link}) {
    link->net = this;
  }
}

void AdamNet::set_roms(std::vector<std::uint8_t> master, std::vector<std::uint8_t> keyboard,
                       std::vector<std::uint8_t> ddp, std::vector<std::uint8_t> fdc,
                       std::vector<std::uint8_t> printer) {
  master_rom_ = std::move(master);
  keyboard_rom_ = std::move(keyboard);
  ddp_rom_ = std::move(ddp);
  fdc_rom_ = std::move(fdc);
  printer_rom_ = std::move(printer);
}

void AdamNet::power_on() {
  control_ = 0;
  bus_reset_ = false;
  master_txd_ = keyboard_txd_ = ddp_txd_ = printer_txd_ = 1;
  fdc_txd_[0] = fdc_txd_[1] = 1;
  ba_ = 0;
  dma_ = 1;
  bwr_ = 1;
  data_in_ = 0;
  data_out_ = 0;
  key_rows_.fill(0xFF);
  key_y_ = 0x1FF;
  for (int n = 0; n < 2; ++n) {
    ddp_pos_[n] = 0;
    ddp_motor_[n] = false;
    ddp_dir_[n] = 1;
    ddp_channel_[n] = 0;
  }
  ddp_speed80_ = false;
  ddp_brake_ = false;
  ddp_wr_ = 0;
  for (auto& ring : tx_rings_) {
    ring = TxRing{};
  }
  current_time_ = 0;
  ddp_ram_.fill(0);
  printer_p1_ = 0xFF;
  printer_sensors_ = 0;
  master_.power_on();
  keyboard_.power_on();
  ddp_.power_on();
  fdc1_.cpu.power_on();
  fdc2_.cpu.power_on();
  fdc1_.executed = fdc2_.executed = 0;
  fdc1_.half = fdc2_.half = 0;
  fdc1_.p1 = 0;
  fdc2_.p1 = 0;
  fdc1_.ram.fill(0);
  fdc2_.ram.fill(0);
  fdc1_.drive.motor_on = false;
  fdc2_.drive.motor_on = false;
  fdc1_.fdc.reset();
  fdc2_.fdc.reset();
  printer_.power_on();
  master_executed_ = keyboard_executed_ = ddp_executed_ = printer_executed_ = 0;
}

void AdamNet::pulse_reset() {
  // adam.cpp's adamnet_device::reset_w: the card devices' 6801s are reset; the master 6801 is not on the loop.
  bus_reset_ = true;
  keyboard_.reset();
  ddp_.reset();
  fdc1_.cpu.reset();
  fdc2_.cpu.reset();
  printer_.reset();
  // A 6801 that is reset lets go of the line, whatever it was sending.
  tx_rings_[1].push(keyboard_executed_, true);
  tx_rings_[2].push(ddp_executed_, true);
  tx_rings_[3].push(fdc1_.executed, true);
  tx_rings_[4].push(fdc2_.executed, true);
  tx_rings_[5].push(printer_executed_, true);
  bus_reset_ = false;
}

void AdamNet::reset_master() {
  master_.reset();
  tx_rings_[0].push(master_executed_, true);
}

void AdamNet::run_to(std::int64_t target_cycles) {
  const auto min_all = [&]() {
    std::int64_t m = master_executed_;
    m = std::min(m, keyboard_executed_);
    m = std::min(m, ddp_executed_);
    m = std::min(m, fdc1_.executed);
    m = std::min(m, fdc2_.executed);
    m = std::min(m, printer_executed_);
    return m;
  };
  const auto flush = [&](std::int64_t up_to) {
    master_.flush_serial_rx(up_to);
    keyboard_.flush_serial_rx(up_to);
    ddp_.flush_serial_rx(up_to);
    fdc1_.cpu.flush_serial_rx(fdc1_.cpu_time(up_to));
    fdc2_.cpu.flush_serial_rx(fdc2_.cpu_time(up_to));
    printer_.flush_serial_rx(up_to);
  };
  flush(min_all());
  for (;;) {
    int unit = -1;
    std::int64_t t = target_cycles;
    if (master_executed_ < t) {
      t = master_executed_;
      unit = 0;
    }
    if (keyboard_executed_ < t) {
      t = keyboard_executed_;
      unit = 1;
    }
    if (ddp_executed_ < t) {
      t = ddp_executed_;
      unit = 2;
    }
    if (fdc1_.executed < t) {
      t = fdc1_.executed;
      unit = 3;
    }
    if (fdc2_.executed < t) {
      t = fdc2_.executed;
      unit = 4;
    }
    if (printer_executed_ < t) {
      t = printer_executed_;
      unit = 5;
    }
    if (unit < 0) {
      break;
    }
    current_time_ = t;
    switch (unit) {
    case 0:
      master_executed_ += master_.step();
      break;
    case 1:
      keyboard_executed_ += keyboard_.step();
      break;
    case 2: {
      const int cycles = ddp_.step();
      ddp_executed_ += cycles;
      advance_ddp(cycles);
      break;
    }
    case 3:
    case 4: {
      AdamFdc& f = unit == 3 ? fdc1_ : fdc2_;
      f.clock(f.cpu.step());
      break;
    }
    default:
      printer_executed_ += printer_.step();
      break;
    }
    flush(min_all());
  }
  std::int64_t keep = min_all();
  keep = std::min(keep, master_.pending_serial_time());
  keep = std::min(keep, keyboard_.pending_serial_time());
  keep = std::min(keep, ddp_.pending_serial_time());
  keep = std::min(keep, fdc1_.net_time(fdc1_.cpu.pending_serial_time()));
  keep = std::min(keep, fdc2_.net_time(fdc2_.cpu.pending_serial_time()));
  keep = std::min(keep, printer_.pending_serial_time());
  for (auto& ring : tx_rings_) {
    ring.prune(keep);
  }
}

void AdamNet::TxRing::push(std::int64_t time, bool level) {
  if (count == kTxSlots) {
    head = (head + 1) % kTxSlots;
    --count;
  }
  const int idx = (head + count) % kTxSlots;
  times[static_cast<std::size_t>(idx)] = time;
  high[static_cast<std::size_t>(idx)] = level ? 1 : 0;
  ++count;
}

void AdamNet::TxRing::prune(std::int64_t min_time) {
  while (count > 1 && times[static_cast<std::size_t>((head + 1) % kTxSlots)] <= min_time) {
    head = (head + 1) % kTxSlots;
    --count;
  }
}

bool AdamNet::TxRing::level_at(std::int64_t time) const {
  bool level = true;
  for (int i = 0; i < count; ++i) {
    const int idx = (head + i) % kTxSlots;
    if (times[static_cast<std::size_t>(idx)] > time) {
      break;
    }
    level = high[static_cast<std::size_t>(idx)] != 0;
  }
  return level;
}

void AdamNet::serial_tx_event(int device, bool high, std::int64_t time) {
  if (device >= 0 && device < 6) {
    tx_rings_[static_cast<std::size_t>(device)].push(time, high);
  }
}

std::uint8_t AdamNet::serial_rx_at(std::int64_t time) const {
  for (const auto& ring : tx_rings_) {
    if (!ring.level_at(time)) {
      return 0;
    }
  }
  return 1;
}

void AdamNet::control_write(std::uint8_t value) {
  if ((control_ & 0x01) != 0 && (value & 0x01) == 0) {
    pulse_reset();
  }
  control_ = value;
}

int AdamNet::rxd() const { return serial_rx_at(current_time_) != 0 ? 1 : 0; }

// ---- the master 6801's DMA bridge to the Z80's RAM (adam.cpp) ----

std::uint8_t AdamNet::master_port_in(int port) {
  switch (port) {
  case 1:
    return static_cast<std::uint8_t>(kMode7 | (rxd() << 3));
  case 2:
    return data_out_;
  default:
    return 0;
  }
}

void AdamNet::master_port_out(int port, std::uint8_t value) {
  switch (port) {
  case 0: // P1: BA15-BA8
    ba_ = static_cast<std::uint16_t>((value << 8) | (ba_ & 0xFF));
    break;
  case 1: // P2: _DMA, _BWR, NET TXD
    dma_ = value & 0x01;
    bwr_ = (value >> 2) & 0x01;
    master_txd_ = (value & kPort2Txd) != 0 ? 1 : 0;
    break;
  case 2: // P3: BD7-BD0 (multiplexed data)
    data_in_ = value;
    break;
  case 3: // P4: BA7-BA0
    ba_ = static_cast<std::uint16_t>((ba_ & 0xFF00) | value);
    break;
  default:
    break;
  }
}

void AdamNet::master_os3(bool level) {
  if (dma_ != 0) {
    return;
  }
  if (bwr_ == 0) {
    if (!level) {
      main_ram_[ba_] = data_in_; // the master writes the Z80's RAM: as the strobe ends, when a byte it goes with is out
    }
  } else if (level) {
    data_out_ = main_ram_[ba_]; // a read latches the byte on port 3 through IS3
    master_.set_is3(true);
    master_.set_is3(false);
  }
}

// ---- the keyboard 6801 ----

std::uint8_t AdamNet::keyboard_port_in(int port) {
  switch (port) {
  case 0: { // P1: the selected rows' keys, active low
    input_read_ = true;
    std::uint8_t data = 0xFF;
    for (int i = 0; i < 13; ++i) {
      if (((key_y_ >> i) & 1) == 0) {
        data = static_cast<std::uint8_t>(data & key_rows_[static_cast<std::size_t>(i)]);
      }
    }
    return data;
  }
  case 1: // P2: mode bits and NET RXD
    return static_cast<std::uint8_t>(kMode7 | (rxd() << 3));
  case 2:
    return 0xFF;
  default:
    return 0xFF;
  }
}

void AdamNet::keyboard_port_out(int port, std::uint8_t value) {
  switch (port) {
  case 1:
    keyboard_txd_ = (value & kPort2Txd) != 0 ? 1 : 0;
    break;
  case 2: // P3: Y0-Y7
    key_y_ = static_cast<std::uint16_t>((key_y_ & 0x1F00) | value);
    break;
  case 3: // P4: Y8-Y12
    key_y_ = static_cast<std::uint16_t>(((value & 0x1F) << 8) | (key_y_ & 0x00FF));
    break;
  default:
    break;
  }
}

// ---- the Digital Data Pack's 6801 and its two drives ----

std::uint8_t AdamNet::ddp_mem_read(std::uint16_t address) const { return ddp_ram_[address & 0x3FF]; }

void AdamNet::ddp_mem_write(std::uint16_t address, std::uint8_t value) { ddp_ram_[address & 0x3FF] = value; }

std::uint8_t AdamNet::ddp_port_in(int port) {
  switch (port) {
  case 1: { // P2: mode bits (mode 6 while the bus is in reset, else drive 1 present) and NET RXD
    std::uint8_t data = 0;
    if (bus_reset_) {
      data |= kMode6;
    } else if (ddp_images_[1]) {
      data |= 0x02; // cassette in place 1
    }
    data |= static_cast<std::uint8_t>(rxd() << 3);
    return data;
  }
  case 3: {                   // P4: motion sense, cassette in place, read data
    std::uint8_t data = 0x40; // read data 0 is always 1
    for (int n = 0; n < 2; ++n) {
      const auto& image = ddp_images_[static_cast<std::size_t>(n)];
      if (!image) {
        continue;
      }
      // The tape moves while its motor runs and the brake is off (the DDP's motion sense, P4 bits 3/4).
      if (ddp_motor_[static_cast<std::size_t>(n)] && !ddp_brake_) {
        data |= static_cast<std::uint8_t>(1 << (n + 3));
      }
      if (n == 0) {
        data |= 1 << 5; // cassette in place (drive 0)
      }
      if (image->read_bit(ddp_channel_[static_cast<std::size_t>(n)], ddp_pos_[static_cast<std::size_t>(n)])) {
        data |= 1 << 7;
      }
    }
    return data;
  }
  default:
    return 0;
  }
}

void AdamNet::ddp_port_out(int port, std::uint8_t value) {
  switch (port) {
  case 0: { // P1: speed, stops, direction, brake, write enables
    ddp_speed80_ = (value & 0x01) != 0;
    ddp_brake_ = (value & 0x20) != 0;
    for (int n = 0; n < 2; ++n) {
      if (!ddp_images_[static_cast<std::size_t>(n)]) {
        continue;
      }
      ddp_motor_[static_cast<std::size_t>(n)] = ((value >> (n + 1)) & 1) == 0; // STOPn active high
      if ((value & 0x08) == 0) {
        ddp_dir_[static_cast<std::size_t>(n)] = 1; // _GO FWD
      }
      if ((value & 0x10) == 0) {
        ddp_dir_[static_cast<std::size_t>(n)] = -1; // _GO REV
      }
    }
    ddp_wr_ = static_cast<std::uint8_t>((value >> 6) & 0x03);
    break;
  }
  case 1: { // P2: write data, track select, NET TXD
    for (int n = 0; n < 2; ++n) {
      if (!ddp_images_[static_cast<std::size_t>(n)]) {
        continue;
      }
      ddp_channel_[static_cast<std::size_t>(n)] = ((value >> 2) & 1) != 0 ? 0 : 1; // TRACK A/B
      // Recording the written bit (p2 bit 0 while the drive's _WRn is low) is not emulated yet.
    }
    ddp_txd_ = (value & kPort2Txd) != 0 ? 1 : 0;
    break;
  }
  default:
    break;
  }
}

void AdamNet::advance_ddp(int cycles) {
  const std::int64_t rate = (ddp_speed80_ ? kDdpRate80 : kDdpRate20) * cycles;
  for (int n = 0; n < 2; ++n) {
    const auto i = static_cast<std::size_t>(n);
    if (!ddp_images_[i] || !ddp_motor_[i] || ddp_brake_) {
      continue;
    }
    ddp_pos_[i] += ddp_dir_[i] > 0 ? rate : -rate;
    if (ddp_pos_[i] < 0) {
      ddp_pos_[i] = 0;
    }
  }
}

void AdamNet::set_ddp_image(int drive, std::shared_ptr<const DdpImage> image) {
  const auto i = static_cast<std::size_t>(drive & 1);
  ddp_images_[i] = std::move(image);
  if (!ddp_images_[i]) {
    ddp_motor_[i] = false;
  }
}

// ---- the printer's 6801 ----

std::uint8_t AdamNet::printer_port_in(int port) {
  switch (port) {
  case 1: // P2: mode bits and NET RXD
    return static_cast<std::uint8_t>(kMode7 | (rxd() << 3));
  case 2:
    return 0xFF;
  case 3: // P4: margin, platen, wheel home, self-test
    return static_cast<std::uint8_t>(0x80 | printer_sensors_);
  default:
    return 0;
  }
}

void AdamNet::printer_port_out(int port, std::uint8_t value) {
  switch (port) {
  case 0: { // P1: carriage and daisy wheel motor phases; a step toggles its home sensor
    if (((value ^ printer_p1_) & 0x0F) != 0) {
      printer_sensors_ ^= 0x10;
    }
    if (((value ^ printer_p1_) & 0xF0) != 0) {
      printer_sensors_ ^= 0x40;
    }
    printer_p1_ = value;
    break;
  }
  case 1:
    printer_txd_ = (value & kPort2Txd) != 0 ? 1 : 0;
    break;
  default:
    break;
  }
}

// ---- media ----

void AdamNet::set_disk(int drive, std::shared_ptr<FluxDisk> disk) { fdc(drive).drive.disk = std::move(disk); }

// ---- savestates ----

void AdamNet::sync_state(emu::StateArchive& ar) {
  ar.section("adamnet", 1, [&] {
    ar.sync("control", control_);
    ar.sync("master_txd", master_txd_);
    ar.sync("keyboard_txd", keyboard_txd_);
    ar.sync("ddp_txd", ddp_txd_);
    ar.sync_array("fdc_txd", std::span(fdc_txd_));
    ar.sync("printer_txd", printer_txd_);
    ar.sync("ba", ba_);
    ar.sync("dma", dma_);
    ar.sync("bwr", bwr_);
    ar.sync("data_in", data_in_);
    ar.sync("data_out", data_out_);
    ar.sync_array("key_rows", std::span(key_rows_));
    ar.sync("key_y", key_y_);
    ar.sync_array("ddp_pos", std::span(ddp_pos_));
    ar.sync_array("ddp_motor", std::span(ddp_motor_));
    ar.sync_array("ddp_dir", std::span(ddp_dir_));
    ar.sync_array("ddp_channel", std::span(ddp_channel_));
    ar.sync("ddp_speed80", ddp_speed80_);
    ar.sync("ddp_brake", ddp_brake_);
    ar.sync("ddp_wr", ddp_wr_);
    ar.sync_array("ddp_ram", std::span(ddp_ram_));
    ar.sync("printer_p1", printer_p1_);
    ar.sync("printer_sensors", printer_sensors_);
    ar.section("master", 1, [&] {
      ar.sync("executed", master_executed_);
      master_.sync_state(ar);
    });
    ar.section("keyboard", 1, [&] {
      ar.sync("executed", keyboard_executed_);
      keyboard_.sync_state(ar);
    });
    ar.section("ddp", 1, [&] {
      ar.sync("executed", ddp_executed_);
      ddp_.sync_state(ar);
    });
    ar.section("fdc1", 1, [&] {
      fdc1_.sync_state(ar);
      fdc1_.cpu.sync_state(ar);
    });
    ar.section("fdc2", 1, [&] {
      fdc2_.sync_state(ar);
      fdc2_.cpu.sync_state(ar);
    });
    ar.section("printer", 1, [&] {
      ar.sync("executed", printer_executed_);
      printer_.sync_state(ar);
    });
    ar.sync("current_time", current_time_);
    for (int i = 0; i < 6; ++i) {
      const std::string name = "tx" + std::to_string(i);
      ar.section(name, 1, [&] {
        auto& ring = tx_rings_[static_cast<std::size_t>(i)];
        ar.sync("head", ring.head);
        ar.sync("count", ring.count);
        ar.sync_array("times", std::span(ring.times));
        ar.sync_array("high", std::span(ring.high));
      });
    }
  });
}

} // namespace vitrine::devices
