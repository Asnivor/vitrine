// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/smp/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/soc/snes_sound/snes_sound.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::uint16_t kBootStart = 0xFFC0;
constexpr std::uint8_t kTestAtReset = 0x0A;
// of the test register
constexpr unsigned kTimersOff = 0x01;
constexpr unsigned kMemoryWritable = 0x02;
constexpr unsigned kMemoryOff = 0x04;
constexpr unsigned kTimersOn = 0x08;

// A cycle's length by the test register's two speeds, for the processor and for the timers. The two slowest ones don't
// work as they should in the chip.
constexpr std::array<std::uint8_t, 4> kCycle = {2, 4, 10, 20};
constexpr std::array<std::uint8_t, 4> kTimerCycle = {2, 4, 8, 16};
constexpr std::array<std::uint8_t, 3> kTimerPeriods = {128, 128, 16};
constexpr int kDspStep = 2;

// Our own boot program, which speaks as Sony's does: it shows AAh and BBh at the first two ports and waits for CCh,
// then takes blocks. The third and fourth port have an address, the second says whether bytes follow (each with its
// number at the first port, which it answers) or the program there is to be begun. Programs come back to FFC0h and
// FFC9h.
constexpr std::array<std::uint8_t, SnesSound::kBootSize> kOwnBoot = {
    0xE8, 0x00,       // FFC0        mov  a,#$00
    0x5D,             // FFC2        mov  x,a
    0xBD,             // FFC3 clear: mov  sp,x          ; ends at EFh
    0xAF,             // FFC4        mov  (x)+,a
    0xC8, 0xF0,       // FFC5        cmp  x,#$F0
    0xD0, 0xFA,       // FFC7        bne  clear
    0xE8, 0xAA,       // FFC9        mov  a,#$AA
    0x8D, 0xBB,       // FFCB        mov  y,#$BB
    0xDA, 0xF4,       // FFCD        movw $F4,ya
    0x78, 0xCC, 0xF4, // FFCF wait:  cmp  $F4,#$CC
    0xD0, 0xFB,       // FFD2        bne  wait
    0xBA, 0xF6,       // FFD4 block: movw ya,$F6
    0xDA, 0x00,       // FFD6        movw $00,ya
    0xBA, 0xF4,       // FFD8        movw ya,$F4
    0xC4, 0xF4,       // FFDA        mov  $F4,a
    0xDD,             // FFDC        mov  a,y
    0x5D,             // FFDD        mov  x,a
    0xF0, 0x19,       // FFDE        beq  begin
    0xEB, 0xF4,       // FFE0 first: mov  y,$F4
    0xD0, 0xFC,       // FFE2        bne  first
    0x7E, 0xF4,       // FFE4 next:  cmp  y,$F4
    0xF0, 0x04,       // FFE6        beq  take
    0x10, 0xFA,       // FFE8        bpl  next
    0x2F, 0xE8,       // FFEA        bra  block
    0xE4, 0xF5,       // FFEC take:  mov  a,$F5
    0xCB, 0xF4,       // FFEE        mov  $F4,y
    0xD7, 0x00,       // FFF0        mov  [$00]+y,a
    0xFC,             // FFF2        inc  y
    0xD0, 0xEF,       // FFF3        bne  next
    0xAB, 0x01,       // FFF5        inc  $01
    0x2F, 0xEB,       // FFF7        bra  next
    0x1F, 0x00, 0x00, // FFF9 begin: jmp  [!$0000+x]
    0x00, 0x00,       // FFFC
    0xC0, 0xFF        // FFFE        the vector
};

} // namespace

SnesSound::SnesSound() : boot_(kOwnBoot), dsp_(ram_) { power_on(); }

void SnesSound::set_boot_rom(std::span<const std::uint8_t> rom) {
  if (rom.size() == kBootSize) {
    std::ranges::copy(rom, boot_.begin());
  }
}

void SnesSound::power_on() {
  constexpr std::size_t kStripe = 0x20;
  for (std::size_t at = 0; at < ram_.size(); ++at) {
    ram_[at] = (at & kStripe) != 0 ? 0xFF : 0x00;
  }
  now_ = dsp_now_ = 0;
  reset();
}

void SnesSound::reset() {
  dsp_.reset();
  dsp_now_ = now_;
  cpu_.reset(static_cast<std::uint16_t>(boot_[kBootSize - 1] << 8 | boot_[kBootSize - 2]));
  from_console_ = {};
  to_console_ = {};
  timers_ = {};
  spare_ = {};
  dsp_address_ = 0;
  test_ = kTestAtReset;
  boot_visible_ = true;
}

void SnesSound::run_to(std::int64_t time) {
  for (;;) {
    const Spc700::Cycle cycle = cpu_.cycle();
    const std::size_t at_speed = speed(cycle);
    // Reading a port takes the console's value in the middle of the cycle.
    const int parts = cycle.bus == Spc700::Bus::Read && is_port(cycle.address) ? 2 : 1;
    const int length = kCycle[at_speed] / parts;
    const unsigned timers = kTimerCycle[at_speed] / static_cast<unsigned>(parts);
    if (now_ + length >= time) {
      return;
    }
    now_ += length;
    while (dsp_now_ < now_) {
      if (dsp_.step()) {
        samples_.push_back({dsp_now_, dsp_.sample()});
      }
      dsp_now_ += kDspStep;
    }
    run_timers(timers);
    access(cycle);
    if (parts == 2) {
      now_ += length;
      run_timers(timers);
    }
  }
}

std::size_t SnesSound::speed(const Spc700::Cycle& cycle) const {
  const bool outside = cycle.bus != Spc700::Bus::Idle && (cycle.address & 0xFFF0) != 0x00F0 &&
                       !(cycle.address >= kBootStart && boot_visible_);
  return (outside ? test_ >> 4 : test_ >> 6) & 3U;
}

void SnesSound::access(const Spc700::Cycle& cycle) {
  switch (cycle.bus) {
  case Spc700::Bus::Idle:
    cpu_.complete();
    break;
  case Spc700::Bus::Read:
    cpu_.complete(read(cycle.address));
    break;
  case Spc700::Bus::Write:
    write(cycle.address, cycle.value);
    cpu_.complete();
    break;
  }
}

std::uint8_t SnesSound::read(std::uint16_t address) {
  if ((address & 0xFFF0) == 0x00F0) {
    return read_register(address);
  }
  if (address >= kBootStart && boot_visible_) {
    return boot_[address - kBootStart];
  }
  constexpr std::uint8_t kNothing = 0x5A;
  return (test_ & kMemoryOff) != 0 ? kNothing : ram_[address];
}

std::uint8_t SnesSound::read_register(std::uint16_t address) {
  switch (address) {
  case 0xF2:
    return dsp_address_;
  case 0xF3:
    return dsp_.read(dsp_address_);
  case 0xF4:
  case 0xF5:
  case 0xF6:
  case 0xF7:
    return from_console_[address & 3];
  case 0xF8:
  case 0xF9:
    return spare_[address & 1];
  case 0xFD:
  case 0xFE:
  case 0xFF: {
    Timer& timer = timers_[address - 0xFDU];
    const std::uint8_t count = timer.output;
    timer.output = 0;
    return count;
  }
  default:
    return 0;
  }
}

// The memory below the registers is written as well.
void SnesSound::write(std::uint16_t address, std::uint8_t value) {
  if ((test_ & (kMemoryWritable | kMemoryOff)) == kMemoryWritable) {
    ram_[address] = value;
  }
  if ((address & 0xFFF0) == 0x00F0) {
    write_register(address, value);
  }
}

void SnesSound::write_register(std::uint16_t address, std::uint8_t value) {
  switch (address) {
  case 0xF0:
    if ((cpu_.psw & Spc700::kDirectPage) == 0) {
      test_ = value;
      std::ranges::for_each(timers_, [this](Timer& timer) { move_timer(timer); });
    }
    break;
  case 0xF1:
    write_control(value);
    break;
  case 0xF2:
    dsp_address_ = value;
    break;
  case 0xF3:
    if (dsp_address_ < 0x80) {
      dsp_.write(dsp_address_, value);
    }
    break;
  case 0xF4:
  case 0xF5:
  case 0xF6:
  case 0xF7:
    to_console_[address & 3] = value;
    break;
  case 0xF8:
  case 0xF9:
    spare_[address & 1] = value;
    break;
  case 0xFA:
  case 0xFB:
  case 0xFC:
    timers_[address - 0xFAU].target = value;
    break;
  default:
    break;
  }
}

void SnesSound::write_control(std::uint8_t value) {
  for (std::size_t index = 0; index < kTimers; ++index) {
    Timer& timer = timers_[index];
    const bool on = (value >> index & 1) != 0;
    if (on && !timer.enabled) {
      timer.count = 0;
      timer.output = 0;
    }
    timer.enabled = on;
  }
  if ((value & 0x10) != 0) {
    from_console_[0] = from_console_[1] = 0;
  }
  if ((value & 0x20) != 0) {
    from_console_[2] = from_console_[3] = 0;
  }
  boot_visible_ = (value & 0x80) != 0;
}

void SnesSound::run_timers(unsigned time) {
  for (std::size_t index = 0; index < kTimers; ++index) {
    Timer& timer = timers_[index];
    timer.clock = static_cast<std::uint8_t>(timer.clock + time);
    if (timer.clock >= kTimerPeriods[index]) {
      timer.clock = static_cast<std::uint8_t>(timer.clock - kTimerPeriods[index]);
      timer.half = !timer.half;
      move_timer(timer);
    }
  }
}

// Counts when the line falls, which the test register can bring about too.
void SnesSound::move_timer(Timer& timer) {
  const bool line = timer.half && (test_ & (kTimersOff | kTimersOn)) == kTimersOn;
  const bool fell = timer.line && !line;
  timer.line = line;
  if (!fell || !timer.enabled) {
    return;
  }
  ++timer.count;
  if (timer.count == timer.target) {
    timer.count = 0;
    timer.output = static_cast<std::uint8_t>((timer.output + 1U) & 0x0F);
  }
}

void SnesSound::sync_state(emu::StateArchive& archive) {
  archive.section("snes_sound", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    cpu_.sync_state(archive);
    dsp_.sync_state(archive);
    archive.sync("now", now_);
    archive.sync("dsp_now", dsp_now_);
    archive.sync_array("from_console", std::span(from_console_));
    archive.sync_array("to_console", std::span(to_console_));
    for (Timer& timer : timers_) {
      archive.sync("clock", timer.clock);
      archive.sync("half", timer.half);
      archive.sync("line", timer.line);
      archive.sync("enabled", timer.enabled);
      archive.sync("target", timer.target);
      archive.sync("count", timer.count);
      archive.sync("output", timer.output);
    }
    archive.sync_array("spare", std::span(spare_));
    archive.sync("dsp_address", dsp_address_);
    archive.sync("test", test_);
    archive.sync("boot_visible", boot_visible_);
  });
  if (archive.is_reading()) {
    samples_.clear();
  }
}

} // namespace vitrine::devices
