// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/sega/sms.cpp, sms_m.cpp (the maps, the ports, the models), copyright-holders
// Wilbert Pol, Charles MacDonald, Mathis Rosenhauer, Brad Oliver, Michael Luong, Fabio Priuli, Enik Land

// Sega's Mark III of 1985 and the Master Systems that came of it: a Z80, a video chip with the tone generator inside
// (devices::Sega315Vdp), 8K of RAM and cartridges in banks of 16K.
//
//   0000h  the cartridge, or the console's own ROM, or both at once
//   C000h  8K of RAM, twice; its last bytes set the cartridge's banks as well
//
// The Game Gear of 1990 is a Master System II to hold in the hand, with more colours, and has its own use for ports 00h
// to 06h. A pin of the cartridge can turn it into a Master System.
//
// Ports, by their upper two bits: 00h what is in the map, and the controllers' pins; 40h the beam's counters, and the
// tones; 80h the video chip; C0h the controllers, and in Japan the FM sound. See docs/sms.md.

#include "cores/sms/sms.h"

#include "common/least.h"
#include "common/sha1.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/sms/cartridge.h"
#include "cores/sms/controllers.h"
#include "cores/sms/gear.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/ym2413/ym2413.h"
#include "devices/video/sega315_5124/sega315_5124.h"
#include "devices/video/tv_decoder/rgb_television.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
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
using devices::Sega315Vdp;
using sms::Board;
using sms::Cartridge;
using sms::PortDevice;

constexpr int kNtscHz = 10'738'635 / 3;
constexpr int kPalHz = 53'203'424 / 15;
constexpr int kLineCycles = Sega315Vdp::kLineDots * 2 / 3;
constexpr std::size_t kRamSize = 0x2000;
constexpr std::uint16_t kRamBase = 0xC000;
constexpr std::uint8_t kFloating = 0xFF;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

// ---- the consoles' own ROMs ----
struct Bios {
  const char* value; // of the setting
  const char* label;
  const char* id;
  const char* file;
  std::size_t size;
  const char* sha1;
};
constexpr std::array<Bios, 10> kBioses = {
    {{"13", "Master System, 1.3", "sms.bios_13", "mpr-10052", 0x2000, "c315672807d8ddb8d91443729405c766dd95cae7"},
     {"20", "Master System, European, 2.0", "sms.bios_20", "mpr-10883", 0x2000,
      "fc7eb9141f38c92bf98d9134816f64b45e811112"},
     {"j21", "Master System, Japanese, 2.1", "sms.bios_j21", "mpr-11124", 0x2000,
      "a8c1b39a2e41137835eda6a5de6d46dd9fadbaf2"},
     {"hangon_safari", "2.4, with Hang On and Safari Hunt", "sms.bios_hangon_safari", "mpr-11459a", 0x20000,
      "9e179392cd416af14024d8f31c981d9ee9a64517"},
     {"hangon", "3.4, with Hang On", "sms.bios_hangon", "mpr-11458", 0x20000,
      "51fd6d7990f62cd9d18c9ecfc62ed7936169107e"},
     {"missile", "4.4, with Missile Defense 3-D", "sms.bios_missile", "missiled.rom", 0x20000,
      "aa92ae576ca670b00855e278378d89e9f85e0351"},
     {"alexkidd", "with Alex Kidd in Miracle World", "sms.bios_alexkidd", "mpr-12808", 0x20000,
      "3af7b66248d34eb26da40c92bf2fa4c73a46a051"},
     {"alexkidd_kr", "Korean, with Alex Kidd in Miracle World", "sms.bios_alexkidd_kr", "akbioskr.rom", 0x20000,
      "2feafd8f1c40fdf1bd5668f8c5c02e5560945b17"},
     {"sonic", "with Sonic the Hedgehog", "sms.bios_sonic", "sonbios.rom", 0x40000,
      "6aca0e3dffe461ba1cb11a86cd4caf5b97e1b8df"},
     {"gear", "Game Gear, with the line on Sega's licence", "sms.bios_gear", "majbios.rom", 0x400,
      "914aa165e3d879f060be77870d345b60cfeb4ede"}}};

// ---- the models ----
struct Model {
  const char* value;
  const char* name;
  const char* bios; // its usual one's setting; none in the Mark III and the Game Gear
  bool old_video;   // the 315-5124
  bool pal;
  bool ports;       // it has 3Eh and 3Fh
  bool loose_ports; // which answer at every port below 40h
  bool foreign;     // it can drive the controllers' TH pins high
  bool fm;
  bool filled_ram; // some Asian games count on what the RAM holds at first
  bool reset_button;
  bool rapid_button;
  bool gear = false; // a Game Gear
};
constexpr std::array<Model, 10> kModels = {
    {{"sms", "Master System (America)", "13", true, false, true, true, true, false, false, true, false},
     {"sms_pal", "Master System (Europe)", "13", true, true, true, true, true, false, false, true, false},
     {"sms2", "Master System II (America)", "alexkidd", false, false, true, true, true, false, false, false, false},
     {"sms2_pal", "Master System II (Europe)", "alexkidd", false, true, true, true, true, false, false, false, false},
     {"mark3", "Mark III (Japan)", nullptr, true, false, false, false, false, true, true, false, false},
     {"sms_jp", "Master System (Japan)", "j21", true, false, true, false, false, true, true, false, true},
     {"gamboy", "Samsung Gam*Boy (Korea)", "j21", true, false, true, false, false, false, true, false, true},
     {"gamboy2", "Samsung Gam*Boy II (Korea)", "alexkidd_kr", false, false, true, false, true, false, true, false,
      false},
     {"gg", "Game Gear", nullptr, false, false, true, false, true, false, false, false, false, true},
     {"gg_jp", "Game Gear (Japan)", nullptr, false, false, true, false, false, false, false, false, false, true}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

constexpr std::array<std::pair<const char*, const char*>, 7> kDevices = {{{"Automatic", "What the game needs"},
                                                                          {"Pad", "Control pad"},
                                                                          {"Gun", "Light Phaser"},
                                                                          {"Paddle", "Paddle Control"},
                                                                          {"Ball", "Sports Pad"},
                                                                          {"BallJapan", "Sports Pad (Japan)"},
                                                                          {"None", "Nothing"}}};

std::optional<PortDevice> chosen_device(std::string_view value) {
  constexpr std::array<PortDevice, 6> kInOrder = {PortDevice::Pad, PortDevice::Gun, PortDevice::Paddle,
                                                  PortDevice::Ball, PortDevice::BallJapan, PortDevice::None};
  for (std::size_t index = 0; index < kInOrder.size(); ++index) {
    if (value == kDevices[index + 1].first) {
      return kInOrder[index];
    }
  }
  return std::nullopt;
}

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

class Console final : public MachineBase {
  friend struct Link;

public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, model.pal ? kPalHz : kNtscHz, (model.pal ? 313 : 262) * kLineCycles), model_(model),
        bios_(find_bios(model, params)), cpu_(Link{this}), vdp_(model.gear        ? Sega315Vdp::Model::Sega315_5377
                                                                : model.old_video ? Sega315Vdp::Model::Sega315_5124
                                                                                  : Sega315Vdp::Model::Sega315_5246,
                                                                model.pal),
        ports_{{sms::Port(controller_, 1, model.gear), sms::Port(controller_, 2, model.gear)}},
        chosen_{chosen_device(params.sync_settings.get_string("port1")),
                chosen_device(params.sync_settings.get_string("port2"))},
        fm_(model.fm && params.sync_settings.get_bool("fm")),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"sms", "gg", "bin", "rom", "sg"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > Cartridge::kLargest) {
                throw std::runtime_error("a Master System cartridge has at most 2M");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
              insert(image, name);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) {
               if (address >= kRamBase) {
                 ram_[address % kRamSize] = value;
               }
             }) {
    sound_.set_variant(0x0009, 16, false); // sixteen bits, taps 0 and 3
    pause_button_ = controller_.add_button(model.gear ? "Start" : "Pause", "Console");
    if (model.reset_button) {
      soft_reset_button_ = controller_.add_button("Console Reset", "Console");
    }
    if (model.rapid_button) {
      rapid_button_ = controller_.add_button("Rapid", "Console");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(colour_domain_);
    add_domain(cartridge_domain_);
    add_domain(cartridge_ram_domain_);
    add_domain(bios_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({}, {});
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    while (frame_cycle_ < frame_cycles_) {
      cpu_.ExecuteOne();
      advance_clock(1);
      if (dot() >= next_event_) {
        vdp_.run_to(dot());
        look_with_guns();
        picture_changed();
      }
    }
    vdp_.run_to(dot());
    play_tones();
    if (fm_) {
      music_.end_frame(frame_cycles_, synth_);
    }
    tones_at_ -= frame_cycles_;
    if (model_.gear) {
      show_gear();
    } else {
      keep_eyes();
      if (flags.render_video) {
        show_on_television();
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    if (model_.gear) { // 160 by 144 dots on a screen of four to three
      constexpr int kGearWidth = sms::GearScreen::kWidth;
      constexpr int kGearHeight = sms::GearScreen::kHeight;
      constexpr int kShownWidth = 576;
      return {screen_.pixels(), kGearWidth, kGearHeight, kGearWidth, kShownWidth, kShownWidth * 3 / 4};
    }
    constexpr int kWidth = Sega315Vdp::kVisibleWidth;
    const int height = vdp_.visible_lines();
    // A dot's shape against a square one at 6.136 MHz and at 7.375 MHz, with the lines doubled
    const int width = model_.pal ? kWidth * 11 / 4 : kWidth * 16 / 7;
    return {on_television_ != nullptr ? on_television_ : clean_picture(), kWidth, height, kWidth, width, height * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    fm_volume_ = static_cast<int>(settings.get_int("fm_volume"));
    if (model_.gear) {
      screen_.set_slow(settings.get_bool("slow_lcd"));
    }
    const std::string glasses = model_.gear ? "Off" : settings.get_string("glasses");
    glasses_ = glasses == "Left"    ? Glasses::Left
               : glasses == "Right" ? Glasses::Right
               : glasses == "Red"   ? Glasses::RedCyan
                                    : Glasses::Off;
    look_through_glasses();
    composite_ = !model_.gear && settings.get_string("signal") == "Composite";
    show_on_television();
    set_volumes();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("sms", 2, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      sound_.sync_state(archive);
      music_.sync_state(archive);
      for (sms::Port& port : ports_) {
        port.sync_state(archive);
      }
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("bios_banks", std::span(bios_banks_));
      archive.sync("map_control", map_control_);
      archive.sync("pin_control", pin_control_);
      archive.sync("sound_control", sound_control_);
      archive.sync("eye", eye_);
      archive.sync("eye_before", eye_before_);
      archive.sync("eye_turns", eye_turns_);
      archive.sync("eye_rests", eye_rests_);
      if (eye_turns_ > 0) {
        archive.sync_array("left_eye", std::span(eyes_[0]));
        archive.sync_array("right_eye", std::span(eyes_[1]));
      }
      archive.sync("tones_at", tones_at_);
      archive.sync_array("light_seen", std::span(light_seen_));
      archive.sync_array("gun_lines", std::span(gun_lines_));
      archive.sync("soft_reset", soft_reset_);
      archive.sync("rapid", rapid_);
      archive.sync("rapid_seen", rapid_seen_);
      if (model_.gear) {
        socket_.sync_state(archive);
        archive.sync("start", start_);
      }
    });
    if (archive.is_reading()) {
      set_volumes();
      picture_changed();
      look_through_glasses();
    }
  }

private:
  enum class Glasses : std::uint8_t { Off, Left, Right, RedCyan };

  // Bits of the map's control, which switch things off.
  static constexpr std::uint8_t kNoCartridge = 0x40;
  static constexpr std::uint8_t kNoRam = 0x10;
  static constexpr std::uint8_t kNoBios = 0x08;
  static constexpr std::uint8_t kNoPorts = 0x04;
  static constexpr std::size_t kGearRomSize = 0x400;
  static constexpr int kPictureLines = 192;

  // ---- what is in it ----
  static std::vector<std::uint8_t> find_bios(const Model& model, const CoreCreateParams& params) {
    const std::string& wanted = params.sync_settings.get_string("bios");
    if ((model.bios == nullptr && (!model.gear || wanted == "Own")) || wanted == "None") {
      return {};
    }
    const auto bios = std::ranges::find_if(
        kBioses, [&](const Bios& each) { return each.value == (wanted == "Own" ? std::string(model.bios) : wanted); });
    if (bios == kBioses.end() || (bios->size == kGearRomSize) != model.gear || !params.firmware) {
      return {};
    }
    auto rom = params.firmware(bios->id);
    if (!rom || rom->size() < bios->size) {
      return {}; // a cartridge starts without it
    }
    return std::move(*rom);
  }

  void insert(std::span<const std::uint8_t> image, std::string_view name) {
    batteries_.remove();
    game_ = image.empty() ? sms::Game{} : sms::find_game(image, name);
    cartridge_.insert(image, game_.board);
    cartridge_domain_.rebind(cartridge_.rom());
    if (!image.empty()) {
      batteries_.insert(sha1_hex(std::as_bytes(image)), cartridge_.ram());
    }
    if (model_.gear) {
      vdp_.set_master_system(game_.master_system);
      ports_[0].plug(PortDevice::Pad);
      ports_[1].plug(game_.master_system && chosen_[1] != PortDevice::None ? PortDevice::Pad : PortDevice::None);
      return;
    }
    for (std::size_t index = 0; index < ports_.size(); ++index) {
      const bool needed = index == 0 || game_.both;
      ports_[index].plug(chosen_[index].value_or(needed ? game_.first : PortDevice::Pad));
    }
  }

  // ---- power and reset ----
  void power_on() override {
    constexpr std::uint8_t kAsianRam = 0xF0;
    ram_.fill(model_.filled_ram ? kAsianRam : std::uint8_t{0});
    vdp_.run_to(dot());
    vdp_.power_on();
    reset_line();
  }
  void reset_line() override {
    constexpr std::uint8_t kSlotsOff = 0xE0;
    vdp_.run_to(dot());
    vdp_.reset();
    play_tones();
    sound_.reset(false);
    music_.reset();
    cartridge_.power_on();
    bios_banks_ = {0, 1, 2};
    // With a ROM of its own the console starts from that, else from the cartridge.
    map_control_ = bios_.empty() ? static_cast<std::uint8_t>((kSlotsOff & ~kNoCartridge) | kNoBios) : kSlotsOff;
    pin_control_ = 0xFF;
    sound_control_ = 0;
    socket_.reset();
    eye_ = eye_before_ = 0;
    eye_turns_ = eye_rests_ = 0;
    for (auto& eye : eyes_) {
      eye.assign(static_cast<std::size_t>(Sega315Vdp::kVisibleWidth * vdp_.visible_lines()), 0xFF000000U);
    }
    light_seen_.fill(false);
    rapid_ = rapid_seen_ = 0;
    for (sms::Port& port : ports_) {
      port.reset();
    }
    set_volumes();
    cpu_.ResetLine();
    if (bios_.empty()) {
      cpu_.Regs[Cpu::SPh] = 0xDF; // where the ROMs leave the stack
      cpu_.Regs[Cpu::SPl] = 0xF0;
    }
    picture_changed();
  }

  // ---- time ----
  [[nodiscard]] std::int64_t dot() const { return clock_ * 3 / 2; }

  void picture_changed() {
    next_event_ = least(vdp_.next_event(), gun_dot(0), gun_dot(1));
    cpu_.FlagI = vdp_.interrupt();
  }

  // ---- memory ----
  // The Game Gear's register does nothing but take its ROM out.
  [[nodiscard]] bool has_ram() const { return model_.gear || (map_control_ & kNoRam) == 0; }
  [[nodiscard]] bool has_cartridge() const { return model_.gear || (map_control_ & kNoCartridge) == 0; }

  // A ROM in the console and one in the cartridge can be there at once, and pull each other's bits low.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kRamBase) {
      return has_ram() ? ram_[address % kRamSize] : kFloating;
    }
    const bool own_rom = (map_control_ & kNoBios) == 0 && !bios_.empty();
    if (model_.gear) { // whose ROM of 1K hides the cartridge
      return own_rom && address < kGearRomSize ? bios_[address] : cartridge_.read(address);
    }
    std::uint8_t value = kFloating;
    if (has_cartridge()) {
      value = cartridge_.read(address);
    }
    if (own_rom) {
      value &= read_bios(address);
    }
    return value;
  }
  [[nodiscard]] std::uint8_t read_bios(std::uint16_t address) const {
    constexpr std::size_t kBank = 0x4000;
    constexpr std::uint16_t kFixed = 0x400;
    const std::size_t bank = address < kFixed ? 0 : bios_banks_[address / kBank];
    return bios_[(bank * kBank + address % kBank) % bios_.size()];
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kRamBase) {
      if (has_cartridge()) {
        cartridge_.write(address, value);
      }
      return;
    }
    constexpr std::uint16_t kGlasses = 0xFFF8;
    constexpr std::uint16_t kControl = 0xFFFC;
    if (has_ram()) {
      debug_.ram_access(address, true);
      ram_[address % kRamSize] = value;
    }
    if (address >= kGlasses && address < kControl && model_.old_video) {
      eye_ = value & 1;
    }
    if (has_cartridge()) {
      cartridge_.write_above(address, value);
    }
    if (address > kControl && (map_control_ & kNoBios) == 0) {
      bios_banks_[address - kControl - 1U] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] bool pin_is_input(std::size_t port) const { return (pin_control_ & (0x02U << (2 * port))) != 0; }
  [[nodiscard]] bool second_is_input(std::size_t port) const { return (pin_control_ & (0x01U << (2 * port))) != 0; }
  [[nodiscard]] bool pin_level(std::size_t port) const { return (pin_control_ & (0x20U << (2 * port))) != 0; }
  [[nodiscard]] bool second_level(std::size_t port) const { return (pin_control_ & (0x10U << (2 * port))) != 0; }

  // A TH pin that goes high, by the console's own hand too, stops the beam's counter across.
  void set_pins(std::uint8_t value) {
    std::array<bool, 2> before{};
    for (std::size_t port = 0; port < ports_.size(); ++port) {
      before[port] = pin_is_input(port) || pin_level(port);
    }
    pin_control_ = value;
    for (std::size_t port = 0; port < ports_.size(); ++port) {
      const bool now = pin_is_input(port) || pin_level(port);
      ports_[port].set_th(now, clock_);
      if (now && !before[port]) {
        vdp_.latch_dot_counter(dot());
      }
    }
  }

  // The lines of a controller as the console sees them, with what it drives itself.
  [[nodiscard]] std::uint8_t controller_lines(std::size_t port) const {
    std::uint8_t lines = ports_[port].lines(clock_);
    if (!second_is_input(port)) {
      lines = static_cast<std::uint8_t>((lines & ~sms::Port::kSecond) | (second_level(port) ? sms::Port::kSecond : 0));
    }
    constexpr std::uint32_t kRapidPulses = 0x100;
    if ((vdp_.sync_pulses() & kRapidPulses) != 0) {
      lines = static_cast<std::uint8_t>(lines | (rapid_ >> (2 * port) & 3) << 4);
    }
    return lines;
  }
  [[nodiscard]] bool read_pin(std::size_t port) {
    if (!pin_is_input(port)) {
      return model_.foreign && pin_level(port);
    }
    return !std::exchange(light_seen_[port], false); // the light stays until the program has seen it
  }

  [[nodiscard]] std::uint8_t read_controllers(bool second) {
    polled_ = true;
    if (!second) {
      return static_cast<std::uint8_t>(controller_lines(0) | controller_lines(1) << 6);
    }
    constexpr std::uint8_t kResetLine = 0x10;
    constexpr std::uint8_t kOpenLine = 0x20;
    return static_cast<std::uint8_t>(controller_lines(1) >> 2 | kOpenLine | (soft_reset_ ? 0 : kResetLine) |
                                     (read_pin(0) ? 0x40 : 0) | (read_pin(1) ? 0x80 : 0));
  }

  std::uint8_t read_port(std::uint8_t port) {
    constexpr std::uint8_t kSoundControl = 0xF2;
    switch (port >> 6) {
    case 0:
      return own_ports() ? read_gear(port) : kFloating;
    case 1:
      return (port & 1) != 0 ? vdp_.read_dot_counter() : vdp_.read_line_counter(dot());
    case 2: {
      const std::uint8_t value = (port & 1) != 0 ? vdp_.read_status(dot()) : vdp_.read_data(dot());
      picture_changed();
      return value;
    }
    default:
      break;
    }
    if (fm_ && port == kSoundControl) {
      return read_sound_control();
    }
    if (model_.ports && !model_.gear && (map_control_ & kNoPorts) != 0) {
      return kFloating;
    }
    if (model_.ports && (!model_.foreign || model_.gear) && port != 0xC0 && port != 0xC1 && port != 0xDC &&
        port != 0xDD) {
      return kFloating; // the Japanese console and the Game Gear look at the whole address
    }
    if (own_ports()) {
      polled_ = true;
      const std::uint8_t others = socket_.lines(socket_inputs());
      return (port & 1) == 0 ? static_cast<std::uint8_t>(ports_[0].lines(clock_) | others << 6)
                             : static_cast<std::uint8_t>(0x70 | (others >> 2 & 0x0F) | (others & 0x40) << 1);
    }
    return read_controllers((port & 1) != 0);
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 6) {
    case 0:
      if (model_.gear) {
        write_gear(port, value);
      } else if (model_.ports && (model_.loose_ports || port >= 0x3E)) {
        if ((port & 1) != 0) {
          set_pins(value);
        } else {
          map_control_ = value;
        }
      }
      break;
    case 1:
      play_tones();
      sound_.write_byte(value);
      break;
    case 2:
      if ((port & 1) != 0) {
        vdp_.write_control(value, dot());
      } else {
        vdp_.write_data(value, dot());
      }
      picture_changed();
      break;
    default:
      if (fm_) {
        write_fm(port, value);
      }
    }
  }

  // ---- the Game Gear's own ----
  // It has ports of its own unless the cartridge makes it a Master System.
  [[nodiscard]] bool own_ports() const { return model_.gear && !game_.master_system; }
  // What a pad on the socket puts on its lines; nothing else is ever there.
  [[nodiscard]] std::uint8_t socket_inputs() const {
    constexpr std::uint8_t kLast = 0x40;
    return ports_[1].lines(clock_) | kLast;
  }
  [[nodiscard]] std::uint8_t read_gear(std::uint8_t port) {
    constexpr std::uint8_t kStart = 0x80;
    constexpr std::uint8_t kAbroad = 0x40;
    if (port != 0) {
      return socket_.read(port, socket_inputs(), clock_);
    }
    polled_ = true;
    return static_cast<std::uint8_t>((start_ ? 0 : kStart) | (model_.foreign ? kAbroad : 0));
  }
  void write_gear(std::uint8_t port, std::uint8_t value) {
    constexpr std::uint8_t kSides = 0x06;
    if (port == 0x3E) {
      map_control_ = value;
    } else if (!own_ports()) {
      if (port == 0x3F) {
        set_pins(value);
      }
    } else if (port == kSides) {
      play_tones();
      sound_.set_panning(value);
    } else {
      socket_.write(port, value, clock_);
    }
  }
  void show_gear() {
    constexpr std::ptrdiff_t kPitch = Sega315Vdp::kVisibleWidth;
    constexpr std::ptrdiff_t kAcross = (Sega315Vdp::kPictureWidth - Sega315Vdp::kGearWidth) / 2;
    constexpr std::ptrdiff_t kDown = (kPictureLines - Sega315Vdp::kGearHeight) / 2;
    // The screen stays where it is when the picture gets taller.
    const std::ptrdiff_t top =
        vdp_.picture_start() + (vdp_.picture_lines() - kPictureLines) / 2 - Sega315Vdp::kFirstVisibleLine;
    const std::uint32_t* picture = vdp_.pixels() + top * kPitch + Sega315Vdp::kLeftBorder;
    if (game_.master_system) {
      screen_.show_master_system(picture, kPitch);
    } else {
      screen_.show(picture + kDown * kPitch + kAcross, kPitch);
    }
  }

  // ---- the sound ----
  void write_fm(std::uint8_t port, std::uint8_t value) {
    if (port < 0xF0 || port > 0xF2) {
      return;
    }
    const auto now = static_cast<int>(sound_time());
    music_.run_to(now, synth_);
    if (port == 0xF0) {
      music_.write_address(value & 0x3F);
    } else if (port == 0xF1) {
      music_.write_data(value);
    } else {
      play_tones();
      sound_control_ = value & 3;
      set_volumes();
    }
  }
  // Its lower bits are how a program finds the FM sound; the upper ones a count of the picture's lines.
  [[nodiscard]] std::uint8_t read_sound_control() const {
    const std::uint32_t pulses = model_.ports ? vdp_.sync_pulses() : 0;
    return static_cast<std::uint8_t>(sound_control_ | (pulses & 0x008) << 2 | (pulses & 0x080) >> 1 |
                                     (pulses & 0x800) >> 4);
  }
  // 0: the tones; 1: FM; 2: neither; 3: both.
  void set_volumes() {
    constexpr int kFmGain = 5;
    const bool tones = sound_control_ == 0 || sound_control_ == 3;
    const bool fm = (sound_control_ & 1) != 0;
    sound_.set_volume(tones ? volume_ : 0);
    music_.set_gain(fm ? fm_volume_ * kFmGain : 0);
  }
  void play_tones() {
    constexpr int kToneCycles = 16;
    while (tones_at_ + kToneCycles <= frame_cycle_) {
      tones_at_ += kToneCycles;
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(std::clamp(tones_at_, 0, frame_cycles_ - 1)));
    }
  }

  // ---- the controls ----
  void sample(const InputFrame& input) {
    for (sms::Port& port : ports_) {
      port.sample(input);
    }
    soft_reset_ = soft_reset_button_ && input.pressed(*soft_reset_button_);
    start_ = input.pressed(pause_button_);
    cpu_.SetNonMaskableInterrupt(start_ && !own_ports());
    if (rapid_button_) {
      sample_rapid(input.pressed(*rapid_button_));
    }
    for (std::size_t port = 0; port < ports_.size(); ++port) {
      gun_lines_[port] = 0;
    }
    picture_changed();
  }
  // With Rapid held, a press of a pad's button turns its rapid fire on or off.
  void sample_rapid(bool held) {
    unsigned now = 0;
    for (std::size_t port = 0; port < ports_.size(); ++port) {
      now |= (ports_[port].pressed(sms::Port::kFirst) ? 1U : 0U) << (2 * port);
      now |= (ports_[port].pressed(sms::Port::kSecond) ? 2U : 0U) << (2 * port);
    }
    if (held) {
      rapid_ = static_cast<std::uint8_t>(rapid_ ^ (now & ~unsigned{rapid_seen_}));
    }
    rapid_seen_ = static_cast<std::uint8_t>(now);
  }

  // ---- the Light Phaser: it sees a disc of the picture, and a line of it at a time as the beam passes ----
  static constexpr std::array<int, 7> kGunReach = {6, 6, 6, 6, 5, 4, 0}; // to either side, by the distance in lines
  static constexpr int kGunRadius = 6;
  static constexpr int kGunLines = 2 * kGunRadius + 1;

  [[nodiscard]] int gun_x(std::size_t port) const {
    return ports_[port].aim_x() * Sega315Vdp::kVisibleWidth / (sms::Port::kAimMost + 1);
  }
  // The picture's row that it sees next.
  [[nodiscard]] int gun_row(std::size_t port) const {
    return ports_[port].aim_y() * vdp_.visible_lines() / (sms::Port::kAimMost + 1) - kGunRadius + gun_lines_[port];
  }
  [[nodiscard]] int gun_reach(std::size_t port) const {
    return kGunReach[static_cast<std::size_t>(std::abs(gun_lines_[port] - kGunRadius))];
  }
  // When the beam has passed there, and the counter is to stop.
  [[nodiscard]] std::int64_t gun_dot(std::size_t port) const {
    if (ports_[port].device() != PortDevice::Gun || gun_lines_[port] >= kGunLines) {
      return kNever;
    }
    const std::int64_t frame_start = (clock_ - frame_cycle_) * 3 / 2;
    return frame_start +
           static_cast<std::int64_t>(gun_row(port) + Sega315Vdp::kFirstVisibleLine) * Sega315Vdp::kLineDots +
           Sega315Vdp::kBorderDot + gun_x(port) + gun_reach(port) + 1 + game_.gun_delay;
  }
  void look_with_guns() {
    for (std::size_t port = 0; port < ports_.size(); ++port) {
      while (gun_dot(port) <= dot()) {
        if (pin_is_input(port) && sees_light(port)) {
          vdp_.latch_dot_counter(gun_dot(port));
          light_seen_[port] = true;
        }
        ++gun_lines_[port];
      }
    }
  }
  [[nodiscard]] bool sees_light(std::size_t port) const {
    constexpr unsigned kBright = 0x7F;
    const int row = gun_row(port);
    if (row < 0 || row >= vdp_.visible_lines()) {
      return false;
    }
    const int first = std::max(gun_x(port) - gun_reach(port), 0);
    const int last = std::min(gun_x(port) + gun_reach(port), Sega315Vdp::kVisibleWidth - 1);
    const std::uint32_t* pixels = vdp_.pixels() + static_cast<std::ptrdiff_t>(row) * Sega315Vdp::kVisibleWidth;
    return std::any_of(pixels + first, pixels + last + 1, [](std::uint32_t colour) {
      const unsigned light = (colour >> 16 & 0xFF) * 299 + (colour >> 8 & 0xFF) * 587 + (colour & 0xFF) * 114;
      return light >= kBright * 1000;
    });
  }

  // ---- the 3-D glasses: a shutter over each eye, and the picture in turns for one and the other ----
  // They are worn while a game opens one eye after the other, whatever the setting says for other games.
  static constexpr std::uint8_t kTurns = 8; // so many make a 3-D game
  static constexpr int kRest = 4;           // frames for which one eye may stay open at the start
  static constexpr int kLongRest = 30;      // and later, when a game is late with its picture

  void keep_eyes() {
    if (eye_ != eye_before_) {
      eye_before_ = eye_;
      eye_turns_ = std::min<std::uint8_t>(eye_turns_ + 1, kTurns);
      eye_rests_ = 0;
    } else if (eye_turns_ > 0 && ++eye_rests_ > (in_3d() ? kLongRest : kRest)) {
      eye_turns_ = 0;
    }
    if (eye_turns_ > 0) {
      // Nought covers the left eye.
      auto& eye = eyes_[eye_ == 0 ? 1 : 0];
      std::copy_n(vdp_.pixels(), eye.size(), eye.begin());
    }
    look_through_glasses();
  }

  [[nodiscard]] bool in_3d() const { return eye_turns_ == kTurns; }

  void look_through_glasses() {
    if (!in_3d() || glasses_ != Glasses::RedCyan) {
      return;
    }
    both_.resize(eyes_[0].size());
    constexpr std::uint32_t kRed = 0xFFFF0000;
    for (std::size_t dot = 0; dot < both_.size(); ++dot) {
      both_[dot] = (eyes_[0][dot] & kRed) | (eyes_[1][dot] & ~kRed) | 0xFF000000;
    }
  }

  [[nodiscard]] const std::uint32_t* clean_picture() const {
    if (!in_3d() || glasses_ == Glasses::Off) {
      return vdp_.pixels();
    }
    return glasses_ == Glasses::RedCyan ? both_.data() : eyes_[glasses_ == Glasses::Left ? 0 : 1].data();
  }

  // The dots and the colour carrier come from one crystal: two dots to three cycles, or in PAL five to six.
  void show_on_television() {
    constexpr int kWidth = Sega315Vdp::kVisibleWidth;
    on_television_ = composite_ ? television_.show(clean_picture(), kWidth, vdp_.visible_lines(), kWidth,
                                                   {model_.pal, model_.pal ? 5 : 2, model_.pal ? 6 : 3})
                                : nullptr;
  }

  const Model& model_;
  std::vector<std::uint8_t> bios_; // empty without one
  Cpu cpu_;
  Sega315Vdp vdp_;
  devices::Sn76489 sound_;
  devices::Ym2413 music_;
  Cartridge cartridge_;
  sms::Game game_;
  CartridgeBatteries batteries_{"MasterSystem-cartridges"};
  std::array<sms::Port, 2> ports_;
  std::array<std::optional<PortDevice>, 2> chosen_;
  const bool fm_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, 3> bios_banks_{};

  std::uint8_t map_control_ = 0;   // 3Eh
  std::uint8_t pin_control_ = 0;   // 3Fh
  std::uint8_t sound_control_ = 0; // F2h
  std::uint8_t eye_ = 0;           // FFF8h
  std::uint8_t eye_before_ = 0;    // in the last frame
  std::uint8_t eye_turns_ = 0;     // how often one eye has followed the other, up to kTurns
  std::uint8_t eye_rests_ = 0;     // frames since
  int tones_at_ = 0;               // in the frame, up to where they have been played
  std::array<bool, 2> light_seen_{};
  std::array<int, 2> gun_lines_{}; // which of its lines each gun looks at next
  bool soft_reset_ = false;
  bool start_ = false;     // the button for a pause, which on the Game Gear is called Start
  std::uint8_t rapid_ = 0; // two bits for each port's buttons
  std::uint8_t rapid_seen_ = 0;
  std::int64_t next_event_ = 0;

  std::size_t pause_button_ = 0;
  std::optional<std::size_t> soft_reset_button_;
  std::optional<std::size_t> rapid_button_;
  int volume_ = 75;
  int fm_volume_ = 75;
  sms::GearSocket socket_;
  sms::GearScreen screen_;
  Glasses glasses_ = Glasses::Left;
  std::array<std::vector<std::uint32_t>, 2> eyes_; // the last picture for each
  std::vector<std::uint32_t> both_;                // for red and cyan glasses
  bool composite_ = false;
  devices::RgbTelevision television_;
  const std::uint32_t* on_television_ = nullptr; // the picture there, or none

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"VRAM", vdp_.vram()};
  ByteSpanDomain colour_domain_{"Colour RAM", vdp_.colours()};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", cartridge_.ram()};
  ByteSpanDomain bios_domain_{"Console ROM", std::span<std::uint8_t>(bios_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

class SmsFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "sms",
        "",
        "Master System",
        "Sega Master System, Mark III and Game Gear",
        "Vitrine contributors",
        "Sega's console of 1985: the Mark III and the Japanese Master System with FM sound, the "
        "Master System and its successor of America and Europe, Samsung's Gam*Boys, and the Game Gear to hold in the "
        "hand.",
        "Sega",
        1985};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model.starts_with("gg"); }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return flat_screen(model) ? emu::LcdDots::Dark : emu::LcdDots::None;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kTones = "SN76489 in the video chip";
    static constexpr const char* kBoth = "SN76489 in the video chip, YM2413";
    static constexpr const char* kStereo = "SN76489 in the video chip, in stereo";
    static constexpr const char* kMemory = "8K, 16K for the picture";
    static constexpr const char* kNtscZ80 = "Zilog Z80A, 3.58 MHz";
    static constexpr const char* kPalZ80 = "Zilog Z80A, 3.55 MHz";
    static constexpr ModelParts kParts[] = {
        {"sms", kNtscZ80, "Sega 315-5124", kTones, kMemory, "cartridge, card"},
        {"sms_pal", kPalZ80, "Sega 315-5124", kTones, kMemory, "cartridge, card"},
        {"sms2", kNtscZ80, "Sega 315-5246", kTones, kMemory, "cartridge"},
        {"sms2_pal", kPalZ80, "Sega 315-5246", kTones, kMemory, "cartridge"},
        {"mark3", kNtscZ80, "Sega 315-5124", kBoth, kMemory, "cartridge, card"},
        {"sms_jp", kNtscZ80, "Sega 315-5124", kBoth, kMemory, "cartridge, card"},
        {"gamboy", kNtscZ80, "Sega 315-5124", kTones, kMemory, "cartridge, card"},
        {"gamboy2", kNtscZ80, "Sega 315-5246", kTones, kMemory, "cartridge"},
        {"gg", kNtscZ80, "Sega 315-5377, liquid crystal display", kStereo, kMemory, "cartridge"},
        {"gg_jp", kNtscZ80, "Sega 315-5377, liquid crystal display", kStereo, kMemory, "cartridge"}};
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum(
          "model", "Model",
          "America and Asia have 60 pictures a second, Europe 50, and some games are too fast or lose their "
          "last lines on the other. The Mark III and the Japanese Master System can have FM sound. The Game Gear takes "
          "Master System cartridges as well, as with its adaptor.",
          "sms", std::move(models));
      std::vector<SettingOption> bioses = {{"Own", "The model's usual one"},
                                           {"None", "None: start the cartridge at once"}};
      for (const Bios& bios : kBioses) {
        bioses.push_back({bios.value, bios.label});
      }
      schema.add_enum(
          "bios", "Console ROM",
          "What the console starts with: a check of the cartridge and Sega's screen, and in some a game "
          "that it plays without one. Without its file the cartridge starts at once. The Game Gear's is only in "
          "some of them: choose it to see it.",
          "Own", std::move(bioses));
      std::vector<SettingOption> devices;
      for (const auto& [value, label] : kDevices) {
        devices.push_back({value, label});
      }
      schema.add_enum("port1", "Controller 1",
                      "What is in the first controller port. The Game Gear always has its own pad.", "Automatic",
                      devices);
      schema.add_enum("port2", "Controller 2",
                      "What is in the second controller port. On the Game Gear a pad can be on the socket when a "
                      "Master System's cartridge is in.",
                      "Automatic", std::move(devices));
      schema.add_bool("fm", "FM sound",
                      "The Mark III's FM Sound Unit, and the chip in the Japanese Master System. Games that know it "
                      "play their music on it.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("glasses", "3-D Glasses",
                      "How the 3-D games look: one eye's picture without the flicker, both eyes' for red and cyan "
                      "glasses, or each in turns as on the television. Other games look the same with all of them.",
                      "Left",
                      {{"Off", "Not worn"},
                       {"Left", "The left eye's picture"},
                       {"Right", "The right eye's picture"},
                       {"Red", "Both, for red and cyan glasses"}});
      schema.add_enum("signal", "Signal",
                      "The picture as the console makes it, or as a television shows it by the aerial or video lead: "
                      "colours smear a little, and fine patterns blend into the shades that some games draw with them.",
                      "Clean", {{"Clean", "Clean"}, {"Composite", "Composite (a TV)"}});
      schema.add_bool(
          "slow_lcd", "Slow LCD",
          "The Game Gear's screen is slow: each picture is seen together with the one before it. Games that "
          "show things in every other picture have them flicker without this.",
          false);
      schema.add_int("volume", "Volume", "The tone generator's.", 75, 0, 100);
      schema.add_int("fm_volume", "FM volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const Bios& bios : kBioses) {
        all.push_back({bios.id,
                       std::string("Console ROM: ") + bios.label,
                       false,
                       {{bios.sha1, bios.size, bios.file, KnownDump::Status::Ideal}}});
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 B1", "Z, Mouse Left, Pad1 A"},
            {"P1 B2", "X, Mouse Right, Pad1 B"},
            {"P2 Up", "Pad2 Up, Pad2 LStickUp"},
            {"P2 Down", "Pad2 Down, Pad2 LStickDown"},
            {"P2 Left", "Pad2 Left, Pad2 LStickLeft"},
            {"P2 Right", "Pad2 Right, Pad2 LStickRight"},
            {"P2 B1", "Pad2 A"},
            {"P2 B2", "Pad2 B"},
            {"Pause", "Return, Pad1 Start"},
            {"Start", "Return, Pad1 Start"},
            {"Console Reset", "Backspace, Pad1 Back"},
            {"Rapid", "C, Pad1 Y"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& sms_factory() {
  static const SmsFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
