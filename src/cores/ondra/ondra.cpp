// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Ondra SPO 186, the small school and home computer that Tesla Liberec made in Czechoslovakia from 1985: a Z80 at
// 2 MHz with 64K, and next to nothing else. The picture is read out of the memory while the CPU is stopped, so the
// program runs only between pictures.
//
//   &0000  16K ROM, or RAM            &D800  the picture, 320 dots by up to 255 lines, in columns
//   &E000  the keyboard, or RAM
//   out, address line 3 low:  the picture, ROM and keyboard on or off, tape output, the 8253's register
//   out, address line 1 low:  the printer socket's data
//   out, address line 0 low:  the lamps, the tape motor, the tone
//   in, with the 8253's first register chosen:  the picture's height, on the address lines
//
// Written from the machine's schematic. What it leaves open follows JOndra and the Ondra emulator, both by omikron88
// (GPL-3.0), and MAME's Ondra driver (src/mame/tesla/ondra.cpp, BSD-3-Clause). See docs/ondra.md.

#include "cores/ondra/ondra.h"

#include "cores/ondra/keyboard.h"
#include "cores/ondra/tone.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/tape/formats/ondra_tap/ondra_tap.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 2'000'000; // the 8 MHz crystal, which times the dots, by four
constexpr int kLineCycles = 128;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines;
constexpr int kInterruptCycles = 128;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kChipSpace = 0x2000; // the address space of each of the two ROM chips
constexpr std::uint16_t kRomEnd = 0x4000;
constexpr std::uint16_t kInputBase = 0xE000;

// What a television shows: 52 us of a line, at 8 dots a microsecond, and 288 lines. The picture's last line is the
// frame's last.
constexpr int kVisibleWidth = 416;
constexpr int kVisibleLines = 288;
constexpr int kPictureWidth = 320;
constexpr int kPictureLeft = (kVisibleWidth - kPictureWidth) / 2;
constexpr int kBottomMargin = 16;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line
constexpr int kDefaultHeight = 255;
constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

// The latch written with address line 3 low.
constexpr std::uint8_t kPictureOn = 0x01;
constexpr std::uint8_t kRamForRom = 0x02;
constexpr std::uint8_t kInputsOn = 0x04;
constexpr std::uint8_t kTapeOutput = 0x08;
constexpr std::uint8_t kTimerRegister = 0x30;
// The one with address line 0 low.
constexpr std::uint8_t kPrinterStrobe = 0x08;
constexpr std::uint8_t kTapeMotor = 0x10;
constexpr int kToneShift = 5;

constexpr std::uint8_t kSocketLine = 0x20; // of the inputs
constexpr std::uint8_t kSpareLine = 0x40;
constexpr std::uint8_t kTapeInput = 0x80;
constexpr int kMelodikRow = 15;
constexpr int kMelodikDivider = 16; // of the clock, in the sound chip

// The loaders' waits for the tape's next edge: a count that runs down as they look, and no count for the end of a bit.
constexpr std::uint8_t kMikosWait[] = {0x7E, 0xA9, 0xF2, 0xE8, 0x0B, 0xA9, 0x18, 0x0A, 0x05, 0x20, 0xF5};
constexpr std::uint8_t kMikosEnd[] = {0x7E, 0xA9, 0xF2};
constexpr std::uint8_t kViliWait25[] = {0x7E, 0xAD, 0xFA, 0xBC, 0x23, 0x10, 0xF9};
constexpr std::uint8_t kViliWait27[] = {0x7E, 0xAD, 0xFA, 0xB9, 0x23, 0x10, 0xF9};
constexpr std::uint8_t kViliDelay[] = {0x3C, 0x20, 0xFD}; // INC A; JR NZ,$-1: where in a bit it looks
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

struct RomSet {
  const char* id;
  const char* label;
  std::size_t chip_size;
  std::array<const char*, 2> sha1;
};
constexpr std::array<RomSet, 5> kRomSets = {{
    {"tesla", "Tesla, version 5 (MIKOS)", 0x800,
     {"7feb4071d5142e4c2f891747b75fa4d48ccad262", "c1eac68b13fedc4d0d6f98b15e2a5397f0139dc3"}},
    {"basic", "Tesla, version 5 with BASIC", 0x2000,
     {"bce84ffb76041dcb831d4dbc7d287899aee89b99", "4103e3d29462948943a79ae43752db79073327e8"}},
    {"vili", "ViLi 2.5", 0x800,
     {"1f3700f670f158e4bed256aed751e2c1331a28e8", "66f198e63f473e09350bcdbb10fe0cf440111bec"}},
    {"vili27", "ViLi 2.7", 0x800,
     {"32a0d21bb29366f89f22ae4bd87dd6c827703389", "c3e6fb6b95a2bcbfc76770dd6753e3d2c71d54ac"}},
    {"plus", "Ondra+ (2021)", 0x2000,
     {"8ccde3f04c3457933815f66433a6d1c44662a76e", "f7b0ecc4d3d859442f4e04702010d9871861a60c"}},
}};
constexpr std::array<const char*, 2> kChips = {"a", "b"};

const RomSet& rom_set(std::string_view id) {
  for (const RomSet& set : kRomSets) {
    if (set.id == id) {
      return set;
    }
  }
  throw std::runtime_error("Ondra: no such ROM: " + std::string(id));
}
std::string firmware_id(const RomSet& set, std::size_t chip) {
  return "ondra." + std::string(set.id) + "_" + kChips[chip];
}

enum class Socket { Nothing, Printer, Melodik };

class Ondra;

struct Link {
  Ondra* machine_;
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

class Ondra final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Ondra(const CoreCreateParams& params)
      : MachineBase("Tesla Ondra", kClockHz, kFrameCycles), cpu_(Link{this}), keyboard_(controller_),
        cassette_({"tap", "bin"}, devices::read_ondra_tap, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_rom(params, rom_set(sync.get_string("rom")));
    const std::string socket = sync.get_string("socket");
    socket_ = socket == "printer" ? Socket::Printer : socket == "melodik" ? Socket::Melodik : Socket::Nothing;
    accelerate_ = sync.get_bool("accelerate");
    framebuffer_.assign(static_cast<std::size_t>(kVisibleWidth) * kVisibleLines, kBlack);

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    if (socket_ == Socket::Printer) {
      offer<Printer>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    cpu_.SetNonMaskableInterrupt(keyboard_.interrupt_down());
    printed_.clear();
    bool shown = false;
    while (frame_cycle_ < kFrameCycles) {
      if (picture_on() && frame_cycle_ >= (kLines - height_) * kLineCycles) {
        // from here on the picture's counters have the bus
        draw_picture(frame_cycle_ / kLineCycles);
        shown = true;
        advance_clock(kFrameCycles - frame_cycle_);
        break;
      }
      cpu_.FlagI = frame_cycle_ < kInterruptCycles;
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    if (!shown) {
      std::ranges::fill(framebuffer_, kBlack);
    }
    tone_.end_frame(synth_, kFrameCycles);
    if (socket_ == Socket::Melodik) {
      run_melodik(kFrameCycles);
      melodik_time_ -= kFrameCycles;
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleWidth, kVisibleLines, kVisibleWidth, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    tone_.set_volume(static_cast<int>(settings.get_int("volume")));
    melodik_.set_volume(static_cast<int>(settings.get_int("melodik_volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("ondra", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("control", control_);
      archive.sync("outputs", outputs_);
      archive.sync("socket_data", socket_data_);
      archive.sync("height", height_);
      archive.sync("melodik_time", melodik_time_);
      cpu_.sync_state(archive);
      tone_.sync_state(archive);
      melodik_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
    });
  }

private:
  void load_rom(const CoreCreateParams& params, const RomSet& set) {
    for (std::size_t chip = 0; chip < kChips.size(); ++chip) {
      const std::string id = firmware_id(set, chip);
      const auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != set.chip_size) {
        throw std::runtime_error("The Ondra needs its firmware (" + id + ", " + set.label +
                                 "): see the firmware manager.");
      }
      for (std::size_t offset = 0; offset < kChipSpace; ++offset) {
        rom_[chip * kChipSpace + offset] = (*data)[offset % set.chip_size];
      }
    }
  }

  // ---- power and reset ----
  void power_on() override {
    constexpr std::size_t kStripe = 128; // half the RAM chips' cells are read inverted
    for (std::size_t address = 0; address < ram_.size(); ++address) {
      ram_[address] = (address / kStripe) % 2 == 0 ? std::uint8_t{0x00} : std::uint8_t{0xFF};
    }
    melodik_.reset(false);
    reset_line();
  }
  void reset_line() override {
    control_ = 0;
    outputs_ = 0;
    socket_data_ = 0;
    height_ = kDefaultHeight;
    tone_.select(0, synth_, sound_time());
    cassette_.motor(false);
    cpu_.ResetLine();
  }

  // ---- the picture ----
  [[nodiscard]] bool picture_on() const { return (control_ & kPictureOn) != 0; }

  // From a line of the frame to its end: the counters run down, and the memory holds the picture in columns.
  void draw_picture(int first_line) {
    std::ranges::fill(framebuffer_, kBlack);
    constexpr int kTop = kLines - kVisibleLines + kBottomMargin;
    for (int line = std::max(first_line, kTop); line < kLines; ++line) {
      const int count = kLines - line;
      std::uint32_t* out =
          framebuffer_.data() + static_cast<std::ptrdiff_t>(line - kTop) * kVisibleWidth + kPictureLeft;
      for (int column = 0; column < kPictureWidth / 8; ++column) {
        const int address = 0xFF00 - column * 0x100 + (count >> 1) + ((count & 1) << 7);
        const std::uint8_t dots = ram_[static_cast<std::size_t>(address)];
        for (int bit = 7; bit >= 0; --bit) {
          *out++ = ((dots >> bit) & 1) != 0 ? kWhite : kBlack;
        }
      }
    }
  }

  // ---- memory ----
  [[nodiscard]] bool is_rom(std::uint16_t address) const {
    return address < kRomEnd && (control_ & kRamForRom) == 0;
  }
  [[nodiscard]] bool is_input(std::uint16_t address) const {
    return address >= kInputBase && (control_ & kInputsOn) != 0;
  }
  [[nodiscard]] std::uint8_t inputs(std::uint16_t address, bool tape) const {
    constexpr std::size_t kLinesOfKeys = 10;
    const int row = address & 0x0F;
    int value = kSpareLine | kSocketLine;
    if (socket_ == Socket::Printer || (socket_ == Socket::Melodik && row == kMelodikRow)) {
      value &= ~kSocketLine; // the printer is ready; the Melodik answers
    }
    const auto index = static_cast<std::size_t>(row);
    value |= index < kLinesOfKeys ? keyboard_.line(index) : 0x1F;
    return static_cast<std::uint8_t>(value | (tape ? kTapeInput : 0));
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (is_rom(address)) {
      return rom_[address];
    }
    return is_input(address) ? inputs(address, true) : ram_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (!is_rom(address) && !is_input(address)) {
      ram_[address] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (!is_input(address)) {
      return peek(address);
    }
    polled_ = true;
    const bool tape = !cassette_.playing() || cassette_.ear();
    tape_skip_.seen(tape);
    tape_sound_.set_level(synth_, sound_time(), tape);
    return inputs(address, tape);
  }

  // ---- ports: each output has its own address line ----
  void read_port(std::uint16_t port) {
    if ((control_ & kTimerRegister) == 0) {
      const int low = port & 0xFF;
      height_ = ((low << 1) | (low >> 7)) & 0xFF;
    }
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    if ((port & 0x08) == 0) {
      control_ = value;
      cassette_.output((value & kTapeOutput) != 0);
    }
    if ((port & 0x01) == 0) {
      const bool strobe = (outputs_ & kPrinterStrobe) != 0 && (value & kPrinterStrobe) == 0;
      if (strobe && socket_ == Socket::Printer) {
        printed_.push_back(socket_data_);
      }
      outputs_ = value;
      cassette_.motor((value & kTapeMotor) != 0);
      tone_.select(value >> kToneShift, synth_, sound_time());
    }
    if ((port & 0x02) == 0) {
      socket_data_ = value;
      if (socket_ == Socket::Melodik && (outputs_ & kPrinterStrobe) != 0) {
        run_melodik(frame_cycle_);
        melodik_.write_byte(value);
      }
    }
  }

  void run_melodik(int until) {
    while (melodik_time_ < until) {
      melodik_.tick(false, 0, synth_, static_cast<std::uint32_t>(melodik_time_));
      melodik_time_ += kMelodikDivider;
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"ondra"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  static constexpr std::array<Z80TapeSkip::PollLoop, 5> kPollLoops = {{
      {kMikosWait, 7 + 4 + 10 + 4 + 12, 5, Cpu::B, false, -1, 0, true},
      {kMikosEnd, 7 + 4 + 10, 3, -1, true},
      {kViliWait25, 7 + 4 + 10 + 13, 4, Cpu::B, false, -1, 0, true},
      {kViliWait27, 7 + 4 + 10 + 13, 4, Cpu::B, false, -1, 0, true},
      {kViliDelay, 4 + 12, 2, Cpu::A, false, 1, 0, true},
  }};

  Cpu cpu_;
  ondra::Keyboard keyboard_;
  ondra::ToneGenerator tone_{kClockHz};
  devices::Sn76489 melodik_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape_in"};

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kRomEnd> rom_{};
  std::vector<std::uint32_t> framebuffer_;
  std::vector<std::uint8_t> printed_; // in this frame
  Socket socket_ = Socket::Nothing;
  bool accelerate_ = true;
  std::uint8_t control_ = 0;     // written with address line 3
  std::uint8_t outputs_ = 0;     // with line 0
  std::uint8_t socket_data_ = 0; // with line 1
  int height_ = kDefaultHeight;
  int melodik_time_ = 0; // of its next step, in the frame

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) {
  machine_->read_port(port);
  return 0xFF;
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
}
void Link::OnExecFetch(std::uint16_t address) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), {machine_->clock_}, address,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
}

class OndraFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "Tesla ");
    presets.push_back({"ondra-plus",
                       "Tesla Ondra with the Ondra+ ROM and Melodik",
                       "The ROM that 72ka made in 2021, with a menu for loading, and the Melodik sound box.",
                       {{"model", std::string("vili")},
                        {"rom", std::string("plus")},
                        {"socket", std::string("melodik")}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"ondra",
                                "",
                                "Ondra",
                                "Tesla Ondra SPO 186",
                                "Vitrine contributors",
                                "Tesla Liberec's small computer for Czechoslovak schools and homes: a Z80 that runs "
                                "between the pictures, 64K and a cassette recorder.",
                                "Tesla",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "UB880D (a Zilog Z80), 2 MHz", "discrete logic, 320x255 dots, black and white",
         "a multivibrator of 7 tones; Melodik box: SN76489AN", "64K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "With the system Tesla sold it with, or the ViLi system that most of its games need.", "vili",
                      {{"tesla", "Ondra SPO 186 (MIKOS)"}, {"vili", "Ondra SPO 186 (ViLi)"}});
      std::vector<SettingOption> roms;
      for (const RomSet& set : kRomSets) {
        roms.push_back({set.id, set.label});
      }
      schema.add_enum("rom", "ROM", "The system in the machine's two EPROMs.", "vili", std::move(roms));
      schema.add_enum("socket", "Printer socket", "What is plugged in: a printer, or the Melodik sound box.", "none",
                      {{"none", "Nothing"}, {"printer", "Printer"}, {"melodik", "Melodik"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loaders' waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 75, 0, 100);
      schema.add_int("melodik_volume", "Melodik volume", "The sound box in the printer socket.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal as the machine reads it.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomSet& set : kRomSets) {
        for (std::size_t chip = 0; chip < kChips.size(); ++chip) {
          const std::string label =
              "Ondra ROM " + std::string(chip == 0 ? "A" : "B") + ": " + std::string(set.label);
          const bool required = std::string_view(set.id) == "vili";
          list.push_back({firmware_id(set, chip), label, required, {{set.sha1[chip], set.chip_size, label}}});
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"rom"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"rom", std::string(model)}};
  }

  std::map<std::string, std::string> default_bindings() const override { return ondra::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Ondra>(params);
  }
};

} // namespace

const emu::CoreFactory& ondra_factory() {
  static const OndraFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
