// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/ausnz/d6800.cpp (the PIA's lines, the keypad's wiring and how the cassette's tones are
// told apart) Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Michael Bauer's DREAM 6800 of 1979, from Electronics Australia: a 6800 with a 6821, 1K of ROM (CHIPOS, with a CHIP-8
// interpreter in it) and a picture of 64 by 32 dots that the processor stands still for.
//
//   0000-03FF  RAM (more with an expansion); the picture is 0100-01FF
//   8010-8013  6821: A the keypad, CA1 any key, CA2 the FN key; B0 the cassette's tone, B6 the speaker,
//              B7 the cassette in; CB1 the frames' pulse, CB2 turns the picture on
//   C000-FFFF  the ROM, again and again
// See docs/dream6800.md.

#include "cores/dream6800/dream6800.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 1'000'000; // a 4 MHz crystal
constexpr int kLineCycles = 64;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines;
// The picture's 32 rows take four lines each. While it is on the processor is halted for all of them, which leaves it
// 59% of its time (MAME's figure, which the lines' count gives exactly).
constexpr int kPictureLines = 128;

constexpr int kDotsAcross = 64;
constexpr int kDotsDown = 32;
constexpr int kBorder = 8;
constexpr int kWidth = kDotsAcross + 2 * kBorder;
constexpr int kHeight = kDotsDown + 2 * kBorder;
constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;

constexpr std::uint16_t kPicture = 0x0100;
constexpr std::uint16_t kPia = 0x8010;
constexpr std::uint16_t kRom = 0xC000;
constexpr std::uint16_t kProgram = 0x0200; // where CHIP-8 programs go

// Port B.
constexpr std::uint8_t kToneHigh = 0x01;
constexpr std::uint8_t kSpeakerOn = 0x40;
constexpr std::uint8_t kTapeIn = 0x80;
// The cassette's two tones, in halves of a wave: 2400 Hz for a one.
constexpr int kHighHalf = kClockHz / 4800;
constexpr int kLowHalf = kClockHz / 2400;
constexpr int kLongestHighHalf = 300; // the one-shot's time, in microseconds

struct Rom {
  const char* model;
  const char* label;
  const char* firmware;
  const char* sha1;
  std::size_t bytes;
};
constexpr std::array<Rom, 3> kRoms = {{
    {"chipos", "CHIPOS", "dream6800.chipos", "60f26e57a058262b30befceceab4363a5d65d877", 0x400},
    {"dreamsoft2", "Dreamsoft 2", "dream6800.dreamsoft2", "f594f313a74d7135c9fdd0bcb0093fc5771a9b7d", 0x800},
    {"dreamsoft2m", "Dreamsoft 2M", "dream6800.dreamsoft2m", "f587ccbc0872f2982d61120d033f481a862b902b", 0x800},
}};

constexpr int kFnKey = 16;

// The keypad as it was laid out, with FN beside it. A key joins row and column: its digit is four times the row plus
// the column.
const std::vector<MatrixRow>& keypad_rows() {
  const auto key = [](const char* control, const char* label, int digit) {
    return MatrixKey{control, label, "", "", digit / 4, digit % 4, label};
  };
  static const std::vector<MatrixRow> kRows = {
      {{key("Key C", "C", 12),
        key("Key D", "D", 13),
        key("Key E", "E", 14),
        key("Key F", "F", 15),
        {"Key FN", "FN", "", "", -1, 0, "Tab", 1.0f, MatrixKey::kModifier}}},
      {{key("Key 8", "8", 8), key("Key 9", "9", 9), key("Key A", "A", 10), key("Key B", "B", 11)}},
      {{key("Key 4", "4", 4), key("Key 5", "5", 5), key("Key 6", "6", 6), key("Key 7", "7", 7)}},
      {{key("Key 0", "0", 0), key("Key 1", "1", 1), key("Key 2", "2", 2), key("Key 3", "3", 3)}},
  };
  return kRows;
}
constexpr std::size_t kFnIndex = 4; // in the table above

std::vector<devices::TapeBlock> no_tape(std::span<const std::uint8_t>, std::string_view) {
  throw devices::TapeFormatError("The DREAM 6800's tapes have no form of their own: use a WAV or CSW recording.");
}

class Dream6800 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6800<Dream6800>;
  friend Cpu;

public:
  explicit Dream6800(const CoreCreateParams& params)
      : MachineBase("DREAM 6800", kClockHz, kFrameCycles), rom_(load_rom(params)), cpu_(*this),
        keypad_(controller_, keypad_rows()), cassette_({}, no_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    ram_.resize(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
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
    keypad_.sample(input);
    cassette_.sample(input);
    set_keys();
    while (frame_cycle_ < frame_cycles_) {
      if (reset_held_ || halted()) {
        run_devices(1);
      } else {
        run_devices(cpu_.step());
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 320;
    constexpr int kVirtualHeight = 240;
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kVirtualWidth, kVirtualHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("dream6800", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("tone_left", tone_left_);
      archive.sync("tone", tone_);
      archive.sync("ear", ear_);
      archive.sync("ear_time", ear_time_);
      archive.sync("tape_bit", tape_bit_);
      cpu_.sync_state(archive);
      pia_.sync_state(archive);
      speaker_.sync_state(archive);
      cassette_.sync_state(archive);
      program_slot_.sync_state(archive);
    });
    if (archive.is_reading()) {
      set_tape_pin();
    }
  }

private:
  [[nodiscard]] static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
    const std::string model = params.sync_settings.get_string("model");
    const Rom& rom = *std::ranges::find_if(kRoms, [&](const Rom& entry) { return model == entry.model; });
    auto data = params.firmware ? params.firmware(rom.firmware) : std::nullopt;
    if (!data || data->size() != rom.bytes) {
      throw std::runtime_error(std::string("The DREAM 6800 needs its firmware (") + rom.label +
                               "): see the firmware manager.");
    }
    return {data->begin(), data->end()};
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    write_program();
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override {
    pia_.reset();
    tape_bit_ = true;
    set_tape_pin();
    set_keys();
    cpu_.reset();
  }

  // ---- time ----
  [[nodiscard]] int line() const { return frame_cycle_ / kLineCycles; }
  [[nodiscard]] bool picture_on() const { return pia_.cb2(); }
  [[nodiscard]] bool halted() const { return picture_on() && line() < kPictureLines; }

  void run_devices(int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      if (frame_cycle_ % kLineCycles == 0) {
        begin_line(line());
      }
      run_tone();
      hear_tape();
      advance_clock(1);
      if (pia_.next_event() <= clock_) {
        pia_.run_events(clock_);
      }
    }
    cpu_.set_irq(pia_.irqa() || pia_.irqb());
  }

  // The frames' pulse comes as the picture ends, so that a program has the rest of the frame to itself.
  void begin_line(int line) {
    if (line == kPictureLines) {
      draw();
      pia_.set_cx1(pia_.b, true, clock_);
    } else if (line == kPictureLines + 1) {
      pia_.set_cx1(pia_.b, false, clock_);
    }
  }

  // The oscillator never stops: it goes to the cassette, and to the speaker when that is on and the picture is.
  void run_tone() {
    const std::uint8_t port = pia_.value_b();
    if (--tone_left_ <= 0) {
      tone_left_ = (port & kToneHigh) != 0 ? kHighHalf : kLowHalf;
      tone_ = !tone_;
      cassette_.output(tone_);
    }
    speaker_.set_level(synth_, sound_time(), tone_ && (port & kSpeakerOn) != 0 && picture_on());
  }

  // A one-shot tells the tones apart by the time between the signal's changes.
  void hear_tape() {
    const bool ear = cassette_.playing() && cassette_.ear();
    ++ear_time_;
    if (ear != ear_) {
      ear_ = ear;
      tape_bit_ = ear_time_ < kLongestHighHalf;
      ear_time_ = 0;
      set_tape_pin();
    }
  }
  void set_tape_pin() {
    pia_.b.in_source = tape_bit_ ? kTapeIn : std::uint8_t{0};
    pia_.b.in_sink = static_cast<std::uint8_t>(tape_bit_ ? 0xFF : 0xFF & ~kTapeIn);
  }

  // ---- the keypad ----
  void set_keys() {
    bool any = false;
    for (std::size_t row = 0; row < 4; ++row) {
      any = any || keypad_.line(row) != 0;
    }
    pia_.set_cx1(pia_.a, any, clock_);
    pia_.a.cx2_in_sink = !keypad_.pressed(kFnIndex);
    pia_.update_ca2(clock_);
    set_key_pins();
  }
  // A pin that is an output and low pulls down whatever a pressed key joins it to.
  void set_key_pins() {
    const int low = pia_.a.direction & ~pia_.a.output;
    int pins = 0xFF;
    for (int row = 0; row < 4; ++row) {
      const std::uint32_t down = keypad_.line(static_cast<std::size_t>(row));
      for (int column = 0; column < 4; ++column) {
        if ((down >> column & 1) == 0) {
          continue;
        }
        const int row_pin = 0x10 << row;
        const int column_pin = 1 << column;
        if ((low & row_pin) != 0) {
          pins &= ~column_pin;
        }
        if ((low & column_pin) != 0) {
          pins &= ~row_pin;
        }
      }
    }
    pia_.a.in_sink = static_cast<std::uint8_t>(pins);
  }

  // ---- the processor's bus ----
  [[nodiscard]] static bool is_pia(std::uint16_t address) { return (address & 0xFFFC) == kPia; }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (is_pia(address)) {
      set_key_pins();
      polled_ = polled_ || (address & 3) == 0;
      const std::uint8_t value = pia_.read(address & 3, clock_);
      cpu_.set_irq(pia_.irqa() || pia_.irqb());
      return value;
    }
    if (!cpu_.opcode_fetch()) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_pia(address)) {
      debug_.port_write(address, value);
      pia_.write(address & 3, value, clock_);
      cpu_.set_irq(pia_.irqa() || pia_.irqb());
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t) { debug_.interrupt(); }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRom) {
      return rom_[(address - kRom) % rom_.size()];
    }
    return is_pia(address) ? pia_.peek(address & 3) : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
  }

  // ---- the picture ----
  void draw() {
    std::ranges::fill(framebuffer_, kBlack);
    if (!picture_on()) {
      return;
    }
    for (int row = 0; row < kDotsDown; ++row) {
      std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(row + kBorder) * kWidth + kBorder;
      for (int byte = 0; byte < kDotsAcross / 8; ++byte) {
        const int bits = ram_[static_cast<std::size_t>(kPicture + row * 8 + byte)];
        for (int dot = 0; dot < 8; ++dot) {
          *out++ = (bits << dot & 0x80) != 0 ? kWhite : kBlack;
        }
      }
    }
  }

  // ---- programs put straight into the memory ----
  void check_program(std::span<const std::uint8_t> image) const {
    if (image.empty() || kProgram + image.size() > ram_.size()) {
      throw std::runtime_error("This program doesn't fit the memory, which has " +
                               std::to_string(ram_.size() - kProgram) + " bytes for it.");
    }
  }
  void insert_program(std::span<const std::uint8_t> image, bool restored) {
    program_.assign(image.begin(), image.end());
    if (!restored && !program_.empty()) {
      write_program();
      reset_line();
    }
  }
  void write_program() {
    if (kProgram + program_.size() <= ram_.size()) {
      std::ranges::copy(program_, ram_.begin() + kProgram);
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keypad_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"dream6800"}; }

  std::vector<std::uint8_t> rom_;
  Cpu cpu_;
  devices::Pia6821 pia_;
  MatrixKeyboard keypad_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper speaker_{"speaker"};

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> program_;
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, kBlack);

  int tone_left_ = 0;
  bool tone_ = false;
  bool ear_ = false;
  int ear_time_ = 0;
  bool tape_bit_ = true;

  ImageSlot program_slot_{{"program", "Program", {"c8", "ch8", "bin"}, false},
                          [this](std::span<const std::uint8_t> image, const std::string&) { check_program(image); },
                          [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                            insert_program(image, restored);
                          }};
  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

class Dream6800Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "DREAM 6800, ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"dream6800",
                                "",
                                "DREAM 6800",
                                "DREAM 6800",
                                "Robbbert, Vitrine contributors",
                                "Michael Bauer's computer to build, from Electronics Australia: a 6800 that plays "
                                "CHIP-8 games on a television, in 64 by 32 dots, from 1K of ROM.",
                                "Electronics Australia",
                                1979};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Motorola 6800, 1 MHz", "discrete logic, 64x32 dots", "a tone of two pitches", "1K to 6K",
         "cassette; CHIP-8 programs"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "ROM", "CHIPOS is the designer's own, of 1K. The Dreamsoft ROMs of 2K came later.",
                      "chipos", {{"chipos", "CHIPOS"}, {"dreamsoft2", "Dreamsoft 2"}, {"dreamsoft2m", "Dreamsoft 2M"}});
      schema.add_enum("ram", "RAM", "1K on the board as designed; a CHIP-8 program can use 4K.", "4",
                      {{"1", "1K"}, {"2", "2K"}, {"4", "4K"}, {"6", "6K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : kRoms) {
        list.push_back({rom.firmware,
                        std::string("DREAM 6800: ") + rom.label,
                        &rom == kRoms.data(),
                        {{rom.sha1, rom.bytes, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keypad_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Dream6800>(params);
  }
};

} // namespace

const emu::CoreFactory& dream6800_factory() {
  static const Dream6800Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
