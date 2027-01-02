// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/display.c (the panels' colours)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// Nintendo's Game Boy of 1989, the Game Boy Pocket, the Game Boy Light and the Game Boy Color: a panel, eight buttons
// and a cartridge round one chip (devices/soc/game_boy).
//
//   0000h  the cartridge's ROM, its upper half in banks; the console's first program over it until it is done
//   8000h  8K for the picture, twice in the Color
//   A000h  the cartridge's RAM
//   C000h  8K of RAM; in the Color 32K, the upper half in banks
//   FE00h  the objects
//   FF00h  the chip's registers, 127 bytes of RAM and the interrupts' enable
//
// See docs/gameboy.md.

#include "cores/gameboy/gameboy.h"

#include "common/sha1.h"
#include "cores/gameboy/debug.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/printer/game_boy_printer/game_boy_printer.h"
#include "devices/soc/game_boy/cartridge.h"
#include "devices/soc/game_boy/game_boy_chip.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using Chip = devices::GameBoyChip;
using devices::GameBoyCartridge;

constexpr int kClockHz = 4'194'304;
constexpr int kTicksPerCycle = 2;
constexpr int kFrameCycles = Chip::kTicksPerFrame / kTicksPerCycle;
constexpr std::size_t kSmallBootRom = 0x100;
constexpr std::size_t kColorBootRom = 0x900;

struct Model {
  const char* value;
  const char* name;
  Chip::Model chip;
  const char* boot_rom;
  std::size_t boot_rom_size;
  int speed;                          // of the panel: sixteenths of the way that a dot goes in a picture
  std::array<std::uint32_t, 5> greys; // from the lightest, and the panel when it is off
};
constexpr std::array<Model, 4> kModels = {
    {{"dmg",
      "Game Boy",
      Chip::Model::Dmg,
      "gameboy.dmg_boot",
      kSmallBootRom,
      8,
      {0xFFC6DE8C, 0xFF84A563, 0xFF396139, 0xFF081810, 0xFFD2E6A6}},
     {"pocket",
      "Game Boy Pocket",
      Chip::Model::Pocket,
      "gameboy.mgb_boot",
      kSmallBootRom,
      10,
      {0xFFC2CE93, 0xFF818D66, 0xFF3A4C3A, 0xFF07100E, 0xFFCFDAAC}},
     {"light",
      "Game Boy Light",
      Chip::Model::Pocket,
      "gameboy.mgb_boot",
      kSmallBootRom,
      10,
      {0xFF7FE2C3, 0xFF56B495, 0xFF357862, 0xFF0A1C15, 0xFF91EAD0}},
     {"color", "Game Boy Color", Chip::Model::Color, "gameboy.cgb_boot", kColorBootRom, 12, {}}}};

const Model& find_model(std::string_view value) {
  const auto model = std::ranges::find_if(kModels, [&](const Model& each) { return value == each.value; });
  return model == kModels.end() ? kModels.front() : *model;
}

struct Button {
  const char* control;
  Chip::Key key;
};
constexpr std::array<Button, Chip::kKeys> kButtons = {{{"P1 Up", Chip::kUp},
                                                       {"P1 Down", Chip::kDown},
                                                       {"P1 Left", Chip::kLeft},
                                                       {"P1 Right", Chip::kRight},
                                                       {"P1 Select", Chip::kSelect},
                                                       {"P1 Start", Chip::kStart},
                                                       {"P1 B", Chip::kB},
                                                       {"P1 A", Chip::kA}}};

constexpr std::array<const char*, 4> kTiltButtons = {"Tilt Left", "Tilt Right", "Tilt Up", "Tilt Down"};

constexpr std::uint32_t kOpaque = 0xFF000000;
constexpr std::uint32_t rgb(unsigned red, unsigned green, unsigned blue) {
  return kOpaque | red << 16 | green << 8 | blue;
}

unsigned square_root(unsigned value) { // the nearest
  unsigned root = 0;
  while ((root + 1) * (root + 1) <= value) {
    ++root;
  }
  return value - root * root > root ? root + 1 : root;
}

// The colours that the Color offers for an older game, and what is held under its logo to have them.
struct Palette {
  const char* value;
  const char* name;
  std::uint8_t combination;
};
constexpr const char* kOwnPanel = "panel";
constexpr const char* kByGame = "game";
constexpr std::array<Palette, 12> kPalettes = {{{"brown", "Brown (Up)", 5},
                                                {"red", "Red (Up and A)", 43},
                                                {"dark_brown", "Dark brown (Up and B)", 28},
                                                {"blue", "Blue (Left)", 48},
                                                {"dark_blue", "Dark blue (Left and A)", 40},
                                                {"grey", "Grey (Left and B)", 7},
                                                {"pastel", "Pastel (Down)", 8},
                                                {"orange", "Orange (Down and A)", 3},
                                                {"yellow", "Yellow (Down and B)", 49},
                                                {"green", "Green (Right)", 1},
                                                {"dark_green", "Dark green (Right and A)", 0},
                                                {"reverse", "Reversed (Right and B)", 6}}};

// What the Color's panel makes of fifteen bits: a curve for each colour, and some of the blue in the green.
std::vector<std::uint32_t> panel_colors(bool as_on_panel) {
  constexpr unsigned kLevels = 32;
  constexpr std::array<std::uint8_t, kLevels> kCurve = {0,   6,   12,  20,  28,  36,  45,  56,  66,  76,  88,
                                                        100, 113, 125, 137, 149, 161, 172, 182, 192, 202, 210,
                                                        218, 225, 232, 238, 243, 247, 250, 252, 254, 255};
  std::vector<std::uint32_t> colors(std::size_t{kLevels} * kLevels * kLevels);
  for (unsigned value = 0; value < colors.size(); ++value) {
    const unsigned red = value % kLevels;
    const unsigned green = value / kLevels % kLevels;
    const unsigned blue = value / (kLevels * kLevels);
    if (as_on_panel) {
      const unsigned light = kCurve[green];
      const unsigned dark = kCurve[blue];
      colors[value] = rgb(kCurve[red], square_root((light * light * 3 + dark * dark) / 4), dark);
    } else {
      const auto full = [](unsigned level) { return level << 3 | level >> 2; };
      colors[value] = rgb(full(red), full(green), full(blue));
    }
  }
  return colors;
}

// The printer at the end of the cable: each picture that it finishes is given to the host in greys.
class PrinterOnCable final : public Chip::Link, public emu::Printer {
public:
  PrinterOnCable() {
    pixels_.reserve(std::size_t{devices::GameBoyPrinter::kWidth} * devices::GameBoyPrinter::kMostRows);
  }

  bool exchange(bool out) override { return device_.exchange(out); }

  void begin_frame() { pixels_.clear(); }
  void end_frame(int cycles) {
    device_.begin_frame();
    device_.run(cycles);
    for (const std::uint8_t dot : device_.picture()) {
      constexpr std::array<std::uint32_t, 4> kGreys{rgb(255, 255, 255), rgb(170, 170, 170), rgb(85, 85, 85),
                                                    rgb(0, 0, 0)};
      pixels_.push_back(kGreys[dot & 3]);
    }
  }
  void sync_state(StateArchive& archive) { device_.sync_state(archive); }

  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return {}; }
  [[nodiscard]] bool prints_pictures() const override { return true; }
  [[nodiscard]] PrintedPicture printed_picture() const override {
    constexpr int kWidth = devices::GameBoyPrinter::kWidth;
    return pixels_.empty() ? PrintedPicture{}
                           : PrintedPicture{pixels_.data(), kWidth, static_cast<int>(pixels_.size()) / kWidth};
  }

private:
  devices::GameBoyPrinter device_{kClockHz};
  std::vector<std::uint32_t> pixels_;
};

class Console final : public MachineBase, public Vibration {
public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, kClockHz, kFrameCycles), model_(model), chip_(model.chip, cartridge_, synth_),
        pixels_(static_cast<std::size_t>(Chip::kWidth) * Chip::kHeight, kOpaque),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"gb", "gbc", "sgb", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { GameBoyCartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(chip_, clock_), bus_([this](std::uint16_t address) { return chip_.peek(address); },
                                    [this](std::uint16_t address, std::uint8_t value) { chip_.poke(address, value); }),
        ram_domain_("RAM", chip_.ram()), video_ram_domain_("Video RAM", chip_.video_ram()),
        oam_domain_("OAM", chip_.oam()), high_ram_domain_("High RAM", chip_.high_ram()) {
    if (params.sync_settings.get_bool("boot_rom") && params.firmware) {
      if (const auto rom = params.firmware(model.boot_rom); rom && rom->size() == model.boot_rom_size) {
        chip_.set_boot_rom(*rom);
      }
    }
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      buttons_[index] = controller_.add_button(kButtons[index].control, "Controls");
    }
    const auto add_tilt = [this](const char* name) {
      return controller_.add_axis(name, {-GameBoyCartridge::kLevel, GameBoyCartridge::kLevel, 0}, "Tilt");
    };
    tilt_ = {add_tilt("Tilt X"), add_tilt("Tilt Y")};
    for (std::size_t index = 0; index < kTiltButtons.size(); ++index) {
      tilt_buttons_[index] = controller_.add_button(kTiltButtons[index], "Tilt");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_ram_domain_);
    add_domain(oam_domain_);
    add_domain(high_ram_domain_);
    add_domain(cartridge_domain_);
    add_domain(cartridge_ram_domain_);
    offer<MediaBay>(bay_);
    offer<Vibration>(*this);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    if (params.sync_settings.get_string("link") == "printer") {
      printer_ = std::make_unique<PrinterOnCable>();
      chip_.set_link(printer_.get());
      offer<emu::Printer>(*printer_);
    }
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  std::span<const Motors> motors() const override { return motors_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    chip_.begin_sound_frame(frame_cycle_ * kTicksPerCycle);
    begin_frame(input);
    if (printer_) {
      printer_->begin_frame();
    }
    chip_.set_keys(keys(input));
    tilt(input);
    int motor_cycles = 0; // games switch it on and off within a frame for less than its full strength
    while (frame_cycle_ < kFrameCycles) {
      if (!chip_.waits()) {
        debug_.instruction(chip_.reg(Chip::kPC), chip_.interrupted());
      }
      half_cycles_ += chip_.step();
      motor_cycles += cartridge_.motor_runs() ? half_cycles_ / kTicksPerCycle : 0;
      advance_clock(half_cycles_ / kTicksPerCycle);
      half_cycles_ %= kTicksPerCycle;
      for (const Chip::Access& access : chip_.accesses()) {
        tell_debugger(access);
      }
    }
    motors_[0].strong = std::min(1.0f, static_cast<float>(motor_cycles) / static_cast<float>(kFrameCycles));
    chip_.finish_sound();
    if (printer_) {
      printer_->end_frame(kFrameCycles);
    }
    polled_ = chip_.take_polled();
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), Chip::kWidth, Chip::kHeight, Chip::kWidth, Chip::kWidth, Chip::kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    chip_.set_volume(static_cast<int>(settings.get_int("volume")));
    slow_ = settings.get_bool("slow_lcd");
    colors_ = panel_colors(model_.chip == Chip::Model::Color && settings.get_bool("panel_colors"));
    palette_ = settings.get_string("palette");
    choose_shades();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("gameboy", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      chip_.sync_state(archive);
      archive.sync("half_cycles", half_cycles_);
      archive.sync_array("tilted", std::span(tilted_));
      archive.sync_array("pixels", std::span(pixels_));
      if (printer_) {
        printer_->sync_state(archive);
      }
    });
  }

private:
  // A Game Boy has a switch for its power and nothing else.
  void power_on() override {
    constexpr std::uint32_t kSeed = 0;
    cartridge_.power_on();
    chip_.power_on(kSeed);
  }
  void reset_line() override { power_on(); }

  void insert(std::span<const std::uint8_t> image) {
    batteries_.remove();
    cartridge_.remove();
    if (!image.empty()) {
      cartridge_.insert(image);
      if (cartridge_.has_battery() && !cartridge_.battery_memory().empty()) {
        batteries_.insert(sha1_hex(std::as_bytes(image)), cartridge_.battery_memory());
      }
    }
    choose_shades();
    cartridge_domain_.rebind(cartridge_.rom());
    cartridge_ram_domain_.rebind(cartridge_.battery_memory());
  }

  [[nodiscard]] unsigned keys(const InputFrame& input) const {
    constexpr unsigned kAcross = 1U << Chip::kLeft | 1U << Chip::kRight;
    constexpr unsigned kUpright = 1U << Chip::kUp | 1U << Chip::kDown;
    unsigned held = 0;
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      if (input.pressed(buttons_[index])) {
        held |= 1U << kButtons[index].key;
      }
    }
    // The cross rocks: it can't be down on both sides.
    for (const unsigned both : {kAcross, kUpright}) {
      if ((held & both) == both) {
        held &= ~both;
      }
    }
    return held;
  }

  // Buttons turn the console bit by bit, and it comes back when they are let go.
  void tilt(const InputFrame& input) {
    constexpr int kFurthest = 50;
    constexpr int kStep = 5;
    std::array<int, 2> now{};
    for (std::size_t axis = 0; axis < now.size(); ++axis) {
      const int wanted = (input.pressed(tilt_buttons_[axis * 2 + 1]) ? kFurthest : 0) -
                         (input.pressed(tilt_buttons_[axis * 2]) ? kFurthest : 0);
      tilted_[axis] += std::clamp(wanted - tilted_[axis], -kStep, kStep);
      now[axis] =
          std::clamp(tilted_[axis] + input.axis(tilt_[axis]), -GameBoyCartridge::kLevel, GameBoyCartridge::kLevel);
    }
    cartridge_.set_tilt(now[0], now[1]);
  }

  void tell_debugger(const Chip::Access& access) {
    constexpr std::uint16_t kRegisters = 0xFF00;
    constexpr std::uint16_t kHighRam = 0xFF80;
    if (access.address >= kRegisters && access.address < kHighRam) {
      if (access.write) {
        debug_.port_write(access.address, access.value);
      }
    } else {
      debug_.ram_access(access.address, access.write);
    }
  }

  // ---- the panel, whose dots take some pictures to follow ----
  [[nodiscard]] std::uint32_t color_of(std::uint16_t value) const {
    if (model_.chip == Chip::Model::Color) {
      constexpr std::uint16_t kWhite = 0x7FFF;
      return colors_[value == Chip::kPanelOff ? kWhite : value & kWhite];
    }
    return value == Chip::kPanelOff ? panel_off_ : shades_[value % shades_.size()];
  }
  // What the first Game Boys show: the panel's own greys, or the Color's colours for an older game.
  void choose_shades() {
    if (model_.chip == Chip::Model::Color) {
      return;
    }
    if (palette_ == kOwnPanel) {
      for (std::size_t at = 0; at < shades_.size(); ++at) {
        shades_[at] = model_.greys[at & 3U];
      }
      panel_off_ = model_.greys.back();
      return;
    }
    const auto chosen =
        std::ranges::find_if(kPalettes, [&](const Palette& each) { return palette_ == each.value; });
    const Chip::OldGameColors colors =
        chosen == kPalettes.end() ? chip_.old_game_colors() : Chip::old_game_colors(chosen->combination);
    std::ranges::transform(colors, shades_.begin(), [&](std::uint16_t color) { return colors_[color]; });
    panel_off_ = shades_.front();
  }
  void draw() {
    const auto& picture = chip_.picture();
    for (std::size_t at = 0; at < pixels_.size(); ++at) {
      const std::uint32_t wanted = color_of(picture[at]);
      pixels_[at] = slow_ ? slow_dot(pixels_[at], wanted, model_.speed) : wanted;
    }
  }

  const Model& model_;
  GameBoyCartridge cartridge_;
  Chip chip_;
  CartridgeBatteries batteries_{"GameBoy-cartridges"};
  std::vector<std::uint32_t> colors_; // of the Color's fifteen bits
  std::string palette_ = kOwnPanel;
  std::array<std::uint32_t, 16> shades_{}; // the background's, the first objects' and the second objects'
  std::uint32_t panel_off_ = kOpaque;
  std::vector<std::uint32_t> pixels_;
  std::array<std::size_t, kButtons.size()> buttons_{};
  std::array<std::size_t, 2> tilt_{};
  std::array<std::size_t, kTiltButtons.size()> tilt_buttons_{};
  std::array<int, 2> tilted_{};
  std::unique_ptr<PrinterOnCable> printer_; // or nothing at the end of the cable
  int half_cycles_ = 0;
  bool slow_ = true;
  std::array<Motors, 1> motors_{};

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  gameboy::Debug debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain video_ram_domain_;
  ByteSpanDomain oam_domain_;
  ByteSpanDomain high_ram_domain_;
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", std::span<std::uint8_t>{}};
};

class GameBoyFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"gameboy",
                                "",
                                "Game Boy",
                                "Nintendo Game Boy and Game Boy Color",
                                "Vitrine contributors",
                                "Nintendo's handheld of 1989, the smaller Game Boy Pocket, the Game Boy Light with its "
                                "lit panel, and the Game Boy Color.",
                                "Nintendo",
                                1989};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return model == "color" ? emu::LcdDots::Dark : emu::LcdDots::Light;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kProcessor = "Sharp SM83, 4.19 MHz";
    static constexpr const char* kPanel = "liquid crystal display of 160 by 144 dots, 4 greys";
    static constexpr const char* kSound = "2 pulses, 4-bit samples and noise, in stereo";
    static constexpr const char* kMemory = "8K, 8K for the picture";
    static constexpr ModelParts kParts[] = {{"dmg", kProcessor, kPanel, kSound, kMemory, "cartridge"},
                                            {"pocket", kProcessor, kPanel, kSound, kMemory, "cartridge"},
                                            {"light", kProcessor, kPanel, kSound, kMemory, "cartridge"},
                                            {"color", "Sharp SM83, 4.19 or 8.39 MHz",
                                             "liquid crystal display of 160 by 144 dots, 32768 colours", kSound,
                                             "32K, 16K for the picture", "cartridge"}};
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
          "The Color takes the older games as well and gives them colours. Its own games mostly don't start "
          "on the others. The Pocket and the Light have a clearer panel.",
          "dmg", std::move(models));
      schema.add_bool("boot_rom", "Start-up",
                      "Start with the console's own program, which shows the logo. It needs that model's ROM file; "
                      "without it the game starts at once.",
                      true);
      schema.add_enum("link", "Link cable",
                      "The Game Boy Printer prints what a game sends it: each picture is saved as a PNG file in the "
                      "folder userdata/printer.",
                      "none", {{"none", "Nothing"}, {"printer", "Game Boy Printer"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("slow_lcd", "Slow LCD",
                      "The panels are slow, the first Game Boy's most of all: what moves leaves a trail. Games that "
                      "show something in every other picture to make it look transparent flicker without this.",
                      true);
      schema.add_bool("panel_colors", "Colours as on the panel",
                      "The Game Boy Color's panel is paler than a monitor, and its games are drawn for it. Off shows "
                      "the numbers as they are.",
                      true);
      std::vector<SettingOption> palettes = {{kOwnPanel, "The panel's own"},
                                             {kByGame, "As the Color chooses for the game"}};
      for (const Palette& palette : kPalettes) {
        palettes.push_back({palette.value, palette.name});
      }
      schema.add_enum(
          "palette", "Colours",
          "The Game Boy Color gives older games colours, by their title or by the buttons held at the start. "
          "This gives the other models the same ones.",
          kOwnPanel, std::move(palettes));
      schema.for_models({"dmg", "pocket", "light"});
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"gameboy.dmg_boot",
         "Boot ROM: Game Boy",
         false,
         {{"4ed31ec6b0b175bb109c0eb5fd3d193da823339f", kSmallBootRom, "dmg_boot.bin", KnownDump::Status::Ideal}}},
        {"gameboy.mgb_boot",
         "Boot ROM: Game Boy Pocket and Light",
         false,
         {{"4e68f9da03c310e84c523654b9026e51f26ce7f0", kSmallBootRom, "mgb_boot.bin", KnownDump::Status::Ideal}}},
        {"gameboy.cgb_boot",
         "Boot ROM: Game Boy Color",
         false,
         {{"1293d68bf9643bc4f36954c1e80e38f39864528d", kColorBootRom, "cgb_boot.bin", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "X, Pad1 A"},
            {"P1 B", "Z, Pad1 X, Pad1 B"},
            {"P1 Select", "Backspace, Pad1 Back"},
            {"P1 Start", "Return, Pad1 Start"},
            {"Tilt Left", "J, Pad1 RStickLeft"},
            {"Tilt Right", "L, Pad1 RStickRight"},
            {"Tilt Up", "I, Pad1 RStickUp"},
            {"Tilt Down", "K, Pad1 RStickDown"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& gameboy_factory() {
  static const GameBoyFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
