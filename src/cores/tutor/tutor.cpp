// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// copyright-holders:Raphael Nabet
// Derived from: MAME @ db241df3f0 src/mame/tomy/tutor.cpp (the memory map, the cartridge's banks and the ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Tomy's Pyuuta (1982), Pyuuta Jr (1983) and Tutor (1983): a TMS9995 with no RAM but its own 256 bytes, a TMS9918A with
// 16K for everything else, and an SN76489A. All of it runs from the one 10.738635 MHz crystal.
//
//   &0000  the system's ROM, 32K (the Jr's: 16K)
//   &8000  BASIC, 16K, or the cartridge; one of 32K has its first half at &4000
//   &E000  the video chip's data, &E002 its registers
//   &E100  &E108: BASIC, &E10C: the cartridge
//   &E200  the sound chip
//   &E800  a Centronics port: &E810 data, &E820 busy, &E840 strobe (the Jr: its buttons, a row each at &E800, &EA00...)
//   &EE00  the tape: a pair of addresses each for its output, its interrupt, its motor and its sound
//   &F000  the processor's own memory
//
// The keys and the tape's input are bits of the CRU, from &EC00 and at &ED00. The tape's last two pairs were told from
// what the ROM does with them. See docs/tutor.md.

#include "cores/tutor/tutor.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/tutor/keyboard.h"
#include "cores/tutor/tms9995_debug.h"
#include "devices/cpu/tms9900/tms9995.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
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
using devices::Tms9918;

constexpr int kClockHz = 10'738'635 / 4; // the processor's cycles
constexpr int kDotsPerCycle = 2;
constexpr int kFrameCycles = 262 * Tms9918::kLineDots / kDotsPerCycle;
constexpr int kSoundTick = 12; // cycles: the sound chip has a third of the crystal, and divides it by sixteen

constexpr std::size_t kBlock = 0x4000;
constexpr std::uint8_t kOpenBus = 0xFF;

struct ModelInfo {
  const char* id;
  const char* label;
  const char* firmware;
  KnownDump dump;
  const char* basic; // the ROM at &8000, or null
  bool junior;
};
const KnownDump& basic_dump() {
  static const KnownDump kDump{"46a14a45f6f9e2c30663a2b87ce60c42768a78d0", kBlock, "Tutor BASIC (tutor2.bin)"};
  return kDump;
}
const std::vector<ModelInfo>& models() {
  static const std::vector<ModelInfo> kModels = {
      {"Tutor", "Tomy Tutor", "tutor.rom",
       {"ce60607c3038895e31915d41bb5cf71cb8522d7a", 2 * kBlock, "Tutor system (tutor1.bin)"}, "tutor.basic", false},
      {"Pyuuta", "Tomy Pyuuta", "tutor.pyuuta",
       {"fa41c45cb6d3daf7435f2a82f77dfa286003255e", 2 * kBlock, "Pyuuta system (tomy29.7)"}, nullptr, false},
      {"PyuutaJr", "Tomy Pyuuta Jr", "tutor.pyuutajr",
       {"eebdc5c37d3b532edd5e5ca65eb785269ebd1ac0", kBlock, "Pyuuta Jr system (ipl.rom)"}, nullptr, true},
  };
  return kModels;
}
const ModelInfo& find_model(const std::string& id) {
  const auto it = std::find_if(models().begin(), models().end(), [&](const auto& model) { return model.id == id; });
  if (it == models().end()) {
    throw std::runtime_error("Tomy Tutor: no such model: " + id);
  }
  return *it;
}

class Tutor;

struct Link {
  Tutor* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool cru_read(int bit);
  void cru_write(int /*bit*/, bool /*level*/) {}
  void external(int /*opcode*/) {}
};
using Cpu = devices::Tms9995<Link>;

class Tutor final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Tutor(const CoreCreateParams& params)
      : MachineBase("Tomy Tutor", kClockHz, kFrameCycles), model_(find_model(params.sync_settings.get_string("model"))),
        link_{this}, cpu_(link_), video_(Tms9918::Model::Tms9918A), keyboard_(controller_, model_.junior),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > 2 * kBlock) {
                throw std::runtime_error("A Tutor cartridge holds up to 32K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              put_in(image);
              if (!restored && running_) {
                power_on(); // it goes in with the power off
              }
            }),
        cassette_({}, [](auto, auto) -> std::vector<devices::TapeBlock> {
          throw devices::TapeFormatError("The Tutor's tapes are WAV or CSW recordings");
        }, clock_, kClockHz),
        debug_(
            cpu_, clock_, [this](std::uint16_t address) { return peek(address); },
            [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    rom_ = firmware(params, model_.firmware, model_.dump.size);
    if (model_.basic != nullptr) {
      basic_ = firmware(params, model_.basic, kBlock);
    }
    printed_.reserve(kPrintedRoom);
    sound_.set_variant(0x0009, 16, false); // an SN76489A
    // The ROM copies its letters with the picture on, a byte every 17 cycles, sooner than a TMS9918A can always take
    // them. How the board held the processor isn't known, so the chip answers at once here.
    video_.set_ideal_timing(true);

    bay_.attach(cartridge_slot_);
    cassette_.add_buttons(controller_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    add_power_buttons();
    offer_services();
    put_settings(params.settings);
    power_on();
    running_ = true;
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    while (frame_cycle_ < kFrameCycles) {
      debug_.instruction();
      advance_clock(cpu_.step());
      run_sound(frame_cycle_);
      if (tape_interrupts_) {
        cpu_.set_interrupt4(tape_level());
      }
    }
    video_.run_to((clock_ - frame_cycle_ + kFrameCycles) * kDotsPerCycle);
    sound_done_ -= kFrameCycles;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Tms9918::kVisibleWidth;
    const int height = video_.visible_lines();
    return {video_.pixels(), kWidth, height, kWidth, kWidth * 16 / 7, height * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    video_.set_palette(settings.get_string("palette") == "Datasheet" ? Tms9918::Palette::Datasheet
                                                                      : Tms9918::Palette::Memu);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("tutor", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cassette_.sync_state(archive);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      archive.sync("cartridge_on", cartridge_on_);
      archive.sync("tape_interrupts", tape_interrupts_);
      archive.sync("tape_heard", tape_heard_);
      archive.sync("strobe", strobe_);
      archive.sync("printer_data", printer_data_);
      archive.sync("sound_done", sound_done_);
    });
  }

private:
  static constexpr std::size_t kPrintedRoom = 1024;

  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const char* id, std::uint64_t size) {
    auto image = params.firmware ? params.firmware(id) : std::nullopt;
    if (!image || image->size() != size) {
      throw std::runtime_error(std::string("This machine needs its firmware (") + id + "): see the firmware manager.");
    }
    return std::move(*image);
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    if (!model_.junior) {
      offer<Printer>(*this);
    }
    offer_debugger(debug_);
    ram_domain_.rebind(cpu_.memory());
    vram_domain_.rebind(std::span<std::uint8_t>(video_.vram()));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(vram_domain_); // the machine's memory, as good as all of it
    add_domain(bus_);
    add_domain(ram_domain_);
    add_domain(rom_domain_);
  }

  void power_on() override {
    std::fill(cpu_.memory().begin(), cpu_.memory().end(), std::uint8_t{0});
    video_.power_on();
    sound_.reset(false);
    reset_line();
  }
  void reset_line() override {
    video_.reset();
    cartridge_on_ = !cartridge_.empty();
    tape_interrupts_ = false;
    tape_heard_ = false;
    strobe_ = false;
    cassette_.motor(false);
    cpu_.reset();
  }

  // A cartridge smaller than its half of the space repeats in it.
  void put_in(std::span<const std::uint8_t> image) {
    cartridge_.clear();
    if (image.empty()) {
      return;
    }
    cartridge_.resize(image.size() > kBlock ? 2 * kBlock : kBlock);
    for (std::size_t at = 0; at < cartridge_.size(); ++at) {
      cartridge_[at] = image[at % image.size()];
    }
  }

  // ---- the time within an instruction ----
  [[nodiscard]] std::int64_t now() const { return clock_ + cpu_.elapsed(); }
  [[nodiscard]] std::int64_t dot() const { return now() * kDotsPerCycle; }

  void run_sound(int frame_cycle) {
    for (; sound_done_ + kSoundTick <= frame_cycle; sound_done_ += kSoundTick) {
      const int at = std::clamp(sound_done_ + kSoundTick, 0, kFrameCycles - 1);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
    }
  }

  bool tape_level() {
    const bool level = cassette_.ear();
    tape_sound_.set_level(synth_, sound_time(), tape_heard_ && level);
    return level;
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (devices::Tms9995State::on_chip(address)) {
      return cpu_.peek_on_chip(address);
    }
    if (address < kBlock) {
      return rom_[address];
    }
    if (address < 2 * kBlock) {
      if (cartridge_on_ && cartridge_.size() > kBlock) {
        return cartridge_[address - kBlock];
      }
      return address < rom_.size() ? rom_[address] : kOpenBus;
    }
    if (address < 3 * kBlock) {
      const std::size_t at = address - 2 * kBlock;
      if (cartridge_on_) {
        return cartridge_[cartridge_.size() - kBlock + at];
      }
      return at < basic_.size() ? basic_[at] : kOpenBus;
    }
    return kOpenBus;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (devices::Tms9995State::on_chip(address)) {
      cpu_.poke_on_chip(address, value);
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (address < 3 * kBlock) {
      return peek(address);
    }
    if (model_.junior && address >= 0xE800 && address < 0xF000) {
      polled_ = true;
      return keyboard_.row((address - 0xE800) >> 9);
    }
    switch (address) {
    case 0xE000: return video_.read_data(dot());
    case 0xE002: return video_.read_status(dot());
    case 0xE110: return 0;    // &42 from a cartridge that replaces the system
    case 0xE820: return 0xFF; // the printer is ready
    default: return (address & 0xFF00) == 0xE600 ? 0 : kOpenBus; // &E600: a device nobody has identified
    }
  }

  void write(std::uint16_t address, std::uint8_t value) {
    switch (address & 0xFF00) {
    case 0xE000:
      if (address == 0xE000) {
        video_.write_data(value, dot());
      } else if (address == 0xE002) {
        video_.write_control(value, dot());
      }
      break;
    case 0xE100:
      if (address == 0xE108) {
        cartridge_on_ = false;
      } else if (address == 0xE10C) {
        cartridge_on_ = !cartridge_.empty();
      }
      break;
    case 0xE200:
      if (address == 0xE200) {
        run_sound(frame_cycle_ + cpu_.elapsed());
        sound_.write_byte(value);
      }
      break;
    case 0xE800:
      if (!model_.junior) {
        write_printer(address, value);
      }
      break;
    case 0xEE00:
      if (!model_.junior && (address & 0x1F) == 0) {
        write_tape(address);
      }
      break;
    default: break;
    }
  }

  void write_printer(std::uint16_t address, std::uint8_t value) {
    if (address == 0xE810) {
      printer_data_ = value;
    } else if (address == 0xE840) {
      const bool strobe = (value & 0x80) != 0;
      if (!strobe && strobe_ && printed_.size() < kPrintedRoom) {
        printed_.push_back(printer_data_);
      }
      strobe_ = strobe;
    }
  }

  // Only the address counts: bit 5 chooses between the two of a pair.
  void write_tape(std::uint16_t address) {
    const bool second = (address & 0x20) != 0;
    switch ((address >> 6) & 3) {
    case 0: cassette_.output(second); break;
    case 1:
      tape_interrupts_ = !second;
      cpu_.set_interrupt4(tape_interrupts_ && cassette_.ear());
      break;
    case 2: cassette_.motor(!second); break;
    default:
      tape_heard_ = !second;
      tape_sound_.set_level(synth_, sound_time(), false);
      break;
    }
  }

  bool cru_read(int bit) {
    constexpr int kKeys = 0xEC00 / 2;
    constexpr int kKeyBits = 64;
    constexpr int kTape = 0xED00 / 2;
    if (bit == kTape) {
      return tape_level();
    }
    if (model_.junior || bit < kKeys || bit >= kKeys + kKeyBits) {
      return false;
    }
    polled_ = true;
    const int key = bit - kKeys;
    return ((keyboard_.row(static_cast<std::size_t>(key >> 3)) >> (key & 7)) & 1) != 0;
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"tutor"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  const ModelInfo& model_;
  Link link_;
  Cpu cpu_;
  Tms9918 video_;
  devices::Sn76489 sound_;
  devices::OneBitBeeper tape_sound_{"tape"};
  tutor::Keyboard keyboard_;
  ImageSlot cartridge_slot_;
  Cassette cassette_;
  SlotBay bay_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> basic_;
  std::vector<std::uint8_t> cartridge_; // empty, or one or two whole blocks
  std::vector<std::uint8_t> printed_;   // this frame

  bool running_ = false;
  bool cartridge_on_ = false;
  bool tape_interrupts_ = false;
  bool tape_heard_ = false;
  bool strobe_ = false;
  std::uint8_t printer_data_ = 0;
  int sound_done_ = 0; // cycles of this frame the sound chip has run

  tutor::Tms9995Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"CPU RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain vram_domain_{"VRAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
bool Link::cru_read(int bit) { return machine_->cru_read(bit); }

class TutorFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"tutor", "Tomy Tutor", "The American one, with BASIC.", {{"model", std::string("Tutor")}}},
        {"pyuuta", "Tomy Pyuuta", "The first, for Japan: G-BASIC in katakana.", {{"model", std::string("Pyuuta")}}},
        {"pyuutajr", "Tomy Pyuuta Jr", "The console, with twelve buttons.", {{"model", std::string("PyuutaJr")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "tutor",
        "",
        "Tomy Tutor",
        "Tomy Tutor",
        "Vitrine contributors",
        "The Tomy Tutor, a home computer with a 16-bit processor, a drawing and animation program and BASIC in ROM, "
        "and games on cartridge. Also the Japanese Pyuuta and Pyuuta Jr.",
        "Tomy",
        1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "TMS9995, 2.68 MHz", "TMS9918A", "SN76489A", "256 bytes, 16K video", "Cartridges, cassettes"},
        {"PyuutaJr", "", "", "", "", "Cartridges"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "Tutor",
                      {{"Tutor", "Tomy Tutor (1983)"},
                       {"Pyuuta", "Tomy Pyuuta (1982)"},
                       {"PyuutaJr", "Tomy Pyuuta Jr (1983)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("palette", "Colours", "How the video chip's colours are shown.", "Datasheet",
                      {{"Datasheet", "Texas Instruments' data sheet"}, {"Memu", "MEMU's"}});
      schema.add_int("volume", "Sound volume", "The sound chip.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The tape, when the machine lets it be heard.", 15, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& model : models()) {
        list.push_back({model.firmware, std::string(model.label) + ": the system ROM", false, {model.dump}});
      }
      list.push_back({"tutor.basic", "Tomy Tutor: the BASIC ROM", false, {basic_dump()}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return tutor::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Tutor>(params);
  }
};

} // namespace

const emu::CoreFactory& tutor_factory() {
  static const TutorFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
