// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/core/x86_core.h"
#include "devices/cpu/x86/tests/pc_bench.h"
#include "devices/io/i8042/i8042.h"
#include "devices/rtc/mc146818/mc146818.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vitrine::x86_tests {

// The least of an IBM PC AT that runs IBM's own BIOS: the 80286 (or a later CPU in its place), two 8259As, two 8237As,
// the 8254, the keyboard controller, the clock with its CMOS, and a diskette adapter. For the tests only, as PcBench
// is. The other chips catch up with the CPU after every instruction, which is close enough here.
template <template <class> class Cpu>
class AtBench {
public:
  static constexpr int kClockHz = 6'000'000;

  AtBench(int base_kilobytes, int extended_kilobytes, bool diskette)
      : cpu(*this), memory(std::size_t{1} << 24, 0xFF), base_(static_cast<std::uint32_t>(base_kilobytes) << 10),
        extended_(static_cast<std::uint32_t>(extended_kilobytes) << 10) {
    std::fill_n(memory.begin(), base_, std::uint8_t{0});
    std::fill_n(memory.begin() + 0x100000, extended_, std::uint8_t{0});
    std::fill_n(memory.begin() + kVideo, 0x4000, std::uint8_t{0});
    pit_.gate(0, true);
    pit_.gate(1, true);
    set_options(base_kilobytes, extended_kilobytes, diskette);
    // A colour display, no lock, the board's RAM at 512K.
    controller.set_input_port(0xB0);
  }

  // The BIOS is in an even and an odd ROM, and shows up at the top of the first and the last megabyte.
  bool load(const char* even, const char* odd) {
    const std::vector<std::uint8_t> low = ibm_rom(even);
    const std::vector<std::uint8_t> high = ibm_rom(odd);
    if (low.size() != 0x8000 || high.size() != 0x8000) {
      return false;
    }
    for (std::size_t i = 0; i < low.size(); ++i) {
      memory[0xF0000 + i * 2] = memory[0xFF0000 + i * 2] = low[i];
      memory[0xF0001 + i * 2] = memory[0xFF0001 + i * 2] = high[i];
    }
    return true;
  }

  void insert(std::shared_ptr<devices::FluxDisk> disk) { diskette_.insert(std::move(disk)); }

  bool run_until(const std::string& text, std::uint64_t clocks) {
    const std::uint64_t end = cpu.cycles() + clocks;
    while (cpu.cycles() < end) {
      for (int i = 0; i < 20000; ++i) {
        step();
      }
      if (screen().find(text) != std::string::npos) {
        return true;
      }
    }
    return false;
  }
  void step() {
    cpu.step();
    if (cpu.cycles() - done_ >= 8) {
      catch_up();
    }
  }

  [[nodiscard]] std::string screen() const { return joined(text_page(memory.data() + kVideo, 80, 25)); }

  // ---- the CPU's bus ----
  devices::X86Page page(std::uint32_t address) {
    const std::uint32_t target = gated(address);
    if (is_ram(target)) {
      return {memory.data() + target, memory.data() + target, 1};
    }
    if (is_rom(target)) {
      return {memory.data() + target, nullptr, 1};
    }
    return {};
  }
  std::uint8_t read8(std::uint32_t address) { return memory[map(address)]; }
  std::uint16_t read16(std::uint32_t address) {
    return static_cast<std::uint16_t>(read8(address) | (read8(address + 1) << 8));
  }
  std::uint32_t read32(std::uint32_t address) {
    return read16(address) | (static_cast<std::uint32_t>(read16(address + 2)) << 16);
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    const std::uint32_t target = map(address);
    if (is_ram(target) || (target >= kVideo && target < kVideo + 0x4000)) {
      memory[target] = value;
    }
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    write8(address, static_cast<std::uint8_t>(value));
    write8(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  void write32(std::uint32_t address, std::uint32_t value) {
    write16(address, static_cast<std::uint16_t>(value));
    write16(address + 2, static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t in8(std::uint16_t port) {
    cpu.stall(kPortWaits);
    catch_up();
    return port_read(port);
  }
  std::uint16_t in16(std::uint16_t port) {
    return static_cast<std::uint16_t>(in8(port) | (in8(static_cast<std::uint16_t>(port + 1)) << 8));
  }
  std::uint32_t in32(std::uint16_t port) {
    return in16(port) | (static_cast<std::uint32_t>(in16(static_cast<std::uint16_t>(port + 2))) << 16);
  }
  void out8(std::uint16_t port, std::uint8_t value) {
    cpu.stall(kPortWaits);
    catch_up();
    port_write(port, value);
  }
  void out16(std::uint16_t port, std::uint16_t value) {
    out8(port, static_cast<std::uint8_t>(value));
    out8(static_cast<std::uint16_t>(port + 1), static_cast<std::uint8_t>(value >> 8));
  }
  void out32(std::uint16_t port, std::uint32_t value) {
    out16(port, static_cast<std::uint16_t>(value));
    out16(static_cast<std::uint16_t>(port + 2), static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t interrupt_acknowledge() {
    std::uint8_t vector = 0;
    for (int pulse = 0; pulse < 2; ++pulse) {
      vector = pic_.inta();
      if (pic_.cascade() == 2) {
        vector = slave_pic_.inta();
      }
    }
    update_interrupt();
    return vector;
  }
  void shutdown() { reset_requested_ = true; }

  // ---- DMA, for the 8-bit controller ----
  std::uint8_t dma_memory_read(int channel, std::uint32_t address) { return read8(dma_address(channel, address)); }
  void dma_memory_write(int channel, std::uint32_t address, std::uint8_t value) {
    write8(dma_address(channel, address), value);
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

  Cpu<AtBench> cpu;
  std::vector<std::uint8_t> memory;
  devices::I8042 controller;
  devices::Mc146818 clock;
  std::vector<std::uint8_t> post_codes; // written to port 80h
  int resets = 0;                       // of the CPU alone, by the keyboard controller or a shutdown

private:
  static constexpr std::uint32_t kVideo = 0xB8000;
  static constexpr std::int64_t kTimerHz = 1'193'182;
  static constexpr int kPortWaits = 4;     // of an 8-bit port
  static constexpr int kRefreshClocks = 5; // that the bus is away for, 66,000 times a second

  [[nodiscard]] bool is_ram(std::uint32_t address) const {
    return address < base_ || (address >= 0x100000 && address < 0x100000 + extended_);
  }
  [[nodiscard]] static bool is_rom(std::uint32_t address) {
    return (address >= 0xF0000 && address < 0x100000) || address >= 0xFF0000;
  }
  [[nodiscard]] std::uint32_t gated(std::uint32_t address) const { return address & (a20_ ? 0xFFFFFFU : 0xEFFFFFU); }
  [[nodiscard]] std::uint32_t map(std::uint32_t address) const {
    const std::uint32_t target = gated(address);
    return target >= kVideo && target < kVideo + 0x8000 ? kVideo | (target & 0x3FFF) : target;
  }
  [[nodiscard]] std::uint32_t dma_address(int channel, std::uint32_t address) const {
    constexpr std::array<std::size_t, 4> kPages = {7, 3, 1, 2}; // 87h, 83h, 81h, 82h
    return (static_cast<std::uint32_t>(pages_[kPages[static_cast<std::size_t>(channel)]]) << 16) | (address & 0xFFFF);
  }

  // What IBM's setup program would have left in the CMOS.
  void set_options(int base_kilobytes, int extended_kilobytes, bool diskette) {
    std::array<std::uint8_t, devices::Mc146818::kRamSize> ram{};
    const auto put = [&ram](std::size_t reg, int value) { ram[reg - 14] = static_cast<std::uint8_t>(value); };
    put(0x10, diskette ? 0x10 : 0x00);       // a 360K drive as A
    put(0x14, 0x20 | (diskette ? 0x01 : 0)); // 80 columns of colour
    put(0x15, base_kilobytes & 0xFF);
    put(0x16, base_kilobytes >> 8);
    put(0x17, extended_kilobytes & 0xFF);
    put(0x18, extended_kilobytes >> 8);
    int sum = 0;
    for (std::size_t reg = 0x10; reg < 0x2E; ++reg) {
      sum += ram[reg - 14];
    }
    put(0x2E, sum >> 8);
    put(0x2F, sum & 0xFF);
    put(0x32, 0x19);
    clock.set_ram(ram);
    clock.set_address(0x0A);
    clock.write(0x26);
    clock.set_address(0x0B);
    clock.write(0x02);
  }

  void catch_up() {
    const auto clocks = static_cast<int>(cpu.cycles() - done_);
    done_ = cpu.cycles();
    timer_phase_ += clocks * kTimerHz;
    while (timer_phase_ >= kClockHz) {
      timer_phase_ -= kClockHz;
      const bool refresh = pit_.output(1);
      pit_.clock(0);
      pit_.clock(1);
      pit_.clock(2);
      pic_.set_request(0, pit_.output(0));
      if (!refresh && pit_.output(1)) {
        refresh_toggle_ = !refresh_toggle_;
        cpu.stall(kRefreshClocks);
      }
    }
    microsecond_phase_ += clocks;
    if (microsecond_phase_ >= kClockHz / 1'000'000) {
      const int microseconds = microsecond_phase_ / (kClockHz / 1'000'000);
      microsecond_phase_ %= kClockHz / 1'000'000;
      clock.advance(microseconds);
      controller.advance(microseconds);
    }
    diskette_.clock(clocks);
    dma_.set_dreq(2, diskette_.dreq());
    if (dma_.active()) {
      run_dma();
    }
    pic_.set_request(1, controller.keyboard_interrupt());
    pic_.set_request(6, diskette_.interrupt());
    slave_pic_.set_request(0, clock.irq());
    if (controller.take_reset() || reset_requested_) {
      reset_requested_ = false;
      ++resets;
      cpu.reset();
      cpu.flush_pages();
    }
    if (controller.a20() != a20_) {
      a20_ = controller.a20();
      cpu.flush_pages();
    }
    update_interrupt();
  }
  // The CPU gives the bus away between instructions here, and waits for it.
  void run_dma() {
    int clocks = 0;
    do {
      dma_.set_hlda(dma_.hrq());
      dma_.clock(*this);
      dma_.set_dreq(2, diskette_.dreq());
      ++clocks;
    } while (dma_.hrq() && clocks < 1000);
    dma_.set_hlda(false);
    cpu.stall(clocks * 2);
  }
  void update_interrupt() {
    pic_.set_request(2, slave_pic_.interrupt());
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
    if (port < 0x70) {
      if ((port & 1) != 0) {
        return static_cast<std::uint8_t>((port_b_ & 0x0F) | (refresh_toggle_ ? 0x10 : 0) | (pit_.output(2) ? 0x20 : 0));
      }
      return (port & 4) != 0 ? controller.read_status() : controller.read_data();
    }
    if (port < 0x80) {
      return (port & 1) != 0 ? clock.read() : std::uint8_t{0xFF};
    }
    if (port < 0xA0) {
      return pages_[port & 15];
    }
    if (port < 0xC0) {
      const std::uint8_t value = slave_pic_.read(port & 1);
      update_interrupt();
      return value;
    }
    if (port < 0xE0) {
      return dma16_.read((port >> 1) & 15);
    }
    if (port == 0x3DA) { // display enable and vertical retrace, roughly
      const std::uint64_t line = cpu.cycles() / 381;
      const bool retrace = line % 262 >= 224;
      const bool blank = retrace || cpu.cycles() % 381 >= 267;
      return static_cast<std::uint8_t>(0xF0 | (retrace ? 8 : 0) | (blank ? 1 : 0));
    }
    if (port == 0x3F1) {
      return 0x50; // the AT's combined diskette and fixed disk adapter, which the BIOS looks for
    }
    if (port >= 0x3F0 && port < 0x3F7) {
      return diskette_.read(port & 7);
    }
    if (port == 0x3F7) {
      return 0; // a 40-track drive has no disk change line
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
    } else if (port < 0x60) {
      pit_.write(port & 3, value);
    } else if (port < 0x70) {
      if ((port & 1) != 0) {
        port_b_ = value;
        pit_.gate(2, (value & 0x01) != 0);
      } else if ((port & 4) != 0) {
        controller.write_command(value);
      } else {
        controller.write_data(value);
      }
    } else if (port < 0x80) {
      if ((port & 1) != 0) {
        clock.write(value);
      } else {
        clock.set_address(value & 0x3F);
      }
    } else if (port < 0xA0) {
      pages_[port & 15] = value;
      if (port == 0x80) {
        post_codes.push_back(value);
      }
    } else if (port < 0xC0) {
      slave_pic_.write(port & 1, value);
    } else if (port < 0xE0) {
      dma16_.write((port >> 1) & 15, value);
    } else if (port == 0x3D4) {
      crtc_index_ = value;
    } else if (port == 0x3D5) {
      crtc_[crtc_index_ & 31] = value;
    } else if (port >= 0x3F0 && port < 0x3F7) {
      diskette_.write(port & 7, value);
    }
    update_interrupt();
  }

  std::uint32_t base_, extended_;
  DisketteAdapter diskette_{kClockHz};
  devices::I8237A<> dma_;
  devices::I8237A<std::uint16_t> dma16_;
  devices::I8253 pit_{devices::I8253::Part::k8254};
  devices::I8259 pic_;
  devices::I8259 slave_pic_{false};
  std::array<std::uint8_t, 16> pages_{};
  std::array<std::uint8_t, 32> crtc_{};
  std::uint8_t crtc_index_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint64_t done_ = 0;
  std::int64_t timer_phase_ = 0;
  int microsecond_phase_ = 0;
  bool refresh_toggle_ = false;
  bool a20_ = true;
  bool reset_requested_ = false;
};

} // namespace vitrine::x86_tests
