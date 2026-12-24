// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Bally Professional Arcade of 1978, which Astrovision sold as the Astrocade from 1981: a Z80 with 8K of ROM (a
// menu, two games, a calculator and a drawing program), 4K of RAM that the picture shows, and Dave Nutting
// Associates' three custom chips.
//
//   0000h  ROM, 8K. A write to an address below 4000h goes to the RAM 4000h above it by way of the magic functions.
//   2000h  cartridge, 8K
//   4000h  RAM, 4K: 102 rows of 40 bytes, then 16 the picture leaves over
//   5000h  the expansion connector
//
// Written from the Nutting Manual and the Bally service manual, with MAME's driver (src/mame/bally/astrocde.cpp,
// BSD-3-Clause) for what they leave out. See docs/astrocade.md.

#include "cores/astrocade/astrocade.h"

#include "cores/astrocade/audio_interface.h"
#include "cores/astrocade/cartridge.h"
#include "cores/astrocade/controls.h"
#include "cores/astrocade/expansion.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/astrocade_io/astrocade_sound.h"
#include "devices/storage/tape/formats/bally_prg/bally_prg.h"
#include "devices/video/astrocade/astrocade_video.h"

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
using devices::AstrocadeVideo;

// The clock is the picture's dot, half of the 14.318 MHz crystal's; four make one cycle of the CPU.
constexpr int kClockHz = 7'159'090;
constexpr int kCycle = 4;
constexpr int kFrameClocks = AstrocadeVideo::kFrameDots;
// The visible dots of a line at the width a television of 4:3 gives them.
constexpr int kVirtualWidth = 322;

constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kBasicSize = 0x1000; // either cartridge
constexpr std::uint16_t kCartridge = 0x2000;
constexpr std::uint16_t kRam = 0x4000;
constexpr std::uint16_t kExpansion = 0x5000;

// The I/O chip's ports.
constexpr std::uint8_t kSound = 0x10;       // 10h-17h, written
constexpr std::uint8_t kSoundBlock = 0x18;  // all of them with one OTIR: register B says which
constexpr std::uint8_t kExpand = 0x19;      // the Data chip's, but for its address
constexpr std::uint8_t kKeypad = 0x14;      // 14h-17h, read; the hand controls are at 10h-13h
constexpr std::uint8_t kKnobs = 0x1C;       // 1Ch-1Fh, read
constexpr std::uint8_t kExpansionPorts = 0x80;
constexpr std::size_t kInterfaceSocket = 2; // the Audio Interface's hand control socket, the third

// AstroBASIC's cartridge writes and reads the tape with reads of its upper half's addresses.
constexpr std::uint16_t kTapeHigh = 0x3800; // to 3BFFh: the output goes high
constexpr std::uint16_t kTapeLow = 0x3C00;  // to 3FFFh: it goes low, and D0 is the input, inverted

struct ModelInfo {
  std::string_view id;
  const char* firmware;
};
constexpr std::array<ModelInfo, 3> kModels = {{{"arcade", "astrocade.arcade"},
                                               {"home-library", "astrocade.home_library"},
                                               {"computer-system", "astrocade.computer_system"}}};

const ModelInfo& find_model(const std::string& id) {
  for (const ModelInfo& model : kModels) {
    if (model.id == id) {
      return model;
    }
  }
  throw std::runtime_error("Astrocade: no such model: " + id);
}

class Astrocade;

struct Link {
  Astrocade* machine_;
  std::uint8_t FetchMemory(std::uint16_t address) { return ReadMemory(address); }
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Astrocade final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Astrocade(const CoreCreateParams& params)
      : MachineBase("Bally Astrocade", kClockHz, kFrameClocks), cpu_(Link{this}), video_(std::span(ram_)),
        controls_(controller_), expansion_(params.sync_settings.get_string("ram")),
        cassette_({"prg"}, devices::read_bally_prg, clock_, kClockHz),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { astrocade::Cartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.insert(image);
              if (!restored) {
                reset_line();
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_rom(params);
    protect_button_ = controller_.add_button("Protect Expansion RAM", "Expansion");
    cassette_.add_buttons(controller_);
    add_power_buttons();

    bay_.attach(cartridge_slot_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    if (!expansion_.ram().empty()) {
      expansion_domain_.rebind(expansion_.ram());
      add_domain(expansion_domain_);
    }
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
    controls_.sample(input);
    cassette_.sample(input);
    const bool protect = input.pressed(protect_button_);
    if (protect && !protect_held_) {
      protected_ = !protected_;
      expansion_.protect(protected_);
    }
    protect_held_ = protect;

    video_.start_frame();
    line_ = 0;
    while (frame_cycle_ < kFrameClocks) {
      run_cycle();
    }
    video_.run_to(kFrameClocks);
    sound_.run_to(synth_, kFrameClocks);
    sound_.end_frame(kFrameClocks);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {video_.pixels(), AstrocadeVideo::kPixels, AstrocadeVideo::kVisibleLines, AstrocadeVideo::kPixels,
            kVirtualWidth,   AstrocadeVideo::kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("astrocade", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("line", line_);
      archive.sync("waits", waits_);
      archive.sync("vector", vector_);
      archive.sync("protected", protected_);
      archive.sync("protect_held", protect_held_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      sound_.sync_state(archive);
      controls_.sync_state(archive);
      expansion_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      cartridge_.sync_state(archive);
      cassette_.sync_state(archive);
      interface_.sync_state(archive);
    });
  }

private:
  void load_rom(const CoreCreateParams& params) {
    const char* id = find_model(params.sync_settings.get_string("model")).firmware;
    const auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data || data->size() != kRomSize) {
      throw std::runtime_error(std::string("The Astrocade needs its ROM (") + id + "): see the firmware manager.");
    }
    rom_ = *data;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    expansion_.power_on();
    interface_.reset();
    reset_line();
  }
  void reset_line() override {
    video_.run_to(frame_cycle_);
    sound_.run_to(synth_, frame_cycle_);
    video_.reset();
    sound_.reset(synth_);
    expansion_.reset();
    cartridge_.reset();
    cpu_.ResetLine();
    update_interrupt();
    waits_ = 0;
  }

  // ---- the CPU's clock ----
  void run_cycle() {
    if (waits_ > 0) {
      --waits_;
    } else {
      cpu_.ExecuteOne();
    }
    advance_clock(kCycle);
    if (frame_cycle_ >= line_ * AstrocadeVideo::kLineDots + kPictureEnd && line_ < AstrocadeVideo::kLines) {
      video_.line_end(line_);
      ++line_;
      update_interrupt();
    }
  }

  void update_interrupt() { cpu_.FlagI = video_.interrupt(); }

  void instruction_start() {
    video_.opcode_fetch();
    if (cassette_.playing() && !cartridge_.has_tape_socket() && !expansion_.has_ports() &&
        interface_.signal(cassette_.ear(), clock_)) {
      video_.light_pen(frame_cycle_);
    }
    update_interrupt();
  }

  // The RAM is behind the custom chips. They hold the CPU for one cycle, and for one more while the picture takes a
  // byte of its own (the Nutting Manual, "wait states"). The CPU makes up for them after the access here, which comes
  // to the same time.
  void wait_for_ram() { waits_ += AstrocadeVideo::fetches_at(frame_cycle_) ? 2 : 1; }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kCartridge) {
      return rom_[address];
    }
    if (address < kRam) {
      return cartridge_.peek(static_cast<std::size_t>(address - kCartridge));
    }
    if (address < kExpansion) {
      return ram_[static_cast<std::size_t>(address - kRam)];
    }
    return expansion_.read(address);
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kExpansion) {
      expansion_.poke(address, value);
    } else if (address >= kRam) {
      ram_[static_cast<std::size_t>(address - kRam)] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (address < kCartridge) {
      return rom_[address];
    }
    if (address < kRam) {
      return read_cartridge(address);
    }
    debug_.ram_access(address, false);
    if (address < kExpansion) {
      wait_for_ram();
    }
    return peek(address);
  }
  [[nodiscard]] std::uint8_t read_cartridge(std::uint16_t address) {
    if (cartridge_.has_tape_socket() && address >= kTapeHigh) {
      const bool high = address < kTapeLow;
      cassette_.output(high);
      return high || !tape_input() ? 0xFF : 0xFE;
    }
    return cartridge_.read(static_cast<std::size_t>(address - kCartridge));
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    debug_.ram_access(address < kRam ? static_cast<std::uint16_t>(address + kRam) : address, true);
    if (address >= kExpansion) {
      expansion_.write(address, value);
      return;
    }
    video_.run_to(frame_cycle_);
    wait_for_ram();
    if (address >= kRam) {
      ram_[static_cast<std::size_t>(address - kRam)] = value;
    } else {
      video_.magic_write(address, value);
    }
  }

  [[nodiscard]] bool tape_input() { return cassette_.playing() && cassette_.ear(); }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (port < kSound) {
      return video_.read_port(port);
    }
    if (port < kKeypad) {
      polled_ = true;
      return read_handle(static_cast<std::size_t>(port - kSound));
    }
    if (port < kSoundBlock) {
      polled_ = true;
      return controls_.keypad(static_cast<std::size_t>(port - kKeypad));
    }
    if (port >= kKnobs && port < kKnobs + astrocade::Controls::kPlayers) {
      polled_ = true;
      return controls_.knob(static_cast<std::size_t>(port - kKnobs));
    }
    if (port >= kExpansionPorts && expansion_.has_ports()) {
      return expansion_.read_port(port, tape_input());
    }
    return 0xFF;
  }
  [[nodiscard]] std::uint8_t read_handle(std::size_t player) const {
    if (player == kInterfaceSocket && cassette_.playing() && !cartridge_.has_tape_socket()) {
      return interface_.bit() ? 1 : 0; // the Audio Interface has the socket
    }
    return controls_.handle(player);
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    const auto port = static_cast<std::uint8_t>(address);
    debug_.port_write(port, value);
    if (port < kSound) {
      video_.run_to(frame_cycle_);
      video_.write_port(address, value);
      update_interrupt();
    } else if (port <= kSoundBlock) {
      sound_.run_to(synth_, frame_cycle_);
      sound_.write(port == kSoundBlock ? address >> 8 : port, value);
    } else if (port == kExpand) {
      video_.write_expand(value);
    } else if (port >= kExpansionPorts && expansion_.has_ports()) {
      expansion_.write_port(port, value);
      cassette_.output(expansion_.tape_output());
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controls_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"astrocade"}; }

  // Where in a line the picture ends, and the interrupt for the line comes.
  static constexpr int kPictureEnd = AstrocadeVideo::kLeftBorder + AstrocadeVideo::kPictureDots;

  std::array<std::uint8_t, AstrocadeVideo::kRamSize> ram_{};
  std::vector<std::uint8_t> rom_;
  Cpu cpu_;
  AstrocadeVideo video_;
  devices::AstrocadeSound sound_{kCycle};
  astrocade::Controls controls_;
  astrocade::Expansion expansion_;
  astrocade::Cartridge cartridge_;
  astrocade::AudioInterface interface_{kClockHz};
  Cassette cassette_;
  ImageSlot cartridge_slot_;
  SlotBay bay_;

  int line_ = 0;  // the next one to end
  std::uint8_t vector_ = 0; // of the interrupt last taken
  int waits_ = 0; // cycles the CPU has yet to stand still
  std::size_t protect_button_ = 0;
  bool protect_held_ = false;
  bool protected_ = false;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain expansion_domain_{"Expansion RAM", std::span<std::uint8_t>{}};
};

std::uint8_t Link::ReadMemory(std::uint16_t address) { return machine_->read_memory(address); }
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->write_memory(address, value); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::OnExecFetch(std::uint16_t /*address*/) { machine_->instruction_start(); }
void Link::IRQACKCallback() {
  machine_->vector_ = machine_->video_.vector(); // the CPU reads it a little later, when the request has gone
  machine_->video_.acknowledge();
  machine_->update_interrupt();
}

class AstrocadeFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"astrocade",
                                "",
                                "Bally Astrocade",
                                "Bally Professional Arcade / Astrocade",
                                "Vitrine contributors",
                                "The Bally Professional Arcade, later the Astrocade: a games console with a keypad, "
                                "built in games and BASIC on a cartridge.",
                                "Bally",
                                1978};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 1.79 MHz", "Nutting custom Data and Address chips, 160x102 bitmap",
         "Nutting custom I/O chip, 3 tones and noise", "4K", "cartridge, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The same machine under its successive names, each with its own version of the ROM.", "arcade",
                      {{"arcade", "Bally Professional Arcade (Astrocade)"},
                       {"home-library", "Bally Home Library Computer"},
                       {"computer-system", "Bally Computer System"}});
      schema.add_enum("ram", "Memory expansion",
                      "A box of memory on the rear connector. Extended BASICs need one; the Blue RAM also has a "
                      "cassette socket.",
                      "none",
                      {{"none", "None"},
                       {"blue-4k", "Blue RAM, 4K"},
                       {"blue-16k", "Blue RAM, 16K"},
                       {"blue-32k", "Blue RAM, 32K"},
                       {"viper", "Viper System 1, 16K"},
                       {"white", "Lil' White RAM, 32K"},
                       {"rl64", "R&L 64K, 44K of it"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The television's.", 60, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"astrocade.arcade",
         "Bally Professional Arcade ROM",
         true,
         {{"b902c941997c9d150a560435bf517c6a28137ecc", kRomSize, "Bally Professional Arcade ROM"}}},
        {"astrocade.home_library",
         "Bally Home Library Computer ROM",
         false,
         {{"6b2bef5d970e54ed204549f58ba6d197a8bfd3cc", kRomSize, "Bally Home Library Computer ROM"}}},
        {"astrocade.computer_system",
         "Bally Computer System ROM",
         false,
         {{"d84341feec1a0a0e8aa6151b649bc3cf6ef69fbf", kRomSize, "Bally Computer System ROM"}}},
        // the machine has no BASIC of its own: the shelf puts one of these in for a tape (host/shelf/start_game.cpp)
        {"astrocade.bally_basic",
         "Bally BASIC cartridge (4K), put in for a 300 baud tape that is started",
         false,
         {{"abb85bc19419a1d81c698884f81a53d85806885d", kBasicSize, "Bally BASIC"}}},
        {"astrocade.astrobasic",
         "AstroBASIC cartridge (4K), put in for a 2000 baud tape that is started",
         false,
         {{"a2ac8995a6217b7190aa9b18f49261c0ed3c6b5a", kBasicSize, "AstroBASIC"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return astrocade::Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Astrocade>(params);
  }
};

} // namespace

const emu::CoreFactory& astrocade_factory() {
  static const AstrocadeFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
