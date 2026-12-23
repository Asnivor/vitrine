// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/c64/cartridge.h"
#include "devices/cpu/csg4510/csg4510.h"
#include "devices/io/cia6526/cia6526.h"
#include "devices/io/f018/f018.h"
#include "devices/io/uart4510/uart4510.h"
#include "devices/sound/sid/sid.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/drives/cbm1581/cbm1581.h"
#include "devices/storage/floppy/controllers/f011/f011.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/video/vic3/vic3.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace vitrine::cores::c65 {

// Where a system ROM's parts are, in the 4510's 20-bit addresses.
struct RomLayout {
  std::uint32_t base = 0x20000;  // of the ROM itself
  std::uint32_t basic64 = 0x2A000, kernal64 = 0x2E000, characters64 = 0x2D000;
  std::uint32_t characters65 = 0x29000;
  std::uint32_t interface = 0x2C000;  // what $D030 bit 5 puts at $C000
};

struct Config {
  bool pal = false;
  std::vector<std::uint8_t> rom;
  RomLayout layout;
  devices::F018::Revision dma = devices::F018::Revision::F018B;
  std::size_t expansion = 0;             // 0, 512K or 1M
  std::vector<std::uint8_t> dos1541;     // 16K: fits a 1541 on the serial bus
  std::vector<std::uint8_t> dos1581;     // 32K: fits a 1581
  int drive_unit = 9;
};

class Machine;

struct CpuLink {
  Machine* machine;
  std::uint8_t cpu_read(std::uint16_t address, bool opcode);
  void cpu_write(std::uint16_t address, std::uint8_t value);
  void cpu_idle();
  [[nodiscard]] bool cpu_slow() const;
  void cpu_map_changed();
  void cpu_instruction(std::uint16_t pc, bool interrupt);
};

// The Commodore 65's board: a CSG 4510 (processor, mapper, two CIAs and a UART), a CSG 4567 (VIC-III), two 8580 SIDs,
// an F018 "DMAgic" and an F011 disk controller, on 128K of RAM and 128K of ROM.
//
// Time runs in memory cycles, a quarter of the 14.3 MHz clock each (Vic3::tick). The processor's bus cycles and the
// DMA's take the ones that the picture leaves; everything at 1 MHz runs every fourteen clocks.
class Machine {
public:
  static constexpr int kMaxSamples = 1200;  // a frame's, for one SID

  explicit Machine(Config config);

  void power_on();
  void reset();
  // Up to the end of the field. Returns the 1 MHz cycles it took.
  unsigned frame();
  void sync_state(emu::StateArchive& ar);

  // The dot clock's fourteen-megahertz parent, times two (PAL's is 28.37516 MHz).
  [[nodiscard]] unsigned master_hz() const { return config_.pal ? 28'375'160u : 28'636'362u; }
  // C1MHz.
  [[nodiscard]] unsigned clock_hz() const { return (master_hz() + 14) / 28; }
  [[nodiscard]] bool pal() const { return config_.pal; }
  // The processor sees the C64's memory: no map, no C65 ROM, and the VIC in its old mode.
  [[nodiscard]] bool c64_mode() const { return !vic.new_mode() && (vic.control_a() & kC65Roms) == 0; }

  // The processor's view of the memory, without side effects.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke(std::uint16_t address, std::uint8_t value);
  // A mapped address from an unmapped one: 20 bits, for the debugger.
  [[nodiscard]] std::uint32_t physical(std::uint16_t address) const;

  void inputs_changed();
  void set_disk(std::shared_ptr<devices::FluxDisk> disk);
  // After the cartridge has changed.
  void cartridge_changed() { rebuild_map(); }

  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x20000);
  std::vector<std::uint8_t> expansion;
  std::array<std::uint8_t, 9> keyboard{};  // C0 to C8, a bit set for a key held
  std::array<std::uint8_t, 2> joysticks{};
  bool caps_lock = false, restore = false, input_read = false;
  std::uint64_t cycles = 0;      // at 1 MHz
  std::uint64_t cpu_cycles = 0;  // of the processor and the DMA
  std::function<void(std::uint16_t, bool)> instruction;
  std::function<void(std::uint64_t, std::uint8_t)> port_write;
  std::function<void(std::uint64_t, bool)> ram_access;

  devices::Vic3 vic;
  CpuLink cpu_link{this};
  devices::Csg4510<CpuLink> cpu{cpu_link};
  devices::FloppyDrive drive{devices::FloppyDriveProfile::kFloppy35};
  devices::F011 fdc{drive};
  std::unique_ptr<devices::Cbm1541> drive1541;
  std::unique_ptr<devices::Cbm1581> drive1581;
  std::optional<c64::Cartridge> cart;
  std::array<std::int16_t, kMaxSamples> right{}, left{};
  int samples = 0;

private:
  friend struct CpuLink;
  friend class devices::F018;

  // $D030: a bit for each part of the C65's ROM that shows whatever the map says
  static constexpr std::uint8_t kColourRam2K = 0x01, kRom8000 = 0x08, kRomA000 = 0x10, kRomC000 = 0x20,
                                kC65Characters = 0x40, kRomE000 = 0x80,
                                kC65Roms = kRom8000 | kRomA000 | kRomC000 | kRomE000;

  // What a 4K page of the processor's memory is.
  enum class Page : std::uint8_t { Memory, Io, Open, RomL, RomH };
  struct PageMap {
    Page kind = Page::Memory;
    std::uint32_t read = 0, write = 0;  // physical addresses of the page
    bool ram_under = true;              // a write reaches `write`
    // (the map moves memory by 256 bytes at the least, so a page need not start on 4K)
    [[nodiscard]] std::uint32_t at(std::uint16_t address) const { return (read + (address & 0xFFFu)) & 0xFFFFFu; }
  };

  void tick();
  void cycle_1mhz();
  void wait_for_bus(bool fast);
  void rebuild_map();
  void update_vic_bus();
  void clock_sids();
  void serial();

  [[nodiscard]] std::uint8_t port_lines() const { return static_cast<std::uint8_t>((port_ | ~port_direction_) & 7); }
  [[nodiscard]] std::uint8_t physical_read(std::uint32_t address) const;
  void physical_write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::size_t expansion_address(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t cpu_read(std::uint16_t address, bool peeking) const;
  std::uint8_t bus_read(std::uint16_t address, bool opcode);
  void bus_write(std::uint16_t address, std::uint8_t value, bool hooks);
  [[nodiscard]] std::uint8_t io_peek(std::uint16_t address) const;
  std::uint8_t io_read(std::uint16_t address);
  void io_write(std::uint16_t address, std::uint8_t value);
  void write_vic(int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t uart_peek(int reg) const;
  [[nodiscard]] std::uint8_t extra_port_pins() const;
  [[nodiscard]] std::uint8_t cartridge_byte(const std::uint8_t* rom, std::uint16_t address) const {
    return rom != nullptr ? rom[address & 0x1FFF] : 0xFF;
  }

  // ---- the DMA's side of the memory ----
  std::uint8_t dma_read(std::uint32_t address, bool io);
  void dma_write(std::uint32_t address, bool io, std::uint8_t value);

  Config config_;
  devices::Cia6526 cia1_{devices::Cia6526::Model::Mos8521}, cia2_{devices::Cia6526::Model::Mos8521};
  devices::Uart4510 uart_;
  devices::F018 dma_;
  devices::Sid sid_right_, sid_left_;

  std::array<PageMap, 16> pages_{};
  std::uint8_t port_ = 0, port_direction_ = 0;  // $0001 and $0000
  std::uint8_t expansion_control_ = 0;          // $D0A0
  std::uint8_t extra_port_ = 0, extra_direction_ = 0, fast_serial_ = 0;  // $D607 to $D609
  std::uint8_t iec_port_ = 0xFF;

  int clocks_ = 0;                // to the next 1 MHz cycle, of fourteen
  std::uint32_t mains_ = 0, drive_clocks_ = 0;
  std::uint64_t sid_cycles_ = 0;  // how far the SIDs have run
  bool nmi_line_ = false;
};

} // namespace vitrine::cores::c65
