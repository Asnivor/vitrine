// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/sound/es5503.cpp, es5503.h (version 3.1)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/es5503/es5503.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// The volume multiplier is analogue: nothing gets through below a soft knee near 22, the level rises a little faster
// than the register above it, and a trace of the sample leaks through inverted. These are MAME's figures, measured on
// an Apple IIGS: level = (k(volume) * s - 0.0042) * 65280, with k(v) = (2.77 * ln(1 + e^((v - 22.1) / 2.77)))^1.104
// and s chosen so that volume 255 gives 65280. A table, so that no floating-point arithmetic touches the state.
constexpr std::array<std::int32_t, 256> kVolumeLevels{
    // clang-format off
    0, -274, -274, -274, -274, -274, -273, -273, -272, -272, -270, -268, -266, -261, -255, -246,
    -233, -215, -189, -152, -103, -38, 45, 147, 269, 409, 567, 740, 925, 1120, 1324, 1534,
    1749, 1969, 2193, 2419, 2648, 2880, 3113, 3348, 3585, 3823, 4063, 4304, 4547, 4790, 5035, 5280,
    5527, 5775, 6024, 6273, 6524, 6775, 7028, 7281, 7535, 7789, 8045, 8301, 8558, 8816, 9074, 9333,
    9592, 9853, 10114, 10375, 10637, 10900, 11163, 11427, 11692, 11957, 12222, 12488, 12755, 13022, 13290, 13558,
    13827, 14096, 14365, 14635, 14906, 15177, 15448, 15720, 15992, 16265, 16538, 16812, 17086, 17360, 17635, 17910,
    18186, 18462, 18738, 19015, 19292, 19569, 19847, 20125, 20404, 20683, 20962, 21242, 21522, 21802, 22083, 22364,
    22645, 22926, 23208, 23491, 23773, 24056, 24339, 24623, 24907, 25191, 25475, 25760, 26045, 26330, 26616, 26902,
    27188, 27474, 27761, 28048, 28335, 28623, 28910, 29198, 29487, 29775, 30064, 30353, 30643, 30932, 31222, 31512,
    31803, 32093, 32384, 32675, 32967, 33258, 33550, 33842, 34135, 34427, 34720, 35013, 35306, 35600, 35893, 36187,
    36481, 36776, 37070, 37365, 37660, 37956, 38251, 38547, 38843, 39139, 39435, 39731, 40028, 40325, 40622, 40920,
    41217, 41515, 41813, 42111, 42409, 42708, 43006, 43305, 43605, 43904, 44203, 44503, 44803, 45103, 45403, 45704,
    46004, 46305, 46606, 46907, 47209, 47510, 47812, 48114, 48416, 48718, 49020, 49323, 49626, 49929, 50232, 50535,
    50839, 51142, 51446, 51750, 52054, 52358, 52663, 52968, 53272, 53577, 53882, 54188, 54493, 54799, 55105, 55410,
    55717, 56023, 56329, 56636, 56942, 57249, 57556, 57863, 58171, 58478, 58786, 59094, 59402, 59710, 60018, 60326,
    60635, 60943, 61252, 61561, 61870, 62180, 62489, 62799, 63108, 63418, 63728, 64038, 64348, 64659, 64969, 65280,
    // clang-format on
};

} // namespace

Es5503::Es5503(std::uint32_t clock, int channels) : clock_(clock), channels_(channels) {}

void Es5503::power_on() {
  oscillators_.fill({}); // dynamic registers that nothing has refreshed read as ones
  may_interrupt_ = true;
  for (Oscillator& oscillator : oscillators_) {
    oscillator.refreshed = slot_;
  }
  reset();
}

// The RES pin turns the scan off. The registers keep their values, but with nothing refreshing them they are soon lost.
void Es5503::reset() {
  enabled_ = 1;
  irq_active_ = false;
  interrupt_slot_ = 0;
  scan_ = kIdleScan;
  idle_ = 1;
  scan_off_ = true;
  bus_ = 0;
  mix_.fill(0);
  output_.fill(0);
}

std::uint8_t Es5503::sample_at(std::uint32_t address) const {
  return memory_.empty() ? 0 : memory_[address & (memory_.size() - 1)];
}

void Es5503::lose_stale_registers(int number) {
  Oscillator& oscillator = oscillators_[static_cast<std::size_t>(number)];
  const std::uint64_t lifetime = static_cast<std::uint64_t>(clock_ / kClocksPerSlot) * 3 / 2;
  if (slot_ - oscillator.refreshed > lifetime) {
    oscillator = {};
    oscillator.refreshed = slot_;
  }
}

void Es5503::play(int number, Oscillator& oscillator, std::uint8_t sample) {
  const auto level = static_cast<std::int32_t>(static_cast<std::int8_t>(sample ^ 0x80));
  const bool even = (number & 1) == 0;
  if (oscillator.mode() == Mode::Sync && !even) {
    // An odd oscillator in this mode is an amplitude modulator: silent, it sets the volume of the next one up.
    if (number + 1 < kOscillators && !oscillators_[static_cast<std::size_t>(number + 1)].halted()) {
      oscillators_[static_cast<std::size_t>(number + 1)].volume = sample;
    }
    return;
  }
  // The highest enabled oscillator stays on the output through the two refresh slots, so it is heard three times.
  const int slots = number == enabled_ - 1 ? 3 : 1;
  const auto channel = static_cast<std::size_t>((oscillator.control >> 4) & (channels_ - 1));
  mix_[channel] += level * kVolumeLevels[oscillator.volume] * slots;
}

bool Es5503::advance(int number, Oscillator& oscillator, Oscillator& partner, std::uint8_t sample) {
  const bool even = (number & 1) == 0;
  const std::uint32_t top = 1u << (17 + oscillator.resolution);
  oscillator.accumulator = (oscillator.accumulator & (top - 1)) + oscillator.frequency;
  if (sample == 0) { // a zero sample always stops it
    oscillator.control |= kHalt;
    return true;
  }
  if (oscillator.accumulator < top) {
    return false;
  }
  oscillator.accumulator &= top - 1;
  const bool partner_swapped = partner.halted() && partner.mode() == Mode::Swap;
  switch (oscillator.mode()) {
  case Mode::FreeRun:
    break;
  case Mode::OneShot:
    // An even oscillator goes on while its partner sits halted in swap mode.
    if (!even || !partner_swapped) {
      oscillator.control |= kHalt;
    }
    break;
  case Mode::Sync:
    if (even) { // it restarts itself and its partner
      oscillator.accumulator = 0;
      partner.accumulator = 0;
    }
    break;
  case Mode::Swap:
    oscillator.control |= kHalt;
    break;
  }
  return true;
}

void Es5503::visit(int number) {
  lose_stale_registers(number);
  Oscillator& oscillator = oscillators_[static_cast<std::size_t>(number)];
  Oscillator& partner = oscillators_[static_cast<std::size_t>(number ^ 1)];
  const bool even = (number & 1) == 0;
  const bool halted = oscillator.halted();
  const Mode mode = oscillator.mode();
  oscillator.refreshed = slot_;

  // One found halted in one-shot or swap mode is rewound a visit late, so the program starts it at the top of its
  // table; free-running and sync oscillators go on from where they stopped.
  if (oscillator.was_halted && (mode == Mode::OneShot || mode == Mode::Swap)) {
    oscillator.accumulator = 0;
  }
  oscillator.was_halted = halted;

  // The table's address: the pointer's high bits, then as many of the accumulator's as the table is long.
  const std::uint32_t length = 0x100u << oscillator.table_size;
  const std::uint32_t base = oscillator.table & ~(length - 1) & 0x1FF00;
  const int shift = 9 + oscillator.resolution - oscillator.table_size;
  bus_ = sample_at(base + ((oscillator.accumulator >> shift) & (length - 1))); // a halted oscillator reads too
  const std::uint8_t sample = bus_;
  if (sample != 0) {
    oscillator.data = sample; // the data register never takes a zero
  }

  bool ended = false;
  if (!halted) {
    if (sample != 0) {
      play(number, oscillator, sample);
    }
    ended = advance(number, oscillator, partner, sample);
  } else {
    ended = sample == 0; // one halted on a zero finds it again every time
    if (even && sample != 0 && partner.halted() && partner.mode() == Mode::Swap) {
      oscillator.control &= static_cast<std::uint8_t>(~kHalt); // a halted odd partner in swap mode keeps it running
    }
  }
  if (ended) {
    if ((oscillator.control & kInterruptEnable) != 0) {
      oscillator.interrupt_pending = true;
    }
    if (even && mode == Mode::Swap && oscillator.halted()) {
      partner.control &= static_cast<std::uint8_t>(~kHalt);
    }
  }
  // One request is presented at a time, and stands until register $E0 is read.
  if (oscillator.interrupt_pending && !irq_active_) {
    interrupt_oscillator_ = static_cast<std::uint8_t>(number);
    irq_active_ = true;
    interrupt_slot_ = slot_;
  }
}

void Es5503::end_round() {
  output_ = mix_;
  mix_.fill(0);
}

bool Es5503::run_slot() {
  bool ended = false;
  if (!scan_off_) {
    if (idle_ == 1) {
      idle_ = 2;
      scan_ = kIdleScan + 1;
    } else if (idle_ == 2) {
      idle_ = 0;
      scan_ = 0;
      end_round();
      ended = true;
      visit(scan_);
    } else if (scan_ == enabled_ - 1) {
      // The end is found by an equality comparison, so a scan already past it runs on to 31.
      idle_ = 1;
      scan_ = kIdleScan;
    } else {
      scan_ = static_cast<std::uint8_t>((scan_ + 1) & (kOscillators - 1));
      if (scan_ == 0) {
        end_round();
        ended = true;
      }
      visit(scan_);
    }
  }
  ++slot_;
  return ended;
}

std::uint8_t Es5503::peek(std::uint8_t address) const {
  const Oscillator& oscillator = oscillators_[address & 0x1F];
  switch (address >> 5) {
  case 0:
    return static_cast<std::uint8_t>(oscillator.frequency);
  case 1:
    return static_cast<std::uint8_t>(oscillator.frequency >> 8);
  case 2:
    return oscillator.volume;
  case 3:
    return oscillator.data;
  case 4:
    return static_cast<std::uint8_t>(oscillator.table >> 8);
  case 5:
    return oscillator.control;
  case 6:
    return static_cast<std::uint8_t>(0x80 | ((oscillator.table & 0x10000) != 0 ? 0x40 : 0) |
                                     (oscillator.table_size << 3) | oscillator.resolution);
  default:
    break;
  }
  switch (address) {
  case 0xE0:
    return static_cast<std::uint8_t>((interrupt_oscillator_ << 1) | 0x41 | (irq_active_ ? 0 : 0x80));
  case 0xE1:
    return static_cast<std::uint8_t>(((enabled_ - 1) << 1) | 0xC1);
  case 0xE2:
    return 0x80; // the A/D converter, with nothing on its input: the middle of its range
  default:
    return 0xFF;
  }
}

std::uint8_t Es5503::read(std::uint8_t address) {
  if (address < 0xE0) {
    lose_stale_registers(address & 0x1F);
  }
  const std::uint8_t value = peek(address);
  // A read in the slot that presents the request leaves it standing.
  if (address == 0xE0 && irq_active_ && interrupt_slot_ + 1 != slot_) {
    oscillators_[interrupt_oscillator_].interrupt_pending = false;
    irq_active_ = false;
  }
  return value;
}

void Es5503::write(std::uint8_t address, std::uint8_t value) {
  if (address >= 0xE0) {
    if (address == 0xE1) {
      enabled_ = static_cast<std::uint8_t>(((value >> 1) & 0x1F) + 1);
      // Written during the refresh slots it calls off the round's end, and the scan goes on from its counter.
      idle_ = 0;
      scan_off_ = false;
    }
    return;
  }
  lose_stale_registers(address & 0x1F);
  Oscillator& oscillator = oscillators_[address & 0x1F];
  oscillator.refreshed = slot_;
  switch (address >> 5) {
  case 0:
    oscillator.frequency = static_cast<std::uint16_t>((oscillator.frequency & 0xFF00) | value);
    break;
  case 1:
    oscillator.frequency = static_cast<std::uint16_t>((oscillator.frequency & 0x00FF) | (value << 8));
    break;
  case 2:
    oscillator.volume = value;
    break;
  case 4:
    oscillator.table = (oscillator.table & 0x10000) | (static_cast<std::uint32_t>(value) << 8);
    break;
  case 5:
    // Halting it from outside raises no interrupt and starts no partner. Any write drops a waiting request.
    oscillator.interrupt_pending = false;
    oscillator.control = value;
    find_interrupts();
    break;
  case 6:
    oscillator.table = (oscillator.table & 0xFF00) | ((value & 0x40) != 0 ? 0x10000u : 0u);
    oscillator.table_size = static_cast<std::uint8_t>((value >> 3) & 7);
    oscillator.resolution = static_cast<std::uint8_t>(value & 7);
    break;
  default: // the data registers are read-only
    break;
  }
}

// Any oscillator with its interrupt enabled, whether it runs now or its partner may start it.
void Es5503::find_interrupts() {
  may_interrupt_ = std::any_of(oscillators_.begin(), oscillators_.end(), [](const Oscillator& oscillator) {
    return (oscillator.control & kInterruptEnable) != 0;
  });
}

void Es5503::sync_state(emu::StateArchive& archive) {
  archive.section("ES5503", 1, [&] {
    for (Oscillator& oscillator : oscillators_) {
      archive.sync("Frequency", oscillator.frequency);
      archive.sync("Control", oscillator.control);
      archive.sync("Volume", oscillator.volume);
      archive.sync("Data", oscillator.data);
      archive.sync("Table", oscillator.table);
      archive.sync("TableSize", oscillator.table_size);
      archive.sync("Resolution", oscillator.resolution);
      archive.sync("Accumulator", oscillator.accumulator);
      archive.sync("InterruptPending", oscillator.interrupt_pending);
      archive.sync("WasHalted", oscillator.was_halted);
      archive.sync("Refreshed", oscillator.refreshed);
      if (archive.is_reading() && (oscillator.table_size > 7 || oscillator.resolution > 7)) {
        throw emu::StateError("ES5503 table size or resolution out of range");
      }
    }
    archive.sync("Enabled", enabled_);
    archive.sync("InterruptOscillator", interrupt_oscillator_);
    archive.sync("IrqActive", irq_active_);
    archive.sync("InterruptSlot", interrupt_slot_);
    archive.sync("Slot", slot_);
    archive.sync("Scan", scan_);
    archive.sync("Idle", idle_);
    archive.sync("ScanOff", scan_off_);
    archive.sync("Bus", bus_);
    archive.sync_array("Mix", std::span(mix_));
    archive.sync_array("Output", std::span(output_));
    if (archive.is_reading() && (interrupt_oscillator_ >= kOscillators || scan_ >= kOscillators)) {
      throw emu::StateError("ES5503 oscillator number out of range");
    }
    if (archive.is_reading()) {
      find_interrupts();
    }
  });
}

} // namespace vitrine::devices
