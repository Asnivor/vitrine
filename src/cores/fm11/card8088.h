// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2026 sueyasu
// Derived from: fm11-emulator src/boards/Main8088Bus.cpp and MainBoard.h @ 8e517dd (github.com/sueyasu/fm11-emulator:
// the
//   card's ports and its interrupts' lines)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The processor, the interrupt and the DMA
//   controller as chips of their own, savestates.

#pragma once

#include "cores/shared/i8086_unit.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8259/i8259.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace vitrine::cores::fm11 {

// The FM-11's 8088 card: the processor at 8 MHz with 4K of ROM at the top of the megabyte, an 8259 and an 8237. The
// rest of the machine is where the 6809 card has it, with ports in place of addresses.
//
//   00, 01      the 8259
//   10 to 1F    the 8237: channel 0 is the 2D disks', 1 the 2HD ones'
//   20 to 23    the high four bits of its channels' addresses
//   FC00, FC80  128 bytes of the card's, and those shared with the display processor
//   FD00        the machine's devices
//
// Machine is what it is plugged into, called directly:
//
//   std::span<std::uint8_t> memory();
//   std::uint8_t card_read(int port);  // from FD00
//   void card_write(int port, std::uint8_t value);
//   std::uint8_t card_shared(std::size_t place) const;  // the display processor's
//   void card_write_shared(std::size_t place, std::uint8_t value);
//   int card_requests() const;         // the 8259's eight lines
//   std::uint8_t disk_byte();          // for the DMA controller
//   void write_disk_byte(std::uint8_t value);
template <class Machine>
class Card8088 {
  using Card = Card8088;

public:
  static constexpr std::size_t kRomSize = 0x1000;
  static constexpr int kClocksPerCycle = 4; // of the machine's 2 MHz
  static constexpr int kKeyLine = 1;

  explicit Card8088(Machine& machine) : machine_(machine), unit_(*this) {}

  void load_rom(std::span<const std::uint8_t> rom) {
    std::copy_n(rom.begin(), std::min(rom.size(), rom_.size()), rom_.begin());
  }
  void power_on() {
    ram_.fill(0);
    unit_.cpu().power_on();
  }
  void reset() {
    pages_.fill(0);
    interrupts_.reset();
    dma_.reset();
    unit_.reset();
    due_ = unit_.now();
    requests_ = kUnknown;
  }

  // One cycle of the machine's. An instruction runs when its first clock comes, and the clocks it took are waited out.
  void run_cycle() {
    due_ += kClocksPerCycle;
    while (unit_.now() < due_) {
      refresh_requests();
      unit_.cpu().step();
    }
  }

  // The disk controller has a byte or wants one. False: the DMA controller doesn't take it.
  bool move_byte(int channel) {
    constexpr int kMostClocks = 16; // a transfer takes six or so
    moved_ = false;
    dma_.set_hlda(true);
    dma_.set_dreq(channel, true);
    for (int clock = 0; clock < kMostClocks && !moved_; ++clock) {
      dma_.clock(*this);
    }
    dma_.set_dreq(channel, false);
    for (int clock = 0; clock < kMostClocks && dma_.active(); ++clock) {
      dma_.clock(*this);
    }
    return moved_;
  }

  // The keyboard's line falls between two codes even where the second comes at once.
  void drop_key_request() {
    interrupts_.set_request(kKeyLine, false);
    requests_ = kUnknown;
  }

  [[nodiscard]] auto& unit() { return unit_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("card8088", 1, [&] {
      archive.sync("due", due_);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("pages", std::span(pages_));
      interrupts_.sync_state(archive);
      dma_.sync_state(archive);
      unit_.sync_state(archive);
      if (archive.is_reading()) {
        requests_ = kUnknown;
      }
    });
  }

  // ---- the processor's bus (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool /*word*/) const { return peek(address); }
  void write_memory(std::uint32_t address, std::uint16_t value, bool /*word*/) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    const std::span<const std::uint8_t> memory = machine_.memory();
    return address < memory.size() ? memory[address] : std::uint8_t{0xFF}; // the ROM counts what is fitted
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    const std::span<std::uint8_t> memory = machine_.memory();
    if (address < memory.size()) {
      memory[address] = value;
    }
  }
  std::uint16_t read_io(std::uint16_t port, bool /*word*/) {
    if (port >= kDevices) {
      return port <= kDevicesEnd ? machine_.card_read(port - kDevices) : std::uint8_t{0xFF};
    }
    if (port >= kShared) {
      return machine_.card_shared(port - kShared);
    }
    if (port >= kRam) {
      return ram_[port - kRam];
    }
    if (port < kDma) {
      return port < 2 ? interrupts_.read(port) : std::uint8_t{0xFF};
    }
    if (port < kPages) {
      return dma_.read(port - kDma);
    }
    return port < kPages + pages_.size() ? pages_[port - kPages] : std::uint8_t{0xFF};
  }
  void write_io(std::uint16_t port, std::uint16_t word, bool /*word*/) {
    const auto value = static_cast<std::uint8_t>(word & 0xFF);
    if (port >= kDevices) {
      if (port <= kDevicesEnd) {
        machine_.card_write(port - kDevices, value);
      }
    } else if (port >= kShared) {
      machine_.card_write_shared(port - kShared, value);
    } else if (port >= kRam) {
      ram_[port - kRam] = value;
    } else if (port < kDma) {
      if (port < 2) {
        interrupts_.write(port, value);
      }
    } else if (port < kPages) {
      dma_.write(port - kDma, value);
    } else if (port < kPages + pages_.size()) {
      pages_[port - kPages] = value & 0x0F;
    }
    refresh_requests();
  }
  std::uint8_t acknowledge_interrupt() { return interrupts_.inta(); }
  int memory_wait(std::uint32_t /*address*/) const { return 0; } // none is known of
  int io_wait(std::uint16_t /*port*/) const { return 0; }
  void run_to(std::int64_t /*now*/) {} // the machine keeps its devices at the present cycle
  [[nodiscard]] std::int64_t next_event() const { return std::numeric_limits<std::int64_t>::max(); }

  // ---- the DMA controller's (see I8237A) ----
  std::uint8_t dma_memory_read(int channel, std::uint16_t address) const { return peek(place(channel, address)); }
  void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) {
    poke(place(channel, address), value);
  }
  std::uint8_t dma_device_read(int channel) {
    served(channel);
    return machine_.disk_byte();
  }
  void dma_device_write(int channel, std::uint8_t value) {
    served(channel);
    machine_.write_disk_byte(value);
  }
  void dma_end(int /*channel*/) { machine_.end_disk_transfer(); }

private:
  static constexpr std::uint32_t kRomBase = 0xFF000;
  static constexpr std::uint16_t kDma = 0x10;
  static constexpr std::uint16_t kPages = 0x20;
  static constexpr std::uint16_t kRam = 0xFC00;
  static constexpr std::uint16_t kShared = 0xFC80;
  static constexpr std::uint16_t kDevices = 0xFD00;
  static constexpr std::uint16_t kDevicesEnd = 0xFDFF;
  static constexpr int kLines = 8;
  static constexpr int kUnknown = -1;

  void refresh_requests() {
    const int requests = machine_.card_requests();
    if (requests != requests_) {
      requests_ = requests;
      for (int line = 0; line < kLines; ++line) {
        interrupts_.set_request(line, ((requests >> line) & 1) != 0);
      }
    }
    unit_.cpu().set_intr(interrupts_.interrupt());
  }
  void served(int channel) {
    moved_ = true;
    dma_.set_dreq(channel, false);
  }
  [[nodiscard]] std::uint32_t place(int channel, std::uint16_t address) const {
    return static_cast<std::uint32_t>(pages_[static_cast<std::size_t>(channel)]) << 16 | address;
  }

  Machine& machine_;
  devices::I8259 interrupts_;
  devices::I8237A<> dma_;
  std::array<std::uint8_t, 4> pages_{};
  std::array<std::uint8_t, 0x80> ram_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::int64_t due_ = 0;    // the clocks that have passed; the processor may be ahead by an instruction
  int requests_ = kUnknown; // as last put on the interrupt controller
  bool moved_ = false;      // within move_byte only
  I8086Unit<Card, false> unit_;
};

} // namespace vitrine::cores::fm11
