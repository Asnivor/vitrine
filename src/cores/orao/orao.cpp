// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Orao, which PEL of Varaždin made for the schools of Croatia from 1984: a 6502 at 1 MHz with 16K of ROM, up to 24K
// of RAM and 8K for a picture of 256x256 dots. It has no interrupt and no timer.
//
//   0000  RAM                          8800  any access turns the loudspeaker and tape output over
//   6000  the picture, 32 bytes a line A000  RAM on the expansion connector
//   8000  the keyboard and the tape    C000  BASIC
//                                      E000  the monitor
//
// Written from the ROMs, the machine's manual and facts in MAME's driver (src/mame/sfrj/orao.cpp, BSD-3-Clause). See
// docs/orao.md.

#include "cores/orao/orao.h"

#include "cores/orao/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/orao_tap/orao_tap.h"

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

constexpr const char* kFirstModel = "102";
constexpr const char* kSecondModel = "103";

constexpr int kClockHz = 1'000'000; // the 8 MHz crystal, which times the dots, by eight
constexpr int kLineCycles = 64;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines;

// What a television shows: 52 us of a line, at 8 dots a microsecond, and 288 lines.
constexpr int kVisibleWidth = 416;
constexpr int kVisibleLines = 288;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line
constexpr int kPictureSize = 256;  // dots either way
constexpr int kBytesPerLine = kPictureSize / 8;
constexpr int kPictureLeft = (kVisibleWidth - kPictureSize) / 2;
constexpr int kPictureTop = (kVisibleLines - kPictureSize) / 2;

constexpr std::uint16_t kPictureBase = 0x6000;
constexpr std::uint16_t kInputBase = 0x8000;
constexpr std::uint16_t kSoundBase = 0x8800;
constexpr std::uint16_t kSoundEnd = 0x9000;
constexpr std::uint16_t kExpansionBase = 0xA000;
constexpr std::uint16_t kRomBase = 0xC000;
constexpr std::size_t kRamSize = 0x8000; // the picture's with it
constexpr std::size_t kExpansionSize = 0x2000;
constexpr std::size_t kChipSize = 0x2000;

constexpr int kKeyColumns = 10; // address lines 1 to 10, low to look at a column's two lines
constexpr std::uint32_t kKeyPins = 0xF0;

constexpr std::uint32_t kBlack = 0xFF000000u;

// The ROM's two waits for the tape's next half wave: INX; BEQ out; BIT $87FF; BVS or BVC back.
constexpr std::uint16_t kWaitWhileHigh = 0xEE00;
constexpr std::uint16_t kWaitWhileLow = 0xEE09;
constexpr std::array<std::uint8_t, 8> kWaitCode = {0xE8, 0xF0, 0x05, 0x2C, 0xFF, 0x87, 0x70, 0xF8};
constexpr std::size_t kWaitBranchAt = 6;
constexpr std::uint8_t kBranchIfClear = 0x50; // BVC, for the second
constexpr int kWaitCycles = 11;

struct RomChip {
  const char* model;
  const char* id;
  const char* label;
  const char* sha1;
};
constexpr std::array<RomChip, 4> kChips = {{
    {kFirstModel, "orao.basic102", "Orao 102 BASIC", "b9d4a544fae13a9c492af027545178addd557111"},
    {kFirstModel, "orao.monitor102", "Orao 102 monitor", "3959d717f96558823ccc806c842d2fb5ab0c3890"},
    {kSecondModel, "orao.basic103", "Orao 103 BASIC", "499c5a4bd930c26ec6226623c2793b4c7f771658"},
    {kSecondModel, "orao.monitor103", "Orao 103 monitor", "0e213287b0b520440af6a2a6297788a9356818c2"},
}};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::orao_tape_blocks(image);
}

std::uint32_t ink_of(const std::string& name) {
  return name == "green" ? 0xFF44FF60u : name == "amber" ? 0xFFFFB044u : 0xFFFFFFFFu;
}

class Orao;

struct Link {
  Orao& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

class Orao final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Orao(const CoreCreateParams& params)
      : MachineBase("PEL Orao", kClockHz, kFrameCycles), cpu_(link_, devices::M6502Variant::Nmos6502),
        keyboard_(controller_, orao::keyboard_rows()), cassette_({"tap"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_roms(params, sync.get_string("model"));
    ram_end_ = sync.get_string("ram") == "8" ? 0x2000 : kPictureBase;
    expansion_fitted_ = sync.get_bool("expansion");
    waits_known_ = has_wait(kWaitWhileHigh, kWaitCode[kWaitBranchAt]) && has_wait(kWaitWhileLow, kBranchIfClear);
    accelerate_ = sync.get_bool("accelerate") && waits_known_;

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(bus_);
    if (expansion_fitted_) {
      add_domain(expansion_domain_);
    }
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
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
        if (accelerate_ && cassette_.playing() && cpu_.sync()) {
          skip_waiting();
        }
        debug_.tick();
      }
      advance_clock(1);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleWidth, kVisibleLines, kVisibleWidth, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    ink_ = ink_of(settings.get_string("colour"));
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("orao", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("expansion", std::span(expansion_));
      archive.sync("output", output_);
      cpu_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
    });
  }

private:
  void load_roms(const CoreCreateParams& params, const std::string& model) {
    std::size_t offset = 0;
    for (const RomChip& chip : kChips) {
      if (model != chip.model) {
        continue;
      }
      const auto data = params.firmware ? params.firmware(chip.id) : std::nullopt;
      if (!data || data->size() != kChipSize) {
        throw std::runtime_error(std::string("The Orao needs its firmware (") + chip.label +
                                 "): see the firmware manager.");
      }
      std::copy(data->begin(), data->end(), rom_.begin() + static_cast<std::ptrdiff_t>(offset));
      offset += kChipSize;
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0xFF);
    expansion_.fill(0xFF);
    output_ = false;
    cpu_.power_on();
  }
  void reset_line() override { cpu_.reset_now(); }

  // ---- the tape in a hurry ----
  [[nodiscard]] bool has_wait(std::uint16_t address, std::uint8_t branch) const {
    const std::size_t start = address - kRomBase;
    for (std::size_t index = 0; index < kWaitCode.size(); ++index) {
      const std::uint8_t wanted = index == kWaitBranchAt ? branch : kWaitCode[index];
      if (rom_[start + index] != wanted) {
        return false;
      }
    }
    return true;
  }
  // At the start of an instruction. The ROM counts the passes it waits for the signal to turn: those that can't see it
  // turn are taken out of the tape, and counted.
  void skip_waiting() {
    const std::uint16_t address = cpu_.address();
    if (address != kWaitWhileHigh && address != kWaitWhileLow) {
      return;
    }
    if (cassette_.ear() != (address == kWaitWhileHigh)) {
      return;
    }
    const std::int64_t edge = cassette_.deck().cycles_to_next_edge(clock_);
    const std::int64_t before_overflow = 0xFF - cpu_.X; // at zero the ROM gives up
    const std::int64_t passes = std::min((edge - 1) / kWaitCycles, before_overflow);
    if (passes > 0) {
      cassette_.deck().advance(clock_, passes * kWaitCycles);
      cpu_.X = static_cast<std::uint8_t>(cpu_.X + passes);
    }
  }

  // ---- memory ----
  // The keys of every column whose address line is low; address line 0 chooses between its two lines.
  [[nodiscard]] std::uint8_t inputs(std::uint16_t address, bool tape) const {
    std::uint32_t down = 0;
    bool chosen = false;
    for (int column = 0; column < kKeyColumns; ++column) {
      if ((address & (2 << column)) == 0) {
        down |= keyboard_.line(static_cast<std::size_t>(column * 2 + (address & 1)));
        chosen = true;
      }
    }
    if (!chosen) {
      return tape ? 0xFF : 0x00;
    }
    return static_cast<std::uint8_t>(0xFF & ~(down & kKeyPins));
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    if (address < kRamSize) {
      return address < ram_end_ || address >= kPictureBase ? ram_[address] : std::uint8_t{0xFF};
    }
    if (address >= kExpansionBase) {
      return expansion_fitted_ ? expansion_[address - kExpansionBase] : std::uint8_t{0xFF};
    }
    return address < kSoundBase ? inputs(address, true) : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_end_ || (address >= kPictureBase && address < kRamSize)) {
      ram_[address] = value;
    } else if (address >= kExpansionBase && address < kRomBase && expansion_fitted_) {
      expansion_[address - kExpansionBase] = value;
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (address >= kInputBase && address < kSoundBase) {
      polled_ = polled_ || (address & 0x7FF) != 0x7FF;
      const bool tape = !cassette_.playing() || cassette_.ear();
      tape_sound_.set_level(synth_, sound_time(), tape);
      return inputs(address, tape);
    }
    if (address >= kSoundBase && address < kSoundEnd) {
      turn_output(); // the ROM's own SOUND reads here
      return 0xFF;
    }
    debug_.ram_access(address, false);
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kSoundBase && address < kSoundEnd) {
      debug_.port_write(address, value);
      turn_output();
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void turn_output() {
    output_ = !output_;
    speaker_.set_level(synth_, sound_time(), output_);
    cassette_.output(output_);
  }

  // ---- the picture ----
  void draw_line(int line) {
    if (line >= kVisibleLines) {
      return;
    }
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleWidth;
    std::fill_n(out, kVisibleWidth, kBlack);
    const int picture_line = line - kPictureTop;
    if (picture_line < 0 || picture_line >= kPictureSize) {
      return;
    }
    out += kPictureLeft;
    const std::uint8_t* dots =
        ram_.data() + kPictureBase + static_cast<std::ptrdiff_t>(picture_line) * kBytesPerLine;
    for (int column = 0; column < kBytesPerLine; ++column) {
      for (int bit = 0; bit < 8; ++bit) {
        *out = ((dots[column] >> bit) & 1) != 0 ? ink_ : kBlack;
        ++out;
      }
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"orao"}; }

  Link link_{*this};
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_in"};

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kExpansionSize> expansion_{};
  std::array<std::uint8_t, 2 * kChipSize> rom_{};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleWidth) * kVisibleLines, kBlack);
  std::uint32_t ink_ = 0xFFFFFFFFu;
  std::size_t ram_end_ = kPictureBase; // of the program's part
  bool expansion_fitted_ = false;
  bool waits_known_ = false;
  bool accelerate_ = true;
  bool output_ = false;

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain expansion_domain_{"Expansion RAM", std::span(expansion_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine.read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine.write(address, value); }

class OraoFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "PEL ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"orao",
                                "",
                                "PEL Orao",
                                "PEL Orao",
                                "Vitrine contributors",
                                "The computer of Croatia's schools in the 1980s, made in Varaždin: a 6502, BASIC, a "
                                "monitor with an assembler, and a picture of 256x256 dots in black and white.",
                                "PEL",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1 MHz", "discrete logic, 256x256 dots, black and white", "beeper", "16K or 32K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The first Orao, which speaks Croatian, or the second, whose monitor loads a program into the "
                      "memory it came from and starts it. The tapes that are around are for the second.",
                      kSecondModel, {{kFirstModel, "Orao 102"}, {kSecondModel, "Orao 103 (YU 102)"}});
      schema.add_enum("ram", "Memory for programs", "It was sold with 8K, and has places for the other 16K.", "24",
                      {{"8", "8K"}, {"24", "24K"}});
      schema.add_bool("expansion", "8K on the expansion connector", "RAM at A000, where a disk interface would be.",
                      false);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM's waits are cut short while a tape plays; the memory loaded is identical. Off, a tape "
                      "loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("colour", "Screen", "The colour of the monitor's phosphor.", "white",
                      {{"white", "White"}, {"green", "Green"}, {"amber", "Amber"}});
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal as the machine reads it.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomChip& chip : kChips) {
        const bool required = std::string_view(chip.model) == kSecondModel;
        list.push_back({chip.id, chip.label, required, {{chip.sha1, kChipSize, chip.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(orao::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Orao>(params); }
};

} // namespace

const emu::CoreFactory& orao_factory() {
  static const OraoFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
