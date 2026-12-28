// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/tiger/k28o.cpp (what the pins are wired to, the clocks and the firmware set)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Tiger's K-2-8 of 1981 (models 7-230 and 7-231).
//
//   8021 port 0   0 to 2  the upper three of the keyboard's columns, and the upper two bits of a phoneme
//                 3       the voice takes the phoneme
//                 4       the speech ROMs' chip enable, low
//                 5       the display driver's data enable, low
//                 6, 7    the speech ROMs' M0 and M1
//        port 1           the eight keys of the columns asked, low
//        port 2   0 to 3  the lower four columns, low; the phoneme's lower bits; the ROMs' address and, on bit 3, data;
//                         bit 0 is the display's data
//        PROG             the display's clock
//        T1               the voice wants a phoneme
//        ALE              the speech ROMs' clock
//
// See docs/k28o.md.

#include "cores/k28o/k28o.h"

#include "cores/k28o/case.h"
#include "cores/shared/mcs48_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/sound/sc01a/sc01a.h"
#include "devices/sound/tms6100/tms6100.h"
#include "devices/video/mm5445/mm5445.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;

constexpr int kVoiceClockHz = 760'000; // as measured
constexpr std::size_t kRamSize = 64;
constexpr std::size_t kSpeechSize = 0x4000; // of a speech ROM, in the machine and in a module
constexpr std::size_t kModuleAt = 0x8000;
constexpr std::size_t kSpeechSpace = 0x10000;

struct Rom {
  const char* id;
  const char* description;
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr Rom kProgram = {"k28o.program", "Program of the 8021", "p8021_7-230-itl", 0x400,
                          "fac98ce652340ffb2d00952697c3a9ce75393fa4"};
constexpr Rom kFirstSpeech = {"k28o.speech.1", "First speech ROM", "cm62050u", kSpeechSize,
                              "e22435568ed11c6516a3b4008131f99cd4e47aa9"};
constexpr Rom kSecondSpeech = {"k28o.speech.2", "Second speech ROM", "cm62051u", kSpeechSize,
                               "831be669423ba60c7f85a896b4b09a1295478bd9"};
constexpr Rom kPhonemes = {"k28o.phonemes", "Phonemes of the Votrax SC-01-A", "sc01a.bin", devices::Sc01a::kRomSize,
                           "1d6da90b1807a01b5e186ef08476119a862b5e6d"};
constexpr std::array<const Rom*, 4> kRoms = {&kProgram, &kFirstSpeech, &kSecondSpeech, &kPhonemes};

[[nodiscard]] std::vector<std::uint8_t> load(const Rom& rom, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(rom.id) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error("The K-2-8 of 1981 needs its firmware: " + std::string(rom.description) + " (" +
                             rom.label + ")");
  }
  return std::move(*bytes);
}

void check_module(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() > kSpeechSize) {
    throw std::runtime_error("This isn't a module for the K-2-8 of 1981: they have up to 16K of speech.");
  }
}

// A zip with a module's one chip, whose own name has no ending.
std::optional<std::vector<std::uint8_t>> lone_chip(std::span<const NamedFile> files) {
  if (files.size() != 1 || files[0].data.empty() || files[0].data.size() > kSpeechSize) {
    return std::nullopt;
  }
  return std::vector<std::uint8_t>(files[0].data.begin(), files[0].data.end());
}

class K28oMachine;
struct Link {
  K28oMachine* machine_;
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value);
  std::uint8_t bus_in() { return 0xFF; } // port 0 only drives here
  void bus_out(std::uint8_t value);
  bool t0() { return false; }
  bool t1();
  bool irq() { return false; }
  void prog(bool level);
};

class K28oMachine final : public handhelds::HandheldMachine {
  friend struct Link;
  using Cpu = devices::Mcs48<Link>;

public:
  explicit K28oMachine(const CoreCreateParams& params)
      : HandheldMachine(k28o::machine(), params.message), program_(load(kProgram, params.firmware)),
        built_in_(load(kFirstSpeech, params.firmware)), cpu_(Link{this}, program_, kRamSize, Cpu::Variant::I8021),
        voice_(load(kPhonemes, params.firmware), kVoiceClockHz),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return program_[address % program_.size()]; }),
        ram_domain_("RAM", cpu_.ram()), program_domain_("Program", std::span(program_), false),
        module_slot_(
            {"module", "Module", {"vsm", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_module(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool /*restored*/) { plug_in(image); },
            lone_chip) {
    built_in_.resize(kSpeechSize, 0xFF);
    const auto second = load(kSecondSpeech, params.firmware);
    built_in_.insert(built_in_.end(), second.begin(), second.end());
    add_domain(ram_domain_);
    add_domain(display_domain());
    add_domain(program_domain_);
    offer_debugger(debug_);
    bay_.attach(module_slot_);
    offer<MediaBay>(bay_);
    put_settings(params.settings);
    plug_in({});
    power_on();
  }

  void put_settings(const SettingsValues& settings) override {
    HandheldMachine::put_settings(settings);
    volume_ = static_cast<int>(settings.get_int("volume"));
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    if (!running_ && pressed(handhelds::Button::Power::On)) {
      power_on();
    }
    while (frame_cycle_ < frame_cycles_) {
      int clocks = k28o::kCycleClocks;
      if (running_) {
        debug_.instruction(cpu_.pc(), false);
        clocks *= cpu_.step();
      }
      advance_clock(clocks);
      starting_ = std::max(0, starting_ - clocks);
      run_voice(clocks);
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    archive.section("k28o", 1, [&] {
      module_slot_.sync_state(archive); // first, as it puts the speech ROMs in anew
      cpu_.sync_state(archive);
      archive.section("speech_rom", 1, [&] { speech_rom_.sync_state(archive); });
      driver_.sync_state(archive);
      voice_.sync_state(archive);
      archive.sync("port0", port0_);
      archive.sync("port2", port2_);
      archive.sync("running", running_);
      archive.sync("starting", starting_);
      archive.sync("voice_time", voice_time_);
      archive.sync("level", level_);
    });
  }

private:
  static constexpr std::uint8_t kSpeaks = 0x08; // on port 0
  static constexpr std::uint8_t kRomsOff = 0x10;
  static constexpr std::uint8_t kDisplayOff = 0x20;
  static constexpr std::uint32_t kOnColumn = 1U << 5;

  void power_on() override {
    constexpr int kOnIsHeld = k28o::kClockHz / 4; // the program looks whether it is, and nobody lets go sooner
    restart_handheld();
    running_ = true;
    starting_ = kOnIsHeld;
    voice_time_ = 0;
    port0_ = port2_ = 0xFF;
    driver_.power_on();
    speech_rom_.reset();
    voice_.power_on();
    cpu_.reset();
    show();
  }
  void reset_line() override { power_on(); } // the only reset is to switch it off and on

  // ---- the pins ----
  [[nodiscard]] std::uint32_t columns() const {
    return (~static_cast<std::uint32_t>(port2_) & 0x0F) | (~static_cast<std::uint32_t>(port0_) & 7) << 4;
  }
  [[nodiscard]] std::uint8_t read_keys() {
    const std::uint32_t held = answer() | (starting_ > 0 && (columns() & kOnColumn) != 0 ? 1U : 0U);
    return static_cast<std::uint8_t>(~held);
  }

  void write_port0(std::uint8_t value) {
    const std::uint8_t before = std::exchange(port0_, value);
    if ((value & ~before & kSpeaks) != 0) {
      voice_.write(static_cast<std::uint8_t>((value & 3) << 4 | (port2_ & 0x0F)));
    }
    driver_.set_enable((value & kDisplayOff) != 0);
    if ((value & kRomsOff) == 0) {
      // The clock never stops, and what counts is the first edge after the two lines have changed.
      speech_rom_.m0((value & 0x40) != 0);
      speech_rom_.m1((value & 0x80) != 0);
      speech_rom_.clk(true);
      speech_rom_.clk(false);
    }
    show();
  }
  void write_port2(std::uint8_t value) {
    port2_ = value;
    driver_.set_data((value & 1) != 0);
    speech_rom_.add(value);
    show();
  }
  void clock_display(bool level) {
    constexpr std::uint64_t kStayOn = std::uint64_t{1} << 25;
    const std::uint64_t before = driver_.outputs();
    if (!driver_.set_clock(level)) {
      return;
    }
    show();
    if ((before & ~driver_.outputs() & kStayOn) != 0) {
      power_off();
    }
  }
  void power_off() {
    running_ = false;
    show();
  }

  // O1 to O16 are the bars, O17 to O25 the places.
  void show() {
    constexpr std::array<std::uint8_t, 16> kBars = {8, 9, 4, 0, 13, 10, 11, 12, 7, 1, 3, 5, 6, 2, 14, 15};
    constexpr std::uint32_t kPlaces = 0x1FF;
    const std::uint64_t outputs = running_ ? driver_.outputs() : 0;
    std::uint32_t bars = 0;
    for (std::size_t bar = 0; bar < kBars.size(); ++bar) {
      bars |= static_cast<std::uint32_t>(outputs >> kBars[bar] & 1) << bar;
    }
    put({static_cast<std::uint32_t>(outputs >> 16) & kPlaces, bars, columns(), 0});
  }

  void run_voice(int clocks) {
    voice_time_ += static_cast<std::int64_t>(clocks) * kVoiceClockHz;
    voice_.run(static_cast<int>(voice_time_ / k28o::kClockHz));
    voice_time_ %= k28o::kClockHz;
    constexpr int kFull = 75; // of the volume; the voice stays below two thirds of the range
    const int level = running_ ? voice_.sample() * volume_ / kFull : 0;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }

  void plug_in(std::span<const std::uint8_t> module) {
    std::vector<std::uint8_t> image(kSpeechSpace, 0xFF);
    std::ranges::copy(built_in_, image.begin());
    std::ranges::copy(module, image.begin() + kModuleAt);
    speech_rom_ = devices::Tms6100(std::move(image));
  }

  std::vector<std::uint8_t> program_;
  std::vector<std::uint8_t> built_in_; // both speech ROMs
  std::uint8_t port0_ = 0xFF;
  std::uint8_t port2_ = 0xFF;
  Cpu cpu_;
  devices::Mm5445 driver_;
  devices::Tms6100 speech_rom_{std::vector<std::uint8_t>{}};
  devices::Sc01a voice_;
  Mcs48Debug<Cpu> debug_;
  bool running_ = true;
  std::int32_t starting_ = 0;   // clocks for which the ON key is still held
  std::int64_t voice_time_ = 0; // clocks times the voice's frequency
  std::int32_t level_ = 0;
  int volume_ = 0; // a setting (not state)
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
  SlotBay bay_;
  ImageSlot module_slot_;
};

std::uint8_t Link::port_in(int port) {
  if (port == 1) {
    return machine_->read_keys();
  }
  return machine_->speech_rom_.data_line() ? 0x08 : 0x00;
}
void Link::port_out(int port, std::uint8_t value) {
  if (port == 2) {
    machine_->write_port2(value);
  }
}
void Link::bus_out(std::uint8_t value) { machine_->write_port0(value); }
bool Link::t1() { return machine_->voice_.request(); }
void Link::prog(bool level) { machine_->clock_display(level); }

class K28oFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"k28o",
                                "",
                                "K-2-8 (1981)",
                                "Tiger K-2-8 Talking Learning Computer (1981)",
                                "Vitrine contributors",
                                "Tiger's first talking computer for children, with a glowing display of nine letters "
                                "and a voice made of phonemes.",
                                "Tiger Electronics",
                                1981};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Intel 8021, 3.58 MHz", "9 letters of 14 bars, fluorescent display",
                                             "Votrax SC-01-A, speech", "64 bytes", "module"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kNone;
    return kNone;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const Rom* rom : kRoms) {
        FirmwareRequirement needed;
        needed.id = rom->id;
        needed.description = rom->description;
        needed.required = true;
        needed.known_dumps.push_back({rom->sha1, rom->size, rom->label, KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    static const std::array<const handhelds::Game*, 1> kMachines = {&k28o::machine()};
    return handhelds::handheld_bindings(kMachines);
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<K28oMachine>(params);
  }
};

} // namespace

const emu::CoreFactory& k28o_factory() {
  static const K28oFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
