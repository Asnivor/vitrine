// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Hardware/Datacorder/DatacorderDevice.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/hardware/datacorder.h"

#include "cores/zxspectrum/machine/spectrum_base.h"

namespace vitrine::cores::zx {

namespace {
constexpr int TAPE_BIT = 0x40;
}

Datacorder::Datacorder(SpectrumBase& machine, bool auto_play)
    : machine_(machine), deck_(*this, machine.ula().clock_speed / 3'500'000.0), auto_play_(auto_play) {}

void Datacorder::load(std::vector<devices::TapeBlock> blocks) {
  deck_.load(std::move(blocks));
  deck_.set_current_block(0);
}

void Datacorder::eject() { deck_.eject(); }

std::int64_t Datacorder::total_cycles() const { return machine_.cpu().TotalExecutedCycles; }
bool Datacorder::is_48k_mode() const { return machine_.is_in_48k_mode(); }

void Datacorder::feed_beeper(bool ear_level) {
  machine_.tape_beeper_.set_level(machine_.synth_, static_cast<std::uint32_t>(machine_.current_frame_cycle()), ear_level);
}

// (The deck notifies even with no tape in it, e.g. on reset; those are not news.)
void Datacorder::notify_play() {
  accel_.reset();
  machine_.accel_pending_ = false;
  if (loaded()) {
    machine_.message("Tape playing");
  }
}
void Datacorder::notify_stop() {
  accel_.reset();
  machine_.accel_pending_ = false;
  if (loaded()) {
    machine_.message("Tape stopped");
  }
}
void Datacorder::notify_rewind() {
  if (loaded()) {
    machine_.message("Tape rewound");
  }
}
void Datacorder::notify_next_block(const std::string& info) { machine_.message("Next block " + info); }
void Datacorder::notify_prev_block(const std::string& info) { machine_.message("Previous block " + info); }
void Datacorder::notify_stopped_auto() { machine_.message("Tape stopped (auto)"); }

// A loader polls the EAR bit in a tight loop: the same PC, a short interval, and exactly one
// register stepping by one (its counter). Sixteen of those in a row start the tape.
void Datacorder::monitor_read() {
  auto& cpu = machine_.cpu();
  const std::int64_t cycle = cpu.TotalExecutedCycles;
  const int delta = static_cast<int>(cycle - last_in_cycle_);
  last_in_cycle_ = cycle;
  using C = Cpu;
  const std::array<std::uint16_t, 7> regs{cpu.Regs[C::A], cpu.Regs[C::B], cpu.Regs[C::C], cpu.Regs[C::D],
                                          cpu.Regs[C::E], cpu.Regs[C::H], cpu.Regs[C::L]};
  if (delta > 0 && delta < 96 && cpu.RegPC == monitor_last_pc_ && monitor_have_regs_) {
    int changed = 0, diff = 0;
    for (std::size_t i = 0; i < regs.size(); ++i) {
      if (monitor_last_regs_[i] != regs[i]) {
        diff = monitor_last_regs_[i] - regs[i];
        ++changed;
      }
    }
    if (changed == 1 && (diff == 1 || diff == -1)) {
      if (++monitor_count_ >= 16 && auto_play_) {
        if (!playing()) {
          play();
          machine_.message("Tape playing (auto)");
        }
        monitor_timeout_ = monitor_frames();
      }
    } else {
      monitor_count_ = 0;
    }
  }
  monitor_last_regs_ = regs;
  monitor_have_regs_ = true;
  monitor_last_pc_ = cpu.RegPC;
}

// How many frames without a loader's tight polling stop the tape: a second. LD-BYTES itself waits that long, looking at
// nothing, once it has seen a first edge, so the TS2068's shorter frames need more of them.
int Datacorder::monitor_frames() const { return machine_.type() == MachineType::TimexTS2068 ? 62 : 50; }

void Datacorder::auto_stop() {
  if (!playing() || !auto_play_) {
    return;
  }
  stop();
  machine_.message("Tape stopped (auto)");
}

void Datacorder::monitor_frame() {
  if (!playing() || !auto_play_) {
    return;
  }
  const auto& blocks = deck_.blocks();
  const int index = deck_.current_block();
  if (index < 0 || index >= static_cast<int>(blocks.size())) {
    return;
  }
  const auto& block = blocks[static_cast<std::size_t>(index)];
  const bool recording = block.type == devices::TapeBlockType::CswRecording || block.type == devices::TapeBlockType::WavRecording;
  if (blocks.size() > 1 || !recording) {
    --monitor_timeout_;
  }
  const bool pause = block.type == devices::TapeBlockType::Pause || block.type == devices::TapeBlockType::PzxPause;
  if (monitor_timeout_ < 0) {
    if (!pause) {
      auto_stop();
    }
    return;
  }
  const std::int64_t diff = machine_.cpu().TotalExecutedCycles - last_in_cycle_;
  if (pause) {
    return;
  }
  const int timeout = ((machine_.ula().frame_length() * 50) / 1000) * block.pause_ms;
  if (timeout == 0 || blocks.size() == 1 || recording) {
    return;
  }
  if (diff >= static_cast<std::int64_t>(timeout) * 2) {
    auto_stop();
    deck_.reset_last_cycle_to_now();
  }
}

bool Datacorder::read_port(std::uint16_t, int& result) {
  if (playing()) {
    const auto cycle = machine_.cpu().TotalExecutedCycles;
    deck_.ear_bit(cycle);
    // not while an RZX recording plays or records: its port reads and fetch counts are the record
    if (accelerate_ && machine_.rzx_mode == SpectrumBase::RzxMode::Off) {
      const auto pc = machine_.cpu().reg16(Cpu::PCl, Cpu::PCh);
      accel_.on_ear_read(machine_, deck_, cycle, pc);
      machine_.accel_pending_ = accel_.pending();
      if (accel_.pending()) {
        // an edge taken: a loader is loading. (Auto-stop counts on its tight polling, which the
        // acceleration has just cut short, so it would stop the tape part way through a block.)
        monitor_timeout_ = monitor_frames();
      }
    }
  }
  if (deck_.ear_level()) {
    result |= TAPE_BIT;
  } else {
    result &= ~TAPE_BIT;
  }
  // ZXHawk monitors twice when the tape is stopped (and the second, at the same cycle, never
  // counts): kept, as it decides when auto-play starts.
  const bool disk_busy = machine_.disk() != nullptr && machine_.disk()->loaded();
  if (!playing() && !disk_busy) {
    monitor_read();
  }
  if (!disk_busy) {
    monitor_read();
  }
  return true;
}

bool Datacorder::write_port(std::uint16_t, std::uint8_t value) {
  deck_.record_level((value & 0x08) != 0, total_cycles());  // MIC, while recording
  if (!playing()) {
    // With no tape signal, the EAR input reads the ULA's own output: MIC, speaker and EAR share one
    // pin. Speaker on (bit 4) is ~3.6 V, well above the EAR threshold; MIC alone (bit 3) is ~0.7 V,
    // right at it (Ferranti measured 0.74 V, and an EAR threshold between 0.5 V and 1 V), so it reads
    // high on an Issue 2 board and low on an Issue 3 one, through their different resistors. See
    // docs/ferranti-ula.md, section 3.7.
    const auto type = machine_.type();
    const bool issue2 = machine_.config().issue2 && (type == MachineType::ZX16 || type == MachineType::ZX48);
    deck_.set_ear_level((value & (issue2 ? 0x18 : 0x10)) != 0);
  }
  return true;
}

void Datacorder::sync_state(emu::StateArchive& ar) {
  ar.section("Datacorder", 5, [&] {
    deck_.sync_state(ar);
    ar.sync("last_in_cycle", last_in_cycle_);
    ar.sync("monitor_count", monitor_count_);
    ar.sync("monitor_timeout", monitor_timeout_);
    ar.sync("monitor_last_pc", monitor_last_pc_);
    ar.sync_array("monitor_last_regs", std::span(monitor_last_regs_));
    ar.sync("monitor_have_regs", monitor_have_regs_);
    if (ar.section_version() >= 3) {  // loader acceleration
      accel_.sync_state(ar);
    } else {
      if (ar.section_version() == 2) {  // the first acceleration's fields, read and dropped
        int mode = 0, block = 0, position = 0;
        std::uint16_t pc = 0;
        bool pending = false, long_pulse = false, level = false;
        ar.sync("accel_mode", mode);
        ar.sync("accel_pc", pc);
        ar.sync("accel_last_block", block);
        ar.sync("accel_last_position", position);
        ar.sync("accel_pending", pending);
        ar.sync("accel_long", long_pulse);
        ar.sync("accel_level", level);
      }
      accel_.reset();
    }
    machine_.accel_pending_ = accel_.pending();
  });
}

} // namespace vitrine::cores::zx
