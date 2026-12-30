// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Bandai's WonderSwan of 1999, the WonderSwan Color of 2000 and the SwanCrystal of 2002: one chip at 3.072 MHz, a
// screen that is held level or upright, and cartridges.
//
//   00000h  the chip's 16K, or 64K while a later one shows colours
//   10000h  a cartridge's RAM, in banks
//   20000h  a bank of its ROM, and another at 30000h
//   40000h  the rest of its ROM, which ends at the top with the header, where the processor starts
//
// See docs/wonderswan.md.

#include "cores/wonderswan/wonderswan.h"

#include "common/sha1.h"
#include "cores/shared/calendar.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "cores/shared/x86_debug.h"
#include "cores/wonderswan/cartridge.h"
#include "devices/soc/aswan/aswan.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::AswanKind;
using devices::AswanSound;
using devices::AswanVideo;
using wonderswan::Cartridge;

struct Model {
  const char* value;
  const char* name;
  AswanKind kind;
  const char* boot_rom;
  std::size_t boot_size;
  std::string_view owner; // what the console's EEPROM comes with
  int panel_speed;        // sixteenths of its way that a dot goes in a picture
};
constexpr std::size_t kFirstBoot = 0x1000, kLaterBoot = 0x2000;
constexpr std::array<Model, 3> kModels = {
    {{"wonderswan", "WonderSwan", AswanKind::Aswan, "wonderswan.boot", kFirstBoot, "WONDERSWAN", 9},
     {"color", "WonderSwan Color", AswanKind::Sphinx, "wonderswan.color_boot", kLaterBoot, "WONDERSWANCOLOR", 11},
     {"crystal", "SwanCrystal", AswanKind::Sphinx2, "wonderswan.crystal_boot", kLaterBoot, "SWANCRYSTAL", 15}}};

const Model& model_of(const std::string& value) {
  const auto found =
      std::find_if(kModels.begin(), kModels.end(), [&](const Model& model) { return model.value == value; });
  return found != kModels.end() ? *found : kModels[1];
}

struct Contact {
  const char* control;
  const char* binding;
};
// Two rings of four keys, of which the lower one is under the thumb with the console held level, and the upper one with
// the console upright.
constexpr std::array<Contact, 12> kContacts = {{{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
                                                {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
                                                {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
                                                {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
                                                {"P1 Second Up", "I, Pad1 RStickUp, Pad1 Y"},
                                                {"P1 Second Right", "L, Pad1 RStickRight, Pad1 RB"},
                                                {"P1 Second Down", "K, Pad1 RStickDown, Pad1 X"},
                                                {"P1 Second Left", "J, Pad1 RStickLeft, Pad1 LB"},
                                                {"P1 Start", "Return, Pad1 Start"},
                                                {"P1 A", "X, Pad1 B"},
                                                {"P1 B", "Z, Pad1 A"},
                                                {"P1 Sound", "Backspace, Pad1 Back"}}};
constexpr unsigned kSecond = 4, kButtons = 8, kSoundButton = 11;

constexpr int kFrameClocks = AswanVideo::kLineClocks * AswanVideo::kLines;
constexpr std::size_t kDots = AswanVideo::kDots;
constexpr std::uint32_t kOpaque = 0xFF000000;

// The processor's megabyte as it sees it.
class AddressSpace final : public MemoryDomain {
public:
  static constexpr std::uint32_t kSize = 0x100000;
  using Peek = std::function<std::uint8_t(std::uint32_t)>;
  using Poke = std::function<void(std::uint32_t, std::uint8_t)>;

  AddressSpace(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return kSize; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint32_t>(address % kSize));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    poke_(static_cast<std::uint32_t>(address % kSize), value);
  }

private:
  Peek peek_;
  Poke poke_;
};

class Console final : public MachineBase {
  using Chip = devices::Aswan<Console>;

public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, Chip::kClockHz, kFrameClocks), model_(model),
        held_(params.sync_settings.get_string("held")), chip_(*this, model.kind),
        eeprom_(model.kind == AswanKind::Aswan ? Chip::kSmallEeprom : Chip::kEeprom, 0),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"ws", "wsc", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { Cartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(
            chip_.cpu(), [this](std::uint32_t address) { return chip_.look(address); }, devices::X86Isa::k80186,
            "V30MZ"),
        bus_([this](std::uint32_t address) { return chip_.look(address); },
             [this](std::uint32_t address, std::uint8_t value) { chip_.v30mz_write(address, value); }) {
    if (params.sync_settings.get_bool("boot_rom") && params.firmware) {
      auto rom = params.firmware(model.boot_rom);
      if (!rom && model.kind == AswanKind::Sphinx2) {
        rom = params.firmware("wonderswan.color_boot"); // the Color's starts the SwanCrystal as well
      }
      if (rom && rom->size() == model.boot_size) {
        chip_.set_boot_rom(*rom);
      }
    }
    clock_start_ = Calendar::from_text(params.sync_settings.get_string("clock_start")).value_or(Calendar{});
    if (clock_start_.year < kFirstYear) {
      throw std::runtime_error("The WonderSwan's clock setting must be a date and time from 2000: "
                               "YYYY-MM-DD HH:MM:SS.");
    }
    chip_.set_headphones(params.sync_settings.get_bool("headphones"));
    chip_.set_eeprom(eeprom_);
    make_factory_eeprom();
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      contacts_[index] = controller_.add_button(kContacts[index].control, "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(eeprom_domain_);
    add_domain(rom_domain_);
    add_domain(kept_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({});
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    chip_.set_keys(keys(input));
    const bool sound = input.pressed(contacts_[kSoundButton]);
    if (sound && !sound_held_) {
      chip_.press_volume();
    }
    sound_held_ = sound;
    do {
      if (chip_.cpu().at_instruction()) {
        debug_.instruction(std::exchange(entered_, false));
      }
      entered_ = chip_.step() || entered_;
    } while (!chip_.take_picture());
    constexpr std::uint8_t kUpright = 0x02, kLevel = 0x04;
    const std::uint8_t segments = chip_.video().segments();
    upright_ = (segments & kLevel) == 0 && (upright_ || (segments & kUpright) != 0);
    take_picture();
    turn();
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = AswanVideo::kWidth, kHeight = AswanVideo::kHeight;
    if (upright()) {
      return {turned_.data(), kHeight, kWidth, kHeight, kHeight, kWidth};
    }
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    slow_ = settings.get_bool("slow_lcd");
    make_colours(settings.get_bool("lcd_colours"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("wonderswan", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      chip_.sync_state(archive);
      cartridge_.sync_state(archive);
      archive.sync_array("eeprom", std::span(eeprom_));
      archive.sync("upright", upright_);
      archive.sync("sound_held", sound_held_);
      archive.sync("left", level_.left);
      archive.sync("right", level_.right);
      archive.sync_array("pixels", std::span(pixels_));
    });
    if (archive.is_reading()) {
      turn();
    }
  }

  // ---- the chip's side (devices::Aswan) ----
  std::uint8_t aswan_read(std::uint32_t address, bool wide) { return cartridge_.read(address, wide); }
  void aswan_write(std::uint32_t address, std::uint8_t value) { cartridge_.write(address, value); }
  std::uint8_t aswan_in(unsigned port) { return cartridge_.in(port, chip_.clocks()); }
  void aswan_out(unsigned port, std::uint8_t value) {
    debug_.port_write(static_cast<std::uint16_t>(port), value);
    cartridge_.out(port, value, chip_.clocks());
  }
  [[nodiscard]] bool aswan_interrupt() const { return cartridge_.interrupt(); }
  void aswan_clock() {
    advance_clock(1);
    cartridge_.clock();
  }
  void aswan_sound(AswanSound::Level sample) {
    constexpr int kWhole = 100;
    const AswanSound::Level level{sample.left * volume_ / kWhole, sample.right * volume_ / kWhole};
    if (level.left != level_.left || level.right != level_.right) {
      synth_.add_delta(static_cast<std::uint32_t>(frame_cycle_), level.left - level_.left, level.right - level_.right);
      level_ = level;
    }
  }
  void aswan_polled() { polled_ = true; }

private:
  static constexpr int kFirstYear = 2000;

  // ---- power ----
  void power_on() override {
    constexpr std::size_t kStart = 6, kGame = 3; // of the header: whose game it is, and which
    constexpr std::size_t kNoted = 0x76, kNotedInColour = 0x80;
    cartridge_.power_on();
    cartridge_.calendar().power_on();
    cartridge_.calendar().set_time(clock_start_.year, clock_start_.month, clock_start_.day, clock_start_.weekday,
                                   clock_start_.hour, clock_start_.minute, clock_start_.second);
    upright_ = cartridge_.header().upright;
    entered_ = false;
    chip_.power_on(cartridge_.header().wide);
    if (cartridge_.present() && chip_.started()) { // the console's program would have written this down
      const auto game = cartridge_.header_bytes().subspan(kStart, kGame);
      std::ranges::copy(game, eeprom_.begin() + kNoted);
      if (chip_.later() && cartridge_.header().colour) {
        std::ranges::copy(game, eeprom_.begin() + kNotedInColour);
      }
    }
  }
  // The console has a switch for its power and nothing else.
  void reset_line() override { power_on(); }

  // The owner's name is one that the maker put there, in the console's own letters.
  void make_factory_eeprom() {
    constexpr std::size_t kName = 0x60, kSoundSetting = 0x83;
    constexpr int kLetters = 'A' - 11;
    for (std::size_t index = 0; index < model_.owner.size(); ++index) {
      eeprom_[kName + index] = static_cast<std::uint8_t>(model_.owner[index] - kLetters);
    }
    if (chip_.later()) {
      eeprom_[kSoundSetting] = 3; // the loudest
    }
    factory_eeprom_ = eeprom_;
  }

  void insert(std::span<const std::uint8_t> image) {
    batteries_.remove();
    cartridge_.remove();
    if (!image.empty()) {
      cartridge_.insert(image);
      if (const auto kept = cartridge_.kept(); !kept.empty()) {
        const std::string sha1 = sha1_hex(std::as_bytes(image));
        if (cartridge_.has_flash()) {
          batteries_.add(sha1, kept, std::vector<std::uint8_t>(kept.begin(), kept.end()));
        } else {
          batteries_.add(sha1, kept);
        }
      }
    }
    batteries_.add(std::string("console ") + model_.value, eeprom_, factory_eeprom_);
    rom_domain_.rebind(cartridge_.rom());
    kept_domain_.rebind(cartridge_.kept());
  }

  // ---- the player ----
  [[nodiscard]] bool upright() const { return held_ == "upright" || (held_ != "level" && upright_); }
  // Upright, the console's right side is at the top: its keys for right are the player's for up.
  [[nodiscard]] std::uint16_t keys(const InputFrame& input) const {
    constexpr unsigned kRing = 4;
    const bool turned = upright();
    unsigned bits = 0;
    for (unsigned index = 0; index < kButtons; ++index) {
      if (!input.pressed(contacts_[index])) {
        continue;
      }
      const unsigned way = turned ? (index + 1) % kRing : index % kRing;
      const bool lower = (index < kSecond) != turned;
      bits |= 1U << (way + (lower ? kRing : 0));
    }
    constexpr unsigned kStart = 0x200;
    for (unsigned index = kButtons; index < kSoundButton; ++index) {
      if (input.pressed(contacts_[index])) {
        bits |= kStart << (index - kButtons);
      }
    }
    return static_cast<std::uint16_t>(bits);
  }

  // ---- the panel ----
  void make_colours(bool as_panel) {
    // What the first one's shades look like, from the darkest.
    constexpr std::array<std::uint32_t, 16> kShades = {0x2B2B26, 0x5F5E56, 0x737168, 0x827F76, 0x8E8B81, 0x98958B,
                                                       0xA29F94, 0xABA79C, 0xB3AFA3, 0xBAB6AA, 0xC1BDB0, 0xC8C3B7,
                                                       0xCECABC, 0xD4CFC2, 0xDAD5C7, 0xE0DBCD};
    for (std::size_t value = 0; value < colours_.size(); ++value) {
      const auto red = static_cast<std::uint32_t>(value >> 8);
      const auto green = static_cast<std::uint32_t>(value >> 4 & 15);
      const auto blue = static_cast<std::uint32_t>(value & 15);
      if (!as_panel) {
        colours_[value] = kOpaque | (red << 16 | green << 8 | blue) * 0x11;
      } else if (!chip_.later()) {
        colours_[value] = kOpaque | kShades[green];
      } else { // each lets some of the others' light through
        colours_[value] = kOpaque | (red * 13 + green * 2 + blue) << 16 | (green * 12 + blue * 4) << 8 |
                          (red * 3 + green * 2 + blue * 11);
      }
    }
  }
  void take_picture() {
    const auto picture = chip_.video().picture();
    for (std::size_t dot = 0; dot < kDots; ++dot) {
      const std::uint32_t wanted = colours_[picture[dot]];
      pixels_[dot] = slow_ ? slow_dot(pixels_[dot], wanted, model_.panel_speed) : wanted;
    }
  }
  void turn() {
    if (!upright()) {
      return;
    }
    constexpr std::size_t kWidth = AswanVideo::kWidth, kHeight = AswanVideo::kHeight;
    for (std::size_t y = 0; y < kHeight; ++y) {
      for (std::size_t x = 0; x < kWidth; ++x) {
        turned_[(kWidth - 1 - x) * kHeight + y] = pixels_[y * kWidth + x];
      }
    }
  }

  const Model& model_;
  const std::string held_;
  Calendar clock_start_;
  Cartridge cartridge_;
  Chip chip_;
  std::vector<std::uint8_t> eeprom_;
  std::vector<std::uint8_t> factory_eeprom_;
  bool upright_ = false;
  bool sound_held_ = false;
  bool entered_ = false; // an interrupt, for the debugger
  AswanSound::Level level_{};

  std::array<std::size_t, kContacts.size()> contacts_{};
  int volume_ = 75;
  bool slow_ = true;
  std::array<std::uint32_t, 4096> colours_{};
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(kDots, kOpaque);
  std::vector<std::uint32_t> turned_ = std::vector<std::uint32_t>(kDots, kOpaque);

  CartridgeBatteries batteries_{"WonderSwan-cartridges"};
  ImageSlot cartridge_slot_;
  SlotBay bay_;
  X86Debug<Chip::Cpu> debug_;
  AddressSpace bus_;
  ByteSpanDomain ram_domain_{"RAM", chip_.ram()};
  ByteSpanDomain eeprom_domain_{"EEPROM", std::span<std::uint8_t>(eeprom_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain kept_domain_{"Cartridge's memory", std::span<std::uint8_t>{}};
};

class WonderSwanFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "wonderswan",
        "",
        "WonderSwan",
        "Bandai WonderSwan, WonderSwan Color and SwanCrystal",
        "Vitrine contributors",
        "Bandai's handheld of 1999, which Gunpei Yokoi's Koto designed, and its two successors in colour. Some games "
        "are played with it held upright.",
        "Bandai",
        1999};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return model == "color" || model == "crystal" ? emu::LcdDots::Dark : emu::LcdDots::Light;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kCpu = "NEC V30MZ, 3.072 MHz";
    static constexpr const char* kSound = "4 wave channels, of which one takes samples, one slides and one is noise";
    static constexpr const char* kLater = "4 wave channels with samples, a slide and noise, and a voice for headphones";
    static constexpr ModelParts kParts[] = {
        {"wonderswan", kCpu, "ASWAN; liquid crystal display of 224 by 144 dots in 8 of 16 greys", kSound,
         "16K, 128 bytes of EEPROM", "cartridge"},
        {"color", kCpu, "SPHINX; liquid crystal display of 224 by 144 dots, 241 of 4096 colours", kLater,
         "64K, 2K of EEPROM", "cartridge"},
        {"crystal", kCpu, "SPHINX2; thin-film display of 224 by 144 dots, 241 of 4096 colours", kLater,
         "64K, 2K of EEPROM", "cartridge"}};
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
      schema.add_enum("model", "Model",
                      "The two later ones play everything. The first shows greys, and doesn't play the games that are "
                      "for the Color only.",
                      "color", std::move(models));
      schema.add_bool("boot_rom", "Start-up",
                      "Start with the console's own program, which needs its ROM file. Without it the game starts at "
                      "once.",
                      true);
      schema.add_enum("held", "Held",
                      "Some games are played with the console upright. \"As the game wants\" turns the picture for "
                      "those, and the keys with it.",
                      "auto", {{"auto", "As the game wants"}, {"level", "Level"}, {"upright", "Upright"}});
      schema.add_bool("headphones", "Headphones",
                      "Headphones are plugged in: stereo, and samples of a better kind on the Color. Without them the "
                      "small speaker plays, and the Sound key sets how loud.",
                      true);
      schema.add_string("clock_start", "Clock start",
                        "The date and time that a cartridge's clock starts at, as YYYY-MM-DD HH:MM:SS, from the year "
                        "2000.",
                        "2001-01-01 12:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("lcd_colours", "Panel's colours", "Colours as the console's screen shows them, which are paler.",
                      true);
      schema.add_bool("slow_lcd", "Slow LCD",
                      "The panel is slow: what moves leaves a trail. Games that show something in every other picture "
                      "flicker without this.",
                      true);
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"wonderswan.boot",
         "WonderSwan boot ROM",
         false,
         {{"4015bcacea76bb0b5bbdb13c5358f7e1abb986a1", kFirstBoot, "boot.rom", KnownDump::Status::Ideal}}},
        {"wonderswan.color_boot",
         "WonderSwan Color boot ROM",
         false,
         {{"c5ad0b8af45d762662a69f50b64161b9c8919efb", kLaterBoot, "boot.rom", KnownDump::Status::Ideal}}},
        {"wonderswan.crystal_boot",
         "SwanCrystal boot ROM",
         false,
         {{"8270c4a72624692842a3cb9f195058f2ffba48c5", kLaterBoot, "boot.rom", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Contact& contact : kContacts) {
      keys[contact.control] = contact.binding;
    }
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(model_of(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& wonderswan_factory() {
  static const WonderSwanFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
