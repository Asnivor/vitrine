// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/vtech/socrates.cpp, socrates_a.cpp (the map, the ports, the picture, the
// voices), copyright-holders Jonathan Gevaryahu

// Video Technology's Socrates of 1988, a console to learn with: a Z80, 64K of RAM that is the picture's as well, and
// one chip for the rest. See docs/socrates.md.
//
//   0000h  the console's ROM, its first 16K
//   4000h  a bank of 16K: 0 to 15 of the console's ROM, from 16 on of the cartridge
//   8000h  a bank of the RAM, and another at C000h
//
// Ports, by their upper four bits: 00h the ROM's bank, 08h the RAM's; 10h the voices; 20h which line is at the top; 30h
// resets the keyboard's receiver; 40h the beam, and the speech module; 50h the keyboard's code.

#include "cores/socrates/socrates.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/socrates/colours.h"
#include "cores/socrates/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/tc8802/tc8802.h"

#include <algorithm>
#include <array>
#include <bit>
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

constexpr std::size_t kBank = 0x4000;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kMostRom = 0x40000;
constexpr std::size_t kMostCartridge = 0x200000;
constexpr std::uint8_t kFloating = 0xF3;
constexpr int kWidth = 264;     // the last dot goes on for eight more
constexpr int kLineBytes = 128; // of the RAM

// ---- the models ----
struct Model {
  const char* value;
  const char* name;
  const char* firmware;
  const char* file;
  const char* sha1;
  int crystal;
  int cycle;     // the processor's, in the crystal's clocks
  int line;      // likewise
  int dot;       // likewise
  int lines;     // of a picture
  int drawn;     // those that the chip draws
  int shown;     // those that a television shows
  const char* language; // of its speech module
  int wide_part; // a dot's width against its height, in thousandths
};
constexpr std::array<Model, 4> kModels = {
    {{"socrates", "Socrates (America)", "socrates.rom", "27-00817-000-000.u1",
      "4fd1ff7f78b5dd2582d5de6f30633e4e4f34ca8f", 21'477'272, 6, 1365, 4, 262, 228, 220, "english", 1143},
     {"socrates_pal", "Socrates (Europe)", "socrates.rom", "27-00817-000-000.u1",
      "4fd1ff7f78b5dd2582d5de6f30633e4e4f34ca8f", 26'601'712, 8, 1702, 5, 312, 238, 230, "english", 1386},
     {"saitout", "Socrates Saitout (Canada)", "socrates.rom_saitout", "27-00884-001-000.u1",
      "9ffc67b2721683b2536727d0592798fbc4d061cb", 21'477'272, 6, 1365, 4, 262, 228, 220, "french", 1143},
     {"weiss", "Yeno Professor Weiss-Alles (Germany)", "socrates.rom_weiss", "27-00885-000-000.u1",
      "a99011ee6a1ef63461c00d062278951252f117db", 26'601'712, 8, 1702, 5, 312, 238, 230, "german", 1386}}};
// The ROMs of the speech modules: the one in the chip, and the serial ones beside it.
struct SpeechRom {
  const char* language;
  const char* part;
  const char* name;
  const char* file;
  const char* sha1;
};
constexpr std::size_t kSerialRom = 0x4000;
constexpr std::array<SpeechRom, 8> kSpeechRoms = {
    {{"english", "internal", "Speech module, English: in the chip", "speech_eng_internal.bin",
      "78b4631fc3b1c038e14911047f9edd6c4e8bae58"},
     {"english", "1", "Speech module, English: serial ROM 1", "speech_eng_vsm1.bin",
      "33af6a21ba6d826071c9d48557b1c9012752570b"},
     {"english", "2", "Speech module, English: serial ROM 2", "speech_eng_vsm2.bin",
      "3dfa853b02df756a9b72def94a39310992ee11c7"},
     {"english", "3", "Speech module, English: serial ROM 3", "speech_eng_vsm3.bin",
      "ffcb1d633ca6bffc7f481ec505da447e5b847f16"},
     {"french", "internal", "Speech module, French: in the chip", "speech_fra_internal.bin",
      "43a3ac3f8206a3bd11d9ac8bac1e93031f935523"},
     {"french", "1", "Speech module, French: serial ROM 1", "speech_fra_vsm1.bin",
      "a2738a017b8257fe0f82731883e90d87a7232560"},
     {"german", "internal", "Speech module, German: in the chip", "speech_ger_internal.bin",
      "8ef128561a846762a20e3fe9513a4a22aaadc7f6"},
     {"german", "1", "Speech module, German: serial ROM 1", "speech_ger_vsm1.bin",
      "0290844619dbdf336757003aaab3ffd0a75b7ee9"}}};
std::string speech_id(const SpeechRom& rom) { return std::string("socrates.speech_") + rom.language + "_" + rom.part; }

constexpr const char* kSecondWeiss = "b80574a3abacf18133dacb9d3a8d9e2916730423";

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

// The time here is counted in thirds of the crystal's clocks. The picture takes the RAM from the processor for so long
// that only nine of its twenty cycles are left. Which ones aren't known, so each is longer.
constexpr int kPerClock = 3;
constexpr int cycle_length(const Model& model) { return model.cycle * kPerClock * 20 / 9; }
constexpr int kSoundClocks = 768 * kPerClock;

class Console;

struct Link {
  Console* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return kFloating; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Console final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, model.crystal * kPerClock, model.lines * model.line * kPerClock), model_(model),
        rom_(firmware(model, params)), cpu_(Link{this}), keyboard_(controller_),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kMostCartridge || !std::has_single_bit(image.size())) {
                throw std::runtime_error("a Socrates cartridge has a power of two of bytes, at most 2M");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.assign(image.begin(), image.end());
              cartridge_domain_.rebind(std::span(cartridge_));
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) {
               if (address >= 2 * kBank) {
                 ram_[ram_place(address)] = value;
               }
             }) {
    fit_speech(params);
    add_power_buttons();
    picture_.assign(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(model.shown), socrates::kColours[0]);
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    const int cycle = cycle_length(model_);
    while (frame_cycle_ < frame_cycles_) {
      cpu_.ExecuteOne();
      advance_clock(cycle);
      if (frame_cycle_ >= next_line_) {
        begin_line();
      }
      if (--until_tick_ <= 0) {
        until_tick_ = socrates::Keyboard::kTickCycles;
        keyboard_.tick();
      }
      if (interrupt_left_ > 0 && --interrupt_left_ == 0) {
        cpu_.FlagI = false;
      }
    }
    play();
    if (has_speech_) {
      speech_chip_.end_frame(frame_cycles_, synth_);
    }
    sound_at_ -= frame_cycles_;
    next_line_ = 0;
    line_ = 0;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kThousand = 1000;
    return {picture_.data(), kWidth, model_.shown, kWidth, 2 * kWidth * model_.wide_part / kThousand, 2 * model_.shown};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    speech_chip_.set_volume(static_cast<int>(settings.get_int("speech_volume")));
    set_level();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    archive.section("socrates", 1, [&] {
      cpu_.sync_state(archive);
      keyboard_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("rom_bank", rom_bank_);
      archive.sync("ram_banks", ram_banks_);
      archive.sync("top", top_);
      archive.sync("speech", speech_);
      archive.sync("until_tick", until_tick_);
      archive.sync("interrupt_left", interrupt_left_);
      archive.sync_array("voices", std::span(voices_));
      archive.sync_array("counts", std::span(counts_));
      archive.sync_array("highs", std::span(highs_));
      archive.sync("sound_at", sound_at_);
      archive.sync("level", level_);
    });
    if (has_speech_) {
      speech_chip_.sync_state(archive);
    }
    if (archive.is_reading()) { // a state is taken between frames
      next_line_ = 0;
      line_ = 0;
      set_level();
    }
  }

private:
  static std::vector<std::uint8_t> firmware(const Model& model, const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(model.firmware) : std::nullopt;
    if (!rom || rom->size() < kBank || rom->size() > kMostRom || !std::has_single_bit(rom->size())) {
      throw std::runtime_error(std::string("The ") + model.name + " needs its ROM (" + model.firmware +
                               "): see the firmware manager.");
    }
    return std::move(*rom);
  }

  // The speech module of the console's language, if it is wanted and its ROMs are there.
  void fit_speech(const CoreCreateParams& params) {
    if (!params.sync_settings.get_bool("speech") || !params.firmware) {
      return;
    }
    std::vector<std::uint8_t> inside;
    std::vector<std::uint8_t> beside;
    for (const SpeechRom& part : kSpeechRoms) {
      if (part.language != std::string_view(model_.language)) {
        continue;
      }
      const auto rom = params.firmware(speech_id(part));
      const bool internal = part.part == std::string_view("internal");
      if (!rom || rom->size() != (internal ? devices::Tc8802::kInternalSize : kSerialRom)) {
        return;
      }
      auto& into = internal ? inside : beside;
      into.insert(into.end(), rom->begin(), rom->end());
    }
    speech_chip_.set_roms(inside, beside);
    speech_chip_.set_clock(model_.crystal * kPerClock);
    has_speech_ = true;
  }

  // ---- power and reset ----
  void power_on() override {
    constexpr std::size_t kOtherWay = 0x100;
    for (std::size_t at = 0; at < ram_.size(); ++at) { // chequered, which shows for a moment
      ram_[at] = ((at & 1) != 0) != ((at & kOtherWay) != 0) ? 0xFF : 0x00;
    }
    rom_bank_ = 0;
    ram_banks_ = 0;
    top_ = 0;
    speech_ = 0;
    speech_chip_.reset();
    until_tick_ = socrates::Keyboard::kTickCycles;
    keyboard_.power_on();
    play();
    voices_ = {0xFF, 0xFF, 0x17, 0x17};
    counts_ = {0xFF, 0xFF};
    highs_ = {};
    set_level();
    reset_line();
  }
  void reset_line() override {
    interrupt_left_ = 0;
    cpu_.FlagI = false;
    keyboard_.reset();
    cpu_.ResetLine();
  }

  // ---- memory ----
  [[nodiscard]] std::size_t ram_place(std::uint16_t address) const {
    const unsigned bank = address >= 3 * kBank ? ram_banks_ >> 2 & 3U : ram_banks_ & 3U;
    return bank * kBank + address % kBank;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= 2 * kBank) {
      return ram_[ram_place(address)];
    }
    if (address < kBank) {
      return rom_[address];
    }
    // Of a bank's number bit 4 is for the cartridge, and doesn't reach it
    constexpr unsigned kCartridge = 0x10;
    constexpr unsigned kNobody = 0x20;
    const unsigned bank = rom_bank_;
    const std::size_t offset = address % kBank;
    if ((bank & kCartridge) != 0) {
      const std::size_t place = ((bank & 0x0FU) | (bank & 0xE0U) >> 1) * kBank + offset;
      return cartridge_.empty() ? kFloating : cartridge_[place & (cartridge_.size() - 1)];
    }
    return (bank & kNobody) != 0 ? kFloating : rom_[((bank & 0x0FU) * kBank + offset) & (rom_.size() - 1)];
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= 2 * kBank) {
      debug_.ram_access(address, true);
      ram_[ram_place(address)] = value;
    }
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 4) {
    case 0:
      return (port & 8) != 0 ? ram_banks_ : rom_bank_;
    case 4:
      if (has_speech_) {
        speech_chip_.run_to(frame_cycle_, synth_);
      }
      return status();
    case 5:
      polled_ = true;
      return keyboard_.read((port & 1) != 0);
    default:
      return kFloating;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 4) {
    case 0:
      ((port & 8) != 0 ? ram_banks_ : rom_bank_) = value;
      break;
    case 1:
      if ((port & 7U) < voices_.size()) {
        play();
        voices_[port & 7U] = value;
        set_level();
      }
      break;
    case 2:
      top_ = static_cast<std::uint16_t>((port & 1) != 0 ? (top_ & 0xFF) | (value & 1) << 8 : (top_ & 0x100) | value);
      break;
    case 3:
      keyboard_.reset();
      break;
    case 4:
      speech_ = value;
      if (has_speech_) {
        speech_chip_.run_to(frame_cycle_, synth_);
        speech_chip_.write(value);
      }
      break;
    case 5:
      keyboard_.ask_for_next();
      break;
    case 6:
      speech_ &= 0x0F;
      break;
    default:
      break;
    }
  }
  [[nodiscard]] std::uint8_t status() const {
    constexpr unsigned kAlways = 0x40;
    constexpr unsigned kInLines = 0x20;
    constexpr unsigned kInDots = 0x10;
    const int line_time = line_length();
    const int line = frame_cycle_ / line_time;
    const int dot = frame_cycle_ % line_time / (kPerClock * model_.dot);
    // The speech module answers with whether it speaks, and with the last bits that it read
    constexpr unsigned kSpeaks = 0x80;
    const unsigned open = (speech_ >> 4 & 7U) == 6 ? 0U : speech_ & 0x0FU;
    const unsigned module = has_speech_ ? speech_chip_.data() | (speech_chip_.busy() ? kSpeaks : 0U) : open;
    return static_cast<std::uint8_t>(kAlways | (line < model_.drawn ? kInLines : 0U) | (dot < kWidth ? kInDots : 0U) |
                                     module);
  }

  // ---- the picture ----
  [[nodiscard]] int line_length() const { return model_.line * kPerClock; }
  void begin_line() {
    if (line_ == 0) {
      skipped_ = 0;
    }
    if (line_ < model_.shown) {
      draw_line();
    } else if (line_ == model_.drawn) {
      constexpr int kInterrupt = 44; // cycles, which is a guess
      cpu_.FlagI = true;
      interrupt_left_ = kInterrupt;
    }
    ++line_;
    next_line_ += line_length();
  }
  void draw_line() {
    constexpr std::size_t kTables = 0xF000; // the colours 8 to 15, a byte for each line of the RAM
    constexpr std::array<std::uint8_t, 8> kFixed = {0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0xF7};
    const std::size_t row = static_cast<std::size_t>(line_) + top_;
    if ((row * kLineBytes) % kRamSize >= kTables) {
      skipped_ = kRamSize - kTables; // from here on the picture passes the tables over
    }
    const std::size_t start = row * kLineBytes + skipped_;
    std::array<std::uint32_t, 16> colours{};
    for (std::size_t index = 0; index < colours.size(); ++index) {
      colours[index] =
          socrates::kColours[index < kFixed.size() ? kFixed[index] : ram_[kTables + (index << 8) + (row & 0xFF)]];
    }
    std::uint32_t* const out = picture_.data() + static_cast<std::ptrdiff_t>(line_) * kWidth;
    constexpr int kDots = 2 * kLineBytes;
    for (int x = 0; x < kWidth; ++x) {
      const int dot = std::min(x, kDots - 1);
      const unsigned pair = ram_[(start + static_cast<std::size_t>(dot / 2)) % kRamSize];
      out[x] = colours[(dot & 1) != 0 ? pair >> 4 : pair & 15U];
    }
  }

  // ---- the two voices: 0 and 1 have the pitches, 2 and 3 bit 4 that they sound and their loudness ----
  static constexpr unsigned kSounds = 0x10;
  void play() {
    for (; sound_at_ + kSoundClocks <= frame_cycle_; sound_at_ += kSoundClocks) {
      for (std::size_t voice = 0; voice < counts_.size(); ++voice) {
        if ((voices_[voice + 2] & kSounds) == 0) {
          counts_[voice] = 0;
          highs_[voice] = 0;
        } else if (counts_[voice]-- == 0) {
          counts_[voice] = voices_[voice];
          highs_[voice] ^= 1;
        }
      }
      set_level(sound_at_ + kSoundClocks);
    }
  }
  void set_level() { set_level(frame_cycle_); }
  void set_level(int when) {
    constexpr std::array<int, 16> kLoudness = {0,   61,  100, 132, 158, 183, 201, 218,
                                               233, 242, 253, 255, 250, 240, 224, 211};
    constexpr std::array<int, 2> kShares = {47, 20}; // the first is about 2.4 times as loud
    constexpr int kDivisor = 150;
    int level = 0;
    for (std::size_t voice = 0; voice < kShares.size(); ++voice) {
      if (highs_[voice] != 0 && (voices_[voice + 2] & kSounds) != 0) {
        level += kLoudness[voices_[voice + 2] & 15U] * kShares[voice];
      }
    }
    level = level * volume_ / kDivisor;
    if (level != level_) {
      const auto time = static_cast<std::uint32_t>(std::clamp(when, 0, frame_cycles_ - 1));
      synth_.add_delta(time, level - level_, level - level_);
      level_ = level;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"socrates"}; }

  const Model& model_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> cartridge_; // empty without one
  Cpu cpu_;
  socrates::Keyboard keyboard_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint32_t> picture_;

  std::uint8_t rom_bank_ = 0;
  std::uint8_t ram_banks_ = 0;
  std::uint16_t top_ = 0;
  std::uint8_t speech_ = 0; // the last command to the module
  devices::Tc8802 speech_chip_;
  bool has_speech_ = false;
  std::int32_t until_tick_ = 0;
  std::int32_t interrupt_left_ = 0;
  int next_line_ = 0;
  int line_ = 0;
  std::size_t skipped_ = 0;

  std::array<std::uint8_t, 4> voices_{};
  std::array<std::uint8_t, 2> counts_{};
  std::array<std::uint8_t, 2> highs_{};
  std::int32_t sound_at_ = 0;
  std::int32_t level_ = 0;
  int volume_ = 75;

  SlotBay bay_;
  ImageSlot cartridge_slot_;
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) { return machine_->peek(address); }
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

class SocratesFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "socrates",
        "",
        "Socrates",
        "Video Technology Socrates",
        "Vitrine contributors",
        "Video Technology's console of 1988 to learn with: spelling, sums, music and drawing, with a "
        "keyboard without a wire.",
        "Video Technology",
        1988};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr const char* kVideo = "Toshiba gate array, 256 by 228 dots in 16 colours a line";
    static constexpr const char* kSound = "gate array, 2 voices; Toshiba TC8802 speech";
    static constexpr ModelParts kParts[] = {
        {"socrates", "Toshiba TMPZ84C00 (Z80), 3.58 MHz", kVideo, kSound, "64K", "cartridge"},
        {"socrates_pal", "Toshiba TMPZ84C00 (Z80), 3.33 MHz", kVideo, kSound, "64K", "cartridge"},
        {"saitout", "Toshiba TMPZ84C00 (Z80), 3.58 MHz", kVideo, kSound, "64K", "cartridge"},
        {"weiss", "Toshiba TMPZ84C00 (Z80), 3.33 MHz", kVideo, kSound, "64K", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum("model", "Model",
                      "The language of the console's own programs. Europe has 50 pictures a second, America 60. A "
                      "cartridge has the languages in it, and asks the console.",
                      kModels.front().value, std::move(models));
      schema.add_bool("speech", "Speech module",
                      "The module with which the console talks, in the model's language. It needs its ROMs.", true);
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      schema.add_int("speech_volume", "Speech volume", "The speech module's.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const Model& model : kModels) {
        if (std::ranges::find(all, std::string(model.firmware), &FirmwareRequirement::id) == all.end()) {
          all.push_back({model.firmware,
                         model.name,
                         &model == &kModels.front(),
                         {{model.sha1, kMostRom, model.file, KnownDump::Status::Ideal}}});
        }
      }
      all.back().known_dumps.push_back({kSecondWeiss, kMostRom, "lh53216d.u1", KnownDump::Status::Acceptable});
      for (const SpeechRom& part : kSpeechRoms) {
        const std::size_t size =
            part.part == std::string_view("internal") ? devices::Tc8802::kInternalSize : kSerialRom;
        all.push_back({speech_id(part), part.name, false, {{part.sha1, size, part.file, KnownDump::Status::Ideal}}});
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return socrates::keyboard_bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& socrates_factory() {
  static const SocratesFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
