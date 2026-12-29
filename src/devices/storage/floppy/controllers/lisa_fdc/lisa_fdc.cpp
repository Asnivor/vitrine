// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/lisafdc.cpp (the memory maps and the speed's scale), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/floppy/controllers/lisa_fdc/lisa_fdc.h"

#include <numeric>
#include <stdexcept>

namespace vitrine::devices {
namespace {

// The 6504 has thirteen address lines.
constexpr std::uint16_t kAddressMask = 0x1fff;
constexpr std::uint16_t kRomStart = 0x1000;

// Offsets in the IWM board's I/O space, which starts at 0800.
constexpr std::uint16_t kIwmBoardIo = 0x0800;
constexpr std::uint16_t kIwmBoardLatch = 0x0810;
constexpr std::uint16_t kIwmBoardSpeed = 0x0820;
constexpr std::uint16_t kIwmBoardEnd = 0x0830;
constexpr std::uint16_t kLiteBoardIo = 0x0400;
constexpr std::uint16_t kLiteBoardEnd = 0x0420;

// The IWM board's latch: MT1 lets the speed's pulses out, HDS is the drive's SEL.
constexpr int kLatchPulses = 3;
constexpr int kLatchLock = 4;
constexpr int kLatchHead = 5;
constexpr int kLatchReady = 6;
constexpr int kLatchInterrupt = 7;

// The lines of the boards with a sequencer, by address.
constexpr int kLiteHead = 4;
constexpr int kLiteQ6 = 6;
constexpr int kLiteQ7 = 7;
constexpr int kFirstDrive = 8;
constexpr int kLiteDrive = 9;
constexpr int kFirstMotor = 10;
constexpr int kLiteSpeedClock = 11;
constexpr int kLiteLock = 12;
constexpr int kLiteReady = 14;
constexpr int kLiteInterrupt = 15;

constexpr std::uint8_t kFloating = 0xff;

// Which of the IWM's two enable lines the drive is on.
constexpr int kDriveSelect = 1;

} // namespace

LisaDiskController::LisaDiskController(Board board, std::vector<std::uint8_t> rom,
                                       std::vector<std::uint8_t> sequencer, std::uint32_t machine_clock)
    : board_(board), rom_(std::move(rom)), sequencer_(std::move(sequencer)) {
  if (rom_.size() != kRomBytes || (board_ != Board::kIwm && sequencer_.size() != kSequencerBytes)) {
    throw std::invalid_argument("The Lisa's disk controller needs its ROM and its sequencer.");
  }
  const std::uint32_t common = std::gcd(kCpuClock, machine_clock);
  cycles_multiplier_ = kCpuClock / common;
  cycles_divider_ = machine_clock / common;
  reset();
}

void LisaDiskController::connect(Sony35Drive* drive) {
  drive_ = drive;
  if (board_ == Board::kIwm) {
    iwm_.connect(kDriveSelect, drive, drive_time());
  }
  rest_lines();
}

void LisaDiskController::connect(int number, TwiggyDrive* drive) {
  twiggy_[static_cast<std::size_t>(number)] = drive;
  rest_lines();
}

IwmDrive* LisaDiskController::selected() {
  if (board_ != Board::kTwiggy) {
    return drive_;
  }
  for (TwiggyDrive* drive : twiggy_) {
    if (drive != nullptr && drive->enabled()) {
      return drive;
    }
  }
  return nullptr;
}

// The drive's lines as a reset leaves them: every latch low. The strobe is one of the phases, so the first pulse of it
// after a reset must find it low.
void LisaDiskController::rest_lines() {
  for (TwiggyDrive* drive : twiggy_) {
    if (drive != nullptr) {
      drive->set_phases(drive_time(), 0);
      drive->set_side(1);
      drive->set_motor(false, false, drive_time());
      drive->set_enabled(drive_time(), false);
    }
  }
  if (drive_ == nullptr) {
    return;
  }
  drive_->set_select(board_ == Board::kLisaLite);  // whose adapter turns it over
  if (board_ == Board::kLisaLite) {
    drive_->set_phases(drive_time(), 0);
    drive_->set_enabled(drive_time(), false);
  }
}

void LisaDiskController::reset() {
  const std::uint64_t now = drive_time();
  if (board_ == Board::kIwm) {
    iwm_.reset(now);
  } else if (IwmDrive* drive = selected(); q7_ && drive != nullptr) {
    drive->end_write(now);
  }
  q6_ = false;
  q7_ = false;
  state_ = 0;
  phases_ = 0;
  interrupt_ = false;
  ready_ = false;
  locked_ = false;
  pulse_enabled_ = false;
  flux_known_ = false;
  rest_lines();
  cpu_.reset_now();
}

void LisaDiskController::sync_drive() {
  flux_known_ = false;
  if (board_ == Board::kIwm) {
    iwm_.sync(drive_time());
  }
}

void LisaDiskController::run_to(std::uint64_t machine_time) {
  const std::uint64_t target = machine_time * cycles_multiplier_ / cycles_divider_;
  while (cycles_ < target) {
    cpu_.tick();
    if (board_ != Board::kIwm) {
      const std::uint64_t now = drive_time();
      for (int tick = 0; tick < kSequencerTicks; ++tick) {
        sequencer_tick(now + static_cast<std::uint64_t>(tick) * kUnitsPerTick);
      }
    }
    ++cycles_;
  }
}

// ---- the 6504's bus ----

std::uint8_t LisaDiskController::bus_read(std::uint16_t address) {
  address &= kAddressMask;
  if (address >= kRomStart) {
    return rom_[address - kRomStart];
  }
  if (address < kRamBytes) {
    return ram_[address];
  }
  if (board_ != Board::kIwm) {
    return address >= kLiteBoardIo && address < kLiteBoardEnd ? sequencer_access(address & 31, false, 0) : kFloating;
  }
  if (address >= kIwmBoardIo && address < kIwmBoardLatch) {
    return iwm_.read(address & 15, drive_time());
  }
  if (address >= kIwmBoardLatch && address < kIwmBoardSpeed) {
    set_line((address >> 1) & 7, (address & 1) != 0);
  }
  return kFloating;
}

void LisaDiskController::bus_write(std::uint16_t address, std::uint8_t value) {
  address &= kAddressMask;
  if (address < kRamBytes) {
    ram_[address] = value;
    return;
  }
  if (address >= kRomStart) {
    return;
  }
  if (board_ != Board::kIwm) {
    if (address >= kLiteBoardIo && address < kLiteBoardEnd) {
      sequencer_access(address & 31, true, value);
    }
    return;
  }
  if (address >= kIwmBoardIo && address < kIwmBoardLatch) {
    iwm_.write(address & 15, value, drive_time());
  } else if (address >= kIwmBoardLatch && address < kIwmBoardSpeed) {
    set_line((address >> 1) & 7, (address & 1) != 0);
  } else if (address >= kIwmBoardSpeed && address < kIwmBoardEnd) {
    set_speed(value);
  }
}

void LisaDiskController::set_line(int line, bool on) {
  switch (line) {
  case kLatchPulses: pulse_enabled_ = on; break;
  case kLatchHead:
    iwm_.sync(drive_time());
    if (drive_ != nullptr) {
      drive_->set_select(on);
    }
    break;
  case kLatchLock: locked_ = on; break;
  case kLatchReady: ready_ = on; break;
  case kLatchInterrupt: interrupt_ = on; break;
  default: break;  // the speed counter's start
  }
}

// The pulse is high while a counter of 256 is above this value. The drive's speed goes by how much of the time that
// is: 361 rpm at 9.4%, 723.5 at 91%, a straight line between.
void LisaDiskController::set_speed(std::uint8_t pulse) {
  sync_drive();
  if (drive_ == nullptr) {
    return;
  }
  constexpr std::int64_t kSlots = 255;
  const std::int64_t above = (kSlots - pulse) * 1000 - 94 * kSlots;
  drive_->set_speed(static_cast<std::uint32_t>(361'000 + above * 362'500 / (816 * kSlots)), drive_time());
}

// ---- the boards with a sequencer ----

void LisaDiskController::set_phase(int phase, bool on) {
  const auto bit = static_cast<std::uint8_t>(1 << phase);
  phases_ = static_cast<std::uint8_t>(on ? phases_ | bit : phases_ & ~bit);
  if (drive_ != nullptr) {
    drive_->set_phases(drive_time(), phases_);
  }
  for (TwiggyDrive* drive : twiggy_) {
    if (drive != nullptr) {
      drive->set_phases(drive_time(), phases_);
    }
  }
}

void LisaDiskController::set_side(bool line) {
  if (drive_ != nullptr) {
    drive_->set_select(!line);  // the adapter turns it over
  }
  for (TwiggyDrive* drive : twiggy_) {
    if (drive != nullptr) {
      drive->set_side(line ? 0 : 1);
    }
  }
}

std::uint8_t LisaDiskController::sequencer_access(int address, bool writing, std::uint8_t value) {
  const int line = address >> 1;
  const bool on = (address & 1) != 0;
  const std::uint64_t now = drive_time();
  const bool twiggy = board_ == Board::kTwiggy;
  if (line != kLiteQ6) {
    flux_known_ = false;  // most of the lines change what the head reads
  }
  if (twiggy && line >= kFirstDrive && line < kFirstDrive + 2 * kTwiggyDrives) {
    // an enable line for each drive, and then a motor's
    const bool motor = line >= kFirstMotor;
    TwiggyDrive* drive = twiggy_[static_cast<std::size_t>(line - (motor ? kFirstMotor : kFirstDrive))];
    if (drive != nullptr && motor) {
      drive->set_motor(on, (phases_ & 1) != 0, now);
    } else if (drive != nullptr) {
      drive->set_enabled(now, on);
    }
  }
  switch (line) {
  case 0:
  case 1:
  case 2:
  case 3: set_phase(line, on); break;
  case kLiteHead: set_side(on); break;
  case kLiteQ6:
    q6_ = on;
    if (writing && on && q7_) {
      data_ = value;  // as on the Disk II: the write strobe loads the register at once
    }
    break;
  case kLiteQ7:
    if (IwmDrive* drive = selected(); on != q7_ && drive != nullptr) {
      if (on) {
        write_level_ = (state_ & 8) != 0;
        write_ticks_ = 0;
        drive->begin_write(now);
      } else {
        drive->end_write(now);
      }
    }
    q7_ = on;
    break;
  case kLiteDrive:
    if (drive_ != nullptr) {
      drive_->set_enabled(now, on);
    }
    break;
  case kLiteSpeedClock:
    // the adapter takes the speed a bit at a time, from PH0
    if (on) {
      speed_shift_ = static_cast<std::uint8_t>((speed_shift_ << 1) | (phases_ & 1));
      set_speed(speed_shift_);
    }
    break;
  case kLiteLock: locked_ = on; break;
  case kLiteReady: ready_ = on; break;
  case kLiteInterrupt: interrupt_ = on; break;
  default: break;
  }
  if (writing) {
    data_bus_ = value;
  }
  // The register is on the bus at every even address, as on the Disk II. The Lisa 1's program ends a write with a read of
  // 040A, where it finds the write-protect switch's bits, and takes that for the order's result.
  return !writing && !on ? data_ : kFloating;
}

// A state of the sequencer (Sather, "Understanding the Apple II", chapter 9): the Disk II's, with a PROM whose waits suit
// the Lisa's cells.
void LisaDiskController::sequencer_tick(std::uint64_t time) {
  bool pulse = false;
  IwmDrive* drive = selected();
  if (drive != nullptr && !q7_) {
    if (!flux_known_ || next_flux_ < time) {
      next_flux_ = drive->next_flux(time, time + kUnitsPerTick);
      flux_known_ = true;
    }
    pulse = next_flux_ < time + kUnitsPerTick;
  }
  // the state's bits are on A7, A6, A0 and A5
  const unsigned index = ((state_ & 12u) << 4) | ((state_ & 1u) << 5) | (pulse ? 0u : 16u) | (q7_ ? 8u : 0u) |
                         (q6_ ? 4u : 0u) | ((data_ & 0x80u) != 0 ? 2u : 0u) | ((state_ & 2u) >> 1);
  const std::uint8_t command = sequencer_[index];
  switch (command & 15) {
  case 8:
  case 12:
  case 14: break;
  case 9: data_ = static_cast<std::uint8_t>(data_ << 1); break;
  case 10:
    data_ = static_cast<std::uint8_t>((data_ >> 1) | (drive == nullptr || drive->sense(time) ? 0x80 : 0x00));
    break;
  case 11:
  case 15: data_ = data_bus_; break;
  case 13: data_ = static_cast<std::uint8_t>((data_ << 1) | 1); break;
  default: data_ = 0; break;
  }
  state_ = command >> 4;

  if (q7_ && ++write_ticks_ == kTicksPerCell) {
    write_ticks_ = 0;
    const bool level = (state_ & 8) != 0;
    if (drive != nullptr) {
      drive->write_cell(time, level != write_level_);
    }
    write_level_ = level;
  }
}

void LisaDiskController::sync_state(emu::StateArchive& archive) {
  flux_known_ = false;
  archive.section("LisaDiskController", 2, [&] {
    cpu_.sync_state(archive);
    archive.sync_array("RAM", std::span(ram_));
    archive.sync("Cycles", cycles_);
    archive.sync("Interrupt", interrupt_);
    archive.sync("Ready", ready_);
    archive.sync("Locked", locked_);
    archive.sync("PulseEnabled", pulse_enabled_);
    if (board_ == Board::kIwm) {
      iwm_.sync_state(archive);
      return;
    }
    archive.sync("State", state_);
    archive.sync("Data", data_);
    archive.sync("DataBus", data_bus_);
    archive.sync("Q6", q6_);
    archive.sync("Q7", q7_);
    archive.sync("Phases", phases_);
    archive.sync("SpeedShift", speed_shift_);
    archive.sync("WriteLevel", write_level_);
    archive.sync("WriteTicks", write_ticks_);
  });
}

} // namespace vitrine::devices
