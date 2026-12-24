// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/cdp1802_debug.h"
#include "cores/shared/cdp1802_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/cdp1802/cdp1802.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

// What every CDP1802 machine here has: the CPU, a cassette recorder on one of its flag lines, the debugger and the
// media bay. The machine derives from it, names itself as `Machine`, and has these, public because the bus below calls
// them:
//
//   static constexpr int kTapeFlag;                  // the flag line the recorder is on (0 to 3)
//   void bus_cycle(devices::Cdp1802State state);     // the start of each machine cycle: the video chip's
//   std::uint8_t peek(std::uint16_t); void poke(std::uint16_t, std::uint8_t);   // for the debugger: no side effects
//   std::uint8_t read_memory(std::uint16_t); void write_memory(std::uint16_t, std::uint8_t);
//   std::uint8_t read_port(int); void write_port(int, std::uint8_t);
//   std::uint8_t dma_in(); void dma_out(std::uint8_t);
//   bool dma_in_request(); bool dma_out_request(); bool interrupt_request();
//   bool read_flag(int line);                        // true when pulled low
//   void q_changed(bool level);
//
// The machine's clock is the CPU's.
template <class Machine>
class CosmacMachine : public MachineBase {
protected:
  struct Link {
    Machine* machine_;

    void machine_cycle(devices::Cdp1802State state) { machine_->bus_cycle(state); }
    void instruction_start(std::uint16_t pc, bool interrupt) {
      CosmacMachine& base = *machine_;
      if (base.accelerate_ && base.cassette_.playing()) {
        base.tape_skip_.at_instruction(base.cpu_, base.cassette_.deck(), base.clock_, pc,
                                       [this](std::uint16_t address) { return machine_->peek(address); });
      }
      base.debug_.instruction(pc, interrupt);
    }
    std::uint8_t fetch(std::uint16_t address) { return machine_->read_memory(address); }
    std::uint8_t read(std::uint16_t address) {
      CosmacMachine& base = *machine_;
      base.debug_.ram_access(address, false);
      return machine_->read_memory(address);
    }
    void write(std::uint16_t address, std::uint8_t value) {
      CosmacMachine& base = *machine_;
      base.debug_.ram_access(address, true);
      base.tape_skip_.wrote(address, value);
      machine_->write_memory(address, value);
    }
    std::uint8_t input(int port) { return machine_->read_port(port); }
    void output(int port, std::uint8_t value) {
      CosmacMachine& base = *machine_;
      base.debug_.port_write(port, value);
      base.tape_skip_.wrote(static_cast<std::uint16_t>(port), value);
      machine_->write_port(port, value);
    }
    std::uint8_t dma_in() { return machine_->dma_in(); }
    void dma_out(std::uint8_t value) { machine_->dma_out(value); }
    bool dma_in_request() { return machine_->dma_in_request(); }
    bool dma_out_request() { return machine_->dma_out_request(); }
    bool interrupt_request() { return machine_->interrupt_request(); }
    bool flag(int line) {
      CosmacMachine& base = *machine_;
      if (line == Machine::kTapeFlag && base.accelerate_ && base.cassette_.playing()) {
        base.tape_skip_.at_read(base.cpu_, base.cassette_.deck(), base.clock_);
      }
      return machine_->read_flag(line);
    }
    void q_changed(bool level) { machine_->q_changed(level); }
  };
  using Cpu = devices::Cdp1802<Link>;

  static constexpr int kClocksPerCycle = Cpu::kClocksPerCycle;

  CosmacMachine(Machine& machine, const std::string& name, int clock_hz, int frame_clocks,
                std::vector<std::string> tape_types, Cassette::Reader reader)
      : MachineBase(name, clock_hz, frame_clocks), link_{&machine}, cpu_(link_),
        cassette_(std::move(tape_types), std::move(reader), clock_, clock_hz), tape_skip_(clock_hz / kLoaderWindow),
        debug_(
            cpu_, [&machine](std::uint16_t address) { return machine.peek(address); }, clock_),
        bus_([&machine](std::uint16_t address) { return machine.peek(address); },
             [&machine](std::uint16_t address, std::uint8_t value) { machine.poke(address, value); }) {}

  // The services all of them offer. Call it once the machine's slots are attached and its own domains are in.
  void offer_common() {
    offer<emu::MediaBay>(bay_);
    offer<emu::TapeDeckStatus>(cassette_);
    offer<emu::DriveLight>(cassette_);
    offer_debugger(debug_);
  }

  void run_cpu() {
    while (frame_cycle_ < frame_cycles_) {
      cpu_.cycle();
      advance_clock(kClocksPerCycle);
    }
  }

  // The recorder's output through its comparator: true while it is below the middle, which pulls the flag low.
  [[nodiscard]] bool tape_low() { return cassette_.playing() && !cassette_.ear(); }

  void sync_common(emu::StateArchive& archive) {
    sync_base(archive);
    cpu_.sync_state(archive);
    cassette_.sync_state(archive);
    tape_skip_.sync_state(archive);
  }

  Link link_;
  Cpu cpu_;
  Cassette cassette_;
  Cdp1802TapeSkip tape_skip_;
  Cdp1802Debug<Cpu> debug_;
  BusDomain bus_;
  SlotBay bay_;
  bool accelerate_ = true;

private:
  static constexpr int kLoaderWindow = 50; // a delay loop within a fiftieth of a second of a wait is the loader's
};

} // namespace vitrine::cores
