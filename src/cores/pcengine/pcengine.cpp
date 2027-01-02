// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/PC Engine/PCEngine.Input.cs (the ports),
// MIT
// Derived from: MAME @ db241df3f0 src/devices/bus/pce_ctrl/mouse.cpp (the mouse), BSD-3-Clause,
// licenses/MAME-pcengine-BSD-3-Clause.txt
#include "cores/pcengine/pcengine.h"

#include "cores/pcengine/arcade_card.h"
#include "cores/pcengine/cd_unit.h"
#include "cores/pcengine/huc6202.h"
#include "cores/pcengine/hucard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/laser_disc_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/huc6280/huc6280.h"
#include "devices/sound/huc6280_psg/huc6280_psg.h"
#include "devices/storage/memory_card/memory_base/memory_base.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "devices/video/huc6260/huc6260.h"
#include "devices/video/huc6270/huc6270.h"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <functional>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace emu;
using devices::HuC6260;
using devices::HuC6270;
using devices::HuC6280;
using pcengine::HuCard;

constexpr int kClock = 21'477'270;
constexpr int kLine = HuC6260::kLineClocks;
constexpr int kWidth = HuC6260::kWidth;
constexpr int kHeight = HuC6260::kHeight;
constexpr int kTop = 14;
constexpr int kLeft = 80;
constexpr int kRam = 0x1f0000, kIo = 0x1fe000;

enum class Drive { None, Original, Super, Duo };
struct Model {
  const char* id;
  const char* name;
  bool usa = false, lcd = false;
  Drive drive = Drive::None;
  const char* laser = nullptr; // a LaserActive's: the module's ROM
};
constexpr Model kModels[] = {{"PCE", "PC Engine (1987)"},
                             {"TG16", "TurboGrafx-16 (1989)", true},
                             {"Shuttle", "PC Engine Shuttle"},
                             {"CoreGrafx", "CoreGrafx"},
                             {"CoreGrafxII", "CoreGrafx II"},
                             {"SGX", "SuperGrafx"},
                             {"GT", "PC Engine GT", false, true},
                             {"Express", "TurboExpress", true, true},
                             {"LT", "PC Engine LT", false, true},
                             {"PCECD", "PC Engine CD-ROM²", false, false, Drive::Original},
                             {"TGCD", "TurboGrafx-CD", true, false, Drive::Original},
                             {"SCD", "Super CD-ROM²", false, false, Drive::Super},
                             {"Duo", "PC Engine Duo", false, false, Drive::Duo},
                             {"DuoR", "PC Engine Duo-R", false, false, Drive::Duo},
                             {"DuoRX", "PC Engine Duo-RX", false, false, Drive::Duo},
                             {"TurboDuo", "TurboDuo", true, false, Drive::Duo},
                             {"LaserActiveJP", "Pioneer LaserActive with NEC's module (Japan)", false, false, Drive::Duo,
                              "pcengine.laseractive_jp"},
                             {"LaserActive", "Pioneer LaserActive with NEC's module (America)", true, false, Drive::Duo,
                              "pcengine.laseractive"}};
constexpr std::size_t kLaserRomBytes = 512 * 1024;

const FirmwareRequirement kCards[] = {
    {"pcengine.jp30",
     "Super System Card 3.0 (Japan)",
     false,
     {{"79f5ff55dd10187c7fd7b8daab0b3ffbd1f56a2c", 262144, "jp30.pce"}}},
    {"pcengine.us30",
     "Super System Card 3.0 (US)",
     false,
     {{"d02611d99921986147c753df14c7349b31d71950", 262144, "us30.pce"}}},
    {"pcengine.jp21",
     "System Card 2.1 (Japan)",
     false,
     {{"88da02e2503f7c32810f5d93a34849d470742b6d", 262144, "jp21.pce"}}},
    {"pcengine.jp20",
     "System Card 2.0 (Japan)",
     false,
     {{"f92ea593c8a935f58f8e1c3b2fc730951ec4fa71", 262144, "jp20.pce"}}},
    {"pcengine.us20",
     "System Card 2.0 (US)",
     false,
     {{"2bea3dac98f84b2f2f469fa77ea720b8770d598d", 262144, "us20.pce"}}},
    {"pcengine.jp10",
     "System Card 1.0 (Japan)",
     false,
     {{"a39a66da7de6ba94ab84d04eef7afeec7d4ee66a", 262144, "jp10.pce"}}},
    {"pcengine.express",
     "Games Express CD Card",
     false,
     {{"014881a959e045e00f4db8f52955200865d40280", 32768, "express.pce"}}},
    {"pcengine.laseractive_jp",
     "LaserActive, NEC's module, Japan: the boot ROM",
     false,
     {{"6973e2593e66fd21627fedccec98d4a364afaaff", kLaserRomBytes, "LaserActive PAC-N1 (Japan) (v1.02).bin"},
      {"c1b9202cbe072db12114b223a9ba5374b30718fb", kLaserRomBytes, "LaserActive PCE-LP1 (Japan) (v1.02).bin"}}},
    {"pcengine.laseractive",
     "LaserActive, NEC's module, America: the boot ROM",
     false,
     {{"f7412aa822d70a55b2ff3d7095137263dc54f6b6", kLaserRomBytes, "LaserActive PAC-N10 (US) (v1.02).bin"}}},
};

class DiscSlot final : public QueuedSlot<std::shared_ptr<const devices::optical::CdImage>> {
public:
  DiscSlot() : QueuedSlot({"cd", "CD-ROM²", {"cue", "iso", "chd"}, true}) {}
  std::function<void(bool)> on_change;
  std::optional<std::size_t> add_file(const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(std::filesystem::file_size(path)));
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
      throw std::runtime_error("Cannot read the PC Engine CD image.");
    }
    return insert(std::move(bytes), std::move(name), identity);
  }
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    return insert(std::move(image), std::move(name), hash);
  }
  std::size_t insert(std::vector<std::uint8_t> image, std::string name, std::uint64_t hash) {
    auto disc =
        devices::optical::CdImage::is_chd(image)
            ? std::make_shared<const devices::optical::CdImage>(devices::optical::CdImage::from_chd(std::move(image)))
            : devices::optical::cd_from_image(image);
    return enqueue(std::move(name), hash, std::move(disc));
  }
  const devices::optical::CdImage* image() const {
    const auto* entry = queue_.current_entry();
    return entry ? entry->value.get() : nullptr;
  }
  std::optional<std::vector<std::uint8_t>> merge_files(std::span<const NamedFile> files) const override {
    return devices::optical::cd_bundle_from_files(files);
  }
  void sync_state(StateArchive& archive) { sync_queue(archive); }

private:
  void changed(bool restored) override { on_change(restored); }
};

const Model& model_for(std::string_view id) {
  for (const auto& model : kModels) {
    if (model.id == id) {
      return model;
    }
  }
  return kModels[0];
}

constexpr std::array kButtons = {"I",    "II",  "Select", "Run", "Up", "Right",   "Down",
                                 "Left", "III", "IV",     "V",   "VI", "Turbo I", "Turbo II"};

template <std::size_t Size>
std::span<std::uint8_t> bytes(std::array<std::uint16_t, Size>& words) {
  return {reinterpret_cast<std::uint8_t*>(words.data()), Size * 2};
}

// One master-clock timeline drives the CPU bus, VCE scanlines and stereo output.
// The console finishes the current CPU operation before returning a frame.
class Console final : public MachineBase,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("PC Engine", kClock, 262 * kLine), model_(model_for(params.sync_settings.get_string("model"))),
        six_(params.sync_settings.get_string("pad") == "Six"), tap_(params.sync_settings.get_bool("tap")),
        mouse_(params.sync_settings.get_string("pad") == "Mouse"),
        detect_region_(params.sync_settings.get_bool("detect_region")),
        has_memory_base_(params.sync_settings.get_bool("memory_base")),
        slot_(
            {"cartridge", "HuCard", {"pce", "sgx", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.size() < 8192 || image.size() > HuCard::kMaximum + 512) {
                throw std::runtime_error("Invalid HuCard size");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
              card_.insert(image);
              configure_video(card_.supergrafx_ || name.ends_with(".sgx") || name.ends_with(".SGX"));
              rom_domain_.rebind(card_.rom_.empty() ? std::span<std::uint8_t>(empty_) : std::span(card_.rom_));
              if (!restored) {
                power_on();
              }
            }),
        laser_slot_("cd", "LaserDisc or CD",
                    [this](const LaserMedium* medium, bool restored) { insert_laser(medium, restored); }),
        message_(params.message), cd_(model_.laser != nullptr),
        bus_([this](std::uint16_t address) { return peek(cpu_.physical(address)); },
             [this](std::uint16_t address, std::uint8_t data) {
               auto mapped = cpu_.physical(address);
               if (is_ram(mapped)) {
                 ram_[mapped & ram_mask_] = data;
               }
             }) {
    for (int i = 0; i < 5; ++i) {
      auto player = "P" + std::to_string(i + 1);
      for (std::size_t j = 0; j < kButtons.size(); ++j) {
        buttons_[i][j] = controller_.add_button(player + " " + kButtons[j], player);
      }
    }
    mouse_buttons_ = {controller_.add_button("Mouse Left", "Mouse"), controller_.add_button("Mouse Right", "Mouse")};
    mouse_axes_ = {controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
                   controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")};
    add_power_buttons();
    bay_.attach(slot_);
    if (std::string_view(model_.id) == "DuoRX" && params.sync_settings.get_string("pad") == "Default") {
      six_ = true;
    }
    if (std::string_view(model_.id) != "Shuttle" && (!model_.lcd || std::string_view(model_.id) == "LT")) {
      const auto expansion = params.sync_settings.get_string("arcade");
      arcade_ = expansion != "Off";
      pro_ = expansion == "Pro";
      load_system(params);
      if (model_.laser != nullptr) {
        bay_.attach(laser_slot_);
        turn_button_ = controller_.add_button("Disc Side", "Disc");
        laser_pixels_.resize(static_cast<std::size_t>(kWidth) * kHeight * 2, 0xff000000);
      } else {
        bay_.attach(disc_);
      }
      disc_.on_change = [this](bool restored) {
        const bool starting = !cd_active_;
        enable_cd();
        if (starting && !restored) {
          power_on();
        } else {
          cd_.reset(disc_image());
        }
      };
    }
    offer<MediaBay>(bay_);
    offer<SaveRam>(*this);
    offer_debugger(*this);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(vram_domain_);
    add_domain(palette_domain_);
    add_domain(sat_domain_);
    add_domain(rom_domain_);
    if (has_memory_base_) {
      add_domain(memory_base_domain_);
    }
    if (model_.drive != Drive::None) {
      enable_cd(); // after the console's memories: the first is the main one
    }
    configure_video(false);
    power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    for (int i = 0; i < 5; ++i) {
      pads_[i] = 0;
      for (int j = 0; j < 12; ++j) {
        if (input.pressed(buttons_[i][j])) {
          pads_[i] |= 1 << j;
        }
      }
      for (int j = 0; j < 2; ++j) {
        if (input.pressed(buttons_[i][12 + j]) && (counters().frame & 2) == 0) {
          pads_[i] |= 1 << j;
        }
      }
    }
    if (turn_button_) {
      turn_disc(input.pressed(*turn_button_));
    }
    if (mouse_) {
      for (int i = 0; i < 2; ++i) {
        movement_[i] = std::clamp(movement_[i] - input.axis(mouse_axes_[i]), -127, 127);
        if (input.pressed(mouse_buttons_[i])) {
          pads_[0] |= 2 >> i; // Button II is the left button.
        }
      }
    }
    while (!frame_complete()) {
      if (observe_ && cpu_.block_ == 0) {
        observe();
      }
      cpu_.step(*this);
    }
    int duration = complete_;
    complete_ = 0;
    sound_.end_frame(duration, synth_);
    return end_frame(flags, duration);
  }
  bool frame_complete() const { return complete_ != 0; }
  Rational refresh_rate() const override { return {kClock, static_cast<std::uint64_t>(encoder_.lines() * kLine)}; }
  VideoView video() const override {
    if (laser_shows_) {
      return {laser_pixels_.data(), kWidth, kHeight * 2, kWidth, 640, 480};
    }
    return {pixels_.data(), kWidth, kHeight, kWidth, 320, 240};
  }
  void put_settings(const SettingsValues&) override {}

  void advance(int clocks) {
    advance_clock(clocks);
    if (cd_active_) {
      cd_.advance(clocks, complete_ ? complete_ : frame_cycle_, synth_);
    }
    while (clocks > 0) {
      int step = std::min(clocks, kLine - horizontal_);
      clocks -= step;
      horizontal_ += step;
      int dots = horizontal_ / divider_;
      video_.advance(dots - video_.dot_);
      if (sgx_) {
        second_.advance(dots - second_.dot_);
      }
      if (horizontal_ == kLine) {
        draw_line();
        horizontal_ = 0;
        if (++line_ >= encoder_.lines()) {
          complete_ = frame_cycle_ - clocks;
          line_ = 0;
          if (cd_.player() != nullptr) {
            cd_.player()->begin_picture();
          }
        }
        divider_ = encoder_.divider();
        video_.begin_line(line_);
        if (sgx_) {
          second_.begin_line(line_);
        }
      }
    }
    update_irq();
  }

  std::uint8_t read(std::uint32_t address, bool stream) {
    if (arcade_ && cd_active_ && address >= 0x80000 && address < 0x88000) {
      return expansion_.read(0x1a00 + ((address >> 13) & 3) * 16);
    }
    if (address < kIo) {
      if (!stream && access_ && is_ram(address)) {
        access_(logical(address), false);
      }
      return peek(address);
    }
    int port = address & 0x1fff;
    switch (port >> 10) {
    case 0: {
      if (sgx_ && (port & 8) != 0) {
        return (port & 16) != 0 ? 255 : priority_.read(port);
      }
      auto& chip = display_controller(port);
      wait_video(chip, port, false);
      auto value = chip.read(port);
      update_irq();
      return value;
    }
    case 1:
      return encoder_.read(port);
    case 2:
      break; // PSG is write only
    case 3:
      latch_ = (latch_ & 128) | cpu_.timer_value();
      break;
    case 4:
      polled_ = true;
      latch_ = pad();
      break;
    case 5:
      if ((port & 3) >= 2) {
        latch_ = (latch_ & 0xf8) | ((port & 1) != 0 ? cpu_.requests_ : cpu_.disabled_);
      }
      break;
    case 6:
      if (cd_active_) {
        if (arcade_ && port >= 0x1a00) {
          return expansion_.read(port);
        }
        if (port >= 0x18c0 && (model_.laser == nullptr || port < 0x18c4 || port >= kLaserEnd)) {
          return signature(port);
        }
        if (port >= kLaserPorts && cd_.player() != nullptr) {
          return cd_.player()->read(static_cast<std::uint32_t>(port) << 1);
        }
        const auto value = cd_.read(port);
        update_irq();
        return value;
      }
      return 255;
    default:
      return 255;
    }
    return latch_;
  }
  void write(std::uint32_t address, std::uint8_t data) {
    if (cd_active_) {
      if (arcade_ && address >= 0x80000 && address < 0x88000) {
        expansion_.write(0x1a00 + ((address >> 13) & 3) * 16, data);
        return;
      }
      if (address >= 0x100000 && address < 0x110000) {
        cd_.ram_[address & 65535] = data;
        return;
      }
      if (address >= 0x1ee000 && address < 0x1ee800 && cd_.unlocked()) {
        cd_.backup_[address & 2047] = data;
        return;
      }
      if (extra_ram_ && address >= 0xd0000 && address < 0x100000) {
        extended_[address - 0xd0000] = data;
        return;
      }
    }
    if (address < 0x100000) {
      card_.write(address, data);
      return;
    }
    if (is_ram(address)) {
      if (access_) {
        access_(logical(address), true);
      }
      ram_[address & ram_mask_] = data;
      return;
    }
    if (address < kIo) {
      return;
    }
    int port = address & 0x1fff;
    if (port_) {
      port_(port, data);
    }
    if (port >= 0x800 && port < 0x1800) {
      latch_ = data;
    }
    switch (port >> 10) {
    case 0:
      if (sgx_ && (port & 8) != 0) {
        if ((port & 16) == 0) {
          priority_.write(port, data);
        }
      } else {
        auto& chip = display_controller(port);
        wait_video(chip, port, true);
        chip.write(port, data);
      }
      break;
    case 1:
      encoder_.write(port, data);
      break;
    case 2:
      sound_.run_to(complete_ != 0 ? complete_ : frame_cycle_, synth_);
      sound_.write(port, data, synth_);
      break;
    case 3:
      if ((port & 1) != 0) {
        cpu_.timer_control(data);
      } else {
        cpu_.reload_ = data & 127;
      }
      break;
    case 4:
      select_pad(data);
      break;
    case 5:
      if ((port & 3) == 2) {
        cpu_.disabled_ = data & 7;
      }
      if ((port & 3) == 3) {
        cpu_.requests_ &= 0xfb;
      }
      break;
    case 6:
      if (cd_active_) {
        if (arcade_ && port >= 0x1a00) {
          expansion_.write(port, data);
        } else if (port == 0x18c0) {
          if (unlock_ == 0xaa && data == 0x55 && super_) {
            extra_ram_ = true;
          }
          unlock_ = data;
        } else if (port >= kLaserPorts && port < kLaserEnd && cd_.player() != nullptr) {
          cd_.player()->write(static_cast<std::uint32_t>(port) << 1, data);
        } else if (port < 0x18c0 || (model_.laser != nullptr && port >= 0x18c4 && port < kLaserEnd)) {
          cd_.write(port, data);
          update_irq();
        }
      }
      break;
    }
  }
  void store(int port, std::uint8_t value) { write(kIo + port + (sgx_ && priority_.second() ? 16 : 0), value); }

private:
  // ---- a LaserActive's disc ----
  static constexpr int kLaserPorts = 0x1920, kLaserEnd = 0x1960;
  const devices::optical::CdImage* disc_image() const {
    return model_.laser == nullptr ? disc_.image()
           : side_ != nullptr      ? &side_->sectors()
                                   : compact_.get();
  }
  void insert_laser(const LaserMedium* medium, bool restored) {
    compact_ = medium != nullptr ? medium->compact : nullptr;
    side_ = medium != nullptr && medium->laser ? &medium->laser->sides()[medium->side] : nullptr;
    cd_.change_disc(disc_image(), side_, restored);
  }
  void turn_disc(bool pressed) {
    if (pressed && !std::exchange(turning_, pressed)) {
      if (const std::optional<std::uint32_t> side = laser_slot_.turn(); side && message_) {
        message_("LaserDisc: side " + std::to_string(*side + 1));
      }
    }
    turning_ = pressed;
  }
  // The line with the disc's picture behind it, in two rows, for both of the disc's fields.
  void draw_before_laser(std::span<const std::uint32_t> drawn) {
    const devices::optical::LaserPicture laser = cd_.player()->picture();
    laser_shows_ = laser.width != 0;
    if (!laser_shows_) {
      return;
    }
    // By eye, on a console, by ares's authors: 1176 clocks of a line, from the 26th, go on the disc's 910 dots from the
    // 118th, and the disc's picture is three lines earlier.
    constexpr std::int64_t kDiscDots = 910, kBlankDots = 118, kClocks = 1176, kFirstClock = 26;
    constexpr int kFieldLines = 263, kLater = 3;
    constexpr int kFirstOfPicture = 21, kNone = 2 * kFieldLines; // the disc's codes for the player are above it
    const std::int64_t scale = std::int64_t{laser.width} * 0x10000;
    std::array<std::uint32_t, kWidth> marked;
    std::copy(drawn.begin(), drawn.end(), marked.begin());
    if (laser.mixed) {
      mark_kinds(marked);
    }
    for (int row = 0; row < 2; ++row) {
      const auto output =
          std::span(laser_pixels_).subspan(static_cast<std::size_t>((line_ - kTop) * 2 + row) * kWidth, kWidth);
      std::copy(marked.begin(), marked.end(), output.begin());
      if (laser.mixed) {
        const bool second = laser.woven ? row == 1 : laser.even;
        const std::int64_t dot = (kDiscDots - kBlankDots) * scale / (kClocks * kDiscDots);
        devices::optical::LaserRow where;
        where.line = std::min(line_ + kLater, kFieldLines - 2);
        if (where.line < kFirstOfPicture) {
          where.line = kNone;
        } else if (second) {
          where.line += kFieldLines;
        }
        where.first = static_cast<std::int32_t>(kBlankDots * scale / kDiscDots + (kLeft - kFirstClock) * dot);
        where.dot = static_cast<std::int32_t>(dot);
        devices::optical::put_laser_behind(laser, where, output);
      }
    }
  }
  // Which of the module's four faders is for a dot: sprites, background, backdrop, and outside the picture.
  void mark_kinds(std::span<std::uint32_t> row) const {
    const auto dots = std::span(video_.dots_).subspan(static_cast<std::size_t>(kLeft / divider_));
    for (std::size_t x = 0; x < row.size(); ++x) {
      const int dot = dots[x / static_cast<std::size_t>(divider_)];
      const std::uint32_t kind = dot == 256 || video_.burst_ ? 3U : dot > 256 ? 0U : dot != 0 ? 1U : 2U;
      row[x] = (row[x] & 0xFFFFFFU) | (0xFFU - kind) << 24;
    }
  }

  void load_system(const CoreCreateParams& params) {
    if (model_.laser != nullptr) {
      auto rom = params.firmware ? params.firmware(model_.laser) : std::nullopt;
      if (!rom || rom->size() != kLaserRomBytes) {
        throw std::runtime_error(std::string(model_.name) + " needs its boot ROM, of 512K: see the firmware manager");
      }
      system_ = std::move(*rom);
      super_ = true;
      return;
    }
    const auto choice = params.sync_settings.get_string("system_card");
    external_system_ = choice == "HuCard";
    if (!params.firmware || external_system_) {
      return;
    }
    for (const auto& card : kCards) {
      const bool version3 = card.id.ends_with("30");
      if (choice == "Auto") {
        if (card.id == "pcengine.express" || card.id.starts_with("pcengine.us") != model_.usa ||
            (version3 && model_.drive == Drive::Original && !pro_) || (!version3 && pro_) ||
            (!version3 && (model_.drive == Drive::Duo || model_.drive == Drive::Super))) {
          continue;
        }
      } else if (choice != card.id) {
        continue;
      }
      if (auto rom = params.firmware(card.id);
          rom && rom->size() == (card.id == "pcengine.express" ? 32768u : 262144u)) {
        system_ = std::move(*rom);
        super_ = version3;
        return;
      }
    }
  }
  void enable_cd() {
    if (cd_active_) {
      return;
    }
    if (system_.empty() && !external_system_) {
      throw std::runtime_error("PC Engine CD-ROM² needs a matching System Card in the firmware directory.");
    }
    cd_active_ = true;
    if (arcade_) {
      expansion_.reset();
      arcade_ram_.rebind(std::span(expansion_.ram_));
      add_domain(arcade_ram_);
    }
    add_domain(cd_ram_);
    add_domain(adpcm_ram_);
    add_domain(bram_);
    if (super_) {
      add_domain(super_ram_);
    }
  }
  std::uint8_t signature(int port) const {
    if (!super_ || (port & ~3) != (model_.drive == Drive::Duo && !pro_ ? 0x18c0 : 0x18c4)) {
      return 255;
    }
    const bool swap = model_.usa && model_.drive != Drive::Duo;
    constexpr std::uint8_t id[] = {0, 0xaa, 0x55, 3};
    return id[(port & 3) ^ (swap && (port & 3) != 0 && (port & 3) != 3 ? 3 : 0)];
  }
  void configure_video(bool enhanced_card) {
    sgx_ = enhanced_card || std::string_view(model_.id) == "SGX";
    ram_mask_ = sgx_ ? 32767 : 8191;
    ram_domain_.rebind(std::span(ram_).first(ram_mask_ + 1));
    if (sgx_ && !second_domains_) {
      add_domain(second_vram_);
      add_domain(second_sat_);
      second_domains_ = true;
    }
  }
  HuC6270& display_controller(int port) { return sgx_ && (port & 16) != 0 ? second_ : video_; }
  void update_irq() {
    if (cd_active_) {
      cpu_.requests_ = (cpu_.requests_ & 0xfe) | (cd_.irq() ? 1 : 0);
    }
    if (video_.irq() || (sgx_ && second_.irq())) {
      cpu_.requests_ |= HuC6280::Irq1;
    } else {
      cpu_.requests_ &= 0xfd;
    }
  }
  void wait_video(HuC6270& chip, int port, bool writing) {
    if (!chip.needs_vram(port, writing)) {
      return;
    }
    while (!chip.accessible()) {
      cpu_.advance_timer(1);
      advance(1);
    }
  }
  void draw_line() {
    if (line_ < kTop || line_ >= kTop + kHeight) {
      return;
    }
    auto output = std::span(pixels_).subspan((line_ - kTop) * kWidth, kWidth);
    if (sgx_) {
      int count = (kLeft + kWidth) / divider_;
      priority_.mix(std::span(video_.dots_).first(count), second_.dots_, divider_);
    }
    encoder_.render(std::span(video_.dots_).subspan(kLeft / divider_), output);
    if (cd_.player() != nullptr) {
      draw_before_laser(output);
    }
  }
  static bool is_ram(std::uint32_t address) { return address >= kRam && address < kRam + 32768; }
  std::uint8_t peek(std::uint32_t address) const {
    if (cd_active_) {
      if (arcade_ && address >= 0x80000 && address < 0x88000) {
        return expansion_.peek((address >> 13) & 3);
      }
      if (address >= 0x100000 && address < 0x110000) {
        return cd_.ram_[address & 65535];
      }
      if (address >= 0x1ee000 && address < 0x1ee800 && cd_.unlocked()) {
        return cd_.backup_[address & 2047];
      }
      if (extra_ram_ && address >= 0xd0000 && address < 0x100000) {
        return extended_[address - 0xd0000];
      }
      if (!slot_.current() && !system_.empty() && address < 0x80000) {
        return system_[address % system_.size()];
      }
    }
    if (is_ram(address)) {
      return ram_[address & ram_mask_];
    }
    return card_.read(address);
  }
  std::uint16_t logical(std::uint32_t address) const {
    for (int i = 0; i < 8; ++i) {
      if (cpu_.mpr_[i] == address >> 13) {
        return static_cast<std::uint16_t>((i << 13) | (address & 8191));
      }
    }
    return 0;
  }

  // CLR with SEL asserted resets the tap. Each rising SEL then advances one pad.
  void select_pad(std::uint8_t data) {
    if (mouse_ && (data & 2) != 0 && (lines_ & 2) == 0) {
      // MAME mouse.cpp gives a 550 microsecond window for reading the four
      // nibbles. The first CLR edge latches X then Y, most significant first.
      if (clock_ - mouse_time_ > kClock * 550LL / 1'000'000) {
        mouse_time_ = clock_;
        packet_ = ((movement_[0] & 255) << 8) | (movement_[1] & 255);
        movement_.fill(0);
      } else {
        packet_ = (packet_ << 4) & 65535;
      }
    }
    if ((data & 3) == 3) {
      player_ = 0;
      if ((lines_ & 2) == 0) {
        extra_ = !extra_;
      }
    } else if (tap_ && (data & 3) == 1 && (lines_ & 1) == 0) {
      player_ = std::min(5, player_ + 1);
    }
    lines_ = data;
    if (has_memory_base_) {
      memory_base_.write((data & 2) != 0, (data & 1) != 0);
    }
  }
  std::uint8_t pad() const {
    int region = model_.usa || (detect_region_ && card_.usa_) ? 0xb0 : 0xf0;
    if (cd_active_) {
      region &= 127;
    }
    if (has_memory_base_ && memory_base_.answers()) {
      return static_cast<std::uint8_t>(region | memory_base_.lines());
    }
    if (mouse_ && player_ == 0) {
      int nibble = (lines_ & 2) != 0 ? 15 : (lines_ & 1) != 0 ? packet_ >> 12 : ~pads_[0] & 15;
      return static_cast<std::uint8_t>(region | nibble);
    }
    if ((lines_ & 2) != 0 || player_ >= 5) {
      return static_cast<std::uint8_t>(region);
    }
    bool directions = (lines_ & 1) != 0;
    if (six_ && extra_ && directions) {
      return static_cast<std::uint8_t>(region);
    }
    int shift = six_ && extra_ ? 8 : directions ? 4 : 0;
    return static_cast<std::uint8_t>(region | ((~pads_[player_] >> shift) & 15));
  }
  void power_on() override {
    if (cd_active_) {
      cd_.ram_.fill(0);
      cd_.adpcm_.fill(0);
      extended_.fill(0);
      extra_ram_ = super_ && (model_.drive != Drive::Duo || pro_);
      if (arcade_) {
        expansion_.reset();
        arcade_ram_.rebind(std::span(expansion_.ram_));
      }
      unlock_ = 0;
    }
    ram_.fill(0);
    pixels_.fill(0xff000000);
    card_.bank_ = 0;
    card_.locked_ = true;
    reset_line();
  }
  void reset_line() override {
    frame_cycle_ = horizontal_ = line_ = complete_ = lines_ = player_ = 0;
    packet_ = 0;
    movement_.fill(0);
    mouse_time_ = clock_;
    latch_ = 0;
    extra_ = false;
    memory_base_.reset();
    divider_ = 4;
    synth_.clear();
    if (cd_active_) {
      cd_.reset(disc_image());
      if (model_.laser != nullptr) {
        cd_.change_disc(disc_image(), side_, false);
      }
    }
    sound_ = {};
    video_ = {};
    encoder_ = {};
    video_.begin_line(0);
    priority_ = {};
    second_ = {};
    second_.begin_line(0);
    cpu_.reset(*this);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pcengine", 1, [&] {
      slot_.sync_state(archive);
      if (has_memory_base_) {
        memory_base_.sync_state(archive);
      }
      archive.section("CD", 1, [&] {
        if (model_.laser != nullptr) {
          laser_slot_.sync_state(archive);
          archive.sync("Turning", turning_);
        } else {
          disc_.sync_state(archive);
        }
        archive.sync("Connected", cd_active_);
        if (cd_active_) {
          cd_.sync_state(archive);
          if (arcade_) {
            expansion_.sync_state(archive);
          }
          archive.sync("Unlock", unlock_);
          archive.sync("Extra", extra_ram_);
          if (super_) {
            archive.sync_array("Extended", std::span(extended_));
          }
        }
      });
      archive.sync_array("work", std::span(ram_));
      archive.sync_array("battery", std::span(card_.ram_));
      archive.sync("cardlocked", card_.locked_);
      archive.sync("carddirty", card_.dirty_);
      archive.sync("cardbank", card_.bank_);
      archive.sync("horizontal", horizontal_);
      archive.sync("line", line_);
      archive.sync("complete", complete_);
      archive.sync("divider", divider_);
      archive.sync("lines", lines_);
      archive.sync("latch", latch_);
      archive.sync("extra", extra_);
      archive.sync("player", player_);
      archive.sync("mouse_time", mouse_time_);
      archive.sync("packet", packet_);
      archive.sync_array("movement", std::span(movement_));
      archive.sync_array("pads", std::span(pads_));
      archive.sync_array("mpr", std::span(cpu_.mpr_));
      archive.sync("cpua", cpu_.a_);
      archive.sync("cpux", cpu_.x_);
      archive.sync("cpuy", cpu_.y_);
      archive.sync("cpupc", cpu_.pc_);
      archive.sync("cpusp", cpu_.sp_);
      archive.sync("cpustatus", cpu_.status_);
      archive.sync("cpulatch", cpu_.latch_);
      archive.sync("cpudivider", cpu_.divider_);
      archive.sync("cpurequests", cpu_.requests_);
      archive.sync("cpudisabled", cpu_.disabled_);
      archive.sync("cpusampled", cpu_.sampled_);
      archive.sync("cpureload", cpu_.reload_);
      archive.sync("cpucounter", cpu_.counter_);
      archive.sync("cpurunning", cpu_.running_);
      archive.sync("cpuprescaler", cpu_.prescaler_);
      archive.sync("cpublock", cpu_.block_);
      archive.sync("cpusource", cpu_.source_);
      archive.sync("cpudestination", cpu_.destination_);
      archive.sync("cpulength", cpu_.length_);
      archive.sync("cpualternating", cpu_.alternating_);
      archive.sync_array("palette", std::span(encoder_.palette_));
      archive.sync("encoderaddress", encoder_.address_);
      archive.sync("encodercontrol", encoder_.control_);
      auto sync_video = [&](HuC6270& chip) {
        archive.sync_array("vram", std::span(chip.vram_));
        archive.sync_array("satb", std::span(chip.satb_));
        archive.sync_array("registers", std::span(chip.registers_));
        archive.sync_array("dots", std::span(chip.dots_));
        archive.sync("videoselected", chip.selected_);
        archive.sync("videostatus", chip.status_);
        archive.sync("videobuffer", chip.buffer_);
        archive.sync("videodot", chip.dot_);
        archive.sync("videostart", chip.start_);
        archive.sync("videowidth", chip.width_);
        archive.sync("videorow", chip.row_);
        archive.sync("videoraster", chip.raster_);
        archive.sync("videofirst", chip.first_);
        archive.sync("videoend", chip.end_);
        archive.sync("videoscroll", chip.scroll_);
        archive.sync("videomode", chip.mode_);
        archive.sync("videocollision_dot", chip.collision_dot_);
        archive.sync("videosat_index", chip.sat_index_);
        archive.sync("videodma_phase", chip.dma_phase_);
        archive.sync("videoburst", chip.burst_);
        archive.sync("videoactive", chip.active_);
        archive.sync("videoqueued", chip.queued_);
        archive.sync("videocopying", chip.copying_);
      };
      sync_video(video_);
      if (sgx_) {
        archive.section("second", 1, [&] { sync_video(second_); });
        archive.sync_array("priority", std::span(priority_.registers_));
      }
      archive.sync("soundselected", sound_.selected_);
      archive.sync("soundmaster", sound_.master_);
      archive.sync("soundlfo_rate", sound_.lfo_rate_);
      archive.sync("soundlfo_control", sound_.lfo_control_);
      archive.sync("soundtime", sound_.time_);
      int index = 0;
      for (auto& voice : sound_.channels_) {
        archive.section("channel" + std::to_string(index++), 1, [&] {
          archive.sync_array("wave", std::span(voice.wave));
          archive.sync("voicefrequency", voice.frequency);
          archive.sync("voiceposition", voice.position);
          archive.sync("voicesample", voice.sample);
          archive.sync("voicecontrol", voice.control);
          archive.sync("voicebalance", voice.balance);
          archive.sync("voicenoise", voice.noise);
          archive.sync("voiceremaining", voice.remaining);
          archive.sync("voiceshift", voice.shift);
          archive.sync("voiceleft", voice.left);
          archive.sync("voiceright", voice.right);
        });
      }
    });
  }

  std::string save_ram_name() const override { return "pcengine-cards"; }
  std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> result(card_.ram_.begin(), card_.ram_.end());
    result.insert(result.end(), cd_.backup_.begin(), cd_.backup_.end());
    // The Memory Base's saves stay in the file while it isn't plugged in.
    const auto base = memory_base_.memory();
    if (has_memory_base_ || std::ranges::any_of(base, [](std::uint8_t byte) { return byte != 0; })) {
      result.insert(result.end(), base.begin(), base.end());
    }
    return result;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    card_.ram_.fill(255);
    const std::size_t own = card_.ram_.size() + cd_.backup_.size();
    const auto base = memory_base_.memory();
    if (data.size() == own + base.size()) {
      std::ranges::copy(data.subspan(own), base.begin());
      data = data.first(own);
    } else {
      std::ranges::fill(base, std::uint8_t{0});
    }
    if (data.size() == own) {
      std::copy(data.begin() + card_.ram_.size(), data.end(), cd_.backup_.begin());
      data = data.first(card_.ram_.size());
    }
    if (data.size() == card_.ram_.size()) {
      std::copy(data.begin(), data.end(), card_.ram_.begin());
    }
  }

  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values = {{"PC", cpu_.pc_, 16}, {"SP", cpu_.sp_}, {"A", cpu_.a_},
                                         {"X", cpu_.x_},       {"Y", cpu_.y_},   {"P", cpu_.status_}};
    for (int i = 0; i < 8; ++i) {
      values.push_back({"MPR" + std::to_string(i), cpu_.mpr_[i]});
    }
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto byte = static_cast<std::uint8_t>(value);
    if (name == "PC") {
      cpu_.pc_ = static_cast<std::uint16_t>(value);
    } else if (name == "SP") {
      cpu_.sp_ = byte;
    } else if (name == "A") {
      cpu_.a_ = byte;
    } else if (name == "X") {
      cpu_.x_ = byte;
    } else if (name == "Y") {
      cpu_.y_ = byte;
    } else if (name == "P") {
      cpu_.status_ = byte;
    } else if (name.size() == 4 && name.starts_with("MPR") && name[3] >= '0' && name[3] <= '7') {
      cpu_.mpr_[name[3] - '0'] = byte;
    } else {
      return false;
    }
    return true;
  }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }
  std::string cpu_name() const override { return "HuC6280"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    std::array<std::uint8_t, 7> data{};
    for (auto& byte : data) {
      byte = peek(cpu_.physical(static_cast<std::uint16_t>(address++)));
    }
    int size = 0;
    return {HuC6280::disassemble(static_cast<std::uint16_t>(address - 7), data, size), size};
  }
  std::string trace_header() const override { return "PC    instruction    A X Y SP P"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_observer();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_observer();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_observer();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    access_ = std::move(hook);
    return true;
  }
  void update_observer() { observe_ = trace_ || step_ || exec_; }
  void observe() {
    auto pc = cpu_.pc_;
    if (step_) {
      step_({pc, cpu_.sp_, cpu_.sampled_ != 0});
    }
    if (cpu_.sampled_ != 0) {
      return;
    }
    if (exec_) {
      exec_(pc);
    }
    if (trace_) {
      trace_({std::format("{:04X}  {}", pc, disassemble(pc).text),
              std::format("{:02X} {:02X} {:02X} {:02X} {:02X}", cpu_.a_, cpu_.x_, cpu_.y_, cpu_.sp_, cpu_.status_)});
    }
  }
  std::function<void(const TraceLine&)> trace_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(std::uint64_t, std::uint8_t)> port_;
  std::function<void(std::uint64_t, bool)> access_;
  bool observe_ = false;

  const Model& model_;
  bool six_, tap_, mouse_, detect_region_, has_memory_base_;
  std::array<std::size_t, 2> mouse_buttons_{}, mouse_axes_{};
  std::array<int, 2> movement_{};
  std::int64_t mouse_time_ = 0;
  int packet_ = 0;
  HuC6280 cpu_;
  HuC6260 encoder_;
  HuC6270 video_;
  HuC6270 second_;
  pcengine::HuC6202 priority_;
  bool sgx_ = false, second_domains_ = false;
  std::uint32_t ram_mask_ = 8191;
  devices::HuC6280Psg sound_;
  HuCard card_;
  std::array<std::uint8_t, 32768> ram_{};
  std::array<std::uint8_t, 1> empty_{255};
  std::array<std::uint32_t, kHeight * kWidth> pixels_{};
  std::array<std::array<std::size_t, kButtons.size()>, 5> buttons_{};
  std::array<int, 5> pads_{};
  int player_ = 0, lines_ = 0;
  bool extra_ = false;
  std::uint8_t latch_ = 0;
  int horizontal_ = 0, line_ = 0, divider_ = 4, complete_ = 0;
  ImageSlot slot_;
  DiscSlot disc_;
  std::shared_ptr<const devices::optical::CdImage> compact_; // of a LaserActive, or
  const devices::optical::LaserSide* side_ = nullptr;        // the one that is up
  LaserDiscSlot laser_slot_;
  std::optional<std::size_t> turn_button_;
  bool turning_ = false, laser_shows_ = false;
  MessageSink message_;
  std::vector<std::uint32_t> laser_pixels_;
  pcengine::ArcadeCard expansion_;
  bool arcade_ = false, pro_ = false;
  ByteSpanDomain arcade_ram_{"Arcade RAM", empty_};
  pcengine::CdUnit cd_;
  std::vector<std::uint8_t> system_;
  std::array<std::uint8_t, 192 * 1024> extended_{};
  bool cd_active_ = false, super_ = false, extra_ram_ = false, external_system_ = false;
  std::uint8_t unlock_ = 0;
  ByteSpanDomain cd_ram_{"CD RAM", cd_.ram_};
  ByteSpanDomain adpcm_ram_{"ADPCM RAM", cd_.adpcm_};
  ByteSpanDomain bram_{"BRAM", cd_.backup_};
  devices::MemoryBase memory_base_;
  ByteSpanDomain memory_base_domain_{"Memory Base 128", memory_base_.memory()};
  ByteSpanDomain super_ram_{"Super CD RAM", extended_};
  SlotBay bay_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"Work RAM", ram_};
  ByteSpanDomain vram_domain_{"VRAM", bytes(video_.vram_)};
  ByteSpanDomain sat_domain_{"SATB", bytes(video_.satb_)};
  ByteSpanDomain second_vram_{"VRAM 2", bytes(second_.vram_)};
  ByteSpanDomain second_sat_{"SATB 2", bytes(second_.satb_)};
  ByteSpanDomain palette_domain_{"Palette", bytes(encoder_.palette_)};
  ByteSpanDomain rom_domain_{"HuCard", empty_, false};
};

class PcEngineFactory final : public CoreFactory {
public:
  std::span<const FirmwareRequirement> firmware() const override { return kCards; }
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pcengine",
                                "",
                                "PC Engine",
                                "PC Engine",
                                "Vitrine contributors",
                                "NEC and Hudson's HuCard console, including TurboGrafx-16, CoreGrafx, SuperGrafx, "
                                "Shuttle, GT, TurboExpress, LT, CD-ROM² and Duo.",
                                "NEC",
                                1987};
    return kInfo;
  }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"PCE|TG16|Shuttle|CoreGrafx|CoreGrafxII", "Hudson HuC6280, 7.16 MHz", "HuC6270 and HuC6260",
         "HuC6280, six stereo channels", "8K RAM, 64K VRAM", "HuCard"},
        {"GT|Express|LT", "Hudson HuC6280, 7.16 MHz", "HuC6270 and HuC6260, a liquid crystal display",
         "HuC6280, six stereo channels", "8K RAM, 64K VRAM", "HuCard"},
        {"SGX", "Hudson HuC6280, 7.16 MHz", "Two HuC6270, HuC6202 and HuC6260", "HuC6280, six stereo channels",
         "32K RAM, 128K VRAM", "HuCard"},
        {"PCECD|TGCD", "Hudson HuC6280, 7.16 MHz", "HuC6270 and HuC6260", "HuC6280, MSM5205 and CD audio",
         "8K RAM, 64K VRAM, 64K CD RAM", "HuCard and CD-ROM²"},
        {"SCD|Duo|DuoR|DuoRX|TurboDuo", "Hudson HuC6280, 7.16 MHz", "HuC6270 and HuC6260",
         "HuC6280, MSM5205 and CD audio", "8K RAM, 64K VRAM, 256K CD RAM", "HuCard and Super CD-ROM²"},
        {"LaserActiveJP|LaserActive", "Hudson HuC6280, 7.16 MHz", "HuC6270 and HuC6260 before the LaserDisc's picture",
         "HuC6280, MSM5205, CD and LaserDisc audio", "8K RAM, 64K VRAM, 256K CD RAM",
         "LD-ROM², Super CD-ROM² and HuCard"}};
    return kParts;
  }
  bool flat_screen(std::string_view id) const override { return model_for(id).lcd; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return flat_screen(model) ? emu::LcdDots::Dark : emu::LcdDots::None;
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema()); }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      std::vector<SettingOption> options;
      for (auto& model : kModels) {
        options.push_back({model.id, model.name});
      }
      schema.add_enum("model", "Model", "The console and its region.", "PCE", std::move(options));
      std::vector<SettingOption> cards{{"Auto", "Newest compatible card"}, {"HuCard", "Use cartridge slot"}};
      for (const auto& card : kCards) {
        cards.push_back({card.id, card.description});
      }
      schema.add_enum("system_card", "System Card", "Firmware for the CD drive.", "Auto", std::move(cards));
      schema.add_enum("arcade", "Arcade Card", "2 MB expansion for CD games.", "Off",
                      {{"Off", "Off"}, {"Duo", "Arcade Card Duo"}, {"Pro", "Arcade Card Pro"}});
      schema.add_enum("pad", "Controller", "The pad in each port.", "Default",
                      {{"Default", "Supplied controller"},
                       {"Two", "Two buttons"},
                       {"Six", "Avenue Pad 6"},
                       {"Mouse", "Mouse on port 1"}});
      schema.add_bool("tap", "TurboTap", "Connect five controllers.", false);
      schema.add_bool("memory_base", "Memory Base 128",
                      "128K for saved games between the console and the controller. Some later CD games use it.",
                      false);
      schema.add_bool("detect_region", "Detect US HuCards", "Set the US port bit for recognised TurboGrafx-16 games.",
                      true);
      return schema;
    }();
    return kSchema;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSchema;
    return kSchema;
  }
  std::map<std::string, std::string> default_bindings() const override {
    constexpr const char* kPad[] = {"A",    "B", "Back", "Start", "Up", "Right", "Down",
                                    "Left", "X", "Y",    "LB",    "RB", "LT",    "RT"};
    constexpr const char* kKeys[] = {"X",    "Z", "Backspace", "Return", "Up", "Right", "Down",
                                     "Left", "C", "A",         "S",      "D",  "V",     "B"};
    std::map<std::string, std::string> bindings{
        {"Mouse Left", "Mouse Left"}, {"Mouse Right", "Mouse Right"}, {"Disc Side", "T"}};
    for (std::size_t i = 0; i < kButtons.size(); ++i) {
      bindings[std::string("P1 ") + kButtons[i]] = std::string(kKeys[i]) + ", Pad1 " + kPad[i];
      bindings[std::string("P2 ") + kButtons[i]] = std::string("Pad2 ") + kPad[i];
    }
    return bindings;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};
} // namespace

const emu::CoreFactory& pcengine_factory() {
  static const PcEngineFactory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
