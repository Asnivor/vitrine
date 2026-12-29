// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/mame/ti/geneve.cpp (the board: what the TMS9901's pins are, the clock's upper bits, the
//   GenMod's memory)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Myarc Geneve 9640 (1987): a whole computer on a card for the TI-99/4A's expansion box, in place of the cable to
// the console. A TMS9995, 512K of memory behind a mapper, Yamaha's V9938 and a PC XT's keyboard, with its own system,
// MDOS, and a mode in which it is a TI-99/4A. See docs/geneve.md.

#include "cores/geneve/geneve.h"

#include "cores/geneve/disks.h"
#include "cores/geneve/gate_array.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/calendar.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/ti99/speech.h"
#include "cores/tutor/tms9995_debug.h"
#include "devices/cpu/tms9900/tms9995.h"
#include "devices/io/tms9901/tms9901.h"
#include "devices/rtc/mm58274/mm58274.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/video/v9938/v9938.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::V9938;
using geneve::GateArray;

constexpr int kClockHz = 3'000'000;     // the processor's cycles, a quarter of its crystal
constexpr int kTwiceDotHz = 10'738'635; // the video chip's dots are a quarter of 21.47727 MHz
constexpr int kFrameDots = 262 * V9938::kLineDots;
constexpr int kLongestFrame = 50'065; // cycles; most are one shorter
constexpr int kServiceCycles = 32;    // how often the devices are brought up to date
constexpr int kSoundHz = 3'579'545;
constexpr int kSoundDivider = 16;
constexpr std::int64_t kKeyboardTicks = ibmpc::kTicksPerSecond / kClockHz;

constexpr std::size_t kMemorySpace = 0x200000;
constexpr std::size_t kRomSize = 0x4000;
constexpr int kPages = 256;
constexpr int kBoardPages = 0x40; // 512K
constexpr int kFirstSramPage = 0xE8;
constexpr int kStockSramPage = 0xEC;
constexpr int kDevicePage = GateArray::kBoxPage + 2; // 4000 to 5FFF in the box: the cards' ROMs
constexpr int kSpeechPage = GateArray::kBoxPage + 4;

struct BootRom {
  const char* version;
  const char* label;
  const char* firmware;
  const char* sha1;
};
constexpr std::array<BootRom, 3> kGeneveRoms{{
    {"0.98", "0.98 (1987)", "geneve.boot098", "2d5d09177afe97d63ceb3ad59b498b1c9e2153f7"},
    {"1.00", "1.00 (1990)", "geneve.boot100", "b44618b54dabac3882543e18555d482b299e0109"},
    {"2.00", "2.00 (2021)", "geneve.boot200", "15d3bb48edb301364ecbd42025c4a2539cc3070d"},
}};
constexpr std::array<BootRom, 2> kGenmodRoms{{
    {"1.00", "1.00 (1990)", "geneve.genmod100", "6ef297eda78dc705946f6494e9d7e95e5216ec47"},
    {"2.00", "2.00 (2021)", "geneve.genmod200", "139ed03d365b21123295cd99c73736ee424dbb74"},
}};

const BootRom& boot_rom(bool genmod, std::string_view version) {
  const std::span<const BootRom> roms = genmod ? std::span<const BootRom>(kGenmodRoms) : std::span(kGeneveRoms);
  const auto found = std::ranges::find_if(roms, [&](const BootRom& rom) { return version == rom.version; });
  return found != roms.end() ? *found : roms.front();
}

// The disk card belongs to the TI-99/4A's core, which asks for the ROMs by its own names.
CoreCreateParams card_params(const CoreCreateParams& params) {
  CoreCreateParams result = params;
  result.firmware = [firmware = params.firmware](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    constexpr std::string_view kTheirs = "ti99.";
    if (!firmware || !id.starts_with(kTheirs)) {
      return std::nullopt;
    }
    return firmware("geneve." + std::string(id.substr(kTheirs.size())));
  };
  return result;
}

class Geneve;

struct Link {
  Geneve* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool cru_read(int bit);
  void cru_write(int bit, bool level);
  void external(int /*opcode*/) {}
};
using Cpu = devices::Tms9995<Link>;

class Geneve final : public MachineBase {
  friend struct Link;

public:
  explicit Geneve(const CoreCreateParams& params)
      : MachineBase("Geneve 9640", kClockHz, kLongestFrame),
        genmod_(params.sync_settings.get_string("model") == "genmod"), turbo_(params.sync_settings.get_bool("turbo")),
        ti_memory_(params.sync_settings.get_bool("ti_memory")), link_{this}, cpu_(link_),
        keyboard_(controller_,
                  params.sync_settings.get_string("keyboard") == "83" ? ibmpc::KeyboardKind::kPc83
                                                                      : ibmpc::KeyboardKind::kEnhanced101,
                  false),
        disks_(card_params(params)), drives_{geneve::DriveSlot(disks_, 0), geneve::DriveSlot(disks_, 1),
                                             geneve::DriveSlot(disks_, 2), geneve::DriveSlot(disks_, 3)},
        drive_watch_(disks_), memory_(kMemorySpace),
        debug_(
            cpu_, clock_, [this](std::uint16_t address) { return peek(address); },
            [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(memory_).first(static_cast<std::size_t>(kBoardPages) * GateArray::kPageSize)),
        sram_domain_("Fast RAM",
                     std::span(memory_).subspan(static_cast<std::size_t>(kFirstSramPage) * GateArray::kPageSize,
                                                static_cast<std::size_t>(GateArray::kRomPage - kFirstSramPage) *
                                                    GateArray::kPageSize)),
        vram_domain_("Video RAM", std::span<std::uint8_t>(video_.vram())), own_domain_("CPU RAM", cpu_.memory()),
        rom_domain_(
            "Boot ROM",
            std::span(memory_).subspan(static_cast<std::size_t>(GateArray::kRomPage) * GateArray::kPageSize, kRomSize),
            false) {
    const auto start = Calendar::from_text(params.sync_settings.get_string("clock"));
    if (!start) {
      throw std::runtime_error("The Geneve's clock needs a date like 1988-06-01 12:00:00.");
    }
    start_ = *start;
    if (params.sync_settings.get_bool("speech")) {
      speech_.emplace(kClockHz, params, "geneve.speech");
    }
    load_rom(params);
    map_memory(params.sync_settings.get_bool("fast_ram"));
    add_controls();
    for (std::size_t drive = 0; drive < static_cast<std::size_t>(disks_.drive_count()); ++drive) {
      bay_.attach(drives_[drive]);
    }
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample_controls(input);
    const std::int64_t begun = clock_ - frame_cycle_;
    frame_end_dot_ += kFrameDots;
    const std::int64_t end = cycle_of(frame_end_dot_);
    while (clock_ < end) {
      if (disks_.waiting(clock_)) {
        advance_clock(kWaitStep); // the card holds the processor until its byte is there
      } else {
        debug_.instruction();
        advance_clock(cpu_.step());
      }
      if (clock_ >= next_service_) {
        service();
      }
    }
    video_.run_to(frame_end_dot_);
    sound_to(end);
    return end_frame(flags, static_cast<int>(end - begun));
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = V9938::kWidth;
    const int height = video_.visible_lines() * 2;
    return {video_.pixels(), kWidth, height, kWidth, kWidth * 8 / 7, height};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(kTwiceDotHz), static_cast<std::uint64_t>(2 * kFrameDots)};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("geneve", 1, [&] {
      archive.sync_array("memory", std::span(memory_).first(kMemorySpace - kRomSpace));
      archive.sync("next_service", next_service_);
      archive.sync("frame_end_dot", frame_end_dot_);
      archive.sync("sound_tick", sound_tick_);
      archive.sync("video_ready", video_ready_);
      archive.sync("mouse_left", mouse_left_);
      archive.sync_array("joysticks", std::span(joysticks_));
      cpu_.sync_state(archive);
      gate_array_.sync_state(archive);
      interface_.sync_state(archive, "tms9901");
      video_.sync_state(archive);
      sound_.sync_state(archive);
      rtc_.sync_state(archive, "clock");
      keyboard_.sync_state(archive);
      disks_.sync_state(archive);
      if (speech_) {
        speech_->sync_state(archive);
      }
    });
  }

private:
  static constexpr int kWaitStep = 4;
  static constexpr std::size_t kRomSpace =
      static_cast<std::size_t>(kPages - GateArray::kRomPage) * GateArray::kPageSize;
  static constexpr std::array<const char*, 5> kSticks{"Fire", "Left", "Right", "Down", "Up"}; // from input 3 on

  void load_rom(const CoreCreateParams& params) {
    const BootRom& rom = boot_rom(genmod_, params.sync_settings.get_string(genmod_ ? "genmod_rom" : "boot_rom"));
    const auto image = params.firmware ? params.firmware(rom.firmware) : std::nullopt;
    if (!image || image->size() != kRomSize) {
      throw std::runtime_error(std::string("The Geneve needs its boot ROM (") + rom.firmware +
                               "): see the firmware manager.");
    }
    for (std::size_t at = kMemorySpace - kRomSpace; at < kMemorySpace; at += kRomSize) {
      std::ranges::copy(*image, memory_.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }

  void map_memory(bool more_sram) {
    for (int page = 0; page < GateArray::kRomPage; ++page) {
      const bool memex = genmod_ && page != kDevicePage && page != kSpeechPage;
      const bool sram = page >= (more_sram ? kFirstSramPage : kStockSramPage);
      ram_page_[static_cast<std::size_t>(page)] = memex || page < kBoardPages || sram;
    }
  }

  void add_controls() {
    for (std::size_t player = 0; player < joystick_buttons_.size(); ++player) {
      for (std::size_t action = 0; action < kSticks.size(); ++action) {
        joystick_buttons_[player][action] =
            controller_.add_button("P" + std::to_string(player + 1) + " " + kSticks[action], "Joysticks");
      }
    }
    mouse_x_ = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
    mouse_y_ = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_buttons_ = {controller_.add_button("P1 Mouse Left", "Mouse"),
                      controller_.add_button("P1 Mouse Middle", "Mouse"),
                      controller_.add_button("P1 Mouse Right", "Mouse")};
    add_power_buttons();
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(keyboard_);
    offer<DriveActivity>(drive_watch_);
    offer<DriveLight>(drive_watch_);
    offer_debugger(debug_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(sram_domain_);
    add_domain(vram_domain_);
    add_domain(own_domain_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(memory_.begin(), memory_.end() - static_cast<std::ptrdiff_t>(kRomSpace), std::uint8_t{0});
    std::ranges::fill(cpu_.memory(), std::uint8_t{0});
    video_.power_on(dot_of(clock_));
    frame_end_dot_ = dot_of(clock_);
    rtc_.run_to(clock_);
    rtc_.set_time(start_.year, start_.month, start_.day, start_.weekday + 1, start_.hour, start_.minute);
    keyboard_.reset(clock_ * kKeyboardTicks);
    sound_.reset(false);
    if (speech_) {
      speech_->restart_clock(clock_);
    }
    reset_line();
  }
  void reset_line() override {
    gate_array_.reset();
    interface_.reset(clock_);
    video_.reset();
    disks_.reset(clock_);
    if (speech_) {
      speech_->reset();
    }
    video_ready_ = clock_;
    next_service_ = clock_;
    sound_tick_ = clock_ * kSoundHz / (std::int64_t{kClockHz} * kSoundDivider);
    update_pins();
    cpu_.reset();
  }

  // ---- time ----
  static std::int64_t dot_of(std::int64_t cycle) { return cycle * kTwiceDotHz / (2 * kClockHz); }
  static std::int64_t cycle_of(std::int64_t dot) { return (dot * 2 * kClockHz + kTwiceDotHz - 1) / kTwiceDotHz; }
  // Within an instruction.
  [[nodiscard]] std::int64_t now() const { return clock_ + cpu_.elapsed(); }

  void service() {
    next_service_ = clock_ + kServiceCycles;
    video_.run_to(dot_of(clock_));
    interface_.advance(clock_);
    rtc_.run_to(clock_);
    disks_.run_to(clock_);
    if (const std::int64_t time = clock_ * kKeyboardTicks; time >= keyboard_.next_event()) {
      if (const int code = keyboard_.receive(time); code >= 0) {
        gate_array_.take_code(static_cast<std::uint8_t>(code));
      }
      keyboard_.set_ready(gate_array_.keyboard_ready(), time);
    }
    update_pins();
  }

  void sound_to(std::int64_t cycle) {
    constexpr std::int64_t kTick = std::int64_t{kClockHz} * kSoundDivider;
    const std::int64_t begun = clock_ - frame_cycle_;
    if (speech_) {
      speech_->run_to(cycle, synth_, begun);
    }
    while (sound_tick_ * kTick < cycle * kSoundHz) {
      const std::int64_t at = std::max<std::int64_t>(sound_tick_ * kTick / kSoundHz - begun, 0);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
      ++sound_tick_;
    }
  }

  // ---- the TMS9901's pins ----
  void update_pins() {
    constexpr int kVideo = 2;
    constexpr int kFirstStick = 3;
    constexpr int kKeyboard = 8;
    constexpr int kGrounded = 9;
    constexpr int kMouse = 10;
    constexpr int kClock = 11;
    constexpr int kStickPort = 2; // high for the first joystick
    interface_.set_interrupt_pin(kVideo, !video_.interrupt());
    const std::uint8_t stick = joysticks_[interface_.port(kStickPort, true) ? 0 : 1];
    for (int input = 0; input < static_cast<int>(kSticks.size()); ++input) {
      interface_.set_interrupt_pin(kFirstStick + input, (stick >> input & 1) == 0);
    }
    interface_.set_interrupt_pin(kKeyboard, !gate_array_.code_waiting());
    interface_.set_interrupt_pin(kGrounded, false);
    interface_.set_interrupt_pin(kMouse, !mouse_left_);
    interface_.set_interrupt_pin(kClock, !rtc_.interrupt());
    cpu_.set_interrupt1(interface_.interrupt());
  }

  void sample_controls(const InputFrame& input) {
    keyboard_.update(input);
    for (std::size_t player = 0; player < joysticks_.size(); ++player) {
      unsigned levels = 0;
      for (std::size_t action = 0; action < kSticks.size(); ++action) {
        levels |= input.pressed(joystick_buttons_[player][action]) ? 1U << action : 0U;
      }
      joysticks_[player] = static_cast<std::uint8_t>(levels);
    }
    mouse_left_ = input.pressed(mouse_buttons_[0]);
    video_.set_mouse_switches(input.pressed(mouse_buttons_[1]), input.pressed(mouse_buttons_[2]));
    video_.move_mouse(input.axis(mouse_x_), input.axis(mouse_y_));
    update_pins();
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (devices::Tms9995State::on_chip(address)) {
      return cpu_.peek_on_chip(address);
    }
    GateArray looked = gate_array_;
    const auto place = looked.decode(address, false, true);
    switch (place.target) {
    case GateArray::Target::kMemory:
      return peek_physical(place.physical);
    case GateArray::Target::kMapper:
      return gate_array_.read_mapper(address & 7);
    case GateArray::Target::kKeyboard:
      return gate_array_.code();
    case GateArray::Target::kClock:
      return rtc_.peek(address & 15);
    default:
      return 0;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (devices::Tms9995State::on_chip(address)) {
      cpu_.poke_on_chip(address, value);
      return;
    }
    const auto place = gate_array_.decode(address, false, true); // as a read, for a cartridge's space
    if (place.target == GateArray::Target::kMemory && is_ram(place.physical)) {
      memory_[place.physical] = value;
    }
  }
  [[nodiscard]] bool is_ram(std::uint32_t physical) const { return ram_page_[page_of(physical)]; }
  static std::size_t page_of(std::uint32_t physical) { return physical >> GateArray::kPageBits; }
  static std::uint16_t box_address(std::uint32_t physical) { return static_cast<std::uint16_t>(physical & 0xFFFF); }

  [[nodiscard]] std::uint8_t peek_physical(std::uint32_t physical) const {
    const std::size_t page = page_of(physical);
    if (ram_page_[page] || page >= GateArray::kRomPage) {
      return memory_[physical];
    }
    return page == kDevicePage && disks_.selected() ? disks_.peek(box_address(physical)) : std::uint8_t{0};
  }

  // The wait states of an access, before its byte is there.
  [[nodiscard]] int waits(const GateArray::Decoded& place) const {
    const bool memory = place.target == GateArray::Target::kMemory;
    const int page = memory ? static_cast<int>(page_of(place.physical)) : 0;
    if (memory && genmod_ && turbo_ && page < GateArray::kRomPage && page != kDevicePage &&
        !(ti_memory_ && page < kBoardPages)) {
      return 0;
    }
    if (gate_array_.extra_waits()) {
      return 2;
    }
    return memory && page >= kFirstSramPage && page < GateArray::kRomPage ? 0 : 1;
  }
  // The video chip has no line of its own to say that it is busy, so the board holds the access after one to it.
  void hold(const GateArray::Decoded& place) {
    cpu_.stall(waits(place) + static_cast<int>(std::max<std::int64_t>(video_ready_ - now(), 0)));
    if (place.target == GateArray::Target::kVideo) {
      constexpr int kVideoWaitPort = 9;
      constexpr int kVideoWaits = 14;
      video_ready_ = now() + (interface_.port(kVideoWaitPort, true) ? kVideoWaits : 0);
    }
  }

  std::uint8_t read(std::uint16_t address) {
    const auto place = gate_array_.decode(address, false, false);
    hold(place);
    switch (place.target) {
    case GateArray::Target::kMemory:
      return read_physical(address, place.physical);
    case GateArray::Target::kVideo:
      switch (address >> 1 & 3) {
      case 0:
        return video_.read_data(dot_of(now()));
      case 1: {
        const std::uint8_t status = video_.read_status(dot_of(now()));
        update_pins();
        return status;
      }
      default:
        return 0;
      }
    case GateArray::Target::kMapper:
      return gate_array_.read_mapper(address & 7);
    case GateArray::Target::kKeyboard:
      polled_ = true;
      return gate_array_.code();
    case GateArray::Target::kClock: {
      rtc_.run_to(now());
      const int upper = gate_array_.native() ? 0xF0 : ((address & 0x1F) + 1) & 0xF0;
      return static_cast<std::uint8_t>(rtc_.read(address & 15) | upper);
    }
    case GateArray::Target::kGromAddress:
      return gate_array_.read_grom_address();
    default:
      return 0;
    }
  }
  // The speech card, at its addresses in the box.
  static constexpr int kSpeechRead = 0x9000;
  static constexpr int kSpeechWrite = 0x9400;
  static bool is_speech(std::uint32_t physical, int at) {
    constexpr int kDecoded = 0xFC01;
    return page_of(physical) == kSpeechPage && (box_address(physical) & kDecoded) == at;
  }
  std::uint8_t use_speech(bool writing, std::uint8_t value) {
    const std::int64_t frame = clock_ - frame_cycle_;
    speech_->run_to(now(), synth_, frame);
    return speech_->access(writing, value, [this, frame] {
      cpu_.stall(kWaitStep);
      speech_->run_to(now(), synth_, frame);
    });
  }

  std::uint8_t read_physical(std::uint16_t address, std::uint32_t physical) {
    const std::size_t page = page_of(physical);
    if (ram_page_[page]) {
      debug_.ram_access(address, false);
      return memory_[physical];
    }
    if (page == kDevicePage && disks_.selected()) {
      disks_.run_to(now());
      return disks_.read(box_address(physical));
    }
    if (speech_ && is_speech(physical, kSpeechRead)) {
      return use_speech(false, 0);
    }
    return peek_physical(physical);
  }

  void write(std::uint16_t address, std::uint8_t value) {
    const auto place = gate_array_.decode(address, true, false);
    hold(place);
    switch (place.target) {
    case GateArray::Target::kMemory:
      write_physical(address, place.physical, value);
      break;
    case GateArray::Target::kVideo:
      write_video(address >> 1 & 3, value);
      break;
    case GateArray::Target::kMapper:
      gate_array_.write_mapper(address & 7, value);
      break;
    case GateArray::Target::kClock:
      rtc_.run_to(now());
      rtc_.write(address & 15, value);
      break;
    case GateArray::Target::kSound: {
      constexpr int kSoundWaits = 32 * (kClockHz / 1000) / (kSoundHz / 1000); // the chip's 32 cycles to take a byte
      sound_to(now());
      sound_.write_byte(value);
      cpu_.stall(kSoundWaits);
      break;
    }
    case GateArray::Target::kGromAddress:
      gate_array_.write_grom_address(value);
      break;
    case GateArray::Target::kBankSwitch:
      gate_array_.switch_bank(address);
      break;
    default:
      break;
    }
  }
  void write_physical(std::uint16_t address, std::uint32_t physical, std::uint8_t value) {
    const std::size_t page = page_of(physical);
    if (ram_page_[page]) {
      debug_.ram_access(address, true);
      memory_[physical] = value;
    } else if (page == kDevicePage && disks_.selected()) {
      disks_.run_to(now());
      disks_.write(box_address(physical), value);
    } else if (speech_ && is_speech(physical, kSpeechWrite)) {
      use_speech(true, value);
    }
  }
  void write_video(int port, std::uint8_t value) {
    const std::int64_t dot = dot_of(now());
    switch (port) {
    case 0:
      video_.write_data(value, dot);
      break;
    case 1:
      video_.write_control(value, dot);
      break;
    case 2:
      video_.write_palette(value, dot);
      break;
    default:
      video_.write_indirect(value, dot);
      break;
    }
    update_pins();
  }

  // ---- the serial I/O bus ----
  static constexpr int kProcessorFlags = 0x1EE0 / 2;
  static bool is_disk(int bit) { return (bit & 0x7F80) == ti99::DiskCard::kCruBase; }

  bool cru_read(int bit) {
    if (bit < devices::Tms9901::kBits) {
      constexpr int kFirstControl = 3;
      constexpr int kLastControl = 8;
      polled_ = polled_ || (bit >= kFirstControl && bit <= kLastControl);
      return interface_.read(bit, now());
    }
    if (is_disk(bit)) {
      disks_.run_to(now());
      return disks_.cru_read(bit);
    }
    return false;
  }
  void cru_write(int bit, bool level) {
    if (bit < devices::Tms9901::kBits) {
      constexpr int kVideoReset = 1; // the port, low to reset
      const bool running = interface_.port(kVideoReset, true);
      interface_.write(bit, level, now());
      if (running && !interface_.port(kVideoReset, true)) {
        video_.reset();
      }
      update_pins();
    } else if (is_disk(bit)) {
      disks_.run_to(now());
      disks_.cru_write(bit, level);
    } else if (bit >= kProcessorFlags && bit < kProcessorFlags + 16) {
      const std::int64_t time = now() * kKeyboardTicks;
      gate_array_.write_flag(bit - kProcessorFlags, level);
      keyboard_.set_clock(gate_array_.keyboard_clock(), time);
      keyboard_.set_ready(gate_array_.keyboard_ready(), time);
      update_pins();
    }
  }

  const bool genmod_;
  const bool turbo_;
  const bool ti_memory_;
  Link link_;
  Cpu cpu_;
  GateArray gate_array_;
  devices::Tms9901 interface_;
  V9938 video_;
  devices::Sn76489 sound_;
  devices::Mm58274 rtc_{kClockHz / 10};
  ibmpc::Keyboard keyboard_;
  ti99::DiskCard disks_;
  std::optional<ti99::SpeechUnit> speech_;
  std::array<geneve::DriveSlot, ti99::DiskCard::kDrives> drives_;
  geneve::DriveWatch drive_watch_;
  SlotBay bay_;
  Calendar start_;

  std::vector<std::uint8_t> memory_; // the whole physical space, with the ROM at its top
  std::array<bool, kPages> ram_page_{};
  std::int64_t next_service_ = 0;
  std::int64_t frame_end_dot_ = 0;
  std::int64_t sound_tick_ = 0;
  std::int64_t video_ready_ = 0;

  std::array<std::array<std::size_t, kSticks.size()>, 2> joystick_buttons_{};
  std::array<std::uint8_t, 2> joysticks_{};
  std::size_t mouse_x_ = 0;
  std::size_t mouse_y_ = 0;
  std::array<std::size_t, 3> mouse_buttons_{};
  bool mouse_left_ = false;

  tutor::Tms9995Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain sram_domain_;
  ByteSpanDomain vram_domain_;
  ByteSpanDomain own_domain_;
  ByteSpanDomain rom_domain_;
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
bool Link::cru_read(int bit) { return machine_->cru_read(bit); }
void Link::cru_write(int bit, bool level) { machine_->cru_write(bit, level); }

class GeneveFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"geneve",
                                "",
                                "Geneve 9640",
                                "Myarc Geneve 9640",
                                "Vitrine contributors",
                                "A computer on a card for the TI-99/4A's expansion box, with 80 columns, a mouse and "
                                "its own system, MDOS.",
                                "Myarc",
                                1987};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"geneve", "TI TMS9995, 12 MHz", "Yamaha V9938, 512x424, 256 colours, sprites", "TI SN76496, TMS5200 speech",
         "512K and 64K fast, 128K video", "5.25-inch disks"},
        {"genmod", "TI TMS9995, 12 MHz", "Yamaha V9938, 512x424, 256 colours, sprites", "TI SN76496, TMS5200 speech",
         "1920K, 128K video", "5.25-inch disks"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      const auto versions = [](std::span<const BootRom> roms) {
        std::vector<SettingOption> options;
        for (const BootRom& rom : roms) {
          options.push_back({rom.version, rom.label});
        }
        return options;
      };
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "geneve",
                      {{"geneve", "Geneve 9640"}, {"genmod", "Geneve 9640 with GenMod"}});
      schema.add_enum("boot_rom", "Boot ROM", "What starts the machine from a disk.", "1.00", versions(kGeneveRoms))
          .for_models({"geneve"});
      schema.add_enum("genmod_rom", "Boot ROM", "What starts the machine from a disk.", "1.00", versions(kGenmodRoms))
          .for_models({"genmod"});
      schema
          .add_bool("fast_ram", "64K of fast memory",
                    "A second 32K chip on top of the first. MDOS needs it from version 2.5 on.", true)
          .for_models({"geneve"});
      schema.add_bool("turbo", "Turbo", "The GenMod's switch that leaves out the wait states of the memory card.", true)
          .for_models({"genmod"});
      schema
          .add_bool("ti_memory", "TI mode",
                    "The GenMod's switch that puts the board's own memory back, for programs of the TI-99/4A.", false)
          .for_models({"genmod"});
      schema.add_enum("disk_card", "Disk controller card",
                      "The card in the expansion box: Myarc's own or CorComp's (double density, four drives), or "
                      "TI's (single density, three drives).",
                      "Myarc", {{"Myarc", "Myarc DDCC-1"}, {"CorComp", "CorComp"}, {"TI", "TI Disk Controller"}});
      schema.add_bool("speech", "Speech card",
                      "TI's Speech Synthesizer on a card in the expansion box, for programs in the TI-99/4A mode.",
                      true);
      schema.add_enum("keyboard", "Keyboard", "The keyboard plugged into the card.", "101",
                      {{"101", "Enhanced, 101 keys"}, {"83", "PC and XT, 83 keys"}});
      schema.add_string("clock", "Clock start", "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS).",
                        "1988-06-01 12:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The sound chip.", 100, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](std::span<const BootRom> roms, const std::string& machine) {
        for (const BootRom& rom : roms) {
          const std::string label = machine + " boot ROM " + rom.label;
          const bool needed = &rom == &kGeneveRoms[1];
          list.push_back({rom.firmware, label, needed, {{rom.sha1, kRomSize, label}}});
        }
      };
      add(kGeneveRoms, "Geneve");
      add(kGenmodRoms, "GenMod");
      list.push_back({"geneve.myarc",
                      "Myarc DDCC-1 disk controller's ROM",
                      true,
                      {{"17af3130d3631b1bc1aa4d7e32a1b1feb66bbfb6", 8192, "Myarc DDCC-1 disk controller's ROM"}}});
      list.push_back({"geneve.corcomp1",
                      "CorComp disk controller's first ROM",
                      false,
                      {{"bd30103d80c43d4b35e0669145cef7b5c6b9813b", 8192, "CorComp disk controller's first ROM"}}});
      list.push_back({"geneve.corcomp2",
                      "CorComp disk controller's second ROM",
                      false,
                      {{"7744f777b51eedf614f766576bbc3f8c2c2e0042", 8192, "CorComp disk controller's second ROM"}}});
      list.push_back({"geneve.disk1",
                      "TI disk controller's first ROM",
                      false,
                      {{"0c24fb4944843ad3f08b0b139244a6bb05e1c6c2", 4096, "TI disk controller's first ROM"}}});
      list.push_back({"geneve.disk2",
                      "TI disk controller's second ROM",
                      false,
                      {{"3646c3bcd2dce16b918ee01ea65312f36ae811d2", 4096, "TI disk controller's second ROM"}}});
      list.push_back({"geneve.speech1",
                      "Speech Synthesizer's first ROM",
                      false,
                      {{"0ef4f178716b575a1c0c970c56af8a8d97561ffe", 16384, "Speech Synthesizer's first ROM"}}});
      list.push_back({"geneve.speech2",
                      "Speech Synthesizer's second ROM",
                      false,
                      {{"a367242c2c96cebf0e2bf21862f3f6734b2b3020", 16384, "Speech Synthesizer's second ROM"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = ibmpc::Keyboard::bindings();
    for (const char* player : {"1", "2"}) {
      for (const char* action : {"Up", "Down", "Left", "Right", "Fire"}) {
        bindings[std::string("P") + player + " " + action] =
            std::string("Pad") + player + " " + (std::string_view(action) == "Fire" ? "A" : action);
      }
    }
    bindings["P1 Mouse Left"] = "Mouse Left";
    bindings["P1 Mouse Middle"] = "Mouse Middle";
    bindings["P1 Mouse Right"] = "Mouse Right";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Geneve>(params);
  }
};

} // namespace

const emu::CoreFactory& geneve_factory() {
  static const GeneveFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
