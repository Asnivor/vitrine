// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The table of PETSCII codes ($D619):
// Derived from: mega65-core src/vhdl/matrix_to_ascii.vhdl (commit 72c79621), by the MEGA65 project
// SPDX-License-Identifier: LGPL-3.0-only

#include "cores/mega65/machine.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::cores::mega65 {

namespace {

// ---- the 28-bit memory map (the Book, "System Memory Map") ----
constexpr std::uint32_t kColourMirror = 0x1F800, kColourMirrorEnd = 0x20000;  // the colour RAM's first 2K, in bank 1
constexpr std::uint32_t kCharacterSet = 0x2D000;       // the ROM's C64 characters, which the hypervisor copies out
constexpr std::uint32_t kAtticStart = 0x8000000;
constexpr std::uint32_t kCharacterStart = 0xFF7E000;   // the VIC-IV's 4K of characters
constexpr std::uint32_t kColourStart = 0xFF80000;
constexpr std::uint32_t kIoStart = 0xFFD0000, kIoEnd = 0xFFD4000;  // the four personalities, 4K each
constexpr std::uint32_t kDiskBuffer = 0xFFD6C00, kDiskBufferEnd = 0xFFD6E00;  // the F011's sector buffer
constexpr std::uint32_t kClock = 0xFFD7110, kClockEnd = 0xFFD7117;            // seconds to the day of the week, in BCD
constexpr std::uint32_t kFarMask = 0x0FFF'FFFF;

// ---- $D030, as far as the memory goes ----
constexpr std::uint8_t kColourRam2K = 0x01, kRom8000 = 0x08, kRomA000 = 0x10, kRomC000 = 0x20, kRomE000 = 0x80;

// ---- $D600-$D6FF ----
constexpr unsigned kExtraPort = 0x07, kExtraDirection = 0x08, kTypedModifiers = 0x0A, kHardware = 0x0F,
                   kTypedAscii = 0x10, kModifiers = 0x11, kMatrixPeek = 0x13, kMatrixSelect = 0x14,
                   kTypedPetscii = 0x19, kModel = 0x29, kTraps = 0x40, kTrapsEnd = 0x80, kDiskFlags = 0x8A,
                   kFloppyControl = 0xA1;
constexpr std::uint8_t kKeyColumn8 = 0x02, kCapsLockKey = 0x01;  // $D607
constexpr std::uint8_t kRealHardware = 0x20;                     // $D60F: not an emulator that needs allowances
constexpr std::uint8_t kModelR3 = 0x03;                          // $D629: the MEGA65 R3 board
constexpr std::uint8_t kUseRealDrive = 0x01;                     // $D6A1: drive 0 is the 3.5-inch drive itself
constexpr std::uint8_t kQueueNotEmpty = 0x80;

// ---- $D700-$D7FF ----
constexpr unsigned kDmaLow = 0x00, kDmaMiddle = 0x01, kDmaBank = 0x02, kDmaRevision = 0x03, kDmaMegabyte = 0x04,
                   kDmaLowEnhanced = 0x05, kDmaInline = 0x07, kDmaLowOnly = 0x0E, kDivideOut = 0x68,
                   kMultiplyA = 0x70, kMultiplyB = 0x74, kMultiplyOut = 0x78, kFrameCount = 0xFA,
                   kCartridgeLines = 0xFD;
constexpr std::uint8_t kNoCartridge = 0xC0;  // $D7FD: EXROM and GAME both high
// the audio DMA: $D711, and sixteen registers a channel from $D720
constexpr unsigned kAudioControl = 0x11, kAudioChannels = 0x20;
constexpr std::uint8_t kAudioEnable = 0x80;
constexpr unsigned kChannelBase = 1, kChannelFrequency = 4, kChannelTop = 7, kChannelVolume = 9, kChannelCurrent = 10;
constexpr std::uint8_t kChannelOn = 0x80, kChannelLoop = 0x40, kChannelUnsigned = 0x20, kChannelStopped = 0x08,
                       kChannelBits = 0x03;

// ---- the hypervisor's calls: trap, then the function in A ----
constexpr unsigned kTrapDos = 0x00, kTrapMachine = 0x01;
constexpr std::uint8_t kGetVersion = 0x00, kGetErrorCode = 0x38, kToggleRomWriteProtect = 0x70; // of trap $00
constexpr std::uint8_t kRomWriteProtect = 0x00, kRomWriteEnable = 0x02;  // of trap $01
constexpr std::uint8_t kNoSuchTrap = 0xFF;
// The version that getversion gives: Hyppo 1.16 and its DOS 1.2, as release 0.96's.
constexpr std::uint8_t kHyppoMajor = 1, kHyppoMinor = 16, kDosMajor = 1, kDosMinor = 2;

constexpr int kUartPeriodsPer1Mhz = 7;

// What a key gives at $D610, by its place in the matrix (column times eight, plus row): plain and with shift. Zero
// for a key that types nothing. Worked out from the keyboard's legends; the keys with CTRL give the letter's low
// five bits.
struct TypedKey {
  std::uint8_t plain, shifted;
};
constexpr std::array<TypedKey, 72> kTypedKeys{{
    {0x14, 0x94}, {0x0D, 0x0D}, {0x1D, 0x9D}, {0xF7, 0xF8}, {0xF1, 0xF2}, {0xF3, 0xF4}, {0xF5, 0xF6}, {0x11, 0x91},
    {'3', '#'},   {'w', 'W'},   {'a', 'A'},   {'4', '$'},   {'z', 'Z'},   {'s', 'S'},   {'e', 'E'},   {0, 0},
    {'5', '%'},   {'r', 'R'},   {'d', 'D'},   {'6', '&'},   {'c', 'C'},   {'f', 'F'},   {'t', 'T'},   {'x', 'X'},
    {'7', '\''},  {'y', 'Y'},   {'g', 'G'},   {'8', '('},   {'b', 'B'},   {'h', 'H'},   {'u', 'U'},   {'v', 'V'},
    {'9', ')'},   {'i', 'I'},   {'j', 'J'},   {'0', '{'},   {'m', 'M'},   {'k', 'K'},   {'o', 'O'},   {'n', 'N'},
    {'+', '+'},   {'p', 'P'},   {'l', 'L'},   {'-', '-'},   {'.', '>'},   {':', '['},   {'@', '@'},   {',', '<'},
    {0xA3, 0xA3}, {'*', '*'},   {';', ']'},   {0x13, 0x93}, {0, 0},       {'=', '_'},   {'^', 0xDE},  {'/', '?'},
    {'1', '!'},   {'_', '_'},   {0, 0},       {'2', '"'},   {' ', ' '},   {0, 0},       {'q', 'Q'},   {0x03, 0x03},
    {0, 0},       {0x09, 0x0F}, {0, 0},       {0x1F, 0x1F}, {0xF9, 0xFA}, {0xFB, 0xFC}, {0xFD, 0xFE}, {0x1B, 0x1B},
}};

// The same key in PETSCII, at $D619, by what is held with it; $FF for a key that then types nothing.
enum PetsciiWith : std::size_t { Nothing, Shift, Control, Mega, CapsLock, PetsciiTables };
constexpr std::array<std::array<std::uint8_t, 72>, PetsciiTables> kPetscii{{
    {0x14, 0x0D, 0x1D, 0x88, 0x85, 0x86, 0x87, 0x11, 0x33, 0x57, 0x41, 0x34, 0x5A, 0x53, 0x45, 0xFF, 0x35, 0x52,
     0x44, 0x36, 0x43, 0x46, 0x54, 0x58, 0x37, 0x59, 0x47, 0x38, 0x42, 0x48, 0x55, 0x56, 0x39, 0x49, 0x4A, 0x30,
     0x4D, 0x4B, 0x4F, 0x4E, 0x2B, 0x50, 0x4C, 0x2D, 0x2E, 0x3A, 0x40, 0x2C, 0x5C, 0x2A, 0x3B, 0x13, 0xFF, 0x3D,
     0x5E, 0x2F, 0x31, 0x5F, 0xFF, 0x32, 0x20, 0xFF, 0x51, 0x03, 0xFF, 0x09, 0xFF, 0x84, 0x10, 0x16, 0x19, 0x1B},
    {0x94, 0x8D, 0x9D, 0x8C, 0x89, 0x8A, 0x8B, 0x91, 0x23, 0xD7, 0xC1, 0x24, 0xDA, 0xD3, 0xC5, 0xFF, 0x25, 0xD2,
     0xC4, 0x26, 0xC3, 0xC6, 0xD4, 0xD8, 0x27, 0xD9, 0xC7, 0x28, 0xC2, 0xC8, 0xD5, 0xD6, 0x29, 0xC9, 0xCA, 0x30,
     0xCD, 0xCB, 0xCF, 0xCE, 0xDB, 0xD0, 0xCC, 0xDD, 0x3E, 0x5B, 0xBA, 0x3C, 0xA9, 0xC0, 0x5D, 0x93, 0xFF, 0x3D,
     0xDE, 0x3F, 0x21, 0x5F, 0xFF, 0x22, 0xA0, 0xFF, 0xD1, 0x83, 0xFF, 0x1A, 0xFF, 0x84, 0x15, 0x17, 0x1A, 0x1B},
    {0xFF, 0xFF, 0xFF, 0x88, 0x85, 0x86, 0x87, 0xFF, 0x1C, 0x17, 0x01, 0x9F, 0x1A, 0x13, 0x05, 0xFF, 0x9C, 0x12,
     0x04, 0x1E, 0x03, 0x06, 0x14, 0x18, 0x1F, 0x19, 0x07, 0x9E, 0x02, 0x08, 0x15, 0x16, 0x12, 0x09, 0x0A, 0x92,
     0x0D, 0x0B, 0x0F, 0x0E, 0xFF, 0x10, 0x0C, 0xFF, 0xFF, 0x1B, 0x00, 0xFF, 0x1C, 0xFF, 0x1D, 0xFF, 0xFF, 0xFF,
     0x1E, 0xFF, 0x90, 0x60, 0xFF, 0x05, 0xFF, 0xFF, 0x11, 0xFF, 0xFF, 0x09, 0xFF, 0x84, 0x10, 0x16, 0x19, 0x1B},
    {0x94, 0x8D, 0x9D, 0x8C, 0x89, 0x8A, 0x8B, 0x91, 0x96, 0xB3, 0xB0, 0x97, 0xAD, 0xAE, 0xB1, 0xFF, 0x98, 0xB2,
     0xAC, 0x99, 0xBC, 0xBB, 0xA3, 0xBD, 0x9A, 0xB7, 0xA5, 0x9B, 0xBF, 0xB4, 0xB8, 0xBE, 0x29, 0xA2, 0xB5, 0x30,
     0xA7, 0xA1, 0xB9, 0xAA, 0xA6, 0xAF, 0xB6, 0xDC, 0x7C, 0x7B, 0xA4, 0x7E, 0xA8, 0xDF, 0x7D, 0x93, 0xFF, 0x5F,
     0xDE, 0x5C, 0x81, 0x60, 0xFF, 0x95, 0xA0, 0xFF, 0xAB, 0x03, 0xFF, 0x18, 0xFF, 0x84, 0x15, 0x17, 0x1A, 0x1B},
    {0x14, 0x0D, 0x1D, 0x88, 0x85, 0x86, 0x87, 0x11, 0x33, 0xD7, 0xC1, 0x34, 0xDA, 0xD3, 0xC5, 0xFF, 0x35, 0xD2,
     0xC4, 0x36, 0xC3, 0xC6, 0xD4, 0xD8, 0x37, 0xD9, 0xC7, 0x38, 0xC2, 0xC8, 0xD5, 0xD6, 0x39, 0xC9, 0xCA, 0x30,
     0xCD, 0xCB, 0xCF, 0xCE, 0x2B, 0xD0, 0xCC, 0x2D, 0x2E, 0x3A, 0x40, 0x2C, 0x5C, 0x2A, 0x3B, 0x13, 0xFF, 0x3D,
     0x5E, 0x2F, 0x31, 0x5F, 0xFF, 0x32, 0x20, 0xFF, 0xD1, 0x03, 0xFF, 0x09, 0xFF, 0x84, 0x10, 0x16, 0x19, 0x1B},
}};

struct MatrixKey {
  unsigned column, row;
};
// the modifiers, in the order of $D611's bits: left shift, right shift, CTRL, MEGA, ALT, NO SCROLL
constexpr std::array<MatrixKey, 6> kModifierKeys{{{1, 7}, {6, 4}, {7, 2}, {7, 5}, {8, 2}, {8, 0}}};
constexpr std::uint8_t kShifts = 0x03, kControl = 0x04, kMega = 0x08, kCapsLockModifier = 0x40;

} // namespace

// ---- the processor's rarer cycles ----

std::uint8_t CpuLink::cpu_read_far(std::uint32_t address) {
  machine->spend(machine->cycle_parts_ + machine->read_parts_);
  ++machine->cpu_cycles;
  return machine->far_read(address);
}

void CpuLink::cpu_write_far(std::uint32_t address, std::uint8_t value) {
  machine->spend(machine->cycle_parts_);
  ++machine->cpu_cycles;
  machine->far_write(address, value);
  machine->update_interrupts();
}

bool CpuLink::cpu_slow() const {
  return machine->speed_ == Machine::Speed::C64 || machine->speed_ == Machine::Speed::C128;
}

void CpuLink::cpu_map_changed() { machine->rebuild_map(); }

void CpuLink::cpu_instruction(std::uint16_t pc, bool interrupt) {
  if (machine->instruction) {
    machine->instruction(pc, interrupt);
  }
}

// ---- power ----

Machine::Machine(Config config) : vic(config.pal), config_(std::move(config)) {
  config_.rom.resize(kRomEnd - kRomStart, 0xFF);
  for (auto& sid : sids_) {
    sid = std::make_unique<devices::Sid>(
        devices::Sid::Config{devices::Sid::Chip::Csg8580, static_cast<double>(clock_hz())});
  }
  if (!config_.dos1541.empty()) {
    drive1541 = std::make_unique<devices::Cbm1541>(
        devices::Cbm1541::Config{std::move(config_.dos1541), config_.drive_unit});
  }
  if (!config_.dos1581.empty()) {
    drive1581 = std::make_unique<devices::Cbm1581>(
        devices::Cbm1581::Config{std::move(config_.dos1581), config_.drive_unit});
  }
  vic.set_memory({ram.data(), colour_ram.data(), characters.data()});
  fdc.configure_timing(clock_hz());
  power_on();
}

void Machine::power_on() {
  for (std::size_t i = 0; i < kChipRam; ++i) {
    ram[i] = (i & 0x40) != 0 ? 0xFF : 0x00;
  }
  std::fill(ram.begin() + kChipRam, ram.end(), std::uint8_t{0});
  std::ranges::fill(colour_ram, std::uint8_t{0});
  std::ranges::fill(attic, std::uint8_t{0xFF}); // Elite 65 looks for an $FF where it has written nothing
  std::copy_n(colour_ram.begin(), kColourMirrorEnd - kColourMirror, ram.begin() + kColourMirror);
  cycles = 0;
  cpu_cycles = 0;
  sid_cycles_ = 0;
  samples = 0;
  mains_ = 0;
  drive_clocks_ = 0;
  now_ = 0;
  raster_end_ = static_cast<std::uint64_t>(clocks_per_raster()) * parts_per_clock();
  tick_at_ = slow_cycle_parts();
  next_event_ = std::min(raster_end_, tick_at_);
  if (drive1541) {
    drive1541->power_on();
  }
  if (drive1581) {
    drive1581->power_on();
  }
  vic.power_on();
  fdc.power_on();
  cpu.A = cpu.X = cpu.Y = 0;
  cpu.SP = 0x01FF;
  reset();
}

// What the reset button does, and then what Hyppo does before it lets a ROM run: the ROM into the fourth and fifth
// 64K, write-protected, its C64 characters into the VIC-IV's, the MEGA65's registers showing, and the processor at
// the reset vector with nothing mapped.
void Machine::reset() {
  port_ = 0;
  port_direction_ = 0;
  force_fast_ = false;
  rom_protected_ = true;
  extra_port_ = 0;
  extra_direction_ = 0;
  iec_port_ = 0xFF;
  nmi_line_ = false;
  misc_.fill(0);
  misc_[kFloppyControl] = kUseRealDrive;
  cpu_registers_.fill(0);
  cpu_registers_[kCartridgeLines] = kNoCartridge;
  dma_revision_b_ = true;
  dma_running_ = false;
  trap_error_ = 0;
  typed_count_ = 0;
  sid_used_.fill(false);
  audio_counter_.fill(0);
  audio_value_.fill(0);
  std::copy(config_.rom.begin(), config_.rom.end(), ram.begin() + kRomStart);
  std::copy_n(ram.begin() + kCharacterSet, characters.size(), characters.begin());
  vic.reset();
  cia1_.reset();
  cia2_.reset();
  uart_.reset();
  fdc.reset();
  for (auto& sid : sids_) {
    sid->reset();
  }
  if (drive1541) {
    drive1541->reset();
  }
  if (drive1581) {
    drive1581->reset();
  }
  update_speed();
  cpu.reset();
  update_port();
  vic.set_bank(~cia2_.port_a_driven() & 3);
  inputs_changed();
  update_interrupts();
}

// ---- time ----

void Machine::frame() {
  samples = 0;
  input_read = false;
  inputs_changed();
  frame_done_ = false;
  while (!frame_done_) {
    cpu.step();
  }
  clock_sids();
  // Each side has its own two SIDs in full and the other side's at half, so that a C64's one SID is in both ears.
  // (The real mixer's levels are set by the user; these are ours.)
  for (std::size_t i = 0; i < static_cast<std::size_t>(samples); ++i) {
    const int right_pair = sid_samples_[0][i] + sid_samples_[1][i];
    const int left_pair = sid_samples_[2][i] + sid_samples_[3][i];
    int from_right = (2 * right_pair + left_pair) / 3, from_left = (2 * left_pair + right_pair) / 3;
    if (audio_samples_ != 0) {  // the audio DMA's samples: there may be one fewer than the SIDs'
      const auto at = std::min(i, static_cast<std::size_t>(audio_samples_ - 1));
      from_left += audio_left_[at];
      from_right += audio_right_[at];
    }
    right[i] = static_cast<std::int16_t>(std::clamp(from_right, -32768, 32767));
    left[i] = static_cast<std::int16_t>(std::clamp(from_left, -32768, 32767));
  }
  audio_samples_ = 0;
}

void Machine::run_events() {
  while (now_ >= next_event_) {
    if (tick_at_ <= raster_end_) {
      cycle_1mhz();
      tick_at_ += slow_cycle_parts();
    } else {
      if (vic.end_raster()) {
        frame_done_ = true;
        ++cpu_registers_[kFrameCount];
      }
      raster_end_ += static_cast<std::uint64_t>(clocks_per_raster()) * parts_per_clock();
    }
    next_event_ = std::min(raster_end_, tick_at_);
  }
  update_interrupts();
}

void Machine::cycle_1mhz() {
  serial();
  cia1_.tick();
  cia2_.tick();
  mains_ += config_.pal ? 50u : 60u;
  if (mains_ >= clock_hz()) {
    mains_ -= clock_hz();
    cia1_.tod_pulse();
    cia2_.tod_pulse();
  }
  uart_.clock(kUartPeriodsPer1Mhz);
  fdc.clock();
  if ((cpu_registers_[kAudioControl] & kAudioEnable) != 0 || audio_samples_ != 0) {
    clock_audio_dma();
  }
  ++cycles;
}

// The audio DMA, a C64 cycle's worth: each channel adds its frequency to 24 bits every clock and takes its next
// sample from the chip RAM when they overflow. Channels 0 and 1 are the left side, 2 and 3 the right. (The Book,
// "Audio DMA". The real one fetches in the processor's idle cycles; the sine wave and the cross volumes aren't done.)
void Machine::clock_audio_dma() {
  constexpr std::uint64_t kOverflow = std::uint64_t{1} << 24;
  const bool enabled = (cpu_registers_[kAudioControl] & kAudioEnable) != 0;
  int sides[2] = {0, 0};
  for (unsigned channel = 0; channel < 4; ++channel) {
    std::uint8_t* const reg = cpu_registers_.data() + kAudioChannels + 16 * channel;
    const auto three = [&](unsigned at) {
      return static_cast<std::uint32_t>(reg[at]) | static_cast<std::uint32_t>(reg[at + 1]) << 8 |
             static_cast<std::uint32_t>(reg[at + 2]) << 16;
    };
    if (enabled && (reg[0] & kChannelOn) != 0 && (reg[0] & kChannelStopped) == 0) {
      // the counter is kept in parts of a clock, so that a C64 cycle is a whole number of steps
      audio_counter_[channel] += static_cast<std::uint64_t>(three(kChannelFrequency)) * slow_cycle_parts();
      const std::uint64_t limit = kOverflow * parts_per_clock();
      while (audio_counter_[channel] >= limit && (reg[0] & kChannelStopped) == 0) {
        audio_counter_[channel] -= limit;
        std::uint32_t address = three(kChannelCurrent);
        const std::uint8_t low = ram[address & (kChipRamSpace - 1)];
        int sample = 0;
        switch (reg[0] & kChannelBits) {
        case 3:  // sixteen bits, the low byte first
          ++address;
          sample = low | ram[address & (kChipRamSpace - 1)] << 8;
          break;
        case 2: sample = low << 8; break;
        case 1: sample = (low & 0xF0) << 8; break;
        default: sample = (low & 0x0F) << 12; break;
        }
        ++address;
        sample = (reg[0] & kChannelUnsigned) != 0 ? sample - 0x8000 : static_cast<std::int16_t>(sample);
        audio_value_[channel] = static_cast<std::int16_t>(sample * reg[kChannelVolume] / 256);
        // the end is known by the address's low sixteen bits alone
        if ((address & 0xFFFF) == (reg[kChannelTop] | static_cast<std::uint32_t>(reg[kChannelTop + 1]) << 8)) {
          if ((reg[0] & kChannelLoop) != 0) {
            address = three(kChannelBase);
          } else {
            reg[0] |= kChannelStopped;
            audio_value_[channel] = 0;
          }
        }
        reg[kChannelCurrent] = static_cast<std::uint8_t>(address);
        reg[kChannelCurrent + 1] = static_cast<std::uint8_t>(address >> 8);
        reg[kChannelCurrent + 2] = static_cast<std::uint8_t>(address >> 16);
      }
      sides[channel / 2] += audio_value_[channel];
    }
  }
  audio_phase_ += 48'000;
  if (audio_phase_ >= clock_hz()) {
    audio_phase_ -= clock_hz();
    if (audio_samples_ < kMaxSamples) {
      const auto at = static_cast<std::size_t>(audio_samples_++);
      audio_left_[at] = static_cast<std::int16_t>(std::clamp(sides[0] / 2, -32768, 32767));
      audio_right_[at] = static_cast<std::int16_t>(std::clamp(sides[1] / 2, -32768, 32767));
    }
  }
}

void Machine::update_interrupts() {
  const bool irq = vic.irq() || cia1_.irq() || fdc.irq() || uart_.irq();
  const bool nmi = cia2_.irq() || restore || uart_.nmi();
  cpu.set_irq(irq);
  if (nmi && !nmi_line_) {
    cpu.nmi_edge();
  }
  nmi_line_ = nmi;
}

// FAST ($D031) alone is the C65's 3.5 MHz, and with VFAST ($D054) the full 40.5 MHz. The C128's 2 MHz bit ($D030
// as a C64 program sees it) gives 2 MHz, and with it VFAST alone is enough for full speed. 65 written to $0000 forces
// full speed. (mega65-core's table, as Xemu's machine_set_speed quotes it.)
void Machine::update_speed() {
  const bool fast = vic.fast(), very_fast = vic.very_fast();
  if (force_fast_ || (very_fast && (fast || vic.c128_fast()))) {
    speed_ = Speed::Full;
  } else if (fast) {
    speed_ = Speed::C65;
  } else {
    speed_ = vic.c128_fast() ? Speed::C128 : Speed::C64;
  }
  // the C65's 3.54 MHz is three and a half times the C64's speed
  constexpr unsigned kC65Parts = 2, kC65Speeds = 7;
  switch (speed_) {
  case Speed::Full: cycle_parts_ = parts_per_clock(); break;
  case Speed::C65: cycle_parts_ = (slow_cycle_parts() * kC65Parts + kC65Speeds / 2) / kC65Speeds; break;
  case Speed::C128: cycle_parts_ = slow_cycle_parts() / 2; break;
  case Speed::C64: cycle_parts_ = slow_cycle_parts(); break;
  }
  // at full speed the RAM answers a cycle late (the Book, "Full Speed (40MHz) Instruction Timing")
  read_parts_ = speed_ == Speed::Full ? parts_per_clock() : 0;
}

void Machine::clock_sids() {
  if (cycles <= sid_cycles_) {
    return;
  }
  const auto count = static_cast<unsigned>(cycles - sid_cycles_);
  sid_cycles_ = cycles;
  const auto at = static_cast<std::size_t>(samples);
  if (sids_[0]->max_samples(count) > kMaxSamples - samples) {
    return;  // (a frame never has that many)
  }
  // the first SID sets how many samples there are; one that has been silent so far may be one out
  const int made = sids_[0]->clock(count, sid_samples_[0].data() + at);
  for (std::size_t i = 1; i < sids_.size(); ++i) {
    std::int16_t* const out = sid_samples_[i].data() + at;
    int own = 0;
    if (sid_used_[i] && sids_[i]->max_samples(count) <= kMaxSamples - samples) {
      own = std::min(sids_[i]->clock(count, out), made);
    }
    std::fill(out + own, out + made, own > 0 ? out[own - 1] : std::int16_t{0});
  }
  samples += made;
}

// The serial bus, as the C64 has it.
void Machine::serial() {
  const std::uint8_t port = iec_port_;
  iec_port_ = cia2_.port_a_driven();
  const devices::IecLines lines{(port & 0x08) != 0, (port & 0x10) != 0, (port & 0x20) != 0};
  bool clock_low = lines.clk, data_low = lines.data;
  const auto run = [&](auto& unit, std::uint32_t hz) {
    unit.set_bus(lines);
    drive_clocks_ += hz;
    while (drive_clocks_ >= clock_hz()) {
      drive_clocks_ -= clock_hz();
      unit.tick();
    }
    clock_low = clock_low || unit.pulls_clk();
    data_low = data_low || unit.pulls_data();
  };
  if (drive1541) {
    run(*drive1541, 1'000'000);
  } else if (drive1581) {
    run(*drive1581, devices::Cbm1581::kClockHz);
  }
  cia2_.set_port_a_input(static_cast<std::uint8_t>(0xFF & ~((clock_low ? 0x40 : 0) | (data_low ? 0x80 : 0))));
}

// ---- the processor's 64K ----

// MAP comes first: a mapped block is memory at its offset, whatever else is set. Then $D030 and the C64's port, each
// of which can put the ROM's 64K at $20000 over an area for reading; writes there go to the RAM underneath.
void Machine::rebuild_map() {
  const std::uint8_t port = port_lines();
  const std::uint8_t control = vic.control_a();
  const bool hooked = static_cast<bool>(ram_access);
  const auto plain = [](std::uint32_t base) {
    constexpr std::uint32_t kLast = 0xFFF;
    return base + kLast < kColourMirror || (base >= kRomStart && base + kLast < kChipRam);
  };
  for (unsigned number = 0; number < pages_.size(); ++number) {
    const auto address = static_cast<std::uint16_t>(number << 12);
    Page page;
    if (cpu.mapped(address)) {
      page.mapped = true;
      page.read_base = cpu.translate(address);
      page.write_base = page.read_base;
    } else {
      page.read_base = address;
      page.write_base = address;
      bool rom = false;
      switch (number) {
      case 0x8:
      case 0x9: rom = (control & kRom8000) != 0; break;
      case 0xA:
      case 0xB: rom = (control & kRomA000) != 0 || (port & 3) == 3; break;
      case 0xC: rom = (control & kRomC000) != 0; break;
      case 0xD:
        page.io = port > 4;
        rom = !page.io && (port & 3) != 0;  // the characters
        break;
      case 0xE:
      case 0xF: rom = (control & kRomE000) != 0 || (port & 2) != 0; break;
      default: break;
      }
      if (rom) {
        page.read_base = kRomStart + address;
      }
    }
    if (!page.io && !hooked) {
      if (plain(page.read_base)) {
        page.read = ram.data() + page.read_base;
      }
      const bool in_rom = page.write_base + 0xFFF >= kRomStart && page.write_base < kRomEnd;
      if (plain(page.write_base) && !(rom_protected_ && in_rom)) {
        page.write = ram.data() + page.write_base;
      }
    }
    pages_[number] = page;
  }
}

std::uint32_t Machine::physical(std::uint16_t address) const {
  const Page& page = pages_[address >> 12];
  if (page.io) {
    return kIoStart | static_cast<std::uint32_t>(personality()) << 12 | (address & 0xFFFu);
  }
  return page.mapped ? cpu.translate(address) : page.read_base + (address & 0xFFFu);
}

std::uint8_t Machine::peek(std::uint16_t address) const { return far_peek(physical(address)); }

void Machine::poke(std::uint16_t address, std::uint8_t value) { slow_write(address, value, false); }

std::uint8_t Machine::slow_read(std::uint16_t address, bool data) {
  const Page& page = pages_[address >> 12];
  if (page.io) {
    const std::uint8_t value = io_read(personality(), address & 0xFFFu);
    update_interrupts();
    return value;
  }
  const std::uint32_t full = page.mapped ? cpu.translate(address) : page.read_base + (address & 0xFFFu);
  if (data && ram_access && full < kChipRam) {
    ram_access(address, false);
  }
  return far_read(full);
}

void Machine::slow_write(std::uint16_t address, std::uint8_t value, bool hooks) {
  const Page page = pages_[address >> 12];
  if (page.io) {
    if (hooks && port_write) {
      port_write(address, value);
    }
    io_write(personality(), address & 0xFFFu, value);
    update_interrupts();
    return;
  }
  const std::uint32_t full = page.mapped ? cpu.translate(address) : page.write_base + (address & 0xFFFu);
  if (hooks && ram_access && full < kChipRam) {
    ram_access(address, true);
  }
  far_write(full, value);
  if (full >= kIoStart) {
    update_interrupts();
  }
}

// ---- the 28 bits ----

std::uint8_t Machine::far_peek(std::uint32_t address) const {
  address &= kFarMask;
  if (address < kChipRam) {
    return ram[address];  // (the processor's port too: see update_port)
  }
  if (address >= kAtticStart && address < kAtticStart + kAtticRam) {
    return attic[address - kAtticStart];
  }
  if (address >= kCharacterStart && address < kCharacterStart + characters.size()) {
    return characters[address - kCharacterStart];
  }
  if (address >= kColourStart && address < kColourStart + kColourRam) {
    return colour_ram[address - kColourStart];
  }
  if (address >= kIoStart && address < kIoEnd) {
    return io_peek(static_cast<int>(address >> 12 & 3), address & 0xFFFu);
  }
  if (address >= kDiskBuffer && address < kDiskBufferEnd) {
    return fdc.buffer()[address - kDiskBuffer];
  }
  if (address >= kClock && address < kClockEnd) {
    return clock_peek(address - kClock);
  }
  return 0xFF;
}

std::uint8_t Machine::clock_peek(std::uint32_t reg) const {
  constexpr std::uint8_t kHours24 = 0x80;
  const auto bcd = [](int value) { return static_cast<std::uint8_t>(value / 10 << 4 | value % 10); };
  switch (reg) {
  case 0:
    return bcd(calendar.second);
  case 1:
    return bcd(calendar.minute);
  case 2:
    return static_cast<std::uint8_t>(bcd(calendar.hour) | kHours24);
  case 3:
    return bcd(calendar.day);
  case 4:
    return bcd(calendar.month);
  case 5:
    return bcd(calendar.year % 100);
  default:
    return calendar.weekday;
  }
}

std::uint8_t Machine::far_read(std::uint32_t address) {
  address &= kFarMask;
  if (address >= kIoStart && address < kIoEnd) {
    return io_read(static_cast<int>(address >> 12 & 3), address & 0xFFFu);
  }
  return far_peek(address);
}

void Machine::far_write(std::uint32_t address, std::uint8_t value) {
  address &= kFarMask;
  if (address < kChipRam) {
    if (address == 0) {
      // 64 and 65 are not directions: they give the speed back to the VIC's bits, or force 40 MHz
      constexpr std::uint8_t kSpeedByVic = 64, kSpeedForced = 65;
      if (value == kSpeedByVic || value == kSpeedForced) {
        force_fast_ = value == kSpeedForced;
        update_speed();
        return;
      }
      port_direction_ = value;
      update_port();
    } else if (address == 1) {
      port_ = value;
      update_port();
    } else if (address >= kRomStart && address < kRomEnd && rom_protected_) {
      return;
    } else {
      ram[address] = value;
      if (address >= kColourMirror && address < kColourMirrorEnd) {
        colour_ram[address - kColourMirror] = value;
      }
    }
  } else if (address >= kAtticStart && address < kAtticStart + kAtticRam) {
    attic[address - kAtticStart] = value;
  } else if (address >= kCharacterStart && address < kCharacterStart + characters.size()) {
    characters[address - kCharacterStart] = value;
  } else if (address >= kColourStart && address < kColourStart + kColourRam) {
    write_colour(address - kColourStart, value);
  } else if (address >= kIoStart && address < kIoEnd) {
    io_write(static_cast<int>(address >> 12 & 3), address & 0xFFFu, value);
  } else if (address >= kDiskBuffer && address < kDiskBufferEnd) {
    fdc.buffer()[address - kDiskBuffer] = value;
  }
}

// The processor's port at $0000 and $0001 has changed. What it reads as is kept in the RAM's first two bytes, so
// that a read of the base page needs no test: the lines that are inputs read high, the cassette's among them.
void Machine::update_port() {
  ram[0] = port_direction_;
  ram[1] = static_cast<std::uint8_t>((port_ & port_direction_) | (~port_direction_ & 0x17));
  rebuild_map();
}

// The colour RAM's first 2K are in bank 1 as well: a write goes to both.
void Machine::write_colour(std::uint32_t offset, std::uint8_t value) {
  colour_ram[offset] = value;
  if (offset < kColourMirrorEnd - kColourMirror) {
    ram[kColourMirror + offset] = value;
  }
}

// ---- input and output: $D000 to $DFFF, as each personality has it ----

std::uint8_t Machine::extra_port_pins() const {
  std::uint8_t pins = 0xFF;
  if (caps_lock) {
    pins &= static_cast<std::uint8_t>(~kCapsLockKey);
  }
  return static_cast<std::uint8_t>((extra_port_ & extra_direction_) | (pins & ~extra_direction_));
}

std::uint8_t Machine::misc_peek(unsigned reg) const {
  if (reg < kExtraPort) {
    return uart_.peek(static_cast<int>(reg));
  }
  std::uint8_t modifiers = caps_lock ? kCapsLockModifier : std::uint8_t{0};
  for (std::size_t i = 0; i < kModifierKeys.size(); ++i) {
    if ((keyboard[kModifierKeys[i].column] & (1u << kModifierKeys[i].row)) != 0) {
      modifiers |= static_cast<std::uint8_t>(1u << i);
    }
  }
  switch (reg) {
  case kExtraPort: return extra_port_pins();
  case kExtraDirection: return extra_direction_;
  case kTypedModifiers:
    return typed_count_ != 0 ? static_cast<std::uint8_t>(typed_modifiers_[0] | kQueueNotEmpty) : modifiers;
  case kHardware: return kRealHardware;
  case kTypedAscii: return typed_count_ != 0 ? typed_[0] : std::uint8_t{0};
  case kTypedPetscii:
    return typed_count_ != 0 ? typed_petscii_[0] : std::uint8_t{0};
  case kModifiers: return modifiers;
  case kMatrixPeek: {  // a column of the matrix, a key held reading 0
    const std::size_t column = misc_[kMatrixSelect];
    return column < keyboard.size() ? static_cast<std::uint8_t>(~keyboard[column]) : std::uint8_t{0xFF};
  }
  case kModel: return kModelR3;
  case kDiskFlags: return static_cast<std::uint8_t>(vic.control_a() & kColourRam2K);
  default: break;
  }
  if (reg >= kTraps && reg < kTrapsEnd) {
    return 0;
  }
  return misc_[reg];
}

void Machine::misc_write(unsigned reg, std::uint8_t value) {
  if (reg < kExtraPort) {
    uart_.write(static_cast<int>(reg), value);
    return;
  }
  switch (reg) {
  case kExtraPort:
    extra_port_ = value;
    inputs_changed();
    return;
  case kExtraDirection:
    extra_direction_ = value;
    inputs_changed();
    return;
  case kTypedModifiers:
    if ((value & kQueueNotEmpty) == 0) {
      typed_count_ = 0;
    }
    return;
  case kTypedAscii: // any write to either takes the character off the queue
  case kTypedPetscii:
    if (typed_count_ != 0) {
      std::copy(typed_.begin() + 1, typed_.end(), typed_.begin());
      std::copy(typed_petscii_.begin() + 1, typed_petscii_.end(), typed_petscii_.begin());
      std::copy(typed_modifiers_.begin() + 1, typed_modifiers_.end(), typed_modifiers_.begin());
      --typed_count_;
    }
    return;
  default: misc_[reg] = value; return;
  }
}

std::uint8_t Machine::cpu_registers_peek(unsigned reg) const {
  if (reg == kDmaRevision) {
    return dma_revision_b_ ? 0x01 : 0x00;
  }
  return cpu_registers_[reg];
}

void Machine::cpu_registers_write(unsigned reg, std::uint8_t value) {
  switch (reg) {
  case kDmaLow:
    cpu_registers_[kDmaLow] = value;
    run_dma(false, false);
    return;
  case kDmaBank:  // the list is in the first megabyte again
    cpu_registers_[kDmaBank] = value;
    cpu_registers_[kDmaMegabyte] = 0;
    return;
  case kDmaRevision: dma_revision_b_ = (value & 0x01) != 0; return;
  case kDmaLowEnhanced:
    cpu_registers_[kDmaLow] = value;
    run_dma(true, false);
    return;
  case kDmaInline: run_dma(true, true); return;
  case kDmaLowOnly: cpu_registers_[kDmaLow] = value; return;
  case kFrameCount:
  case kCartridgeLines: return;
  default: break;
  }
  if (reg >= kDivideOut && reg < kMultiplyA) {
    return;  // results
  }
  cpu_registers_[reg] = value;
  if (reg >= kMultiplyA && reg < kMultiplyOut) {
    update_arithmetic();
  }
}

// MULTINA times MULTINB, and MULTINA divided by MULTINB as 32 bits of whole and 32 of fraction, as soon as either is
// written (the real unit takes up to a few clocks).
void Machine::update_arithmetic() {
  const auto input = [&](unsigned at) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 4; ++i) {
      value |= static_cast<std::uint64_t>(cpu_registers_[at + i]) << (8 * i);
    }
    return value;
  };
  const auto output = [&](unsigned at, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) {
      cpu_registers_[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
  };
  const std::uint64_t a = input(kMultiplyA), b = input(kMultiplyB);
  output(kMultiplyOut, a * b);
  output(kDivideOut, b != 0 ? (a << 32) / b : ~std::uint64_t{0});
}

std::uint8_t Machine::io_peek(int personality, unsigned address) const {
  const unsigned page = address >> 8 & 0x0F, reg = address & 0xFF;
  const bool c64 = personality == 0, c65 = personality == 1;
  if (page >= 0x8) {
    if (page < 0xC || (vic.control_a() & kColourRam2K) != 0) {
      return colour_ram[address - 0x800];
    }
    if (page == 0xC) {
      return cia1_.peek(static_cast<int>(reg & 0x0F));
    }
    return page == 0xD ? cia2_.peek(static_cast<int>(reg & 0x0F)) : std::uint8_t{0xFF};
  }
  const auto sid = [&] { return sids_[reg >> 5 & 3]->peek(static_cast<int>(reg & 0x1F)); };
  if (c64) {  // the VIC-II and the SID again and again, as on a C64
    return page < 4 ? vic.peek(static_cast<int>(reg & 0x3F)) : sid();
  }
  switch (page) {
  case 0x0:
    if (reg < 0x80) {
      return vic.peek(static_cast<int>(reg));
    }
    return reg < 0x8B ? fdc.peek(static_cast<int>(reg & 0x1F)) : std::uint8_t{0xFF};
  case 0x1:
  case 0x2:
  case 0x3: return vic.read_palette(static_cast<int>(page) - 1, static_cast<int>(reg));
  case 0x4: return sid();
  case 0x6: return c65 && reg >= 0x10 ? std::uint8_t{0xFF} : misc_peek(reg);
  case 0x7: return c65 && reg >= 0x10 ? std::uint8_t{0xFF} : cpu_registers_peek(reg);
  default: return 0xFF;
  }
}

std::uint8_t Machine::io_read(int personality, unsigned address) {
  const unsigned page = address >> 8 & 0x0F, reg = address & 0xFF;
  const bool c64 = personality == 0;
  const bool colour = page >= 0x8 && (page < 0xC || (vic.control_a() & kColourRam2K) != 0);
  if (!colour && page == 0xC) {
    input_read = input_read || (reg & 0x0F) < 2;
    return cia1_.read(static_cast<int>(reg & 0x0F));
  }
  if (!colour && page == 0xD) {
    return cia2_.read(static_cast<int>(reg & 0x0F));
  }
  if (page == 0x4 || (c64 && page >= 0x4 && page < 0x8)) {
    const std::size_t number = reg >> 5 & 3;
    if (sid_used_[number]) {
      clock_sids();
      return sids_[number]->read(static_cast<int>(reg & 0x1F));
    }
  } else if (!c64 && page == 0x0 && reg >= 0x80 && reg < 0x8B) {
    return fdc.read(static_cast<int>(reg & 0x1F));
  } else if (!c64 && page == 0x6 && reg < kExtraPort) {
    return uart_.read(static_cast<int>(reg));
  } else if (!c64 && page == 0x6 && (reg == kTypedAscii || reg == kTypedPetscii || reg == kMatrixPeek)) {
    input_read = true;  // the keyboard has been asked, without the CIA
  }
  return io_peek(personality, address);
}

void Machine::io_write(int personality, unsigned address, std::uint8_t value) {
  const unsigned page = address >> 8 & 0x0F, reg = address & 0xFF;
  const bool c64 = personality == 0, c65 = personality == 1;
  if (page >= 0x8) {
    if (page < 0xC || (vic.control_a() & kColourRam2K) != 0) {
      write_colour(address - 0x800, value);
    } else if (page == 0xC) {
      cia1_.write(static_cast<int>(reg & 0x0F), value);
      if ((reg & 0x0F) < 4) {
        inputs_changed();
      }
    } else if (page == 0xD) {
      cia2_.write(static_cast<int>(reg & 0x0F), value);
      if ((reg & 0x0F) == 0 || (reg & 0x0F) == 2) {
        vic.set_bank(~cia2_.port_a_driven() & 3);
      }
    }
    return;
  }
  const auto write_vic = [&](unsigned number) {
    const std::uint8_t before = vic.control_a();
    vic.write(static_cast<int>(number), value);
    if (vic.control_a() != before) {
      rebuild_map();
    }
    update_speed();
  };
  const auto write_sid = [&] {
    const std::size_t number = reg >> 5 & 3;
    clock_sids();
    sid_used_[number] = true;
    sids_[number]->write(static_cast<int>(reg & 0x1F), value);
  };
  if (c64) {
    if (page < 4) {
      write_vic(reg & 0x3F);
    } else {
      write_sid();
    }
    return;
  }
  switch (page) {
  case 0x0:
    if (reg < 0x80) {
      write_vic(reg);
    } else if (reg < 0x8B) {
      fdc.write(static_cast<int>(reg & 0x1F), value);
    }
    return;
  case 0x1:
  case 0x2:
  case 0x3: vic.write_palette(static_cast<int>(page) - 1, static_cast<int>(reg), value); return;
  case 0x4: write_sid(); return;
  case 0x6:
    if (reg >= kTraps && reg < kTrapsEnd) {
      if (personality == 3) {  // the hypervisor's doors are in the MEGA65's own registers only
        trap(reg - kTraps);
      }
    } else if (!c65 || reg < 0x10) {
      misc_write(reg, value);
    }
    return;
  case 0x7:
    if (!c65 || reg < 0x10) {
      cpu_registers_write(reg, value);
    }
    return;
  default: return;
  }
}

// ---- the hypervisor ----

// A write to $D640-$D67F would stop the program and run Hyppo, which looks at A for what is asked and comes back with
// the carry set for success. There is no Hyppo here: the calls that have a meaning without an SD card are answered,
// and every other one fails with "no such trap". (The Book, "Hypervisor Calls".)
void Machine::trap(unsigned number) {
  const std::uint8_t function = cpu.A;
  bool done = false;
  if (number == kTrapDos && function == kGetVersion) {
    cpu.A = kHyppoMajor;
    cpu.X = kHyppoMinor;
    cpu.Y = kDosMajor;
    cpu.Z = kDosMinor;
    done = true;
  } else if (number == kTrapDos && function == kGetErrorCode) {
    cpu.A = trap_error_;
    done = true;
  } else if (number == kTrapMachine && (function == kRomWriteProtect || function == kRomWriteEnable)) {
    rom_protected_ = function == kRomWriteProtect;
    rebuild_map();
    done = true;
  } else if (number == kTrapDos && function == kToggleRomWriteProtect) {
    rom_protected_ = !rom_protected_;
    constexpr std::uint8_t kProtected = 0x04; // the answer's bit; the others mean nothing
    cpu.A = rom_protected_ ? kProtected : 0;
    rebuild_map();
    done = true;
  }
  if (!done) {
    trap_error_ = kNoSuchTrap;
  }
  const std::uint8_t carry = devices::M45gs02<CpuLink>::kCarry;
  cpu.P = static_cast<std::uint8_t>(done ? cpu.P | carry : cpu.P & ~carry);
}

// ---- the DMA controller ----

std::uint8_t Machine::dma_read(const DmaEnd& end) {
  spend(parts_per_clock());
  ++cpu_cycles;
  const std::uint32_t address = end.megabyte | (end.address >> 8 & 0xFFFFF);
  // the I/O bit shows the registers at $D000-$DFFF, and memory everywhere else
  if (end.io && (address & 0xF000) == 0xD000) {
    return io_read(personality(), address & 0xFFFu);
  }
  return far_read(address);
}

void Machine::dma_write(const DmaEnd& end, std::uint8_t value) {
  spend(parts_per_clock());
  ++cpu_cycles;
  const std::uint32_t address = end.megabyte | (end.address >> 8 & 0xFFFFF);
  if (end.io && (address & 0xF000) == 0xD000) {
    io_write(personality(), address & 0xFFFu, value);
  } else {
    far_write(address, value);
  }
}

// A list of jobs, each a copy, a fill, a swap or a mix of up to 64K, run to its end before the processor goes on.
// An "enhanced" list has options before each job; an "inline" one is read from the program itself. (The Book,
// "F018-Compatible Direct Memory Access (DMA) Controller".) The modulo and the line drawing are not done.
void Machine::run_dma(bool enhanced, bool in_line) {
  // the job's command byte, and the F018B's second one
  constexpr std::uint8_t kOperation = 0x03, kChain = 0x04, kSourceDown = 0x10, kTargetDown = 0x20;
  constexpr std::uint8_t kSourceModulo = 0x01, kSourceHold = 0x02, kTargetModulo = 0x04, kTargetHold = 0x08;
  // the bank byte: the I/O bit, and the first F018's direction, modulo and hold
  constexpr std::uint8_t kIo = 0x80, kDown = 0x40, kModulo = 0x20, kHold = 0x10;
  enum Operation { kCopy, kMix, kSwap, kFill };
  // the options of an enhanced list
  enum Option : std::uint8_t {
    kEnd = 0x00,
    kTransparencyOff = 0x06,
    kTransparencyOn = 0x07,
    kListOf11 = 0x0A,
    kListOf12 = 0x0B,
    kSourceMegabyte = 0x80,
    kTargetMegabyte = 0x81,
    kSourceStepFraction = 0x82,
    kSourceStep = 0x83,
    kTargetStepFraction = 0x84,
    kTargetStep = 0x85,
    kTransparentValue = 0x86,
  };
  if (dma_running_) {
    return;  // (a job that writes to the controller's own registers)
  }
  dma_running_ = true;
  std::uint32_t list = static_cast<std::uint32_t>(cpu_registers_[kDmaLow]) |
                       static_cast<std::uint32_t>(cpu_registers_[kDmaMiddle]) << 8 |
                       static_cast<std::uint32_t>(cpu_registers_[kDmaBank] & 0x7F) << 16 |
                       static_cast<std::uint32_t>(cpu_registers_[kDmaMegabyte]) << 20;
  const auto next = [&]() -> std::uint8_t {
    spend(parts_per_clock());
    ++cpu_cycles;
    if (in_line) {
      return peek(cpu.PC++);
    }
    return far_peek(list++);
  };
  const auto word = [&]() -> std::uint32_t {
    const std::uint32_t low = next();
    return low | static_cast<std::uint32_t>(next()) << 8;
  };
  bool revision_b = dma_revision_b_;
  DmaEnd source, target;
  bool transparent = false;
  std::uint8_t transparent_value = 0;
  bool chained = true;
  while (chained) {
    if (enhanced) {
      for (std::uint8_t option = next(); option != kEnd; option = next()) {
        const std::uint8_t argument = (option & 0x80) != 0 ? next() : std::uint8_t{0};
        switch (option) {
        case kTransparencyOff: transparent = false; break;
        case kTransparencyOn: transparent = true; break;
        case kListOf11: revision_b = false; break;
        case kListOf12: revision_b = true; break;
        case kSourceMegabyte: source.megabyte = static_cast<std::uint32_t>(argument) << 20; break;
        case kTargetMegabyte: target.megabyte = static_cast<std::uint32_t>(argument) << 20; break;
        case kSourceStepFraction: source.step = (source.step & 0xFF00) | argument; break;
        case kSourceStep: source.step = (source.step & 0x00FF) | static_cast<std::uint32_t>(argument) << 8; break;
        case kTargetStepFraction: target.step = (target.step & 0xFF00) | argument; break;
        case kTargetStep: target.step = (target.step & 0x00FF) | static_cast<std::uint32_t>(argument) << 8; break;
        case kTransparentValue: transparent_value = argument; break;
        default: break;  // one that isn't known is passed over
        }
      }
    }
    const std::uint8_t command = next();
    const std::uint32_t count = word();
    const std::uint32_t source_address = word();
    const std::uint8_t source_bank = next();
    const std::uint32_t target_address = word();
    const std::uint8_t target_bank = next();
    const std::uint8_t second = revision_b ? next() : std::uint8_t{0};
    static_cast<void>(word());  // the modulo
    chained = (command & kChain) != 0;
    const auto set = [&](DmaEnd& end, std::uint32_t address, std::uint8_t bank, bool down, bool hold, bool modulo) {
      end.address = (static_cast<std::uint32_t>(bank & 0x0F) << 16 | address) << 8;
      end.io = (bank & kIo) != 0;
      end.down = revision_b ? down : (bank & kDown) != 0;
      end.hold = revision_b ? hold : (bank & kHold) != 0;
      end.modulo = revision_b ? modulo : (bank & kModulo) != 0;
    };
    set(source, source_address, source_bank, (command & kSourceDown) != 0, (second & kSourceHold) != 0,
        (second & kSourceModulo) != 0);
    set(target, target_address, target_bank, (command & kTargetDown) != 0, (second & kTargetHold) != 0,
        (second & kTargetModulo) != 0);
    const auto advance = [](DmaEnd& end) {
      if (!end.hold) {
        end.address = (end.down ? end.address - end.step : end.address + end.step) & 0x0FFF'FFFF;
      }
    };
    const auto fill = static_cast<std::uint8_t>(source_address);
    const std::uint8_t minterms = static_cast<std::uint8_t>((revision_b ? second : command) >> 4);
    const std::uint32_t length = count != 0 ? count : 0x10000u;
    for (std::uint32_t i = 0; i < length; ++i) {
      switch (command & kOperation) {
      case kFill:
        dma_write(target, fill);
        break;
      case kSwap: {
        const std::uint8_t from_source = dma_read(source), from_target = dma_read(target);
        dma_write(source, from_target);
        dma_write(target, from_source);
        break;
      }
      case kMix: {
        const std::uint8_t from_source = dma_read(source), from_target = dma_read(target);
        int mixed = 0;
        mixed |= (minterms & 1) != 0 ? ~from_source & ~from_target : 0;
        mixed |= (minterms & 2) != 0 ? ~from_source & from_target : 0;
        mixed |= (minterms & 4) != 0 ? from_source & ~from_target : 0;
        mixed |= (minterms & 8) != 0 ? from_source & from_target : 0;
        dma_write(target, static_cast<std::uint8_t>(mixed));
        break;
      }
      default: {  // kCopy
        const std::uint8_t value = dma_read(source);
        if (!transparent || value != transparent_value) {
          dma_write(target, value);
        }
        break;
      }
      }
      advance(source);
      advance(target);
    }
  }
  dma_running_ = false;
  update_interrupts();
}

// ---- the keyboard ----

void Machine::inputs_changed() {
  auto a = static_cast<std::uint8_t>(~joysticks[1]);
  auto b = static_cast<std::uint8_t>(~joysticks[0]);
  const std::uint8_t driven_a = cia1_.port_a_driven();
  const std::uint8_t driven_b = cia1_.port_b_driven();
  for (unsigned column = 0; column < 8; ++column) {
    if ((driven_a & (1 << column)) == 0) {
      b &= static_cast<std::uint8_t>(~keyboard[column]);
    }
    if ((keyboard[column] & ~driven_b) != 0) {
      a &= static_cast<std::uint8_t>(~(1 << column));
    }
  }
  if ((extra_port_pins() & kKeyColumn8) == 0) {
    b &= static_cast<std::uint8_t>(~keyboard[8]);
  }
  cia1_.set_port_a_input(a);
  cia1_.set_port_b_input(b);
}

void Machine::key_pressed(unsigned column, unsigned row) {
  const std::size_t index = column * 8 + row;
  if (index >= kTypedKeys.size() || typed_count_ >= typed_.size()) {
    return;
  }
  const std::uint8_t modifiers = misc_peek(kModifiers);
  const TypedKey key = kTypedKeys[index];
  std::uint8_t character = (modifiers & kShifts) != 0 ? key.shifted : key.plain;
  if ((modifiers & kControl) != 0 && character >= '@' && character < 0x80) {
    character &= 0x1F;
  }
  if (character == 0) {
    return;
  }
  const PetsciiWith with = (modifiers & kMega) != 0               ? Mega
                           : (modifiers & kShifts) != 0           ? Shift
                           : (modifiers & kControl) != 0          ? Control
                           : (modifiers & kCapsLockModifier) != 0 ? CapsLock
                                                                  : Nothing;
  typed_[typed_count_] = character;
  typed_petscii_[typed_count_] = kPetscii[with][index];
  typed_modifiers_[typed_count_] = modifiers;
  ++typed_count_;
}

void Machine::set_disk(std::shared_ptr<devices::FluxDisk> disk) {
  drive.disk = std::move(disk);
  fdc.disk_changed();
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("Board", 2, [&] {
    ar.sync_array("RAM", std::span(ram).first(kChipRam));
    ar.sync_array("Colour RAM", std::span(colour_ram));
    ar.sync_array("Attic RAM", std::span(attic));
    ar.sync_array("Characters", std::span(characters));
    ar.sync_array("Keyboard", std::span(keyboard));
    ar.sync_array("Joysticks", std::span(joysticks));
    ar.sync("Caps Lock", caps_lock);
    ar.sync("Restore", restore);
    ar.sync("Port", port_);
    ar.sync("Port direction", port_direction_);
    ar.sync("Forced fast", force_fast_);
    ar.sync("ROM protected", rom_protected_);
    ar.sync("Extra port", extra_port_);
    ar.sync("Extra port direction", extra_direction_);
    ar.sync("IEC port", iec_port_);
    ar.sync_array("Registers D600", std::span(misc_));
    ar.sync_array("Registers D700", std::span(cpu_registers_));
    ar.sync("DMA revision B", dma_revision_b_);
    ar.sync("Trap error", trap_error_);
    ar.sync_array("Typed", std::span(typed_));
    ar.sync_array("Typed modifiers", std::span(typed_modifiers_));
    ar.sync("Typed count", typed_count_);
    if (ar.section_version() >= 2) {
      ar.sync_array("Typed PETSCII", std::span(typed_petscii_));
    }
    ar.sync_array("SIDs used", std::span(sid_used_));
    ar.sync("Now", now_);
    ar.sync("Raster end", raster_end_);
    ar.sync("Tick at", tick_at_);
    ar.sync("Mains", mains_);
    ar.sync("Drive clocks", drive_clocks_);
    ar.sync("SID cycles", sid_cycles_);
    ar.sync_array("Audio counters", std::span(audio_counter_));
    ar.sync_array("Audio values", std::span(audio_value_));
    ar.sync("Audio phase", audio_phase_);
    ar.sync("Cycles", cycles);
    ar.sync("CPU cycles", cpu_cycles);
    ar.sync("NMI line", nmi_line_);
    vic.sync_state(ar);
    cia1_.sync_state(ar);
    cia2_.sync_state(ar);
    uart_.sync_state(ar);
    for (auto& sid : sids_) {
      sid->sync_state(ar);
    }
    drive.sync_state(ar);
    fdc.sync_state(ar);
    if (drive1541) {
      drive1541->sync_state(ar);
    }
    if (drive1581) {
      drive1581->sync_state(ar);
    }
    cpu.sync_state(ar);
  });
  if (ar.is_reading()) {
    next_event_ = std::min(raster_end_, tick_at_);
    update_speed();
    update_port();
  }
}

} // namespace vitrine::cores::mega65
