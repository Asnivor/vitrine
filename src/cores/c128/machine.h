// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/c64/cartridge.h"
#include "cores/c64/control_ports.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6510_port.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/cia6526/cia6526.h"
#include "devices/sound/sid/sid.h"
#include "devices/storage/drives/cbm1571/cbm1571.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/vdc8563/vdc8563.h"
#include "devices/video/vic2/vic2.h"

#include <functional>

namespace vitrine::cores::c128 {

struct Config {
  bool pal = true, dcr = false, vdc64 = false;
  bool national = false;
  std::vector<std::uint8_t> basic_lo, basic_hi, kernal, chargen, basic64, kernal64, dos, dos1541;
};

class Machine;

struct CpuLink {
  Machine* machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

struct Z80Link {
  Machine* machine;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() const { return 0xff; }
  void OnExecFetch(std::uint16_t pc);
  void IRQCallback();
  void NMICallback();
  void IRQACKCallback() {}
};

class Machine final : private devices::TapeHost {
public:
  explicit Machine(Config config);
  void power_on();
  void reset();
  unsigned frame();
  void sync_state(emu::StateArchive& ar);

  [[nodiscard]] unsigned clock_hz() const { return config_.pal ? 985'248 : 1'022'727; }
  [[nodiscard]] bool c64_mode() const { return (mmu_[5] & 0x40) != 0; }
  [[nodiscard]] bool z80_active() const { return (mmu_[5] & 1) == 0; }
  [[nodiscard]] bool fast() const { return !c64_mode() && (vic_speed_ & 1); }
  [[nodiscard]] std::uint8_t border() const { return vic.peek(0x20) & 15; }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address);
  void poke(std::uint16_t address, std::uint8_t value);
  void inputs_changed();
  void set_pots(std::size_t port, std::uint8_t x, std::uint8_t y);
  void set_disk(std::shared_ptr<devices::GcrDisk> disk);
  void tape_play(bool on);
  void tape_press_record();
  void tape_press_stop();
  [[nodiscard]] bool tape_motor() const { return tape_motor_; }
  [[nodiscard]] bool tape_button() const { return tape_play_; }

  std::array<std::uint8_t, 0x20000> ram{};
  std::array<std::uint8_t, 11> keyboard{};
  std::array<std::uint8_t, 2> joysticks{};
  bool sense80 = false, boot80 = false, caps = false, restore = false, input_read = false;
  std::uint64_t cycles = 0;
  std::function<void(std::uint16_t, bool)> instruction;
  std::function<void(std::uint64_t, std::uint8_t)> port_write;
  std::function<void(std::uint64_t, bool)> ram_access;
  devices::Vic2 vic;
  devices::Vdc8563 vdc;
  CpuLink cpu_link{this};
  devices::M6502<CpuLink> cpu{cpu_link, devices::M6502Variant::Nmos6502};
  devices::Z80<Z80Link> z80{Z80Link{this}};
  std::unique_ptr<devices::Cbm1571> drive1571;
  std::unique_ptr<devices::Cbm1541> drive1541;
  std::array<std::int16_t, 1100> mono{};
  int samples = 0;
  devices::TapeDeck tape;
  std::optional<c64::Cartridge> cart;
  std::vector<std::uint8_t> function_rom;

private:
  friend struct CpuLink;
  friend struct Z80Link;

  enum class Space { Cpu8502, Z80, Z80Port };
  enum class Target {
    Ram,
    Port,
    Io,
    Mmu,
    BasicLo,
    BasicHi,
    Kernal,
    Character,
    Basic64,
    Kernal64,
    RomL,
    RomH,
    Function,
    Open
  };
  struct Decode {
    Target target;
    unsigned offset;
  };

  [[nodiscard]] unsigned ram_address(std::uint16_t address) const;
  [[nodiscard]] bool is_io(std::uint16_t address, Space space) const;
  [[nodiscard]] Decode decode(std::uint16_t address, Space space, bool write) const;
  std::uint8_t read(std::uint16_t address, Space space, bool peek, bool data);
  void write(std::uint16_t address, std::uint8_t value, Space space, bool hook);
  [[nodiscard]] std::uint8_t mmu_read(unsigned reg) const;
  void mmu_write(unsigned reg, std::uint8_t value);
  std::uint8_t io_read(std::uint16_t address, bool peek);
  void io_write(std::uint16_t address, std::uint8_t value);
  void vic_bus();
  void serial();
  void tick_8502();
  void clock_sid();
  void advance_pots() { pots_.advance(cycles, cia1_.port_a() >> 6); }
  void tape_cycle();
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cycles); }

  Config config_;
  devices::M6510Port port_{{0x57, 0x20, 0x80, 1'500'000}};
  devices::Cia6526 cia1_, cia2_;
  devices::Sid sid_;
  c64::PotMeter pots_;
  std::array<std::uint8_t, 12> mmu_{};
  std::array<std::uint8_t, 2> mmu_page_latch_{};
  std::array<std::uint8_t, 2048> color_{};
  std::uint8_t vic_keys_ = 7, vic_speed_ = 0, bus_data_ = 0, iec_port_ = 0xff;
  unsigned drive_clocks_ = 0, tod_clocks_ = 0, vdc_clocks_ = 0;
  std::uint64_t sid_cycle_ = 0;
  bool srq_ = true;
  bool tape_play_ = false, tape_motor_ = false, tape_level_ = true;
  std::uint64_t tape_edge_ = 0;
  bool irq_ = false, nmi_ = false, cpu_interrupt_ = false, z80_interrupt_ = false;
};

} // namespace vitrine::cores::c128
