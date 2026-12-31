// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/cpu/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/w65816/w65816.h"
#include "devices/video/snes_ppu/snes_beam.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Super Nintendo's processor chip, the S-CPU (Ricoh 5A22, its second version): a 65C816 with eight channels of DMA,
// which can also give the picture chips new values on every line, a multiplier and divider, two timers on the beam, the
// refresh of the memory, and the shift registers that read the controllers.
//
// Time is in clocks of the crystal, two at a time. Bus provides, called directly:
//
//   std::uint8_t read(std::uint32_t address, std::uint8_t open);  // without the chip's own registers
//   void write(std::uint32_t address, std::uint8_t value);
//   void advance(int clocks);          // after each step; the time that has passed
//   void begin_line(int line);
//   int end_line();                    // the first after the picture
//   bool interlaced();
//   bool cartridge_interrupt();
//   void latch_pads(bool on);
//   unsigned read_pad(int port);       // the next two bits
//   void set_io_port(std::uint8_t before, std::uint8_t now);
template <class Bus>
class SCpu {
public:
  SCpu(Bus& bus, bool pal) : bus_(bus), cpu_(*this), beam_(pal) { reset(); }

  void power_on();
  void reset();
  // One instruction, or an interrupt's beginning.
  void execute();

  [[nodiscard]] W65816<SCpu>& core() { return cpu_; }
  [[nodiscard]] const SnesBeam& beam() const { return beam_; }
  // The lines to the controllers, the second port's to the picture chips as well.
  [[nodiscard]] std::uint8_t io_port() const { return io_port_; }
  [[nodiscard]] bool fast_memory() const { return fast_; }
  // Where the latest access went, a cartridge's own processor may have to wait for it.
  [[nodiscard]] std::uint32_t bus_address() const { return bus_address_; }
  // The memory isn't free while it is refreshed; some cartridges look.
  [[nodiscard]] bool refreshing() const { return refresh_active_; }

  void sync_state(emu::StateArchive& archive);

  // ---- for the 65C816 ----
  std::uint8_t read(std::uint32_t address, W65816Read kind);
  void write(std::uint32_t address, std::uint8_t value);
  void internal(std::uint32_t address);

private:
  static constexpr int kPadsDone = 33;
  static constexpr int kPadsTime = 128;
  static constexpr int kLinesAt = 1104; // of a line, when its DMA begins
  static constexpr int kChannels = 8;

  struct Channel {
    bool on = false;
    bool on_lines = false; // HDMA
    // DMAPx
    std::uint8_t mode = 7;
    bool fixed = true;
    bool down = true;
    bool unused = true;
    bool indirect = true;
    bool to_memory = true;
    std::uint8_t target = 0xFF;
    std::uint16_t source = 0xFFFF;
    std::uint8_t source_bank = 0xFF;
    std::uint16_t size = 0xFFFF; // or where the values are
    std::uint8_t indirect_bank = 0xFF;
    std::uint16_t table = 0xFFFF;
    std::uint8_t lines = 0xFF;
    std::uint8_t unknown = 0xFF;
    bool finished = false;
    bool transfers = false;

    [[nodiscard]] bool active() const { return on_lines && !finished; }
  };

  // ---- time ----
  void step(int clocks);
  [[nodiscard]] bool is_quiet(int clocks) const;
  [[nodiscard]] int quiet_clocks() const;
  void begin_line();
  void refresh();
  [[nodiscard]] int dma_phase() const { return static_cast<int>(clock_ & 7); }
  [[nodiscard]] int cycle_clocks(std::uint32_t address) const;
  void begin_cycle(int clocks);
  void end_cycle();

  // ---- interrupts ----
  void poll_nmi();
  void poll_irq();
  void write_enables(std::uint8_t value);
  bool read_nmi_flag();
  bool read_irq_flag();

  // ---- DMA ----
  void run_dma();
  [[nodiscard]] bool lines_requested() const;
  [[nodiscard]] bool any_on() const;
  [[nodiscard]] bool any_on_lines() const;
  void step_dma(int clocks);
  void run_channels();
  void set_up_lines();
  void run_lines();
  void transfer(Channel& channel, std::uint32_t address, unsigned index);
  void reload(Channel& channel, bool last);
  std::uint8_t read_for_dma(std::uint32_t address);
  void write_for_dma(std::uint32_t address, std::uint8_t value);

  // ---- the registers ----
  [[nodiscard]] static bool is_own(std::uint32_t address);
  std::uint8_t read_bus(std::uint32_t address);
  void write_bus(std::uint32_t address, std::uint8_t value);
  std::uint8_t read_register(std::uint32_t address);
  void write_register(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_channel(std::uint32_t address) const;
  void write_channel(std::uint32_t address, std::uint8_t value);
  void set_dot_time(unsigned dot);
  void step_arithmetic();
  void step_pads();
  void latch_pads();

  Bus& bus_;
  W65816<SCpu> cpu_;
  SnesBeam beam_;
  std::int64_t clock_ = 0;
  std::int64_t quiet_until_ = 0; // nothing but time passes until then; not in the state, as it is found again
  std::uint8_t open_ = 0;        // what the bus had last
  std::uint32_t bus_address_ = 0;
  bool reset_due_ = true;

  // ---- of the line ----
  std::int32_t refresh_at_ = 0;
  bool refreshed_ = false;
  bool refresh_active_ = false;
  std::int32_t set_up_at_ = 0;
  bool set_up_done_ = false;
  bool lines_done_ = true;

  // ---- interrupts ----
  bool nmi_enabled_ = false;
  bool nmi_valid_ = false;
  bool nmi_line_ = false;
  bool nmi_held_ = false;
  bool nmi_due_ = false;
  bool dot_irq_ = false;
  bool line_irq_ = false;
  bool irq_valid_ = false;
  bool irq_line_ = false;
  bool irq_held_ = false;
  bool irq_due_ = false;
  bool locked_ = false; // the next cycle doesn't see them yet
  std::int32_t dot_time_ = 0;
  std::int32_t line_time_ = 0;

  // ---- DMA ----
  std::array<Channel, kChannels> channels_{};
  bool dma_active_ = false;
  bool dma_pending_ = false;
  bool lines_pending_ = false;
  bool lines_run_ = false;    // a line's transfers, and not the picture's preparation
  bool transferring_ = false; // only within an instruction
  std::int32_t dma_clocks_ = 0;
  std::int32_t cycle_ = 6;

  // ---- the rest ----
  std::uint8_t io_port_ = 0xFF;
  bool fast_ = false;
  std::uint8_t factor_ = 0xFF;
  std::uint16_t dividend_ = 0xFFFF;
  std::uint16_t quotient_ = 0;
  std::uint16_t product_ = 0; // or the remainder
  std::uint32_t shift_ = 0;
  std::uint8_t multiply_left_ = 0;
  std::uint8_t divide_left_ = 0;

  bool read_pads_ = false;
  bool strobe_ = false;      // the program's
  bool pads_strobe_ = false; // its own
  std::int32_t pads_step_ = kPadsDone;
  std::array<std::uint8_t, 2> pad_bits_{};
  std::array<std::uint16_t, 4> pads_{};
};

} // namespace vitrine::devices

#include "devices/soc/s_cpu/s_cpu.inl"
