// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/tiger/k28.cpp (what the processors' pins are wired to, the clocks and the
// firmware set) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Tiger's K-2-8 (model 7-232), which Coleco sold as the Talking Teacher and Sears as Talkatron.
//
//   TMS1400   O0 to O7, R5   the keyboard's columns, which K1 to K8 answer
//             R0             the speech processor's PDC
//             R1 to R4       its CTL8 to CTL1, which can be read on K8 to K1
//             R6             switches the machine off by going low
//             R7 to R10      four bits for the SMC1112, which any of them interrupts
//   SMC1112   the display, eight letters of fourteen bars
//   TMS5110A  the voice, with 16K of speech in a TMS6100 and as much in a module
//
// See docs/k28.md.

#include "cores/k28/k28.h"

#include "cores/k28/case.h"
#include "cores/shared/slot_bay.h"
#include "cores/tms1000/tms1000_debug.h"
#include "devices/cpu/smc1102/smc1102.h"
#include "devices/cpu/tms1000/tms1000.h"
#include "devices/sound/tms5110/tms5110.h"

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

constexpr int kDisplayClockHz = 32'768;
constexpr int kSpeechClockHz = 2 * k28::kMainClockHz;
constexpr int kSampleCycles = devices::Tms5110::kClockDivider / (kSpeechClockHz / k28::kMainClockHz);

constexpr std::size_t kSpeechSize = 0x4000; // of a speech ROM, in the machine and in a module
constexpr std::size_t kModuleAt = 0x4000;
constexpr std::size_t kSpeechSpace = 0x10000;

struct Rom {
  const char* id;
  const char* description;
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr Rom kProgram = {"k28.program", "Program of the TMS1400", "mp7324", 0x1000,
                          "d649b6477ea8634b3a3ba34dde7e5e913855801f"};
constexpr Rom kOutputs = {"k28.outputs", "Output array of the TMS1400", "tms1400_k28_output.pla", 557,
                          "3fe5819c138a90e7fc12817415f2622ca81b40b2"};
constexpr Rom kDisplayProgram = {"k28.display", "Program of the SMC1112, for the display", "smc1112_d2n0", 0x800,
                                 "a0b0280920bf0ac02a1aaf02d534dddbae829433"};
constexpr Rom kSpeech = {"k28.speech", "Speech ROM", "cm62084", kSpeechSize,
                         "96fa484c392c451599bc083b8376cad9c998df7d"};
constexpr std::array<const Rom*, 4> kRoms = {&kProgram, &kOutputs, &kDisplayProgram, &kSpeech};

[[nodiscard]] std::vector<std::uint8_t> load(const Rom& rom, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(rom.id) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error("The K-2-8 needs its firmware: " + std::string(rom.description) + " (" + rom.label + ")");
  }
  return std::move(*bytes);
}

[[nodiscard]] devices::Tms1000Program load_program(const FirmwareProvider& firmware) {
  const auto rom = load(kProgram, firmware);
  const auto outputs = load(kOutputs, firmware);
  devices::Tms1000Files files;
  files.rom = rom;
  files.output_array = outputs;
  return {devices::Tms1000Model::Tms1400, files};
}

void check_module(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() > kSpeechSize) {
    throw std::runtime_error("This isn't a module for the K-2-8: they have up to 16K of speech.");
  }
}

class K28Machine;
struct DisplayLink {
  K28Machine* machine;
  [[nodiscard]] std::uint8_t read_k() const;
  void write_r(std::uint8_t /*lines*/) {} // nothing is wired to them
  void instruction_start(std::uint16_t /*address*/) {}
};

class K28Machine final : public handhelds::HandheldMachine {
  friend struct DisplayLink;

public:
  explicit K28Machine(const CoreCreateParams& params)
      : HandheldMachine(k28::machine(), params.message), program_(load_program(params.firmware)),
        main_(*this, program_), display_link_{this}, display_(display_link_, load(kDisplayProgram, params.firmware)),
        speech_rom_(load(kSpeech, params.firmware)), speech_({}), debug_(main_, program_, clock_),
        ram_domain_("RAM", main_.ram()), display_ram_domain_("Display RAM", display_.ram()),
        program_domain_("Program", std::span(listing_), false),
        module_slot_(
            {"module", "Module", {"vsm", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_module(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool /*restored*/) { plug_in(image); },
            // a zip with a module's chip under its own name, which has no ending
            [](std::span<const NamedFile> files) -> std::optional<std::vector<std::uint8_t>> {
              if (files.size() != 1 || files[0].data.size() != kSpeechSize) {
                return std::nullopt;
              }
              return std::vector<std::uint8_t>(files[0].data.begin(), files[0].data.end());
            }) {
    for (std::size_t at = 0; at < program_.traits().rom_size; ++at) {
      const std::uint32_t address = debug_.order().address(static_cast<std::uint32_t>(at));
      listing_.push_back(static_cast<std::uint8_t>(program_.opcode(static_cast<std::uint16_t>(address)) & 0xFF));
    }
    program_domain_.rebind(std::span(listing_));
    add_domain(ram_domain_);
    add_domain(display_ram_domain_);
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
      if (running_) {
        main_.step();
      }
      const int cycles = instruction_cycles();
      advance_clock(cycles);
      run_display(cycles);
      run_speech(cycles);
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    module_slot_.sync_state(archive); // before the speech, which it starts anew
    main_.sync_state(archive);
    display_.sync_state(archive);
    speech_.sync_state(archive);
    archive.section("k28", 1, [&] {
      archive.sync("r", r_);
      archive.sync("o", o_);
      archive.sync("running", running_);
      archive.sync("display_time", display_time_);
      archive.sync("place", place_);
      archive.sync("sample_time", sample_time_);
      archive.sync("heard", heard_);
    });
    place_ %= kPlaces;
  }

  // ---- the TMS1400's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.order().order(address), false); }
  [[nodiscard]] std::uint8_t read_k() {
    return static_cast<std::uint8_t>((answer() & 0x0F) | speech_.read_ctl() | control_lines());
  }
  void write_r(std::uint32_t lines) {
    constexpr std::uint32_t kStayOn = 1u << 6;
    const bool off = (r_ & ~lines & kStayOn) != 0;
    r_ = lines;
    speech_.write_ctl(control_lines());
    speech_.write_pdc((lines & 1) != 0);
    display_.set_interrupt_line(message() != 0);
    show();
    if (off) {
      power_off();
    }
  }
  void write_o(std::uint16_t lines) {
    o_ = lines;
    show();
  }
  void power_off() {
    running_ = false;
    show();
  }

private:
  using Main = devices::Tms1000<K28Machine>;
  using Display = devices::Smc1102<DisplayLink>;
  static constexpr std::uint8_t kPlaces = 8;

  void power_on() override {
    restart_handheld();
    running_ = true;
    r_ = 0;
    o_ = 0;
    display_time_ = 0;
    speech_.power_on();
    display_.power_on();
    display_.set_interrupt_line(false);
    main_.power_on();
  }
  void reset_line() override { power_on(); } // the only reset is to switch it off and on

  // R1 to R4 are CTL8 to CTL1.
  [[nodiscard]] std::uint8_t control_lines() const {
    return static_cast<std::uint8_t>((r_ >> 1 & 1) << 3 | (r_ >> 2 & 1) << 2 | (r_ >> 3 & 1) << 1 | (r_ >> 4 & 1));
  }
  // Four bits for the display's processor.
  [[nodiscard]] std::uint8_t message() const { return static_cast<std::uint8_t>(r_ >> 7 & 0x0F); }

  // The bars of a place, by the order that the picture has them in. Each of the four commons has four.
  [[nodiscard]] std::uint32_t bars(std::uint8_t place) const {
    constexpr std::array<std::uint8_t, 14> kBars = {14, 15, 7, 2, 4, 12, 8, 11, 9, 5, 1, 13, 10, 6};
    std::uint32_t wires = 0;
    for (std::size_t common = 0; common < 4; ++common) {
      wires = wires << 4 | (display_.segments(common) >> (place * 4) & 0x0F);
    }
    std::uint32_t shown = 0;
    for (std::size_t bar = 0; bar < kBars.size(); ++bar) {
      shown |= (wires >> kBars[bar] & 1) << bar;
    }
    return shown;
  }
  // One place at a time goes to the picture, which is as good as all: they come round many times in a frame.
  void show() { put({1u << place_, running_ ? bars(place_) : 0u, (o_ & 0xFFu) | (r_ >> 5 & 1) << 8, 0}); }

  void run_display(int cycles) {
    constexpr int kInstruction = Display::kClocks * k28::kMainClockHz;
    display_time_ += cycles * kDisplayClockHz;
    while (display_time_ >= kInstruction) {
      display_time_ -= kInstruction;
      if (running_) {
        display_.step();
      }
      place_ = (place_ + 1) % kPlaces;
      show();
    }
  }

  void run_speech(int cycles) {
    sample_time_ += cycles;
    if (sample_time_ < kSampleCycles) {
      return;
    }
    sample_time_ -= kSampleCycles;
    constexpr int kFull = 160; // of the volume: the filter's output is loud for a voice
    const int level = running_ ? speech_.sample() * volume_ / kFull : 0;
    if (level != heard_) {
      synth_.add_delta(sound_time(), level - heard_, level - heard_);
      heard_ = level;
    }
  }

  void plug_in(std::span<const std::uint8_t> module) {
    std::vector<std::uint8_t> image(kSpeechSpace, 0xFF);
    std::ranges::copy(speech_rom_, image.begin());
    std::ranges::copy(module, image.begin() + kModuleAt);
    speech_ = devices::Tms5110(std::move(image));
  }

  devices::Tms1000Program program_;
  std::uint32_t r_ = 0;
  std::uint16_t o_ = 0;
  Main main_;
  DisplayLink display_link_;
  Display display_;
  std::vector<std::uint8_t> speech_rom_;
  devices::Tms5110 speech_;
  Tms1000Debug<Main> debug_;
  bool running_ = true;
  int display_time_ = 0; // the main clock's cycles times the display's frequency
  std::uint8_t place_ = 0;
  int sample_time_ = 0;
  int heard_ = 0;
  int volume_ = 0;                    // a setting (not state)
  std::vector<std::uint8_t> listing_; // the program in the debugger's order
  ByteSpanDomain ram_domain_;
  ByteSpanDomain display_ram_domain_;
  ByteSpanDomain program_domain_;
  SlotBay bay_;
  ImageSlot module_slot_;
};

std::uint8_t DisplayLink::read_k() const { return machine->message(); }

class K28Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"k28",
                                "",
                                "K-2-8 Talking Learning Computer",
                                "Tiger K-2-8 Talking Learning Computer",
                                "Vitrine contributors",
                                "A talking computer for children, with games of spelling and arithmetic and modules "
                                "with more words. Coleco sold it as the Talking Teacher.",
                                "Tiger Electronics",
                                1985};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "TMS1400 and SMC1112", "8 letters of 14 bars, liquid crystal display",
                                             "TMS5110A, speech", "64 bytes, and 64 bytes for the display", "module"}};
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
    static const std::array<const handhelds::Game*, 1> kMachines = {&k28::machine()};
    return handhelds::handheld_bindings(kMachines);
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<K28Machine>(params);
  }
};

} // namespace

const emu::CoreFactory& k28_factory() {
  static const K28Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
