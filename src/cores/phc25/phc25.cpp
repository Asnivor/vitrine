// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sanyo PHC-25 of 1982: a Z80 with BASIC in 24K of ROM, 16K of RAM, a picture chip with 6K of its own, a cassette
// recorder, a printer, and an add-on (the PSG-01) with a sound chip and two joysticks.
//
//   &0000  ROM, 24K            &C000  RAM, 16K
//   &6000  the picture's RAM, 6K
//
//   port &00  the printer's data                port &80-&88  the keyboard's lines
//   port &40  tape, sync, printer and picture   port &C0, &C1  the PSG's data and address
//
// Written from the machine's ROM and MAME's driver (src/mame/sanyo/phc25.cpp, BSD-3-Clause, Curt Coder, Robbbert),
// which documents the maps and the port's bits. See docs/phc25.md.

#include "cores/phc25/phc25.h"

#include "cores/phc25/keyboard.h"
#include "cores/phc25/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/phc_tape/phc_tape.h"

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

// The CPU has a crystal of its own, 4 MHz, beside the picture's 14.318 MHz (315/22). One clock counts both exactly: 315
// of its ticks are a cycle of the CPU, 88 one of the picture's.
constexpr int kCpuHz = 4'000'000;
constexpr int kCycle = 315;
constexpr int kPictureTick = 88;
constexpr int kClockHz = kCpuHz * kCycle;
// BASIC's PLAY sets the period of the A of 440 Hz to 284, which needs 2 MHz.
constexpr int kPsgHz = 2'000'000;

constexpr std::size_t kRomPart = 0x2000;
constexpr std::size_t kRomSize = 0x6000;
constexpr std::size_t kFontSize = 0x1000;
constexpr std::uint16_t kPictureRam = 0x6000;
constexpr std::size_t kPictureRamSize = 0x1800;
constexpr std::uint16_t kRam = 0xC000;
constexpr std::size_t kRamSize = 0x4000;

// Port &40, written.
constexpr std::uint8_t kTapeOut = 0x01;
constexpr std::uint8_t kTapeStopped = 0x02;
constexpr std::uint8_t kLockLamp = 0x04;
constexpr std::uint8_t kPrinterStrobe = 0x08;
constexpr std::uint8_t kMode1 = 0x10;
constexpr std::uint8_t kMode0 = 0x20;
constexpr std::uint8_t kOtherColours = 0x40;
constexpr std::uint8_t kGraphics = 0x80;
// And read.
constexpr std::uint8_t kPictureShown = 0x10;
constexpr std::uint8_t kTapeIn = 0x20;
constexpr std::uint8_t kLineSync = 0x80;
constexpr std::uint8_t kOpenInputs = 0x0F;

constexpr const char* kEuropean = "phc25";
constexpr const char* kJapanese = "phc25j";

// The ROM's waits for the tape: until the signal rises, and then for one whole wave, counted in C. The same loop is
// known from its own look at the port too.
constexpr std::array<std::uint8_t, 6> kWaitRise = {0xDB, 0x40, 0xCB, 0x6F, 0x28, 0xFA};
constexpr std::array<std::uint8_t, 14> kTimeWave = {0x2F, 0x5F, 0xDB, 0x40, 0x47, 0xA3, 0xCB,
                                                    0x6F, 0x20, 0x04, 0x0C, 0x78, 0x18, 0xF2};
constexpr std::span<const std::uint8_t> kTimeWaveLook = std::span(kTimeWave).subspan(2);
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

class Phc25;

struct Link {
  Phc25* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

constexpr std::array<Z80TapeSkip::PollLoop, 3> kPollLoops = {{{kWaitRise, 11 + 8 + 12, 4},
                                                              {kTimeWave, 4 + 4 + 11 + 4 + 4 + 8 + 7 + 4 + 4 + 12, 11,
                                                               Cpu::C},
                                                              {kTimeWaveLook, 62, 11, Cpu::C}}};

struct ModelInfo {
  std::string_view id;
  bool japanese;
  std::array<const char*, 4> firmware; // three parts of BASIC and the characters
};
constexpr std::array<ModelInfo, 2> kModels = {
    {{kEuropean, false, {"phc25.rom0", "phc25.rom1", "phc25.rom2", "phc25.font"}},
     {kJapanese, true, {"phc25.j_rom0", "phc25.j_rom1", "phc25.j_rom2", "phc25.j_font"}}}};

const ModelInfo& find_model(const std::string& id) {
  const auto model = std::ranges::find(kModels, id, &ModelInfo::id);
  if (model == kModels.end()) {
    throw std::runtime_error("PHC-25: no such model: " + id);
  }
  return *model;
}

class Phc25 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Phc25(const CoreCreateParams& params)
      : Phc25(params, find_model(params.sync_settings.get_string("model"))) {}

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.sample(input);
    cassette_.sample(input);
    printer_.begin_frame();
    while (frame_cycle_ < frame_cycles_) {
      cpu_.ExecuteOne();
      advance_clock(kCycle);
      if (clock_ >= picture_due_) {
        run_picture();
      }
    }
    psg_.end_frame(synth_, frame_cycles_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // the width of this much of a line on a television of 4:3, beside two of its lines for each of the picture's
    const int width = model_.japanese ? 617 : 743;
    return {video_.pixels(), phc25::Video::kWidth, video_.height(), phc25::Video::kWidth, width,
            2 * video_.height(), 1};
  }

  void put_settings(const SettingsValues& settings) override {
    psg_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("phc25", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("picture_ram", std::span(picture_ram_));
      archive.sync("port", port_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      psg_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
      if (archive.is_reading()) {
        picture_due_ = video_.next_event() * kPictureTick;
      }
    });
  }

private:
  Phc25(const CoreCreateParams& params, const ModelInfo& model)
      : MachineBase("Sanyo PHC-25", kClockHz,
                    (model.japanese ? phc25::Video::kLines60 : phc25::Video::kLines50) * phc25::Video::kLineTicks *
                        kPictureTick),
        model_(model), has_psg_(params.sync_settings.get_bool("psg")),
        accelerate_(params.sync_settings.get_bool("accelerate")), cpu_(Link{this}),
        video_(std::span(picture_ram_), std::span(font_), !model.japanese),
        controls_(controller_, model.japanese, has_psg_),
        cassette_(
            {"phc"},
            [](std::span<const std::uint8_t> image, std::string_view) { return devices::read_phc_tape(image); }, clock_,
            kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_firmware(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    psg_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    psg_.init_variable(kPsgHz, kClockHz);
    psg_.set_pan(devices::Ay3891x::Pan::Mono);
    psg_.port_a_input = [this] { return read_joystick(0); };
    psg_.port_b_input = [this] { return read_joystick(1); };

    add_domain(ram_domain_);
    add_domain(picture_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  void load_firmware(const CoreCreateParams& params) {
    const auto load = [&](const char* id, std::span<std::uint8_t> to) {
      const auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != to.size()) {
        throw std::runtime_error(std::string("The PHC-25 needs its ROMs (") + id + "): see the firmware manager.");
      }
      std::copy(data->begin(), data->end(), to.begin());
    };
    for (std::size_t part = 0; part < 3; ++part) {
      load(model_.firmware[part], std::span(rom_).subspan(part * kRomPart, kRomPart));
    }
    load(model_.firmware[3], font_);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    picture_ram_.fill(0);
    video_.power_on(clock_ / kPictureTick);
    picture_due_ = video_.next_event() * kPictureTick;
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    psg_.update(synth_, static_cast<int>(sound_time()));
    psg_.reset();
    write_port_40(0);
  }

  void run_picture() {
    video_.run_to(clock_ / kPictureTick);
    picture_due_ = video_.next_event() * kPictureTick;
    if (video_.take_field_end()) {
      cpu_.FlagI = true; // held until the CPU takes it
    }
  }

  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, kCycle}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
  }

  // ---- memory ----
  static bool in_picture(std::uint16_t address) {
    return address >= kPictureRam && address < kPictureRam + kPictureRamSize;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSize) {
      return rom_[address];
    }
    if (address >= kRam) {
      return ram_[static_cast<std::size_t>(address - kRam)];
    }
    return in_picture(address) ? picture_ram_[static_cast<std::size_t>(address - kPictureRam)] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRam) {
      ram_[static_cast<std::size_t>(address - kRam)] = value;
    } else if (in_picture(address)) {
      picture_ram_[static_cast<std::size_t>(address - kPictureRam)] = value;
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (in_picture(address)) {
      video_.draw_to(clock_ / kPictureTick);
    }
    poke(address, value);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (port == 0x40) {
      return read_port_40();
    }
    if (port >= 0x80 && port < 0x80 + phc25::Controls::kLines) {
      polled_ = true;
      return controls_.keys(port - 0x80);
    }
    if (port == 0xC1 && has_psg_) {
      psg_.update(synth_, static_cast<int>(sound_time()));
      return static_cast<std::uint8_t>(psg_.read());
    }
    return 0xFF;
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port) {
    case 0x00:
      printer_.data(value);
      break;
    case 0x40:
      write_port_40(value);
      break;
    case 0xC0:
      if (has_psg_) {
        psg_.update(synth_, static_cast<int>(sound_time()));
        psg_.write(value);
      }
      break;
    case 0xC1:
      if (has_psg_) {
        psg_.select_register(value & 0x0F);
      }
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_port_40() {
    const bool ear = cassette_.ear();
    tape_skip_.seen(ear);
    // The printer is always ready: its busy line stays low.
    return static_cast<std::uint8_t>(kOpenInputs | (video_.field_sync() ? kPictureShown : 0) | (ear ? kTapeIn : 0) |
                                     (video_.line_sync() ? 0 : kLineSync));
  }
  void write_port_40(std::uint8_t value) {
    port_ = value;
    const bool out = (value & kTapeOut) != 0;
    cassette_.output(out);
    tape_sound_.set_level(synth_, sound_time(), out);
    cassette_.motor((value & kTapeStopped) == 0);
    printer_.strobe((value & kPrinterStrobe) != 0);
    video_.set_mode((value & kGraphics) != 0, ((value & kMode1) != 0 ? 2 : 0) | ((value & kMode0) != 0 ? 1 : 0),
                    (value & kOtherColours) != 0, clock_ / kPictureTick);
  }

  [[nodiscard]] std::uint8_t read_joystick(std::size_t number) {
    polled_ = true;
    return controls_.joystick(number);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controls_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"phc25"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return (port_ & kLockLamp) != 0 ? std::vector<std::string>{"Key Lock"} : std::vector<std::string>{};
  }

  const ModelInfo& model_;
  const bool has_psg_;
  const bool accelerate_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPictureRamSize> picture_ram_{};

  Cpu cpu_;
  phc25::Video video_;
  phc25::Controls controls_;
  Cassette cassette_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Ay3891x psg_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::int64_t picture_due_ = 0; // when the picture's next event is
  std::uint8_t port_ = 0;

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"VRAM", std::span<std::uint8_t>(picture_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kRomSize) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kRomSize) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }
void Link::IRQACKCallback() { machine_->cpu_.FlagI = false; }

class Phc25Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"phc25",
                                "",
                                "PHC-25",
                                "Sanyo PHC-25",
                                "Vitrine contributors",
                                "Sanyo's home computer of 1982, sold in Japan and France: a Z80 with BASIC, an MC6847 "
                                "picture with 6K of its own, and an add-on with sound and joysticks.",
                                "Sanyo",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Mitsubishi M5C6847P-1 (Motorola MC6847), 6K",
         "General Instrument AY-3-8910 (PSG-01 synthesiser)", "16K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The two differ in BASIC, in the characters (the Japanese one has kana) and in the picture: 50 Hz "
                      "in Europe, 60 Hz in Japan.",
                      kEuropean, {{kEuropean, "PHC-25 (Europe)"}, {kJapanese, "PHC-25 (Japan)"}});
      schema.add_bool("psg", "PSG-01 synthesiser", "The add-on with the sound chip and two joystick sockets.", true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The PSG-01's sound chip.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      struct File {
        const char* id;
        const char* label;
        std::uint64_t size;
        const char* sha1;
      };
      constexpr std::array<File, 8> kFiles = {{
          {"phc25.rom0", "PHC-25 BASIC, Europe, part 1", kRomPart, "582376bee455e124de24ba4ac02326c8a592fa5a"},
          {"phc25.rom1", "PHC-25 BASIC, Europe, part 2", kRomPart, "dc3db78c0cdc89f1605200d39535be65a4091705"},
          {"phc25.rom2", "PHC-25 BASIC, Europe, part 3", kRomPart, "1587827fe9438780b50164727ce3fdea1b98078a"},
          {"phc25.font", "PHC-25 characters, Europe", kFontSize, "6fc388c17fb43debfbc1464f767d0ce1375ce27b"},
          {"phc25.j_rom0", "PHC-25 BASIC, Japan, part 1", kRomPart, "9fe960a8245f28efc04defeeeaceb1e5ec6793b8"},
          {"phc25.j_rom1", "PHC-25 BASIC, Japan, part 2", kRomPart, "5d44b883b6264cb5d2e21b2269308630c62e0e56"},
          {"phc25.j_rom2", "PHC-25 BASIC, Japan, part 3", kRomPart, "6121e85947921e434d0157c378de3d81537f6b9f"},
          {"phc25.j_font", "PHC-25 characters, Japan", kFontSize, "88b5095a5d3f09f9f508c8779c02823a887b7ba6"},
      }};
      std::vector<FirmwareRequirement> list;
      for (const File& file : kFiles) {
        list.push_back({file.id, file.label, list.size() < 4, {{file.sha1, file.size, file.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return phc25::Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Phc25>(params);
  }
};

} // namespace

const emu::CoreFactory& phc25_factory() {
  static const Phc25Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
