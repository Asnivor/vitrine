// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/calendar.h"
#include "devices/cpu/m45gs02/m45gs02.h"
#include "devices/io/cia6526/cia6526.h"
#include "devices/io/uart4510/uart4510.h"
#include "devices/sound/sid/sid.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/drives/cbm1581/cbm1581.h"
#include "devices/storage/floppy/controllers/f011/f011.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/video/vic4/vic4.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace vitrine::cores::mega65 {

struct Config {
  bool pal = true;
  std::vector<std::uint8_t> rom;      // 128K, which the hypervisor would have put at $20000
  std::vector<std::uint8_t> dos1541;  // 16K: fits a 1541 on the serial bus
  std::vector<std::uint8_t> dos1581;  // 32K: fits a 1581
  int drive_unit = 10;
};

class Machine;

// The processor's bus cycles. They are here, inline, because at 40 MHz there are forty million of them a second.
struct CpuLink {
  Machine* machine;
  std::uint8_t cpu_fetch(std::uint16_t address, bool opcode);
  std::uint8_t cpu_read(std::uint16_t address);
  void cpu_write(std::uint16_t address, std::uint8_t value);
  std::uint8_t cpu_read_far(std::uint32_t address);
  void cpu_write_far(std::uint32_t address, std::uint8_t value);
  void cpu_idle();
  [[nodiscard]] bool cpu_slow() const;
  void cpu_map_changed();
  void cpu_instruction(std::uint16_t pc, bool interrupt);
};

// The MEGA65's board as a program finds it once the hypervisor has started a ROM: a 45GS02 with its DMA controller
// and arithmetic unit, the VIC-IV, four SIDs, two CIAs, the F011 disk controller with a 3.5-inch drive, 384K of chip
// RAM of which the ROM is the fourth and fifth 64K, 32K of colour RAM and 8 MB of "attic" RAM. Written from the
// MEGA65 Book (the memory map, the I/O personalities, the DMA controller, the hypervisor's calls) and mega65-core's
// iomap.txt; Xemu was read for what a started machine looks like.
//
// There is no hypervisor program. What Hyppo does before a ROM runs is done by reset(), and its calls (the traps at
// $D640-$D67F) are answered here: see trap().
//
// Time is counted in parts of a 40.5 MHz clock, seven to a clock in PAL and five in NTSC, so that a cycle of the
// C64's speed is a whole number of them. A raster is 1296 clocks (PAL) or 1287 (NTSC); the processor's cycle is one
// clock at full speed and as many as give the C64's, the C128's or the C65's number of cycles a frame at the others.
// The CIAs, SIDs, disk controller and serial drives step once a C64 cycle. The DMA controller runs inside the write
// that starts it, at one clock a byte read or written.
class Machine {
public:
  static constexpr int kMaxSamples = 1200;  // a frame's, for one SID
  static constexpr int kSids = 4;
  static constexpr std::uint32_t kChipRam = 0x60000, kChipRamSpace = 0x80000, kColourRam = 0x8000,
                                 kAtticRam = 0x800000;
  static constexpr std::uint32_t kRomStart = 0x20000, kRomEnd = 0x40000;

  explicit Machine(Config config);

  void power_on();
  void reset();
  // Up to the end of the frame.
  void frame();
  void sync_state(emu::StateArchive& ar);

  [[nodiscard]] bool pal() const { return config_.pal; }
  // The 40.5 MHz clocks of a raster, and how many parts each is counted in.
  [[nodiscard]] unsigned clocks_per_raster() const { return config_.pal ? 1296u : 1287u; }
  [[nodiscard]] unsigned parts_per_clock() const { return config_.pal ? 7u : 5u; }
  // The C64's clock, which the CIAs and the SIDs keep.
  [[nodiscard]] unsigned clock_hz() const {
    return 40'500'000u * parts_per_clock() / slow_cycle_parts();
  }

  // The processor's view of the memory, without side effects, and the 28-bit address behind it.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint32_t physical(std::uint16_t address) const;
  // Any of the 28 bits, without side effects.
  [[nodiscard]] std::uint8_t far_peek(std::uint32_t address) const;

  void inputs_changed();
  // A key of the matrix (column 0-8, row 0-7) has gone down: the typing queue at $D610 gets its character.
  void key_pressed(unsigned column, unsigned row);
  void set_disk(std::shared_ptr<devices::FluxDisk> disk);
  // The debugger's hooks have been set or taken away.
  void hooks_changed() { rebuild_map(); }

  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(kChipRamSpace);  // (the last 128K are not there)
  std::vector<std::uint8_t> colour_ram = std::vector<std::uint8_t>(kColourRam);
  std::vector<std::uint8_t> attic = std::vector<std::uint8_t>(kAtticRam);
  std::array<std::uint8_t, 0x1000> characters{};  // what the VIC-IV shows for "the character ROM"
  std::array<std::uint8_t, 9> keyboard{};         // C0 to C8, a bit set for a key held
  std::array<std::uint8_t, 2> joysticks{};
  bool caps_lock = false, restore = false, input_read = false;
  std::uint64_t cycles = 0;      // of the C64's clock
  Calendar calendar;             // the clock at $FFD7110, which the core counts on
  std::uint64_t cpu_cycles = 0;  // of the processor and the DMA
  std::function<void(std::uint16_t, bool)> instruction;
  std::function<void(std::uint64_t, std::uint8_t)> port_write;
  std::function<void(std::uint64_t, bool)> ram_access;

  devices::Vic4 vic;
  CpuLink cpu_link{this};
  devices::M45gs02<CpuLink> cpu{cpu_link};
  devices::FloppyDrive drive{devices::FloppyDriveProfile::kFloppy35};
  devices::F011 fdc{drive};
  std::unique_ptr<devices::Cbm1541> drive1541;
  std::unique_ptr<devices::Cbm1581> drive1581;
  std::array<std::int16_t, kMaxSamples> right{}, left{};
  int samples = 0;

private:
  friend struct CpuLink;

  // 4K of the processor's 64K: plain memory with a pointer, or something that needs a look at each access.
  struct Page {
    const std::uint8_t* read = nullptr;  // null: go the slow way
    std::uint8_t* write = nullptr;
    std::uint32_t read_base = 0, write_base = 0;  // 28 bits, of the page's first byte
    bool io = false;                              // the registers at $D000
    bool mapped = false;                          // by MAP: the address goes through the processor's offsets
  };
  enum class Speed : std::uint8_t { C64, C128, C65, Full };
  // The DMA controller's two ends.
  struct DmaEnd {
    std::uint32_t megabyte = 0;  // bits 20 to 27, in place
    std::uint32_t address = 0;   // twenty bits and eight of fraction
    std::uint32_t step = 0x100;  // added for each byte
    bool io = false, hold = false, down = false, modulo = false;
  };

  [[nodiscard]] unsigned slow_cycle_parts() const { return config_.pal ? 288u : 198u; }
  void spend(unsigned parts) {
    now_ += parts;
    if (now_ >= next_event_) {
      run_events();
    }
  }
  void run_events();
  void cycle_1mhz();
  void update_interrupts();
  void update_speed();
  void rebuild_map();
  void clock_sids();
  void serial();

  [[nodiscard]] std::uint8_t port_lines() const { return static_cast<std::uint8_t>((port_ | ~port_direction_) & 7); }
  std::uint8_t slow_read(std::uint16_t address, bool data);
  void slow_write(std::uint16_t address, std::uint8_t value, bool hooks);
  std::uint8_t far_read(std::uint32_t address);
  void far_write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] int personality() const { return static_cast<int>(vic.personality()); }
  [[nodiscard]] std::uint8_t io_peek(int personality, unsigned address) const;
  std::uint8_t io_read(int personality, unsigned address);
  void io_write(int personality, unsigned address, std::uint8_t value);
  [[nodiscard]] std::uint8_t misc_peek(unsigned reg) const;
  [[nodiscard]] std::uint8_t clock_peek(std::uint32_t reg) const;
  void misc_write(unsigned reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t cpu_registers_peek(unsigned reg) const;
  void cpu_registers_write(unsigned reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t extra_port_pins() const;
  void update_port();
  void write_colour(std::uint32_t offset, std::uint8_t value);
  void trap(unsigned number);
  void run_dma(bool enhanced, bool in_line);
  std::uint8_t dma_read(const DmaEnd& end);
  void dma_write(const DmaEnd& end, std::uint8_t value);
  void update_arithmetic();
  void clock_audio_dma();

  Config config_;
  devices::Cia6526 cia1_{devices::Cia6526::Model::Mos8521}, cia2_{devices::Cia6526::Model::Mos8521};
  devices::Uart4510 uart_;
  std::array<std::unique_ptr<devices::Sid>, kSids> sids_;
  std::array<bool, kSids> sid_used_{};  // written to since the reset: the others are not run
  std::array<std::array<std::int16_t, kMaxSamples>, kSids> sid_samples_{};

  std::array<Page, 16> pages_{};
  std::uint8_t port_ = 0, port_direction_ = 0;  // $0001 and $0000
  bool force_fast_ = false;                     // 65 written to $0000: 40 MHz whatever the VIC says
  bool rom_protected_ = true;
  std::uint8_t extra_port_ = 0, extra_direction_ = 0;  // $D607 and $D608
  std::uint8_t iec_port_ = 0xFF;
  std::array<std::uint8_t, 0x100> misc_{};           // $D600-$D6FF as written, where nothing else keeps them
  std::array<std::uint8_t, 0x100> cpu_registers_{};  // $D700-$D7FF likewise: the DMA's, the arithmetic unit's
  bool dma_revision_b_ = true;
  bool dma_running_ = false;
  std::uint8_t trap_error_ = 0;
  std::array<std::uint8_t, 16> typed_{};  // the typing queue: characters, and the modifiers held with each
  std::array<std::uint8_t, 16> typed_petscii_{}; // the same characters in PETSCII
  std::array<std::uint8_t, 16> typed_modifiers_{};
  std::uint8_t typed_count_ = 0;

  std::uint64_t now_ = 0, next_event_ = 0;  // in parts of a clock
  std::uint64_t raster_end_ = 0, tick_at_ = 0;
  unsigned cycle_parts_ = 0;  // one cycle of the processor at its speed now
  unsigned read_parts_ = 0;   // what a read of data costs on top, at full speed
  Speed speed_ = Speed::C64;
  bool frame_done_ = false;
  std::uint32_t mains_ = 0, drive_clocks_ = 0;
  std::uint64_t sid_cycles_ = 0;  // how far the SIDs have run
  // ---- the four channels that play samples out of the RAM ----
  std::array<std::uint64_t, 4> audio_counter_{};  // each channel's 24 bits, in parts of a clock
  std::array<std::int16_t, 4> audio_value_{};     // the sample that each is playing
  std::uint32_t audio_phase_ = 0;                 // towards the next sample given out
  int audio_samples_ = 0;                         // given out this frame
  std::array<std::int16_t, kMaxSamples> audio_left_{}, audio_right_{};
  bool nmi_line_ = false;
};

// ---- the processor's cycles ----

inline std::uint8_t CpuLink::cpu_fetch(std::uint16_t address, bool /*opcode*/) {
  machine->spend(machine->cycle_parts_);
  ++machine->cpu_cycles;
  const auto& page = machine->pages_[address >> 12];
  return page.read != nullptr ? page.read[address & 0xFFF] : machine->slow_read(address, false);
}

inline std::uint8_t CpuLink::cpu_read(std::uint16_t address) {
  machine->spend(machine->cycle_parts_ + machine->read_parts_);
  ++machine->cpu_cycles;
  const auto& page = machine->pages_[address >> 12];
  return page.read != nullptr ? page.read[address & 0xFFF] : machine->slow_read(address, true);
}

inline void CpuLink::cpu_write(std::uint16_t address, std::uint8_t value) {
  machine->spend(machine->cycle_parts_);
  ++machine->cpu_cycles;
  const auto& page = machine->pages_[address >> 12];
  if (page.write != nullptr && address > 1) {  // (the processor's port is at 0 and 1)
    page.write[address & 0xFFF] = value;
  } else {
    machine->slow_write(address, value, true);
  }
}

inline void CpuLink::cpu_idle() {
  machine->spend(machine->cycle_parts_);
  ++machine->cpu_cycles;
}

} // namespace vitrine::cores::mega65
