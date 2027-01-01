// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Sega's Visual Memory of 1998: the Dreamcast's memory card, with a display of 48 by 32 dots, a buzzer and eight keys.
// Out of the console it is a clock, shows which files it holds, and runs the game in its flash memory. All of it is one
// chip of Sanyo's (devices/soc/lc8670). See docs/vmu.md.

#include "cores/vmu/vmu.h"

#include "common/sha1.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/lc86k_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/soc/lc8670/lc8670.h"
#include "devices/storage/memory_card/vmu/vmu_flash.h"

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

using namespace vitrine::emu;

struct Key {
  const char* control;
  const char* binding;
};
constexpr std::array<Key, 8> kKeys = {{{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"}, // as port 3 has them
                                       {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
                                       {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
                                       {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
                                       {"P1 A", "Z, Pad1 A"},
                                       {"P1 B", "X, Pad1 B"},
                                       {"P1 Mode", "Return, Pad1 Start"},
                                       {"P1 Sleep", "Backspace, Pad1 Back"}}};

std::string lower_ascii(std::string_view text) {
  std::string lower(text);
  std::ranges::transform(lower, lower.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return lower;
}

std::string archive_stem(std::string_view name) {
  const std::size_t slash = name.find_last_of("/\\");
  name.remove_prefix(slash == std::string_view::npos ? 0 : slash + 1);
  const std::size_t dot = name.rfind('.');
  return lower_ascii(dot == std::string_view::npos ? name : name.substr(0, dot));
}

bool archive_extension(std::string_view name, std::string_view extension) {
  const std::size_t dot = name.rfind('.');
  return dot != std::string_view::npos && lower_ascii(name.substr(dot)) == extension;
}

std::optional<std::vector<std::uint8_t>> merge_vmi(std::span<const emu::NamedFile> files) {
  const emu::NamedFile* vmi = nullptr;
  for (const emu::NamedFile& file : files) {
    if (archive_extension(file.name, ".vmi")) {
      vmi = &file;
      break;
    }
  }
  if (vmi == nullptr) {
    return std::nullopt;
  }

  const devices::VmuVmi info = devices::vmu_vmi(vmi->data);
  std::string missing = info.resource_name_.empty() ? "RESOURCE" : info.resource_name_;
  const emu::NamedFile* vms = nullptr;
  for (const emu::NamedFile& file : files) {
    if (archive_extension(file.name, ".vms") && archive_stem(file.name) == lower_ascii(missing)) {
      vms = &file;
      break;
    }
  }
  if (vms == nullptr) {
    throw std::runtime_error("Visual Memory file " + missing + ".vms is missing");
  }
  if (static_cast<std::uint64_t>(info.size_) != vms->data.size()) {
    throw std::runtime_error(missing + ".vms is " + std::to_string(vms->data.size()) + " bytes, but " + missing +
                             ".vmi says " + std::to_string(info.size_) + " bytes");
  }
  return std::vector<std::uint8_t>(vms->data.begin(), vms->data.end());
}

// The four signs below the dots: a file, a game, a clock, and that the flash memory is being written.
constexpr int kSignLines = 7;
constexpr std::array<std::array<std::uint16_t, kSignLines>, 4> kSigns = {
    {{0x0F8, 0x08C, 0x08E, 0x082, 0x0BA, 0x082, 0x0FE},
     {0x000, 0x0FE, 0x1BB, 0x111, 0x1BB, 0x1FF, 0x0C6},
     {0x07C, 0x092, 0x111, 0x11D, 0x101, 0x082, 0x07C},
     {0x010, 0x038, 0x028, 0x06C, 0x06C, 0x0FE, 0x1EF}}};

class Console final : public MachineBase {
  using Chip = devices::Lc8670<Console>;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Visual Memory", Chip::kTicksPerSecond, kFrameTicks), rom_(rom(params)),
        chip_(*this, std::span<const std::uint8_t, Chip::kRomSize>(rom_), flash_),
        slot_(
            {"flash", "Memory", {"vms", "vmi", "dci", "dcm", "vmu", "bin"}, false}, check,
            [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
              insert(image, name, restored);
            },
            merge_vmi),
        debug_(chip_.cpu(), clock_, [this](std::uint16_t address) { return chip_.program(address); }) {
    for (std::size_t index = 0; index < kKeys.size(); ++index) {
      keys_[index] = controller_.add_button(kKeys[index].control, "Player 1");
    }
    add_power_buttons();
    slot_.holds_cards({[this](auto file, const auto& name) {
                         const auto kind = devices::vmu_file(file, file.size());
                         const bool whole = kind == devices::VmuFile::Flash || kind == devices::VmuFile::TurnedFlash;
                         const std::string extension = file_extension(name);
                         return MediaBay::Written{devices::vmu_flash_as(kind, flash_),
                                                  whole && !extension.empty() ? extension : "vmu",
                                                  !file.empty() && !whole};
                       },
                       [this] { return batteries_.changed(flash_); }, [this] { batteries_.kept_elsewhere(flash_); },
                       [] { return MediaBay::Written{devices::blank_vmu_flash(), "vmu"}; }});
    bay_.attach(slot_);
    add_domain(memory_domain_);
    add_domain(work_domain_);
    add_domain(display_domain_);
    add_domain(flash_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({}, {}, false);
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    unsigned down = 0;
    for (std::size_t index = 0; index < keys_.size(); ++index) {
      down |= input.pressed(keys_[index]) ? 1U << index : 0U;
    }
    levels_ = static_cast<std::uint8_t>(~down & 0xFF);
    while (frame_cycle_ < kFrameTicks) {
      chip_.step();
    }
    take_picture();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight}; }

  void put_settings(const SettingsValues& settings) override {
    slow_ = settings.get_bool("slow_lcd");
    const bool panel = settings.get_bool("lcd_colours");
    paper_ = kOpaque | (panel ? 0x9FA99BU : 0xFFFFFFU);
    ink_ = kOpaque | (panel ? 0x2C3440U : 0x000000U);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("vmu", 1, [&] {
      slot_.sync_state(archive);
      batteries_.sync_state(archive);
      archive.sync_array("flash", std::span(flash_));
      chip_.sync_state(archive);
      archive.sync("levels", levels_);
      archive.sync("sound", sound_);
      archive.sync_array("pixels", std::span(pixels_));
    });
  }

  // ---- the chip's side (devices::Lc8670) ----
  [[nodiscard]] std::uint8_t lc8670_keys() const { return levels_; }
  void lc8670_keys_read() { polled_ = true; }
  [[nodiscard]] static std::uint8_t lc8670_port7() {
    constexpr std::uint8_t kMissing = 0xF0, kBatteryGood = 0x02; // bit 0 would be a controller's five volts
    return kMissing | kBatteryGood;
  }
  void lc8670_elapsed(int ticks) { advance_clock(ticks); }
  void lc8670_sound(bool level) {
    constexpr std::int32_t kLoudness = 6000;
    const std::int32_t wanted = level ? kLoudness : 0;
    if (wanted != sound_) {
      synth_.add_delta(sound_time(), wanted - sound_, wanted - sound_);
      sound_ = wanted;
    }
  }
  void lc8670_instruction(std::uint16_t pc, bool entered) { debug_.instruction(pc, entered); }

private:
  static constexpr int kFrameTicks = Chip::kTicksPerSecond / 60;
  static constexpr int kWidth = Chip::kDotsAcross, kSignsTop = Chip::kDotsDown + 1,
                       kHeight = kSignsTop + kSignLines + 1;
  static constexpr std::size_t kPixels = static_cast<std::size_t>(kWidth) * kHeight;
  static constexpr std::uint32_t kOpaque = 0xFF000000;

  static void check(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (devices::vmu_file(image, image.size()) == devices::VmuFile::None) {
      throw std::runtime_error("This is no game or saved game for the Visual Memory (VMS, DCI), nor all of one's memory.");
    }
  }
  static std::vector<std::uint8_t> rom(const CoreCreateParams& params) {
    const bool japan = params.sync_settings.get_string("rom") == "japan";
    auto data = params.firmware ? params.firmware(japan ? "vmu.bios_japan" : "vmu.bios") : std::nullopt;
    if (!data || data->size() != Chip::kRomSize) {
      throw std::runtime_error(japan ? "The Japanese Visual Memory needs its ROM of 64K."
                                     : "The Visual Memory needs its ROM of 64K.");
    }
    return std::move(*data);
  }

  void power_on() override {
    lc8670_sound(false);
    chip_.power_on();
  }
  void reset_line() override {
    lc8670_sound(false);
    chip_.reset();
  }

  void insert(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    batteries_.remove();
    original_ = image.empty() ? devices::blank_vmu_flash() : devices::vmu_flash_with(image, name);
    std::ranges::copy(original_, flash_.begin());
    batteries_.add(image.empty() ? "empty" : sha1_hex(std::as_bytes(image)), flash_, original_);
    if (!restored) {
      power_on();
    }
  }

  void take_picture() {
    constexpr int kSpeed = 4; // sixteenths of its way that a dot goes in a picture: nine tenths in 0.13 s
    constexpr int kSignWidth = 12, kSignDots = 9; // across
    const bool on = chip_.display_on();
    const auto picture = chip_.picture();
    const unsigned icons = chip_.icons();
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        bool dark = false;
        if (y < Chip::kDotsDown) {
          dark = (picture[static_cast<std::size_t>(y * kWidth + x) / 8] >> (7 - x % 8) & 1) != 0;
        } else if (y >= kSignsTop && y < kSignsTop + kSignLines && x % kSignWidth > 0 && x % kSignWidth <= kSignDots) {
          const auto sign = static_cast<std::size_t>(x / kSignWidth);
          dark = (icons >> sign & 1) != 0 &&
                 (kSigns[sign][static_cast<std::size_t>(y - kSignsTop)] >> (kSignDots - x % kSignWidth) & 1) != 0;
        }
        std::uint32_t& pixel = pixels_[static_cast<std::size_t>(y * kWidth + x)];
        const std::uint32_t wanted = on && dark ? ink_ : paper_;
        pixel = slow_ ? slow_dot(pixel, wanted, kSpeed) : wanted;
      }
    }
  }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, Chip::kFlashSize> flash_{};
  std::vector<std::uint8_t> original_;
  Chip chip_;
  std::array<std::size_t, kKeys.size()> keys_{};
  std::uint8_t levels_ = 0xFF;
  std::int32_t sound_ = 0;

  bool slow_ = true;
  std::uint32_t paper_ = 0;
  std::uint32_t ink_ = 0;
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(kPixels, kOpaque);

  CartridgeBatteries batteries_{"VisualMemory"};
  ImageSlot slot_;
  SlotBay bay_;
  Lc86kDebug<Chip::Cpu> debug_;
  ByteSpanDomain memory_domain_{"RAM", chip_.cpu().ram()};
  ByteSpanDomain work_domain_{"Work RAM", chip_.work_ram()};
  ByteSpanDomain display_domain_{"Display RAM", chip_.display_ram()};
  ByteSpanDomain flash_domain_{"Flash", std::span<std::uint8_t>(flash_)};
};

class VmuFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vmu",
                                "",
                                "Visual Memory",
                                "Sega Visual Memory (VMU)",
                                "Vitrine contributors",
                                "The Dreamcast's memory card of 1998, a console by itself: the small games that came "
                                "with Sonic Adventure and others, and a clock.",
                                "Sega",
                                1998};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Sanyo LC86K87 (LC86000), 32 kHz",
                                             "liquid crystal display of 48 by 32 dots and four signs",
                                             "a timer of the processor's and a buzzer, one tone",
                                             "512 bytes and 512 for work, 128K of flash memory", "its flash memory"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("rom", "Language",
                      "The ROM inside: the one sold in America and Europe, or Japan's, which was out first.", "west",
                      {{"west", "English"}, {"japan", "Japanese"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("lcd_colours", "Panel's colours", "The grey-green of a panel without a light. Without it, white.",
                      true);
      schema.add_bool("slow_lcd", "Slow LCD", "The panel is slow: what moves leaves a trail.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"vmu.bios",
         "Visual Memory ROM, America and Europe",
         true,
         {{"6242320d705c156f8369969d6caa8c737f01e4f3", Chip::kRomSize, "en1005-19991026-315-6208-05.bin",
           Status::Ideal},
          {"4a7bfd1b8eb599d87883312df0bb48e0edd13034", Chip::kRomSize, "en1005-19990428-315-6124-07.bin",
           Status::Acceptable}}},
        {"vmu.bios_japan",
         "Visual Memory ROM, Japan",
         false,
         {{"6cc2fbf4a67770988922117c300d006aa20899ac", Chip::kRomSize, "jp1005-19991026-315-6208-04.bin",
           Status::Ideal},
          {"fca1aceff8a2f8c6826f3a865f4d5ef88dfd9ed1", Chip::kRomSize, "jp1005-19981209-315-6124-05.bin",
           Status::Acceptable},
          {"dc2fa2963138a1049a43f7f36439ad0a416ee8b4", Chip::kRomSize, "jp1004-19980930-315-6208-01.bin",
           Status::Acceptable},
          {"9ee7c87d7b033235e0b315a0b421e70deb547c7a", Chip::kRomSize, "jp1002-19980604-315-6124-03.bin",
           Status::Acceptable},
          {"688b2e1ff8c60bde6e8b07a2d2695cdacc07bd0c", Chip::kRomSize, "jp1001-19980528-315-6124-02.bin",
           Status::Acceptable}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Key& key : kKeys) {
      keys[key.control] = key.binding;
    }
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }

private:
  using Chip = devices::Lc8670<Console>;
};

} // namespace

const emu::CoreFactory& vmu_factory() {
  static const VmuFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
