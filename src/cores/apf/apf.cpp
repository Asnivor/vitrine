// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// APF Electronics' M-1000 of 1978, a games console with a 6800 and an MC6847, and the Imagination Machine of 1979: the
// console slid into a base with a keyboard, a cassette deck, 8K of RAM and a box for disks, and BASIC on a cartridge.
//
//   0000h  RAM, 1K, which the picture is made from; repeated up to 1FFFh
//   2000h  PIA: the hand controllers, the picture's mode, the sound and the frame interrupt
//   4000h  ROM, 2K; the Imagination Machine's own devices are from 6000h
//   6800h  cartridge, BASIC's second part
//   8000h  cartridge, 8K
//   A000h  the Imagination Machine's RAM, 8K or 16K
//   E000h  the ROM again, for the CPU's vectors
//
// Written from APF's documents and what the ROMs do, with MAME's driver (src/mame/apf/apf.cpp, BSD-3-Clause) for the
// wiring. See docs/apf.md.

#include "cores/apf/apf.h"

#include "cores/apf/cartridge.h"
#include "cores/apf/controls.h"
#include "cores/apf/disks.h"
#include "cores/apf/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/apf_tape/apf_tape.h"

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

// The clock is the picture chip's in quarters: 16 of its ticks are one cycle of the CPU, and 57 of those a line.
constexpr int kClockHz = 14'318'180;
constexpr int kCycle = 16;

constexpr std::size_t kRomSize = 0x800;
constexpr std::size_t kLargeRomSize = 0x1000;
constexpr std::size_t kBasicLowSize = 0x1000;
constexpr std::size_t kBasicHighSize = 0x2000;

// Where each part of the memory map begins.
constexpr std::uint16_t kConsolePia = 0x2000;
constexpr std::uint16_t kRom = 0x4000;
constexpr std::uint16_t kKeyboardPia = 0x6000;
constexpr std::uint16_t kSerial = 0x6400;
constexpr std::uint16_t kDiskChip = 0x6500;
constexpr std::uint16_t kDiskLatch = 0x6600;
constexpr std::uint16_t kRam = 0xA000;
constexpr std::uint16_t kRomAgain = 0xE000;

// The console's PIA, port B: the hand controllers' rows and the picture.
constexpr std::uint8_t kFinePicture = 0x40;
constexpr std::uint8_t kGraphics = 0x80;
// The keyboard's PIA, port B.
constexpr std::uint8_t kKeyRow = 0x07;
constexpr std::uint8_t kTapeHeard = 0x08;
constexpr std::uint8_t kTapeMotor = 0x10;
constexpr std::uint8_t kTapeNotWriting = 0x20;
constexpr std::uint8_t kTapeOut = 0x40;
constexpr std::uint8_t kTapeIn = 0x80;

constexpr int kTapeVolume = 4; // the tape's share of the speaker's: one part in this

constexpr const char* kConsole = "m1000";
constexpr const char* kImaginationMachine = "imagination";

struct RomInfo {
  std::string_view id; // the "rom" setting's
  const char* firmware;
};
constexpr std::array<RomInfo, 3> kRoms = {
    {{"standard", "apf.rom"}, {"modified", "apf.rom_modified"}, {"trash", "apf.rom_trash"}}};

class Apf;

struct Link {
  Apf* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::M6800<Link>;

class Apf final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Apf(const CoreCreateParams& params)
      : MachineBase("APF", kClockHz, apf::Video::kFrameTicks),
        has_base_(params.sync_settings.get_string("model") == kImaginationMachine), link_{this}, cpu_(link_),
        video_(std::span(screen_)), controls_(controller_, has_base_),
        cassette_({"cas", "cpf", "apt"}, devices::read_apf_tape, clock_, kClockHz), disks_(kClockHz),
        light_(cassette_, disks_),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { apf::Cartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.insert(image.empty() ? std::span<const std::uint8_t>(basic_) : image);
              if (!restored) {
                reset_line();
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_firmware(params);
    cartridge_.insert(basic_);
    bay_.attach(cartridge_slot_);
    screen_domain_.rebind(std::span<std::uint8_t>(screen_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    if (has_base_) {
      ram_.resize(params.sync_settings.get_string("ram") == "16k" ? 0x4000 : 0x2000);
      ram_domain_.rebind(std::span<std::uint8_t>(ram_));
      add_domain(ram_domain_);
      cassette_.add_buttons(controller_);
      cassette_.set_slot_number(bay_.attach(cassette_));
      disks_.attach(bay_);
      offer<TapeDeckStatus>(cassette_);
      offer<DriveLight>(light_);
      offer<DriveActivity>(disks_);
      offer<DiskInfo>(disks_);
    }
    add_power_buttons();
    add_domain(screen_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.sample(input);
    if (has_base_) {
      cassette_.sample(input);
    }
    while (frame_cycle_ < frame_cycles_) {
      run_instruction();
    }
    if (has_base_) {
      disks_.catch_up(clock_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // the width a television of 4:3 gives this many of the picture's half dots
    constexpr int kVirtualWidth = 617;
    return {video_.pixels(), apf::Video::kWidth, apf::Video::kHeight,    apf::Video::kWidth,
            kVirtualWidth,   2 * apf::Video::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    speaker_.set_volume(volume);
    tape_sound_.set_volume(volume / kTapeVolume);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("apf", 1, [&] {
      archive.sync_array("screen", std::span(screen_));
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      console_pia_.sync_state(archive);
      keyboard_pia_.sync_state(archive);
      video_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      cartridge_.sync_state(archive);
      if (has_base_) {
        cassette_.sync_state(archive);
        disks_.sync_state(archive);
      }
    });
  }

private:
  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const char* id) {
    return (params.firmware ? params.firmware(id) : std::nullopt).value_or(std::vector<std::uint8_t>{});
  }

  void load_firmware(const CoreCreateParams& params) {
    const std::string wanted = params.sync_settings.get_string("rom");
    const auto rom = std::ranges::find(kRoms, wanted, &RomInfo::id);
    if (rom == kRoms.end()) {
      throw std::runtime_error("APF: no such ROM: " + wanted);
    }
    rom_ = firmware(params, rom->firmware);
    if (rom_.size() != kRomSize && rom_.size() != kLargeRomSize) {
      throw std::runtime_error(std::string("The APF needs its ROM (") + rom->firmware + "): see the firmware manager.");
    }
    if (!has_base_) {
      return;
    }
    // BASIC's cartridge came with the machine: it is in when no other is.
    const auto low = firmware(params, "apf.basic_low");
    const auto high = firmware(params, "apf.basic_high");
    if (low.size() == kBasicLowSize && high.size() == kBasicHighSize) {
      basic_ = low;
      basic_.insert(basic_.end(), high.begin(), high.end());
    }
  }

  // ---- power and reset ----
  void power_on() override {
    screen_.fill(0);
    // The Imagination Machine's RAM comes on with a pattern of its own. "Columns" misbehaves when it finds only zeroes
    // (MAME puts one byte there for it).
    for (std::size_t index = 0; index < ram_.size(); ++index) {
      ram_[index] = (index & 2) != 0 ? 0xFF : 0x00;
    }
    cartridge_.clear_ram();
    video_.power_on(clock_);
    console_pia_.reset();
    keyboard_pia_.reset();
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override {
    console_pia_.reset();
    console_pia_changed(clock_);
    if (has_base_) {
      keyboard_pia_.reset();
      keyboard_pia_changed();
      disks_.reset(clock_);
    }
    cpu_.reset();
  }

  // ---- the CPU's clock ----
  void run_instruction() {
    advance_clock(cpu_.step() * kCycle);
    video_.run_to(clock_);
    console_pia_.set_cb1(video_.field_sync());
    update_interrupt();
    if (tape_heard_) {
      tape_sound_.set_level(synth_, sound_time(), cassette_.ear());
    }
  }
  void update_interrupt() { cpu_.set_irq(console_pia_.irq_a() || console_pia_.irq_b()); }

  // A store happens in its instruction's last cycle, while the clock stands at the first.
  [[nodiscard]] int access_offset() const { return (cpu_.instruction_cycles() - 1) * kCycle; }

  // ---- the PIAs ----
  void console_pia_changed(std::int64_t now) {
    const std::uint8_t port = console_pia_.b_output();
    video_.set_mode((port & kGraphics) != 0, (port & kFinePicture) != 0, now);
    video_.set_latch_open(console_pia_.ca2(), now);
    const int time = frame_cycle_ + static_cast<int>(now - clock_);
    speaker_.set_level(synth_, static_cast<std::uint32_t>(std::clamp(time, 0, frame_cycles_ - 1)),
                       console_pia_.cb2());
  }
  [[nodiscard]] std::uint8_t read_console_pia(int address) {
    if ((address & 3) == 0) {
      polled_ = true;
      console_pia_.input_a = controls_.pads(console_pia_.b_output());
    }
    const std::uint8_t value = console_pia_.read_access(address & 3);
    update_interrupt();
    return value;
  }
  void write_console_pia(int address, std::uint8_t value) {
    console_pia_.write(address & 3, value);
    console_pia_changed(clock_ + access_offset());
    update_interrupt();
  }

  void keyboard_pia_changed() {
    const std::uint8_t port = keyboard_pia_.b_output();
    cassette_.motor((port & kTapeMotor) != 0);
    tape_heard_ = (port & kTapeHeard) != 0;
    if ((port & kTapeNotWriting) == 0) {
      cassette_.output((port & kTapeOut) == 0);
    }
  }
  [[nodiscard]] std::uint8_t read_keyboard_pia(int address) {
    const int index = address & 3;
    if (index == 0) {
      polled_ = true;
      keyboard_pia_.input_a = controls_.keyboard(keyboard_pia_.b_output() & kKeyRow);
    } else if (index == 2) {
      keyboard_pia_.input_b = static_cast<std::uint8_t>(~kTapeIn | (cassette_.ear() ? kTapeIn : 0));
    }
    return keyboard_pia_.read_access(index);
  }
  void write_keyboard_pia(int address, std::uint8_t value) {
    keyboard_pia_.write(address & 3, value);
    keyboard_pia_changed();
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t& ram_at(std::uint16_t address) { return ram_[static_cast<std::size_t>(address - kRam)]; }
  [[nodiscard]] bool has_ram_at(std::uint16_t address) const {
    return address >= kRam && address < kRomAgain && static_cast<std::size_t>(address - kRam) < ram_.size();
  }
  [[nodiscard]] std::uint8_t rom_at(std::uint16_t address) const {
    return rom_[static_cast<std::size_t>(address) & (rom_.size() - 1)];
  }

  // What the CPU would read, without a read's effects.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kConsolePia) {
      return screen_[address & (screen_.size() - 1)];
    }
    if (address < kRom) {
      return console_pia_.read(address & 3);
    }
    if (address < kKeyboardPia || address >= kRomAgain) {
      return rom_at(address);
    }
    if (address < apf::Cartridge::kLow) {
      if (has_base_ && address < kSerial) {
        return keyboard_pia_.read(address & 3);
      }
      return has_base_ && address >= kDiskChip && address < kDiskLatch ? disks_.peek(address) : std::uint8_t{0xFF};
    }
    if (address < kRam) {
      return cartridge_.read(address);
    }
    return has_ram_at(address) ? ram_[static_cast<std::size_t>(address - kRam)] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kConsolePia) {
      screen_[address & (screen_.size() - 1)] = value;
    } else if (has_ram_at(address)) {
      ram_at(address) = value;
    } else if (address >= apf::Cartridge::kLow && address < kRam) {
      cartridge_.write(address, value);
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (address >= kConsolePia && address < kRom) {
      return read_console_pia(address);
    }
    if (has_base_ && address >= kKeyboardPia && address < kDiskLatch) {
      if (address < kSerial) {
        return read_keyboard_pia(address);
      }
      if (address >= kDiskChip) {
        return disks_.read(address, clock_ + access_offset());
      }
    }
    if (address < kConsolePia || has_ram_at(address)) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address < kConsolePia) {
      debug_.ram_access(address, true);
      video_.draw_to(clock_ + access_offset());
      poke(address, value);
    } else if (address < kRom) {
      debug_.port_write(address, value);
      write_console_pia(address, value);
    } else if (has_base_ && address >= kKeyboardPia && address < apf::Cartridge::kLow) {
      debug_.port_write(address, value);
      write_base(address, value);
    } else {
      debug_.ram_access(address, true);
      poke(address, value);
    }
  }
  void write_base(std::uint16_t address, std::uint8_t value) {
    if (address < kSerial) {
      write_keyboard_pia(address, value);
    } else if (address >= kDiskLatch) {
      disks_.select(value, clock_ + access_offset());
    } else if (address >= kDiskChip) {
      disks_.write(address, value, clock_ + access_offset());
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controls_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {has_base_ ? "apfimag" : "apf"}; }

  const bool has_base_; // the console is in the Imagination Machine's base
  std::array<std::uint8_t, 0x400> screen_{};
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> basic_;
  Link link_;
  Cpu cpu_;
  apf::Video video_;
  devices::Mc6821 console_pia_;
  devices::Mc6821 keyboard_pia_;
  apf::Controls controls_;
  apf::Cartridge cartridge_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape"};
  bool tape_heard_ = false; // the base plays the tape through the speaker
  Cassette cassette_;
  apf::DiskInterface disks_;
  apf::TapeAndDiskLight light_;
  ImageSlot cartridge_slot_;
  SlotBay bay_;

  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain screen_domain_{"Screen RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read_memory(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write_memory(address, value); }
void Link::instruction_start(std::uint16_t pc) { machine_->debug_.instruction(pc); }
void Link::interrupt_taken(std::uint16_t /*vector*/) { machine_->debug_.interrupt(); }

class ApfFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "APF");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"apf",
                                "",
                                "APF Imagination Machine",
                                "APF M-1000 / Imagination Machine",
                                "Vitrine contributors",
                                "The APF M-1000 games console, and the Imagination Machine: the same console in a base "
                                "with a keyboard, a tape deck and BASIC.",
                                "APF",
                                1978};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {kConsole, "Motorola 6800, 0.89 MHz", "Motorola 6847, 256x192", "one-bit speaker", "1K", "cartridge"},
        {kImaginationMachine, "Motorola 6800, 0.89 MHz", "Motorola 6847, 256x192", "one-bit speaker",
         "9K, up to 17K", "cartridge, cassette, 5.25\" disk"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The games console alone, or in the base that makes a computer of it.",
                      kImaginationMachine,
                      {{kConsole, "APF M-1000"}, {kImaginationMachine, "APF Imagination Machine"}});
      schema.add_enum("ram", "Memory",
                      "The Imagination Machine's own RAM. A tape loads only with as much as the machine that saved it: "
                      "nearly all are from 8K.",
                      "8k", {{"8k", "8K"}, {"16k", "16K"}});
      schema.add_enum("rom", "ROM",
                      "The console's own, with the game Rocket Patrol, or one of two that owners made.", "standard",
                      {{"standard", "APF (Rocket Patrol)"},
                       {"modified", "Modified by W. Lunquist, with a monitor (CALL 18450)"},
                       {"trash", "Trash II"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The television's.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"apf.rom",
         "APF M-1000 ROM (Rocket Patrol)",
         true,
         {{"1110a234bcad99bd0894ad44c591389d16376ca4", kRomSize, "APF M-1000 ROM"}}},
        {"apf.basic_low",
         "APF BASIC cartridge, first part (6800h)",
         false,
         {{"cf11bd975749b88df4d82cd460035cb92563ceff", kBasicLowSize, "APF BASIC, 6800h"}}},
        {"apf.basic_high",
         "APF BASIC cartridge, second part (8000h)",
         false,
         {{"7f98aa482589bf7c5a26d338fec105e797ba43f6", kBasicHighSize, "APF BASIC, 8000h"}}},
        {"apf.rom_modified",
         "APF ROM modified by W. Lunquist",
         false,
         {{"9442349fca8b001a5765e2fe8b84db4ece7886c1", kLargeRomSize, "APF modified ROM"}}},
        {"apf.rom_trash",
         "APF ROM with the game Trash II",
         false,
         {{"da4cd8163990adbc5acd3eab604b41e1066bb832", kLargeRomSize, "APF Trash II ROM"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return apf::Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Apf>(params); }
};

} // namespace

const emu::CoreFactory& apf_factory() {
  static const ApfFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
