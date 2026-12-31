// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/saturn/sound_board.h"

#include "Moira.h"

#include <algorithm>
#include <cstdint>
#include <utility>

// Moira is built in this namespace, which only this file uses.
namespace vitrine::cores::saturnsound {

using devices::Scsp;

class Processor final : public Moira {
public:
  explicit Processor(Scsp& chip) : chip_(chip) {}

  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops a 68000 (MC68000 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
    if (std::exchange(restarts_, false)) {
      restart();
    }
  }
  void restart() {
    forget_interrupts();
    reset();
    look_at_interrupts();
  }
  // Its reset output is wired to its own reset input: "OutRun" starts its next sound program with this instruction.
  void reset_line_pulled() { restarts_ = true; }
  void look_at_interrupts() {
    if (const unsigned level = chip_.interrupt_level(); level != level_) {
      level_ = level;
      setIPL(static_cast<std::uint8_t>(level));
    }
  }
  void forget_interrupts() {
    level_ = 0;
    setIPL(0);
  }

  // 000000h: the memory; 100000h: the SCSP.
  [[nodiscard]] std::uint16_t bus_read(std::uint32_t address) const {
    address &= 0xFFFFFE;
    if (address < Scsp::kMemory) {
      const auto memory = chip_.memory();
      return static_cast<std::uint16_t>(memory[address] << 8 | memory[address + 1]);
    }
    return address >= kChip && address < kChip + kChipSize ? chip_.read(address & (kChipSize - 1)) : std::uint16_t{0};
  }
  void bus_write(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
    address &= 0xFFFFFE;
    if (address < Scsp::kMemory) {
      const auto memory = chip_.memory();
      if ((mask & 0xFF00) != 0) {
        memory[address] = static_cast<std::uint8_t>(value >> 8);
      }
      if ((mask & 0xFF) != 0) {
        memory[address + 1] = static_cast<std::uint8_t>(value);
      }
    } else if (address >= kChip && address < kChip + kChipSize) {
      chip_.write(address & (kChipSize - 1), value, mask);
      look_at_interrupts();
    }
  }

  unsigned level_ = 0;

private:
  static constexpr std::uint32_t kChip = 0x100000, kChipSize = 0x1000;

  Scsp& chip_;
  bool restarts_ = false; // only within an instruction
};

namespace {

struct CpuArchive {
  emu::StateArchive& archive;

  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

Processor& board(const Moira& cpu) { return const_cast<Processor&>(static_cast<const Processor&>(cpu)); }

} // namespace

std::uint8_t Moira::read8(std::uint32_t address) const {
  const std::uint16_t word = board(*this).bus_read(address);
  return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  board(*this).bus_write(address, static_cast<std::uint16_t>(value << 8 | value),
                         (address & 1) != 0 ? std::uint16_t{0xFF} : std::uint16_t{0xFF00});
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const {
  board(*this).bus_write(address, value, 0xFFFF);
}
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}

#define VITRINE_MOIRA_HOST_DID_EXECUTE_INSTRUCTION
void Moira::didExecute(const char*, Instr instruction, Mode, Size, u16) {
  if (instruction == Instr::RESET) {
    board(*this).reset_line_pulled();
  }
}

#include "moira_hooks.h"

} // namespace vitrine::cores::saturnsound

namespace vitrine::cores::saturn {

class SoundBoard::Processor {
public:
  explicit Processor(devices::Scsp& chip) : cpu(chip) {}

  saturnsound::Processor cpu;
  std::int64_t until = 0; // its cycles, by the SCSP's time
};

SoundBoard::SoundBoard() : cpu_(std::make_unique<Processor>(chip_)) {}
SoundBoard::~SoundBoard() = default;

void SoundBoard::power_on() {
  std::ranges::fill(chip_.memory(), std::uint8_t{0});
  reset();
}

void SoundBoard::reset() {
  running_ = false;
  chip_.reset();
}

void SoundBoard::set_running(bool on) {
  if (on && !running_) {
    cpu_->cpu.restart();
    cpu_->until = cpu_->cpu.getClock();
  }
  running_ = on;
}

bool SoundBoard::step() {
  constexpr int kCycles = 8;
  const bool sample = chip_.step();
  if (running_) {
    saturnsound::Processor& cpu = cpu_->cpu;
    cpu.look_at_interrupts();
    cpu_->until += kCycles;
    while (cpu.getClock() < cpu_->until) {
      cpu.execute_instruction();
    }
  }
  return sample;
}

void SoundBoard::sync_state(emu::StateArchive& archive) {
  archive.section("saturn_sound", 1, [&] {
    saturnsound::CpuArchive adapter{archive};
    cpu_->cpu.serialize(adapter);
    archive.sync("level", cpu_->cpu.level_);
    archive.sync("until", cpu_->until);
    archive.sync("running", running_);
    chip_.sync_state(archive);
  });
}

} // namespace vitrine::cores::saturn
