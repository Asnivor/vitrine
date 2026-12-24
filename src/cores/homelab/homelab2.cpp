// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HomeLab 2, a computer to build at home by József and Endre Lukács (1982), which was sold as the Aircomp-16 too: a
// Z80 at 4 MHz, whose own fetches make the picture.
//
//   0000  the ROMs                     4000  RAM; 6000 is the picture in the graphics mode
//   3800  the RESET key                C000  1K of text, 40 characters a line
//   3A00  the keyboard                 E000  the picture's lines while it is on; the tape while it is off
//   3C00  a pulse for speaker and tape
//   3E00  the picture off, 3F00 on     3900  the graphics mode
//
// At each frame the NMI calls the ROM, which jumps to E000 and "runs" a line: the hardware shows the byte at that place
// of the text or picture, and gives the processor LD A,A thirty-nine times and then an RST back to the ROM.
//
// Written from the ROM and from facts in MAME's driver (src/mame/homelab/homelab.cpp, BSD-3-Clause). See
// docs/homelab.md.

#include "cores/homelab/common.h"
#include "cores/homelab/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::homelab {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 4'000'000;
constexpr int kFrameCycles = kClockHz / 50;
constexpr int kVisibleWidth = 416;
constexpr int kColumns = 40;
constexpr int kPictureLeft = 48;
constexpr int kPictureTop = 44; // of the ROM's 200 lines
constexpr int kPulseCycles = 40; // 10 us, as the ROM's own readers need it at least; the real one's is not known

constexpr std::size_t kRomSpace = 0x3000;
constexpr std::uint16_t kResetKeyBase = 0x3800;
constexpr std::uint16_t kKeyBase = 0x3A00;
constexpr std::uint16_t kPulseBase = 0x3C00;
constexpr std::uint16_t kModeBase = 0x3E00;
constexpr std::uint16_t kRamBase = 0x4000;
constexpr std::uint16_t kTextBase = 0xC000;
constexpr std::uint16_t kTextEnd = 0xD000;
constexpr std::uint16_t kVideoBase = 0xE000;
constexpr std::size_t kTextSize = 0x400;
constexpr std::size_t kLargestRam = 0x8000;
constexpr std::size_t kPictureInRam = 0x2000;
constexpr int kSwitchOn = 0x100; // the address line that tells the pairs of switches apart

constexpr std::uint8_t kLoadAA = 0x7F;
constexpr std::uint8_t kRestart30 = 0xF7;
constexpr std::uint8_t kRestart38 = 0xFF;

class Homelab2;

struct Link {
  Homelab2* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t /*port*/) { return 0xFF; }
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// The ROM's two waits for a pulse: DEC L; SCF; BIT 0,(HL); JR NZ and BIT 0,(HL); RET NZ; DEC L; JR NZ.
constexpr std::uint8_t kWaitForEnd[] = {0x2D, 0x37, 0xCB, 0x46, 0x20, 0xFA};
constexpr std::uint8_t kWaitForPulse[] = {0xCB, 0x46, 0xC0, 0x2D, 0x20, 0xFA};
constexpr std::array<Z80TapeSkip::PollLoop, 2> kPollLoops = {{
    {kWaitForEnd, 32, 5, Cpu::L, false, -1, 2},
    {kWaitForPulse, 33, 5, Cpu::L, false, -1, 0, true},
}};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

class Homelab2 final : public HomelabBase {
  friend struct Link;

public:
  explicit Homelab2(const CoreCreateParams& params)
      : HomelabBase(params, "HomeLab 2", kClockHz, kFrameCycles, kVisibleWidth), cpu_(Link{this}),
        rom_(load_program(params, kRomSpace)), reset_key_(keyboard_.key_index(kResetKey)),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    ram_size_ = params.sync_settings.get_string("ram") == "full" ? kLargestRam : kLargestRam / 2;
    fit_common();
    ram_domain_.rebind(std::span(ram_).first(ram_size_));
    rom_domain_.rebind(std::span(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(text_domain_);
    add_domain(rom_domain_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    std::ranges::fill(framebuffer_, kBlack);
    line_ = 0;
    cpu_.SetNonMaskableInterrupt(false);
    cpu_.SetNonMaskableInterrupt(picture_on_);
    while (frame_cycle_ < kFrameCycles) {
      if (pulse_left_ > 0) {
        --pulse_left_;
        if (pulse_left_ == 0) {
          set_output(false);
        }
      }
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    return end_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("homelab2", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("text", std::span(text_));
      archive.sync("picture_on", picture_on_);
      archive.sync("graphics", graphics_);
      archive.sync("column", column_);
      archive.sync("line", line_);
      archive.sync("pulse_left", pulse_left_);
      cpu_.sync_state(archive);
      tape_skip_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    text_.fill(0);
    reset_line();
  }
  void reset_line() override {
    picture_on_ = false;
    graphics_ = false;
    column_ = 0;
    line_ = 0;
    pulse_left_ = 0;
    set_output(false);
    cpu_.ResetLine();
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t keys(std::uint16_t address) const {
    std::uint32_t down = 0;
    for (std::size_t line = 0; line < 8; ++line) {
      if (((address >> line) & 1) == 0) {
        down |= keyboard_.line(line);
      }
    }
    return static_cast<std::uint8_t>(~down & 0xFF);
  }
  // What every read gives but those of the picture and the tape.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSpace) {
      return rom_[address];
    }
    if (address >= kRamBase && address < kRamBase + ram_size_) {
      return ram_[address - kRamBase];
    }
    if (address >= kTextBase && address < kTextEnd) {
      return text_[address % kTextSize];
    }
    if (address >= kResetKeyBase && address < kKeyBase) {
      return keyboard_.pressed(reset_key_) ? 1 : 0;
    }
    return address >= kKeyBase && address < kPulseBase ? keys(address) : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRamBase && address < kRamBase + ram_size_) {
      ram_[address - kRamBase] = value;
    } else if (address >= kTextBase && address < kTextEnd) {
      text_[address % kTextSize] = value;
    }
  }

  std::uint8_t read(std::uint16_t address, bool opcode) {
    if (address >= kVideoBase) {
      if (picture_on_ && opcode) {
        return show_byte(address - kVideoBase);
      }
      const bool level = cassette_.ear();
      tape_sound_.set_level(synth_, sound_time(), level);
      tape_skip_.seen(level);
      return level ? 0xFF : 0x00;
    }
    polled_ = polled_ || (address >= kResetKeyBase && address < kPulseBase);
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kResetKeyBase || address >= kRamBase) {
      poke(address, value);
      return;
    }
    const bool on = (address & kSwitchOn) != 0;
    if (address < kKeyBase) {
      if (on) {
        graphics_ = true;
        column_ = 0;
      }
    } else if (address >= kModeBase) {
      picture_on_ = on;
      if (on) {
        graphics_ = false;
        column_ = 0;
        cpu_.SetNonMaskableInterrupt(false);
      }
    } else if (address >= kPulseBase) {
      set_output(true);
      pulse_left_ = kPulseCycles;
    }
  }

  // ---- the picture ----
  std::uint8_t show_byte(int offset) {
    std::uint8_t dots = 0;
    if (graphics_) {
      dots = ram_[kPictureInRam + static_cast<std::size_t>(offset)];
    } else {
      const int row = ((offset - 1) & 0x1C00) >> 10;
      const int character = text_[static_cast<std::size_t>(offset) % kTextSize];
      dots = characters_[static_cast<std::size_t>(character | (row << 8))];
    }
    const int line = kPictureTop + line_;
    if (line < kVisibleLines) {
      std::uint32_t* out =
          framebuffer_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleWidth + kPictureLeft + column_ * 8;
      for (int bit = 7; bit >= 0; --bit) {
        *out = ((dots >> bit) & 1) != 0 ? ink_ : kBlack;
        ++out;
      }
    }
    ++column_;
    if (column_ < kColumns) {
      return kLoadAA;
    }
    column_ = 0;
    ++line_;
    return graphics_ ? kRestart30 : kRestart38;
  }

  Cpu cpu_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kLargestRam> ram_{};
  std::array<std::uint8_t, kTextSize> text_{};
  std::size_t ram_size_ = kLargestRam;
  std::size_t reset_key_;
  bool picture_on_ = false;
  bool graphics_ = false;
  std::int32_t column_ = 0; // of the picture's next byte
  std::int32_t line_ = 0;
  std::int32_t pulse_left_ = 0;

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain text_domain_{"Screen", std::span(text_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read(address, true); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address, false);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->debug_.port_write(port, value); }
void Link::OnExecFetch(std::uint16_t address) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), {machine_->clock_}, address,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
}

} // namespace

std::unique_ptr<Core> make_homelab2(const CoreCreateParams& params) { return std::make_unique<Homelab2>(params); }

} // namespace vitrine::cores::homelab
