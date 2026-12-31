// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/coleco/adam.cpp, adam.h and src/devices/bus/adamnet/{adamnet,kb,ddp,fdc,printer}.cpp
// (the ADAMnet bus, the master 6801's DMA into the Z80's RAM, the keyboard matrix, the Digital Data Pack, the
// floppy controller and the printer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/bus/adamnet/ddp_image.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/storage/floppy/controllers/fdc_host.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

class AdamNet;

// The ADAMnet's devices are Motorola 6801 microcontrollers at 1 MHz instruction rate (a 4 MHz crystal / 4),
// each running its own 2K or 4K ROM and talking over the open-collector serial line on port 2 bit 4 (TXD)
// and bit 3 (RXD). The link types below connect each 6801's ports to the board as MAME's adamnet/*.cpp does.

struct MasterLink {
  AdamNet* net = nullptr;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t) {}
  [[nodiscard]] std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t ddr);
  void io_write(std::uint16_t, std::uint8_t) {}
  void os3(bool level);
  void serial_tx_event(bool high, std::int64_t time);
  [[nodiscard]] std::uint8_t serial_rx_at(std::int64_t time) const;
};

struct KeyboardLink {
  AdamNet* net = nullptr;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t, std::uint8_t) {}
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t) {}
  [[nodiscard]] std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t ddr);
  void io_write(std::uint16_t, std::uint8_t) {}
  void serial_tx_event(bool high, std::int64_t time);
  [[nodiscard]] std::uint8_t serial_rx_at(std::int64_t time) const;
};

struct DdpLink {
  AdamNet* net = nullptr;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t) {}
  [[nodiscard]] std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t ddr);
  void io_write(std::uint16_t, std::uint8_t) {}
  void serial_tx_event(bool high, std::int64_t time);
  [[nodiscard]] std::uint8_t serial_rx_at(std::int64_t time) const;
};

struct FdcLink {
  AdamNet* net = nullptr;
  int unit = 0;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t) {}
  [[nodiscard]] std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t ddr);
  void io_write(std::uint16_t, std::uint8_t) {}
  void serial_tx_event(bool high, std::int64_t time);
  [[nodiscard]] std::uint8_t serial_rx_at(std::int64_t time) const;
  [[nodiscard]] int external_serial_divisor() const;
};

struct PrinterLink {
  AdamNet* net = nullptr;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t, std::uint8_t) {}
  void instruction_start(std::uint16_t) {}
  void interrupt_taken(std::uint16_t) {}
  [[nodiscard]] std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t ddr);
  void io_write(std::uint16_t, std::uint8_t) {}
  void serial_tx_event(bool high, std::int64_t time);
  [[nodiscard]] std::uint8_t serial_rx_at(std::int64_t time) const;
};

// One of the two disk drives: a 6801/6803 with the 4K controller ROM, a WD2793 and a 5.25" drive.
struct AdamFdc {
  struct Host final : FdcHost {
    AdamFdc* unit = nullptr;
    void on_fdc_interrupt(bool on) override;
  };

  AdamFdc(AdamNet* net, int index);
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value);
  void clock(int cycles);
  // The board for 1.44 MB disks: its 6803 and its WD2793 at twice the speed, for bits at twice the rate, and a 500 kHz
  // clock for the 6803's serial port, so that the network's rate stays the same.
  void set_high_density();
  // The 6803's own time to the network's 1 MHz cycles, and back to the last moment that is still within them.
  [[nodiscard]] std::int64_t net_time(std::int64_t cpu_time) const { return cpu_time / speed; }
  [[nodiscard]] std::int64_t cpu_time(std::int64_t net_time) const { return net_time * speed + (speed - 1); }
  void sync_state(emu::StateArchive& ar);

  FdcLink link;
  M6801<FdcLink> cpu;
  Host host;
  Wd1793 fdc;
  FloppyDrive drive{FloppyDriveProfile::kFloppy525};
  std::array<std::uint8_t, 0x400> ram{};
  int unit = 0;          // 0: drive 1 (SW3 = DS1), 1: drive 2 (SW3 = DS2)
  bool a720dipi = false; // the A720DIPI controller inverts the disk-in-place line
  int speed = 1;         // 2: the 1.44 MB board
  std::int64_t executed = 0; // in the network's cycles
  int half = 0;              // and what is left of the 6803's
  std::uint8_t p1 = 0;
};

// The ADAMnet: the master 6801 (with the Z80's 64K RAM it DMAs into through port 3 and BA), the keyboard,
// the two-drive Digital Data Pack, the two floppy controllers and the printer.
class AdamNet {
public:
  explicit AdamNet(std::span<std::uint8_t> main_ram);

  void set_roms(std::vector<std::uint8_t> master, std::vector<std::uint8_t> keyboard, std::vector<std::uint8_t> ddp,
                std::vector<std::uint8_t> fdc, std::vector<std::uint8_t> printer);
  void power_on();
  // The Z80's low-to-high transition of port 20h bit 0 resets every device on the network.
  void pulse_reset();
  void run_to(std::int64_t target_cycles);

  // ---- the Z80's side ----
  [[nodiscard]] std::uint8_t control_read() const { return static_cast<std::uint8_t>(control_ & 0x0F); }
  // A write to port 20h-3Fh: bit 0 resets the network, bit 1 enables the EOS ROM bank.
  void control_write(std::uint8_t value);
  // The reset button sets the latch to zero without the network-reset pulse (adam.cpp's mioc_reset).
  void set_control(std::uint8_t value) { control_ = value; }
  void reset_master();
  // True once the keyboard's 6801 or a joystick read has been polled since the last clear (for lag).
  [[nodiscard]] bool input_read() const { return input_read_; }
  void clear_input_read() { input_read_ = false; }

  // ---- the media and inputs ----
  void set_key_matrix(const std::array<std::uint8_t, 13>& rows) { key_rows_ = rows; }
  void set_ddp_image(int drive, std::shared_ptr<const DdpImage> image);
  [[nodiscard]] const std::shared_ptr<const DdpImage>& ddp_image(int drive) const {
    return ddp_images_[static_cast<std::size_t>(drive & 1)];
  }
  void set_disk(int drive, std::shared_ptr<FluxDisk> disk);
  [[nodiscard]] AdamFdc& fdc(int drive) { return drive == 0 ? fdc1_ : fdc2_; }
  [[nodiscard]] const AdamFdc& fdc(int drive) const { return drive == 0 ? fdc1_ : fdc2_; }
  [[nodiscard]] bool bus_reset() const { return bus_reset_; }

  void sync_state(emu::StateArchive& ar);

  // The timestamped ADAMnet serial line: each device's transmitted level changes at its time; a receiver
  // samples the AND of all devices' levels at its sample's exact time.
  void serial_tx_event(int device, bool high, std::int64_t time);
  [[nodiscard]] std::uint8_t serial_rx_at(std::int64_t time) const;

  // port handlers called by the links
  [[nodiscard]] std::uint8_t master_port_in(int port);
  void master_port_out(int port, std::uint8_t value);
  void master_os3(bool level);
  [[nodiscard]] std::uint8_t keyboard_port_in(int port);
  void keyboard_port_out(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t ddp_port_in(int port);
  void ddp_port_out(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t ddp_mem_read(std::uint16_t address) const;
  void ddp_mem_write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t printer_port_in(int port);
  void printer_port_out(int port, std::uint8_t value);

  [[nodiscard]] std::int64_t executed(char unit) const;
  [[nodiscard]] int rxd() const;
  [[nodiscard]] const std::vector<std::uint8_t>& master_rom() const { return master_rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& keyboard_rom() const { return keyboard_rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& ddp_rom() const { return ddp_rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& printer_rom() const { return printer_rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& fdc_rom() const { return fdc_rom_; }
  void set_fdc_txd(int unit, int state) { fdc_txd_[static_cast<std::size_t>(unit & 1)] = state; }

private:
  void advance_ddp(int cycles);
  static constexpr int kTxSlots = 64;
  struct TxRing {
    std::array<std::int64_t, kTxSlots> times{};
    std::array<std::uint8_t, kTxSlots> high{};
    int head = 0;
    int count = 0;
    void push(std::int64_t time, bool level);
    void prune(std::int64_t min_time);
    [[nodiscard]] bool level_at(std::int64_t time) const;
  };

  std::span<std::uint8_t> main_ram_;
  std::vector<std::uint8_t> master_rom_, keyboard_rom_, ddp_rom_, printer_rom_, fdc_rom_;

  MasterLink master_link_;
  M6801<MasterLink> master_{master_link_};
  KeyboardLink keyboard_link_;
  M6801<KeyboardLink> keyboard_{keyboard_link_};
  DdpLink ddp_link_;
  M6801<DdpLink> ddp_{ddp_link_};
  AdamFdc fdc1_, fdc2_;
  PrinterLink printer_link_;
  M6801<PrinterLink> printer_{printer_link_};

  std::int64_t master_executed_ = 0, keyboard_executed_ = 0, ddp_executed_ = 0, printer_executed_ = 0;

  // ADAMnet wiring (adam.cpp and the device files)
  std::uint8_t control_ = 0; // the Z80's port 20h latch: bit 0 reset, bit 1 EOS enable
  bool bus_reset_ = false;
  int master_txd_ = 1;
  int keyboard_txd_ = 1, ddp_txd_ = 1, fdc_txd_[2] = {1, 1}, printer_txd_ = 1;

  // master 6801 DMA state
  std::uint16_t ba_ = 0;
  int dma_ = 1, bwr_ = 1;
  std::uint8_t data_in_ = 0, data_out_ = 0;

  // keyboard
  std::array<std::uint8_t, 13> key_rows_{};
  std::uint16_t key_y_ = 0x1FF;

  // DDP
  std::array<std::shared_ptr<const DdpImage>, 2> ddp_images_;
  std::array<std::int64_t, 2> ddp_pos_{0, 0};
  std::array<bool, 2> ddp_motor_{false, false};
  std::array<int, 2> ddp_dir_{1, 1};
  std::array<int, 2> ddp_channel_{0, 0};
  bool ddp_speed80_ = false;
  bool ddp_brake_ = false;
  std::uint8_t ddp_wr_ = 0;
  std::array<std::uint8_t, 0x400> ddp_ram_{};

  // printer sensors
  std::uint8_t printer_p1_ = 0xFF;
  std::uint8_t printer_sensors_ = 0;
  mutable bool input_read_ = false;
  std::array<TxRing, 6> tx_rings_{};
  std::int64_t current_time_ = 0;
};

} // namespace vitrine::devices
