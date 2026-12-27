// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Fairchild's Channel F, the first console with a processor and programs on cartridges, of 1976, and its relations: the
// Channel F II, and those that Saba, Luxor and Adman sold in Europe.
//
//   0000  ROM, 1K, whose chip has ports 4 and 5
//   0400  ROM, 1K
//   0800  the cartridge
//
//   port 0  the console's four buttons; bit 5 writes a dot, bit 6 switches the hand controllers off
//   port 1  the right hand controller; bits 6 and 7 the dot's colour
//   port 4  the left hand controller; the dot's column
//   port 5  the dot's row; bits 6 and 7 the tone
//
// The ports are open: a bit reads as set when the program has set it, or when nothing outside says otherwise. Follows
// Fairchild's schematics (FVE100, 1977) and Luxor's service manuals (1978, 1980). See docs/channelf.md.

#include "cores/channelf/channelf.h"

#include "cores/channelf/cartridge.h"
#include "cores/channelf/tone.h"
#include "cores/channelf/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/f8_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/f8/f8.h"
#include "devices/io/f3853/f3853.h"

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
using channelf::Cartridge;
using channelf::Timing;
using channelf::Tone;
using channelf::Video;

class ChannelF;
struct Link {
  ChannelF* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  std::uint16_t interrupt_vector();
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::F8<Link>;

// The American consoles divide 3.579545 MHz by two for the processor, and take 224 of its cycles for a line. The first
// European ones have a crystal of 4 MHz for the picture, and count 320 lines. The later ones have one of 8.867238 MHz;
// a fifth of it, and 112 of that to a line, are what fits Luxor's figures.
constexpr Timing kAmerican = {1'789'773, 112, 4, 0, 264};
constexpr Timing kEuropean = {2'000'000, 128, 5, 1, 320};
constexpr Timing kLaterEuropean = {1'773'448, 112, 5, 0, 312};

// The width of the 104 dots on a set, in lines, where 52.66 us (52 in Europe) and 240 lines (288) are 4 by 3.
constexpr int kAmericanWidth = 309;
constexpr int kEuropeanWidth = 384;
constexpr int kLaterEuropeanWidth = 379;

constexpr std::size_t kRomSize = 0x400;
constexpr std::string_view kFirstRom = "channelf.sl31253";
constexpr std::string_view kFirstRomII = "channelf.sl90025";
constexpr std::string_view kSecondRom = "channelf.sl31254";

struct Model {
  std::string_view id;
  const Timing& timing;
  int width;
  std::string_view first_rom;
  bool dies_away; // the first consoles' loudspeaker
};
constexpr std::array<Model, 7> kModels = {
    {{"channelf", kAmerican, kAmericanWidth, kFirstRom, true},
     {"channelf2", kAmerican, kAmericanWidth, kFirstRomII, false},
     {"videoplay", kEuropean, kEuropeanWidth, kFirstRom, true},
     {"videoplay2", kLaterEuropean, kLaterEuropeanWidth, kFirstRomII, false},
     {"luxor", kEuropean, kEuropeanWidth, kFirstRom, true},
     {"luxor2", kLaterEuropean, kLaterEuropeanWidth, kFirstRom, false}, // its parts list has the first ROM
     {"grandstand", kLaterEuropean, kLaterEuropeanWidth, kFirstRomII, false}}};

const Model& find_model(const std::string& id) {
  for (const Model& model : kModels) {
    if (model.id == id) {
      return model;
    }
  }
  throw std::runtime_error("Channel F: no such model: " + id);
}

constexpr std::uint8_t kWriteLine = 0x20;
constexpr std::uint8_t kControllersOff = 0x40;
constexpr std::uint8_t kSharedBits = 0xC0; // of port 1: the right controller's that are switched with the left's

constexpr std::size_t kConsoleButtons = 4;
constexpr std::array<const char*, kConsoleButtons> kConsoleNames = {"TIME", "MODE", "HOLD", "START"};
constexpr std::size_t kHandButtons = 8;
constexpr std::array<const char*, kHandButtons> kHandNames = {"Right", "Left", "Back", "Forward",
                                                              "CCW",   "CW",   "Pull", "Push"};

class ChannelF final : public MachineBase, private DriveLight {
  friend struct Link;

public:
  explicit ChannelF(const CoreCreateParams& params)
      : ChannelF(params, find_model(params.sync_settings.get_string("model"))) {}

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    if (inserted_) {
      inserted_ = false;
      cpu_.reset();
    }
    while (frame_cycle_ < frame_cycles_) {
      constexpr int kIdle = 8; // the button holds the processor
      const int clocks = reset_held_ ? kIdle : cpu_.step();
      advance_clock(clocks);
      run_to(clock_);
      if (cartridge_.has_timer()) {
        timer_.run_to(clock_);
        cpu_.set_interrupt(timer_.interrupt());
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {video_.pixels(), Video::kWidth, video_.height(), Video::kWidth, model_.width, video_.height(), 1};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("channelf", 1, [&] {
      archive.sync_array("ports", std::span(ports_));
      archive.sync("console", console_);
      archive.sync_array("hands", std::span(hands_));
      archive.sync("sound", sound_);
      archive.sync("inserted", inserted_);
      cpu_.sync_state(archive);
      timer_.sync_state(archive);
      video_.sync_state(archive);
      tone_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      cartridge_.sync_state(archive);
    });
  }

private:
  ChannelF(const CoreCreateParams& params, const Model& model)
      : MachineBase("Channel F", model.timing.clock_hz, model.timing.line_clocks * model.timing.frame_lines),
        model_(model), link_{this}, cpu_(link_), video_(model.timing), tone_(model.dies_away),
        cartridge_slot_(
            {"cartridge", "Videocart", {"bin", "rom", "chf"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { Cartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.insert(image);
              timer_.reset();
              inserted_ = inserted_ || !restored;
            }),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); }, clock_),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { cartridge_.write(address, value); }) {
    load_firmware(params, model.first_rom, std::span(rom_).first(kRomSize));
    load_firmware(params, kSecondRom, std::span(rom_).last(kRomSize));
    for (std::size_t player = 0; player < hand_buttons_.size(); ++player) {
      const std::string prefix = "P" + std::to_string(player + 1) + " ";
      for (std::size_t button = 0; button < kHandButtons; ++button) {
        hand_buttons_[player][button] =
            controller_.add_button(prefix + kHandNames[button], player == 0 ? "Right hand" : "Left hand");
      }
    }
    for (std::size_t button = 0; button < kConsoleButtons; ++button) {
      console_buttons_[button] = controller_.add_button(kConsoleNames[button], "Console");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);

    add_domain(scratchpad_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer<DriveLight>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  static void load_firmware(const CoreCreateParams& params, std::string_view id, std::span<std::uint8_t> into) {
    const auto data = params.firmware ? params.firmware(std::string(id)) : std::nullopt;
    if (!data || data->size() != into.size()) {
      throw std::runtime_error("The Channel F needs its firmware (" + std::string(id) + "): see the firmware manager.");
    }
    std::copy(data->begin(), data->end(), into.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    ports_ = {};
    cpu_.scratchpad.fill(0);
    cartridge_.power_on();
    timer_.reset();
    video_.power_on();
    tone_.power_on();
    cpu_.reset();
  }
  void reset_line() override {
    cpu_.reset();
    timer_.reset();
  }

  void sample(const InputFrame& input) {
    console_ = 0;
    for (std::size_t button = 0; button < kConsoleButtons; ++button) {
      console_ = static_cast<std::uint8_t>(console_ | (input.pressed(console_buttons_[button]) ? 1 << button : 0));
    }
    for (std::size_t player = 0; player < hands_.size(); ++player) {
      hands_[player] = 0;
      for (std::size_t button = 0; button < kHandButtons; ++button) {
        const bool down = input.pressed(hand_buttons_[player][button]);
        hands_[player] = static_cast<std::uint8_t>(hands_[player] | (down ? 1 << button : 0));
      }
    }
  }

  // ---- the picture and the sound ----
  void run_to(std::int64_t now) {
    while (video_.next_line() <= now) {
      const std::int64_t line = video_.next_line();
      video_.run_to(line);
      tone_.set_counter(tone_rows(), line);
      update_sound(line);
    }
    video_.run_to(now);
  }
  // The later consoles' tones come from a chip of their own that counts lines. Only its frequencies are known, and they
  // are the American picture's.
  [[nodiscard]] int tone_rows() const {
    if (model_.dies_away) {
      return video_.row_counter();
    }
    return static_cast<int>(video_.lines() % kAmerican.frame_lines) / kAmerican.row_lines;
  }
  void update_sound(std::int64_t now) {
    constexpr int kFullVolume = 32'767 / 3; // which leaves the headroom that the other machines' beepers do
    const int level = static_cast<int>(std::int64_t{tone_.level()} * kFullVolume * volume_ / (Tone::kFull * 100));
    if (level != sound_) {
      const auto within = static_cast<int>(now - (clock_ - frame_cycle_));
      synth_.add_delta(static_cast<std::uint32_t>(std::clamp(within, 0, frame_cycles_ - 1)), level - sound_,
                       level - sound_);
      sound_ = level;
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return address < rom_.size() ? rom_[address] : cartridge_.read(address);
  }

  // ---- ports ----
  [[nodiscard]] std::int64_t access_time() const { return clock_ + cpu_.elapsed(); }

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    const bool on = (ports_[0] & kControllersOff) == 0;
    int outside = 0; // bits that something holds low, which read as set
    switch (port) {
    case 0:
      polled_ = true;
      outside = ~console_ & 0x0F;
      return static_cast<std::uint8_t>(ports_[0] | outside);
    case 1:
      polled_ = true;
      outside = ~hands_[0] & (on ? 0xFF : 0xFF & ~kSharedBits);
      return static_cast<std::uint8_t>(ports_[1] | outside);
    case 4:
      polled_ = polled_ || on;
      return static_cast<std::uint8_t>(ports_[2] | (on ? ~hands_[1] : 0));
    case 5:
      return ports_[3];
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F:
      return cartridge_.has_timer() ? timer_.read(port) : std::uint8_t{0};
    default:
      return cartridge_.input(port);
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const std::int64_t now = access_time();
    run_to(now);
    switch (port) {
    case 0:
      ports_[0] = value;
      video_.set_write((value & kWriteLine) != 0);
      break;
    case 1:
      ports_[1] = value;
      video_.set_colour(value);
      break;
    case 4:
      ports_[2] = value;
      video_.set_column(value);
      break;
    case 5:
      ports_[3] = value;
      video_.set_row(value);
      tone_.set_choice(value, now);
      update_sound(now);
      break;
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F:
      if (cartridge_.has_timer()) {
        timer_.write(port, value, now);
      }
      break;
    default:
      cartridge_.output(port, value);
      break;
    }
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return cartridge_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return "Thinking"; }

  const Model& model_;
  Link link_;
  Cpu cpu_;
  devices::F3853 timer_; // on a cartridge with memory
  Video video_;
  Tone tone_;
  Cartridge cartridge_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;

  std::array<std::array<std::size_t, kHandButtons>, 2> hand_buttons_{};
  std::array<std::size_t, kConsoleButtons> console_buttons_{};
  std::array<std::uint8_t, 2 * kRomSize> rom_{};
  std::array<std::uint8_t, 4> ports_{}; // what was written to ports 0, 1, 4 and 5
  std::uint8_t console_ = 0;
  std::array<std::uint8_t, 2> hands_{};
  bool inserted_ = false; // a cartridge has gone in or out: the processor starts again
  int sound_ = 0;         // what the synth was last told
  int volume_ = 0;

  F8Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain scratchpad_domain_{"Scratchpad", std::span(cpu_.scratchpad)};
  ByteSpanDomain video_domain_{"Video RAM", video_.memory()};
  ByteSpanDomain cartridge_domain_{"Cartridge RAM", cartridge_.ram()};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->peek(address); }
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->cartridge_.write(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint16_t Link::interrupt_vector() { return machine_->timer_.acknowledge(); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

class ChannelFFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"channelf",
                                "",
                                "Channel F",
                                "Fairchild Channel F",
                                "Vitrine contributors",
                                "The first console with a processor and games on cartridges, of 1976, its successor "
                                "and the European ones made from it.",
                                "Fairchild and others",
                                1976};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Fairchild F8 (3850), 1.79 MHz", "TTL logic, 128x64 dots, 8 colours", "three tones, own loudspeaker",
         "64 bytes, 2K for the picture", "cartridge"},
        {"channelf2", "", "Fairchild 9101, 128x64 dots, 8 colours", "Fairchild 9102, three tones", "", ""},
        {"videoplay", "Fairchild F8 (3850), 2 MHz", "", "", "", ""},
        {"videoplay2", "Fairchild F8 (3850), 1.77 MHz", "Fairchild 9101, 128x64 dots, 8 colours",
         "Fairchild 9102, three tones", "", ""},
        {"luxor", "Fairchild F8 (3850), 2 MHz", "", "", "", ""},
        {"luxor2", "Fairchild F8 (3850), 1.77 MHz", "Fairchild 9111, 128x64 dots, 8 colours",
         "Fairchild 9102, three tones, own loudspeaker", "", ""},
        {"grandstand", "Fairchild F8 (3850), 1.77 MHz", "Fairchild 9101, 128x64 dots, 8 colours",
         "Fairchild 9102, three tones", "", ""}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The console. The first ones' notes die away in their own loudspeaker; the later ones' go on. "
                      "European ones have another speed.",
                      "channelf",
                      {{"channelf", "Fairchild Channel F"},
                       {"channelf2", "Fairchild Channel F System II"},
                       {"videoplay", "Saba Videoplay"},
                       {"videoplay2", "Saba Videoplay 2"},
                       {"luxor", "Luxor Video Entertainment System"},
                       {"luxor2", "Luxor Video Entertainment Computer"},
                       {"grandstand", "Adman Grandstand Video Entertainment Computer"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's loudspeaker, or the television's.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {std::string(kFirstRom),
         "Channel F ROM 1 (SL31253), Hockey and Tennis",
         true,
         {{"81193965a374d77b99b4743d317824b53c3e3c78", kRomSize, "SL31253"}}},
        {std::string(kSecondRom),
         "Channel F ROM 2 (SL31254)",
         true,
         {{"8f70d1b74483ba3a37e86cf16c849d601a8c3d2c", kRomSize, "SL31254"}}},
        {std::string(kFirstRomII),
         "Channel F II ROM 1 (SL90025)",
         false,
         {{"759e2ed31fbde4a2d8daf8b9f3e0dffebc90dae2", kRomSize, "SL90025"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> out = {
        {"P1 Forward", "Up"},  {"P1 Back", "Down"},      {"P1 Left", "Left"},   {"P1 Right", "Right"},
        {"P1 CCW", "N"},       {"P1 CW", "M"},           {"P1 Push", "Space"},  {"P1 Pull", "B"},
        {"P2 Forward", "W"},   {"P2 Back", "S"},         {"P2 Left", "A"},      {"P2 Right", "D"},
        {"P2 CCW", "Q"},       {"P2 CW", "E"},           {"P2 Push", "F"},      {"P2 Pull", "R"},
        {"TIME", "1, Pad1 X"}, {"MODE", "2, Pad1 Back"}, {"HOLD", "3, Pad1 B"}, {"START", "4, Return, Pad1 Start"}};
    constexpr std::array<std::array<const char*, 2>, 4> kDirections = {
        {{"Forward", "Up"}, {"Back", "Down"}, {"Left", "Left"}, {"Right", "Right"}}};
    constexpr std::array<std::array<const char*, 2>, 4> kOthers = {
        {{"CCW", "LB"}, {"CW", "RB"}, {"Push", "A"}, {"Pull", "Y"}}};
    for (const char* player : {"1", "2"}) {
      const std::string control = std::string("P") + player + " ";
      const std::string pad = std::string(", Pad") + player + " ";
      for (const auto& [name, button] : kDirections) {
        out[control + name] += pad + button + pad + "LStick" + button;
      }
      for (const auto& [name, button] : kOthers) {
        out[control + name] += pad + button;
      }
    }
    return out;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<ChannelF>(params);
  }
};

} // namespace

const emu::CoreFactory& channelf_factory() {
  static const ChannelFFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
