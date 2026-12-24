// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HomeLab 3 and 4 and the BraiLab 4, a HomeLab that speaks: a Z80 at 3 MHz, 64x32 characters, and up to 48K of RAM
// that the ROM switches in whole or with the screen and the keyboard in its place.
//
//   0000  the ROMs                     E800  the keyboard, the tape and the speaker
//   4000  RAM                          F800  2K of screen
//   D000  the BraiLab's fifth ROM
//
// OUT (7Fh) gives RAM from 4000 to FFFF, OUT (FFh) what is above. The BraiLab has a MEA 8000 at ports F8h and F9h.
//
// Written from the ROMs and from facts in MAME's driver (src/mame/homelab/homelab.cpp, BSD-3-Clause). See
// docs/homelab.md.

#include "cores/homelab/common.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/mea8000/mea8000.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::homelab {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 3'000'000; // the 12 MHz crystal, which times the dots, by four
constexpr int kLineCycles = 192;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines;
constexpr int kVisibleWidth = 624; // 52 us of dots at 12 MHz
constexpr int kColumns = 64;
constexpr int kPictureLeft = (kVisibleWidth - kColumns * 8) / 2;
constexpr int kPictureTop = 16;
constexpr int kPictureLines = 256;

constexpr std::size_t kRomSpace = 0x4000;
constexpr std::uint16_t kRamBase = 0x4000;
constexpr std::uint16_t kSpeechRomBase = 0xD000;
constexpr std::uint16_t kSpeechRomEnd = 0xE000;
constexpr std::uint16_t kInputBase = 0xE800;
constexpr std::uint16_t kInputEnd = 0xF000;
constexpr std::uint16_t kScreenBase = 0xF800;
constexpr std::size_t kScreenSize = 0x800;
constexpr std::size_t kLargestRam = 0xC000;
constexpr std::size_t kSmallRam = 0x4000;

constexpr std::uint8_t kPortBankMask = 0x7F; // both ports have these lines high; line 7 tells them apart
constexpr std::uint8_t kPortBankLine = 0x80;
constexpr std::uint8_t kPortSpeechData = 0xF8;
constexpr std::uint8_t kPortSpeechCommand = 0xF9;

constexpr std::uint16_t kOutputLine = 0x80;    // of the address of a look at the keyboard
constexpr std::uint16_t kNotConnected = 0x10;
constexpr std::size_t kBlankingLine = 2; // of the keyboard, at its first contact
constexpr std::size_t kTapeLine = 3;

// A sample of the speech every 60 clocks of its 3.84 MHz: 375 eighths of the processor's.
constexpr int kSpeechPart = 8;
constexpr int kSpeechWhole = 375;
constexpr int kSpeechScale = 300; // its volume's

class Homelab3;

struct Link {
  Homelab3* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// The ROM's waits for the tape to change: INC C; LD A,(HL); XOR D; RRA; JR NC, and the same without the count.
constexpr std::uint8_t kCountedWait[] = {0x0C, 0x7E, 0xAA, 0x1F, 0x30, 0xFA};
constexpr std::uint8_t kPlainWait[] = {0x7E, 0xA9, 0x1F, 0x30, 0xFB};
constexpr std::array<Z80TapeSkip::PollLoop, 2> kPollLoops = {{
    {kCountedWait, 31, 5, Cpu::C, false, 1, 1},
    {kPlainWait, 27, 4},
}};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

std::string name_of(const std::string& model) {
  return model == "homelab3" ? "HomeLab 3" : model == "brailab4" ? "BraiLab 4" : "HomeLab 4";
}

class Homelab3 final : public HomelabBase {
  friend struct Link;

public:
  explicit Homelab3(const CoreCreateParams& params)
      : HomelabBase(params, name_of(params.sync_settings.get_string("model")), kClockHz, kFrameCycles, kVisibleWidth),
        cpu_(Link{this}), rom_(load_program(params, kSpeechRomEnd)),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    speaks_ = params.sync_settings.get_string("model") == "brailab4";
    ram_size_ = params.sync_settings.get_string("ram") == "full" ? kLargestRam : kSmallRam;
    fit_common();
    ram_domain_.rebind(std::span(ram_).first(ram_size_));
    rom_domain_.rebind(std::span(rom_).first(kRomSpace));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(screen_domain_);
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
    while (frame_cycle_ < kFrameCycles) {
      if (frame_cycle_ % kLineCycles == 0) {
        draw_line(frame_cycle_ / kLineCycles);
      }
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      if (speaks_) {
        run_speech();
      }
      advance_clock(1);
    }
    return end_frame(flags);
  }

  void put_settings(const SettingsValues& settings) override {
    HomelabBase::put_settings(settings);
    speech_volume_ = static_cast<int>(settings.get_int("speech_volume"));
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("homelab3", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("screen", std::span(screen_));
      archive.sync("all_ram", all_ram_);
      archive.sync("speech_time", speech_time_);
      archive.sync("speech_level", speech_level_);
      cpu_.sync_state(archive);
      speech_.sync_state(archive);
      tape_skip_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    screen_.fill(0);
    reset_line();
  }
  void reset_line() override {
    all_ram_ = true;
    set_output(false);
    speech_.reset();
    cpu_.ResetLine();
  }

  // ---- speech ----
  void run_speech() {
    speech_time_ += kSpeechPart;
    if (speech_time_ < kSpeechWhole) {
      return;
    }
    speech_time_ -= kSpeechWhole;
    const std::int32_t level = speech_.sample() * speech_volume_ / kSpeechScale;
    if (level != speech_level_) {
      synth_.add_delta(sound_time(), level - speech_level_, level - speech_level_);
      speech_level_ = level;
    }
  }

  // ---- memory ----
  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    return address >= kRamBase && address < kRamBase + ram_size_ &&
           (all_ram_ || address < (speaks_ ? kSpeechRomBase : kSpeechRomEnd));
  }
  [[nodiscard]] std::uint8_t inputs(std::uint16_t address, bool tape) const {
    if ((address & kNotConnected) != 0) {
      return 0xFF;
    }
    const auto line = static_cast<std::size_t>(address & 0x0F);
    std::uint32_t value = 0xFF & ~keyboard_.line(line);
    if (line == kBlankingLine) {
      const int now = frame_cycle_ / kLineCycles;
      const bool blank = now < kPictureTop || now >= kPictureTop + kPictureLines;
      value = (value & 0xFE) | (blank ? 1u : 0u);
    } else if (line == kTapeLine) {
      value = (value & 0xFE) | (tape ? 1u : 0u);
    }
    return static_cast<std::uint8_t>(value);
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSpace) {
      return rom_[address];
    }
    if (is_ram(address)) {
      return ram_[address - kRamBase];
    }
    if (all_ram_) {
      return 0xFF;
    }
    if (address >= kScreenBase) {
      return screen_[address - kScreenBase];
    }
    if (address >= kInputBase && address < kInputEnd) {
      return inputs(address, false);
    }
    return speaks_ && address >= kSpeechRomBase && address < kSpeechRomEnd ? rom_[address] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      ram_[address - kRamBase] = value;
    } else if (!all_ram_ && address >= kScreenBase) {
      screen_[address - kScreenBase] = value;
    }
  }
  [[nodiscard]] bool is_input(std::uint16_t address) const {
    return !all_ram_ && address >= kInputBase && address < kInputEnd;
  }

  std::uint8_t read(std::uint16_t address) {
    if (!is_input(address)) {
      return peek(address);
    }
    look(address);
    const bool level = cassette_.ear();
    if ((address & kNotConnected) == 0) {
      if ((address & 0x0F) == kTapeLine) {
        tape_sound_.set_level(synth_, sound_time(), level);
        tape_skip_.seen(level);
      } else {
        polled_ = true;
      }
    }
    return inputs(address, level);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_input(address)) {
      look(address);
      return;
    }
    poke(address, value);
  }
  // Every access to the keyboard sets the output by its address.
  void look(std::uint16_t address) { set_output((address & kOutputLine) == 0); }

  std::uint8_t in(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    return speaks_ && (low == kPortSpeechData || low == kPortSpeechCommand) ? speech_.status() : std::uint8_t{0xFF};
  }
  void out(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if ((low & kPortBankMask) == kPortBankMask) {
      all_ram_ = (low & kPortBankLine) == 0;
    } else if (speaks_ && low == kPortSpeechData) {
      speech_.write_data(value);
    } else if (speaks_ && low == kPortSpeechCommand) {
      speech_.write_command(value);
    }
  }

  // ---- the picture ----
  void draw_line(int line) {
    if (line >= kVisibleLines) {
      return;
    }
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleWidth;
    std::fill_n(out, kVisibleWidth, kBlack);
    const int picture_line = line - kPictureTop;
    if (picture_line < 0 || picture_line >= kPictureLines) {
      return;
    }
    out += kPictureLeft;
    const std::uint8_t* text = screen_.data() + static_cast<std::ptrdiff_t>(picture_line / 8) * kColumns;
    const int row = (picture_line % 8) << 8;
    for (int column = 0; column < kColumns; ++column) {
      const std::uint8_t dots = characters_[static_cast<std::size_t>(text[column] | row)];
      for (int bit = 7; bit >= 0; --bit) {
        *out = ((dots >> bit) & 1) != 0 ? ink_ : kBlack;
        ++out;
      }
    }
  }

  Cpu cpu_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kLargestRam> ram_{};
  std::array<std::uint8_t, kScreenSize> screen_{};
  std::size_t ram_size_ = kLargestRam;
  bool speaks_ = false;
  bool all_ram_ = true;

  devices::Mea8000 speech_;
  int speech_volume_ = 100;
  std::int32_t speech_time_ = 0;
  std::int32_t speech_level_ = 0; // as the mixer has it

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain screen_domain_{"Screen", std::span(screen_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->out(port, value); }
void Link::OnExecFetch(std::uint16_t address) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), {machine_->clock_}, address,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
}

} // namespace

std::unique_ptr<Core> make_homelab3(const CoreCreateParams& params) { return std::make_unique<Homelab3>(params); }

} // namespace vitrine::cores::homelab
