// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/x86_common.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// The least of an IBM PC or XT that runs IBM's own BIOS, to prove the CPU and the support chips together. It is for the
// tests only and is no start of a core: there is no picture and no sound.
namespace vitrine::x86_tests {

namespace x86 = devices::x86;

enum class PcModel { kPc, kXt };

// The PC's diskette adapter: a uPD765 and one 40-track drive behind the digital output register at 3F2h, on DMA channel
// 2 and interrupt 6. READY is tied high for every unit.
class DisketteAdapter final : public devices::FdcHost {
public:
  explicit DisketteAdapter(std::int64_t clock_hz);

  void insert(std::shared_ptr<devices::FluxDisk> disk) { drive_.disk = std::move(disk); }
  void clock(int clocks) { fdc_.clock(clocks); }
  std::uint8_t read(int port); // the port's low three bits
  void write(int port, std::uint8_t value);

  [[nodiscard]] bool dreq() const { return data_request_ && (output_ & 0x08) != 0; }
  [[nodiscard]] bool interrupt() const { return interrupt_ && (output_ & 0x08) != 0; }
  std::uint8_t dma_read() { return fdc_.dma_read(); }
  void dma_write(std::uint8_t value) { fdc_.dma_write(value); }
  void terminal_count() { fdc_.terminal_count(); }

  void on_fdc_interrupt(bool level) override { interrupt_ = level; }
  void on_fdc_data_request(bool level) override { data_request_ = level; }

private:
  devices::Upd765 fdc_;
  devices::FloppyDrive drive_;
  std::uint8_t output_ = 0;
  bool interrupt_ = false;
  bool data_request_ = false;
};

// A 360K disk whose boot sector reads seven sectors through INT 13h and prints the text at the end of the last.
[[nodiscard]] std::shared_ptr<devices::FluxDisk> boot_disk(const std::string& text);

// tests/data/local/firmware/ibmpc/<name>; empty if it isn't there.
[[nodiscard]] std::vector<std::uint8_t> ibm_rom(const std::string& name);
// A CGA or MDA text page as lines, without trailing spaces.
[[nodiscard]] std::vector<std::string> text_page(const std::uint8_t* memory, int columns, int rows);
[[nodiscard]] std::string joined(const std::vector<std::string>& lines);

// Cpu is a class template over its Link: I8088 or anything with the same bus.
template <template <class> class Cpu>
class PcBench {
public:
  // `diskette`: a diskette adapter with one drive; the switches say so.
  PcBench(PcModel model, int kilobytes, bool diskette = false)
      : cpu(*this), memory(1 << 20, 0xFF), model_(model), ram_(static_cast<std::uint32_t>(kilobytes) << 10),
        has_diskette_(diskette) {
    std::fill_n(memory.begin(), ram_, std::uint8_t{0});
    std::fill_n(memory.begin() + kVideo, 0x4000, std::uint8_t{0});
    pit_.gate(0, true);
    pit_.gate(1, true);
    cpu.power_on();
  }

  // Loads ROMs at their addresses. False if one is missing.
  bool load(std::initializer_list<std::pair<std::uint32_t, const char*>> roms) {
    for (const auto& [address, name] : roms) {
      const std::vector<std::uint8_t> contents = ibm_rom(name);
      if (contents.empty()) {
        return false;
      }
      std::copy(contents.begin(), contents.end(), memory.begin() + address);
    }
    return true;
  }

  void insert(std::shared_ptr<devices::FluxDisk> disk) { diskette_.insert(std::move(disk)); }

  // Runs until the screen shows `text`, or for that many clocks. True if it did.
  bool run_until(const std::string& text, std::uint64_t clocks) {
    const std::uint64_t end = cpu.cycles() + clocks;
    while (cpu.cycles() < end) {
      for (int i = 0; i < 20000; ++i) {
        cpu.step();
      }
      if (screen().find(text) != std::string::npos) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] std::string screen() const { return joined(text_page(memory.data() + kVideo, 80, 25)); }

  void press(std::uint8_t scan_code) { keys_.push_back(scan_code); }

  // ---- the CPU's bus ----
  void bus_start(x86::BusCycle kind, std::uint32_t address, bool) {
    bus_active_ = kind != x86::BusCycle::kHalt;
    // The system board gives every port access one wait state.
    waits_ = kind == x86::BusCycle::kIoRead || kind == x86::BusCycle::kIoWrite ? 1 : 0;
    (void)address;
  }
  bool ready() {
    if (dma_has_bus()) {
      return false;
    }
    if (waits_ > 0) {
      --waits_;
      return false;
    }
    bus_active_ = false;
    return true;
  }
  std::uint16_t bus_read(x86::BusCycle kind, std::uint32_t address, bool) {
    switch (kind) {
    case x86::BusCycle::kInterruptAcknowledge: {
      const std::uint8_t value = pic_.inta();
      update_interrupt();
      return value;
    }
    case x86::BusCycle::kIoRead: return port_read(static_cast<std::uint16_t>(address));
    default: return memory[map(address)];
    }
  }
  void bus_write(x86::BusCycle kind, std::uint32_t address, std::uint16_t value, bool) {
    if (kind == x86::BusCycle::kIoWrite) {
      port_write(static_cast<std::uint16_t>(address), static_cast<std::uint8_t>(value));
    } else {
      dma_memory_write(-1, map(address), static_cast<std::uint8_t>(value));
    }
  }
  void tick() {
    if (++pit_phase_ == 4) { // 14.31818 MHz / 12, a quarter of the CPU's clock
      pit_phase_ = 0;
      clock_timer();
    }
    if (dma_.active() || dma_release_ > 0) {
      clock_dma();
    }
  }

  // ---- DMA ----
  std::uint8_t dma_memory_read(int channel, std::uint32_t address) const { return memory[dma_address(channel, address)]; }
  void dma_memory_write(int channel, std::uint32_t address, std::uint8_t value) {
    const std::uint32_t target = channel < 0 ? address : dma_address(channel, address);
    if (target < ram_ || (target >= kVideo && target < kVideo + 0x4000)) {
      memory[target] = value;
    }
  }
  std::uint8_t dma_device_read(int channel) { return channel == 2 ? diskette_.dma_read() : std::uint8_t{0xFF}; }
  void dma_device_write(int channel, std::uint8_t value) {
    if (channel == 2) {
      diskette_.dma_write(value);
    }
  }
  void dma_end(int channel) {
    if (channel == 2) {
      diskette_.terminal_count();
    }
  }

  // ---- the 8255 ----
  void ppi_port_a_output(int) {}
  int ppi_port_a_input() {
    if (model_ == PcModel::kPc && (port_b_ & 0x80) != 0) {
      return switches();
    }
    return (port_b_ & 0x80) != 0 ? 0 : key_;
  }
  int ppi_port_b_input() { return port_b_; }
  void ppi_port_b_output(int value) {
    const bool clock_was_low = (port_b_ & 0x40) == 0;
    port_b_ = static_cast<std::uint8_t>(value);
    pit_.gate(2, (value & 0x01) != 0);
    if ((value & 0x80) != 0) {
      key_ = 0;
      pic_.set_request(1, false);
      update_interrupt();
    }
    // The keyboard resets when its clock is held low, and says so when it is let go.
    if (clock_was_low && (value & 0x40) != 0) {
      keys_.assign(1, 0xAA);
      key_delay_ = kKeyInterval;
    }
  }
  void ppi_port_c_output(int, bool, bool) {}
  int ppi_port_c_pins() {
    int value = pit_.output(2) ? 0x20 : 0;
    if (model_ == PcModel::kPc) {
      // With its motor off the cassette's output comes back in on bit 4. The low bits are the switches for RAM on
      // cards, in 32K blocks above the board's 64K.
      value |= (port_b_ & 0x08) != 0 && pit_.output(2) ? 0x10 : 0;
      const int blocks = static_cast<int>((ram_ >> 15) - 2);
      value |= (port_b_ & 0x04) != 0 ? blocks & 15 : blocks >> 4;
    } else {
      value |= (port_b_ & 0x08) != 0 ? switches() >> 4 : switches() & 15;
    }
    return value;
  }

  Cpu<PcBench> cpu;
  std::vector<std::uint8_t> memory;
  std::vector<std::uint8_t> post_codes; // written to port 60h or 80h by BIOSes that do
  std::uint64_t refreshes = 0;

private:
  static constexpr std::uint32_t kVideo = 0xB8000;
  static constexpr int kClockHz = 4772727;
  static constexpr int kKeyInterval = 4000; // timer ticks between keys

  // No 8087, all of the board's RAM, CGA in 80 columns. Bit 0 is the PC's "there are disk drives"; the XT has it for
  // "don't loop in the power-on test", and always looks for the drives.
  [[nodiscard]] int switches() const { return 0x2C | (has_diskette_ ? 1 : 0); }
  [[nodiscard]] std::uint32_t map(std::uint32_t address) const {
    return address >= kVideo && address < kVideo + 0x8000 ? kVideo | (address & 0x3FFF) : address;
  }
  [[nodiscard]] std::uint32_t dma_address(int channel, std::uint32_t address) const {
    return (static_cast<std::uint32_t>(pages_[static_cast<std::size_t>(channel)]) << 16) | address;
  }

  void clock_timer() {
    const bool refresh = pit_.output(1);
    pit_.clock(0);
    pit_.clock(1);
    pit_.clock(2);
    pic_.set_request(0, pit_.output(0));
    if (!refresh && pit_.output(1)) {
      dma_.set_dreq(0, true);
    }
    if (key_delay_ > 0) {
      --key_delay_;
    } else if (!keys_.empty() && key_ == 0 && (port_b_ & 0xC0) == 0x40) {
      key_ = keys_.front();
      keys_.erase(keys_.begin());
      key_delay_ = kKeyInterval;
      pic_.set_request(1, true);
    }
    if (has_diskette_) {
      diskette_.clock(4);
      dma_.set_dreq(2, diskette_.dreq());
      pic_.set_request(6, diskette_.interrupt());
    }
    update_interrupt();
  }
  void clock_dma() {
    using State = devices::I8237A<>::State;
    if (dma_release_ > 0) {
      --dma_release_; // the CPU's cycle starts again from its T1 and T2
      if (!dma_.active()) {
        return;
      }
    }
    // The bus is given when the CPU isn't using it. The CPU isn't told: it finds READY low.
    if (dma_.hrq() && !hold_acknowledged_ && !bus_active_) {
      hold_acknowledged_ = true;
    } else {
      dma_.set_hlda(hold_acknowledged_);
    }
    const State before = dma_.state();
    dma_.clock(*this);
    if (dma_.dack() == 0) {
      dma_.set_dreq(0, false);
    }
    if (has_diskette_) {
      dma_.set_dreq(2, diskette_.dreq());
    }
    if (before == State::k4 && !dma_.hrq()) {
      dma_release_ = 2;
      hold_acknowledged_ = false;
      dma_.set_hlda(false);
      refreshes += dma_.channel() == 0 ? 1 : 0;
    }
  }
  [[nodiscard]] bool dma_has_bus() const { return hold_acknowledged_ || dma_release_ > 0; }
  void update_interrupt() {
    cpu.set_intr(pic_.interrupt());
  }

  std::uint8_t port_read(std::uint16_t port) {
    if (port < 0x20) {
      return dma_.read(port & 15);
    }
    if (port < 0x40) {
      const std::uint8_t value = pic_.read(port & 1);
      update_interrupt();
      return value;
    }
    if (port < 0x60) {
      return pit_.read(port & 3);
    }
    if (port < 0x80) {
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    }
    if (port == 0x3DA) { // the CGA's display enable and vertical retrace, roughly
      const std::uint64_t line = cpu.cycles() / 304;
      const bool retrace = line % 262 >= 224;
      const bool blank = retrace || cpu.cycles() % 304 >= 213;
      return static_cast<std::uint8_t>(0xF0 | (retrace ? 8 : 0) | (blank ? 1 : 0));
    }
    if (has_diskette_ && port >= 0x3F0 && port < 0x3F8) {
      return diskette_.read(port & 7);
    }
    if (port == 0x3D5) {
      return crtc_[crtc_index_ & 31];
    }
    return 0xFF;
  }
  void port_write(std::uint16_t port, std::uint8_t value) {
    if (port < 0x20) {
      dma_.write(port & 15, value);
    } else if (port < 0x40) {
      pic_.write(port & 1, value);
      update_interrupt();
    } else if (port < 0x60) {
      pit_.write(port & 3, value);
    } else if (port < 0x80) {
      if ((port & 3) == 0) {
        post_codes.push_back(value);
      }
      ppi_.write(port & 3, value);
    } else if (port < 0xA0) {
      constexpr std::array<std::uint8_t, 4> kChannels = {0, 2, 3, 1}; // 81h is channel 2's, 82h 3's, 83h 0's and 1's
      const std::uint8_t channel = kChannels[port & 3];
      pages_[channel] = static_cast<std::uint8_t>(value & 15);
      if (channel == 1) {
        pages_[0] = pages_[1];
      }
    } else if (has_diskette_ && port >= 0x3F0 && port < 0x3F8) {
      diskette_.write(port & 7, value);
    } else if (port == 0x3D4) {
      crtc_index_ = value;
    } else if (port == 0x3D5) {
      crtc_[crtc_index_ & 31] = value;
    }
  }

  PcModel model_;
  std::uint32_t ram_;
  bool has_diskette_;
  DisketteAdapter diskette_{kClockHz};
  devices::I8237A<> dma_;
  devices::I8253 pit_;
  devices::I8259 pic_;
  devices::Ppi8255<PcBench> ppi_{*this};
  std::array<std::uint8_t, 4> pages_{};
  std::array<std::uint8_t, 32> crtc_{};
  std::uint8_t crtc_index_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint8_t key_ = 0;
  std::vector<std::uint8_t> keys_;
  int key_delay_ = 0;
  int pit_phase_ = 0;
  int waits_ = 0;
  bool bus_active_ = false;
  bool hold_acknowledged_ = false;
  int dma_release_ = 0;
};

} // namespace vitrine::x86_tests
