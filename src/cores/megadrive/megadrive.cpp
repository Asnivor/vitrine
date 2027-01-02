// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/bus/, ares/md/cpu/, ares/md/apu/ (the maps, the waits, who has which bus),
// Copyright (c) 2004-2025 ares team, Near et al

// Sega's Mega Drive of 1988, the Genesis in America: a 68000 at 7.67 MHz with 64K of RAM, a Z80 with 8K that plays the
// sound and starts the Master System's games, the 315-5313 video chip, a YM2612 and the tone generator.
//
//   000000h  the cartridge
//   A00000h  the Z80's space, while the 68000 holds its bus
//   A10000h  the controllers' ports; A11100h, A11200h the Z80's bus and reset; A13000h the cartridge's own registers;
//            A14000h Sega's licence check
//   C00000h  the video chip and the tones
//   E00000h  64K of RAM, over and over
//
// Time is the console's crystal: seven clocks of it are one of the 68000, fifteen one of the Z80. See
// docs/megadrive.md.

#include "cores/megadrive/megadrive.h"

#include "Moira.h"
#include "common/sha1.h"
#include "cores/megadrive/cartridge.h"
#include "cores/megadrive/controllers.h"
#include "cores/megadrive/mega_32x.h"
#include "cores/megadrive/mega_cd.h"
#include "cores/megadrive/screen.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/kept_memory.h"
#include "cores/shared/laser_disc_slot.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/ym2612/ym2612.h"
#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "devices/video/sega315_5313/sega315_5313.h"
#include "devices/video/tv_decoder/rgb_television.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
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
namespace genesis {

using namespace vitrine::emu;
using devices::Ym2612;
using megadrive::Board;
using megadrive::Cartridge;
using megadrive::PortDevice;

constexpr int kNtscCrystal = 53'693'175;
constexpr int kPalCrystal = 53'203'424;
constexpr int kCpuClocks = 7; // of the crystal, one of the 68000
constexpr int kZ80Clocks = 15;
constexpr int kToneClocks = 16 * kZ80Clocks;
constexpr int kLineClocks = 3420;
// How long after its light the console hears of a gun, in the crystal's clocks. Not measured on the guns: with these
// the games that were made for each place a shot in the middle of the picture there, before the player adjusts
// anything.
constexpr int kMenacerDelay = 1000;
constexpr int kJustifierDelay = 600;

constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRamWords = 0x8000;
constexpr std::size_t kSoundRamSize = 0x2000;
constexpr std::uint32_t kRam = 0xE00000;
constexpr std::uint16_t kNothing = 0xFFFF;

constexpr const char* kTmssRom = "megadrive.tmss";
constexpr std::size_t kTmssSize = 0x800;

constexpr const char* kLaserBios = "megadrive.laseractive";
constexpr const char* kLaserBiosJapan = "megadrive.laseractive_jp";
constexpr const char* k32xVectors = "megadrive.32x_vectors";
constexpr const char* k32xMaster = "megadrive.32x_master";
constexpr const char* k32xSlave = "megadrive.32x_slave";

struct Model {
  const char* value;
  const char* name;
  const char* video;
  bool pal;
  bool abroad;                // not Japan
  bool later;                 // a second version, with the licence check, and the sound chip made anew
  bool locked_write;          // the 68000's TAS can write to the RAM
  bool pads_only;             // the first pad is part of it
  const char* bios = nullptr; // with a Mega-CD: its ROM
  bool with_32x = false;
  [[nodiscard]] bool laser() const {
    return bios != nullptr && std::string_view(bios).starts_with("megadrive.laseractive");
  }
};
constexpr std::array<Model, 29> kModels = {
    {{"genesis", "Genesis (America)", "Sega 315-5313", false, true, false, false, false},
     {"megadrive", "Mega Drive (Europe)", "Sega 315-5313", true, true, false, false, false},
     {"megadrive_jp", "Mega Drive (Japan)", "Sega 315-5313", false, false, false, false, false},
     {"genesis2", "Genesis, second model (America)", "Sega 315-5660", false, true, true, false, false},
     {"megadrive2", "Mega Drive II (Europe)", "Sega 315-5660", true, true, true, false, false},
     {"megadrive2_jp", "Mega Drive 2 (Japan)", "Sega 315-5660", false, false, true, false, false},
     {"megajet", "Mega Jet (Japan)", "Sega 315-5660", false, false, true, false, true},
     {"nomad", "Nomad (America)", "Sega 315-5700, liquid crystal display", false, true, true, false, false},
     {"genesis3", "Genesis 3 (America)", "Sega 315-6123", false, true, true, true, false},
     {"segacd", "Genesis with Sega CD (America)", "Sega 315-5313", false, true, false, false, false,
      "megadrive.segacd"},
     {"megacd", "Mega Drive with Mega-CD (Europe)", "Sega 315-5313", true, true, false, false, false,
      "megadrive.megacd"},
     {"megacd_jp", "Mega Drive with Mega-CD (Japan)", "Sega 315-5313", false, false, false, false, false,
      "megadrive.megacd_jp"},
     {"segacd2", "Genesis with Sega CD, second models (America)", "Sega 315-5660", false, true, true, false, false,
      "megadrive.segacd2"},
     {"megacd2", "Mega Drive II with Mega-CD II (Europe)", "Sega 315-5660", true, true, true, false, false,
      "megadrive.megacd2"},
     {"megacd2_jp", "Mega Drive 2 with Mega-CD 2 (Japan)", "Sega 315-5660", false, false, true, false, false,
      "megadrive.megacd2_jp"},
     {"wondermega", "Wondermega (Japan)", "Sega 315-5313", false, false, false, false, false, "megadrive.wondermega"},
     {"wondermega2", "Wondermega M2 (Japan)", "Sega 315-5660", false, false, true, false, false,
      "megadrive.wondermega2"},
     {"xeye", "JVC X'Eye (America)", "Sega 315-5660", false, true, true, false, false, "megadrive.xeye"},
     {"cdx", "Genesis CDX (America)", "Sega 315-5660", false, true, true, false, false, "megadrive.cdx"},
     {"multimega", "Multi-Mega (Europe)", "Sega 315-5660", true, true, true, false, false, "megadrive.multimega"},
     {"csdg1m", "Aiwa CSD-G1M (Japan)", "Sega 315-5660", false, false, true, false, false, "megadrive.csdg1m"},
     {"laseractive", "Pioneer LaserActive with Sega's module (America)", "Sega 315-5313", false, true, false, false,
      false, kLaserBios},
     {"laseractive_jp", "Pioneer LaserActive with Sega's module (Japan)", "Sega 315-5313", false, false, false, false,
      false, kLaserBiosJapan},
     {"genesis_32x", "Genesis with 32X (America)", "Sega 315-5660", false, true, true, false, false, nullptr, true},
     {"megadrive_32x", "Mega Drive with 32X (Europe)", "Sega 315-5660", true, true, true, false, false, nullptr, true},
     {"megadrive_32x_jp", "Mega Drive with Super 32X (Japan)", "Sega 315-5660", false, false, true, false, false,
      nullptr, true},
     {"genesis_cd_32x", "Genesis with Sega CD and 32X (America)", "Sega 315-5660", false, true, true, false, false,
      "megadrive.segacd2", true},
     {"megadrive_cd_32x", "Mega Drive with Mega-CD and 32X (Europe)", "Sega 315-5660", true, true, true, false, false,
      "megadrive.megacd2", true},
     {"megadrive_cd_32x_jp", "Mega Drive with Mega-CD and Super 32X (Japan)", "Sega 315-5660", false, false, true,
      false, false, "megadrive.megacd2_jp", true}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

// What can be chosen for a controller port.
struct DeviceChoice {
  const char* value;
  const char* label;
  PortDevice device;
  bool six;
};
constexpr std::array<DeviceChoice, 8> kDevices = {
    {{"3", "Control pad with three buttons", PortDevice::Pad, false},
     {"6", "Control pad with six buttons", PortDevice::Pad, true},
     {"Mouse", "Mouse", PortDevice::Mouse, false},
     {"Menacer", "Menacer (Sega's light gun)", PortDevice::Menacer, false},
     {"Justifier", "Two Justifiers (Konami's light guns)", PortDevice::Justifier, false},
     {"Team", "Team Player, with four pads", PortDevice::Team, true},
     {"FourWay", "4-Way Play, with four pads, in both ports", PortDevice::FourWay, false},
     {"None", "Nothing", PortDevice::None, false}}};
constexpr std::size_t kSecondPortDevices = 6; // the second port's, before "None"

std::optional<DeviceChoice> chosen_device(std::string_view value) {
  const auto found = std::ranges::find(kDevices, value, &DeviceChoice::value);
  return found != kDevices.end() ? std::optional(*found) : std::nullopt;
}

class Machine;

class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}

  using Moira::sync;

  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops a 68000 (MC68000 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }

  Machine& machine_;
};

struct CpuArchive {
  StateArchive& archive;

  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

struct SoundLink {
  Machine* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t /*port*/) { return 0xFF; }
  void WriteHardware(std::uint16_t /*port*/, std::uint8_t /*value*/) {}
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using SoundCpu = devices::Z80<SoundLink>;

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
  using Vdp = devices::Sega315_5313<Machine>;
  friend class devices::Sega315_5313<Machine>;
  friend struct SoundLink;

public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, (model.pal ? kPalCrystal : kNtscCrystal) / kCpuClocks,
                    (model.pal ? Vdp::kPalLines : Vdp::kNtscLines) * kLineClocks / kCpuClocks),
        model_(model), licence_check_(model.later && params.sync_settings.get_bool("tmss")), z80_(SoundLink{this}),
        vdp_(*this, model.pal), music_(model.later ? Ym2612::Part::kYm3438 : Ym2612::Part::kYm2612),
        players_{{megadrive::Player(controller_, 1), megadrive::Player(controller_, 2),
                  megadrive::Player(controller_, 3), megadrive::Player(controller_, 4),
                  megadrive::Player(controller_, 5)}},
        hands_{{megadrive::GunHand(controller_, 1), megadrive::GunHand(controller_, 2)}},
        chosen_{chosen_device(params.sync_settings.get_string("port1")),
                chosen_device(params.sync_settings.get_string("port2"))},
        cartridge_slot_({"cartridge", "Cartridge", {"md", "gen", "smd", "bin", "32x"}, false}, check_image,
                        [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                          image_ = image.empty() ? std::vector<std::uint8_t>{} : megadrive::as_in_cartridge(image);
                          insert(restored);
                        }),
        locked_slot_({"locked", "Cartridge on Sonic & Knuckles", {"md", "gen", "smd", "bin"}, false}, check_image,
                     [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                       locked_image_ = image.empty() ? std::vector<std::uint8_t>{} : megadrive::as_in_cartridge(image);
                       insert(restored);
                     }),
        disc_slot_("cdrom", "CD",
                   [this](const devices::optical::CdImage* disc, bool restored) {
                     if (cd_) {
                       cd_->insert(disc, restored);
                       if (disc != nullptr && !restored) {
                         tell_of_region(*disc);
                       }
                     }
                   }),
        laser_slot_("cdrom", "LaserDisc or CD",
                    [this](const LaserMedium* medium, bool restored) { insert_laser(medium, restored); }),
        message_(params.message) {
    constexpr int kNoiseTaps = 0x0009;
    constexpr int kNoiseLength = 16;
    tones_.set_variant(kNoiseTaps, kNoiseLength, false);
    add_power_buttons();
    cartridge_.lock(&locked_);
    if (licence_check_ && params.firmware) {
      if (auto rom = params.firmware(kTmssRom); rom && rom->size() >= kTmssSize) {
        rom->resize(kTmssSize);
        tmss_rom_ = std::move(*rom);
      }
    }
    if (model_.bios != nullptr) {
      add_mega_cd(params);
      if (model_.laser()) {
        bay_.attach(laser_slot_);
        turn_button_ = controller_.add_button("Disc Side", "Disc");
      } else {
        bay_.attach(disc_slot_);
      }
    }
    if (model_.with_32x) {
      add_mega_32x(params);
    }
    bay_.attach(cartridge_slot_);
    bay_.attach(locked_slot_);
    if (cd_) {
      const std::vector<std::string> extensions{"brm", "crm", "srm", "sav", "ram", "bin"};
      const auto blank = megadrive::formatted_backup();
      memory_.emplace(MediaSlot{"memory", "The CD unit's memory", extensions, false}, batteries_, "Mega-CD",
                      cd_->backup_ram(), std::vector<std::uint8_t>(blank.begin(), blank.end()),
                      cd_memory_format(megadrive::MegaCd::kBackupBytes));
      bay_.attach(memory_->slot());
      if (!extra_ram_.empty()) {
        memory_cartridge_.emplace(MediaSlot{"memory_cartridge", "Backup RAM cartridge", extensions, false}, batteries_,
                                  "Mega-CD RAM cartridge", std::span(extra_ram_),
                                  devices::blank_mega_cd_backup(kExtraRamBytes), cd_memory_format(kExtraRamBytes));
        bay_.attach(memory_cartridge_->slot());
      }
    }
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(sound_domain_);
    add_domain(picture_domain_);
    add_domain(colour_domain_);
    add_domain(scroll_domain_);
    add_domain(cartridge_domain_);
    add_domain(cartridge_ram_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    if (cd_) {
      program_domain_.emplace("CD Program RAM", cd_->program_ram());
      word_domain_.emplace("CD Word RAM", cd_->word_ram());
      sample_domain_.emplace("CD Sample RAM", cd_->sample_ram());
      backup_domain_.emplace("CD Backup RAM", cd_->backup_ram());
      add_domain(*program_domain_);
      add_domain(*word_domain_);
      add_domain(*sample_domain_);
      add_domain(*backup_domain_);
    }
    if (x32_) {
      x32_domain_.emplace("32X SDRAM", x32_->memory());
      buffer_domain_.emplace("32X Frame buffers", x32_->frame_buffers());
      palette_domain_.emplace("32X Palette", x32_->colours());
      add_domain(*x32_domain_);
      add_domain(*buffer_domain_);
      add_domain(*palette_domain_);
    }
    put_settings(params.settings);
    insert(true);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(model_.pal ? kPalCrystal : kNtscCrystal),
            static_cast<std::uint64_t>((model_.pal ? Vdp::kPalLines : Vdp::kNtscLines) * kLineClocks)};
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    if (turn_button_) {
      turn_disc(input.pressed(*turn_button_));
    }
    if (cd_) {
      cd_->begin_frame(clock_ - frame_cycle_);
    }
    if (x32_) {
      x32_->begin_frame((clock_ - frame_cycle_) * kCpuClocks);
    }
    for (megadrive::Player& player : players_) {
      player.sample(input);
    }
    for (megadrive::GunHand& hand : hands_) {
      hand.sample(input);
    }
    cartridge_.restore_kept(); // if what the battery kept has just been loaded
    locked_.restore_kept();
    while (!vdp_.take_frame()) {
      if (stalled_) {
        if (has_to_wait()) {
          cpu_.sync(1);
          continue;
        }
        stalled_ = false;
      }
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    cartridge_.store_kept();
    locked_.store_kept();
    if (megadrive::Svp* const svp = cartridge_.svp()) {
      svp->run_to(clock_);
    }
    if (x32_) {
      x32_->run_to(clock_ * kCpuClocks);
    }
    if (flags.render_video) {
      paint();
    }
    play_to(clock_ * kCpuClocks);
    if (cd_) {
      cd_->run_to(clock_);
      cd_->finish_sound(clock_);
    }
    const FrameResult result = end_frame(flags, frame_cycle_);
    filter();
    return result;
  }

  [[nodiscard]] VideoView video() const override { return view_; }
  [[nodiscard]] AudioView audio() const override { return {std::span<const std::int16_t>(heard_)}; }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kFmUnits = 256;
    constexpr int kFull = 75;
    constexpr int kToneLevel = 48; // beside the FM sound
    const auto volume = static_cast<int>(settings.get_int("volume"));
    music_.set_gain(static_cast<int>(settings.get_int("fm")) * volume * kFmUnits / (kFull * 100));
    tones_.set_volume(static_cast<int>(settings.get_int("tones")) * volume * kToneLevel / (kFull * 100));
    if (cd_) {
      // Of 16 bits each: the disc's sound at a half, the samples' at a quarter
      const int level = static_cast<int>(settings.get_int("cd")) * volume;
      cd_->set_levels(level * kFmUnits / 2 / (kFull * 100), level * kFmUnits / 4 / (kFull * 100));
    }
    if (x32_) {
      x32_->use_recompiler(settings.get_bool("recompiler"));
      x32_->set_level(static_cast<int>(settings.get_int("pulses")) * volume * kFmUnits / (kFull * 100));
    }
    filters_ = settings.get_bool("filter");
    border_ = settings.get_bool("border");
    composite_ = settings.get_string("signal") == "Composite";
    paint();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("megadrive", 2, [&] {
      cartridge_slot_.sync_state(archive);
      locked_slot_.sync_state(archive);
      if (cd_ && archive.section_version() >= 2) {
        memory_->slot().sync_state(archive);
        if (memory_cartridge_) {
          memory_cartridge_->slot().sync_state(archive);
        }
      }
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      if (cd_) {
        if (model_.laser()) {
          laser_slot_.sync_state(archive);
          archive.sync("turning", turning_);
        } else {
          disc_slot_.sync_state(archive);
        }
        cd_->sync_state(archive);
        archive.sync_array("extra_ram", std::span(extra_ram_));
        archive.sync("extra_open", extra_open_);
      }
      if (x32_) {
        x32_->sync_state(archive);
      }
      archive.section("locked", 1, [&] { locked_.sync_state(archive); });
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      z80_.sync_state(archive);
      vdp_.sync_state(archive);
      music_.sync_state(archive);
      tones_.sync_state(archive);
      for (megadrive::Player& player : players_) {
        archive.section("player", 1, [&] { player.sync_state(archive); });
      }
      for (megadrive::Port& port : ports_) {
        port.sync_state(archive);
      }
      if (gun_port_ != nullptr) {
        for (std::size_t gun = 0; gun < hands_.size(); ++gun) {
          archive.section("gun", 1, [&] {
            hands_[gun].sync_state(archive);
            archive.sync("last_row", sights_[gun].last_row);
            archive.sync("due", sights_[gun].due);
          });
        }
      }
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("sound_ram", std::span(sound_ram_));
      archive.sync("vdp_time", vdp_time_);
      archive.sync("z80_time", z80_time_);
      archive.sync("tone_time", tone_time_);
      archive.sync("bus_free", bus_free_);
      archive.sync("stalled", stalled_);
      archive.sync("stolen", stolen_);
      archive.sync("ram_refresh", ram_refresh_);
      archive.sync("cartridge_refresh", cartridge_refresh_);
      archive.sync("level", level_);
      archive.sync("z80_runs", z80_runs_);
      archive.sync("z80_held", z80_held_);
      archive.sync("z80_bank", z80_bank_);
      archive.sync("rom_shown", rom_shown_);
      archive.sync_array("licensed", std::span(licensed_));
      archive.sync_array("filtered", std::span(filtered_));
    });
  }

  // ---- the 68000's bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, upper one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask & ~1U;
    take_bus();
    const std::uint16_t open = cpu_.getIRC();
    if (address >= kRam) {
      wait_for_ram();
      debug_.ram_access(address, false);
      return ram_[address >> 1 & (kRamWords - 1)];
    }
    if (address < 0x800000) {
      wait_for_cartridge();
    }
    return read_bus(address, lanes, open);
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask & ~1U;
    take_bus();
    if (address >= kRam) {
      wait_for_ram();
      debug_.ram_access(address, true);
    } else if (address < 0x800000) {
      wait_for_cartridge();
    }
    write_bus(address, value, lanes);
  }

  // Of the bus' cycles only TAS's write doesn't arrive, save on the last model.
  [[nodiscard]] bool takes_locked_write() const { return model_.locked_write; }
  void acknowledge(int level) {
    vdp_.acknowledge(level);
    set_level();
  }

  void advance(int cycles) {
    advance_clock(cycles);
    ram_refresh_ += cycles;
    cartridge_refresh_ += cycles;
    run_others(clock_ * kCpuClocks);
    set_level();
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) {
    address &= kAddressMask;
    std::uint16_t word = kNothing;
    if (address >= kRam) {
      word = ram_[address >> 1 & (kRamWords - 1)];
    } else if (cd_ && in_mega_cd(address)) {
      word = cd_->peek(address);
    } else if (x32_ && address < 0xA00000 && rom_shown_) {
      word = x32_->peek(address & ~1U);
    } else if (address < 0x400000) {
      word = read_cartridge(address & ~1U, kNothing);
    } else if (address >= 0xA00000 && address < 0xA10000 && (address & 0x7FFF) < 0x4000) {
      return sound_ram_[address % kSoundRamSize];
    }
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >= kRam) {
      put_byte(ram_[address >> 1 & (kRamWords - 1)], address, value);
    } else if (address >= 0xA00000 && address < 0xA10000 && (address & 0x7FFF) < 0x4000) {
      sound_ram_[address % kSoundRamSize] = value;
    }
  }

private:
  static void put_byte(std::uint16_t& word, std::uint64_t address, std::uint8_t value) {
    word = static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0xFF00) | value : (word & 0x00FF) | value << 8);
  }

  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1ULL; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };
  // A memory of words, as the 68000 sees its bytes.
  class WordDomain final : public MemoryDomain {
  public:
    WordDomain(std::string name, std::span<std::uint16_t> words) : name_(std::move(name)), words_(words) {}
    [[nodiscard]] std::string_view name() const override { return name_; }
    [[nodiscard]] std::uint64_t size() const override { return words_.size() * 2; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      const std::uint16_t word = words_[address / 2];
      return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
    }
    void poke(std::uint64_t address, std::uint8_t value) override { put_byte(words_[address / 2], address, value); }

  private:
    std::string name_;
    std::span<std::uint16_t> words_;
  };

  // ---- what is in it ----
  static void check_image(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    constexpr std::size_t kSmallest = 0x200;
    if (image.size() < kSmallest || image.size() > Cartridge::kLargest) {
      throw std::runtime_error("a Mega Drive cartridge has 512 bytes to 32M");
    }
  }

  void add_mega_cd(const CoreCreateParams& params) {
    std::optional<std::vector<std::uint8_t>> bios;
    if (params.firmware) {
      bios = params.firmware(model_.bios);
    }
    if (!bios || bios->size() != megadrive::MegaCd::kBiosBytes) {
      throw std::runtime_error(std::string(model_.name) + " needs its boot ROM, of 128K: see the firmware manager");
    }
    cd_ = std::make_unique<megadrive::MegaCd>(*bios, model_.pal ? kPalCrystal : kNtscCrystal, synth_, model_.laser());
    if (model_.laser()) {
      vdp_.mark_backdrop();
    }
    if (params.sync_settings.get_bool("cd_ram")) {
      extra_ram_.resize(kExtraRamBytes);
    }
  }
  void insert_laser(const LaserMedium* medium, bool restored) {
    if (!cd_) {
      return;
    }
    if (medium != nullptr && medium->laser) {
      cd_->insert(&medium->laser->sides()[medium->side], restored);
    } else {
      cd_->insert(medium != nullptr ? medium->compact.get() : nullptr, restored);
    }
  }
  void turn_disc(bool pressed) {
    if (pressed && !std::exchange(turning_, pressed)) {
      if (const std::optional<std::uint32_t> side = laser_slot_.turn(); side && message_) {
        message_("LaserDisc: side " + std::to_string(*side + 1));
      }
    }
    turning_ = pressed;
  }
  void add_mega_32x(const CoreCreateParams& params) {
    const auto rom = [&](const char* id, std::size_t size) {
      std::optional<std::vector<std::uint8_t>> bytes;
      if (params.firmware) {
        bytes = params.firmware(id);
      }
      if (!bytes || bytes->size() != size) {
        throw std::runtime_error(std::string(model_.name) +
                                 " needs the 32X's three boot ROMs, of 256 bytes, 2K and 1K: see the firmware manager");
      }
      return std::move(*bytes);
    };
    const std::vector<std::uint8_t> vectors = rom(k32xVectors, megadrive::Mega32x::kVectorBytes);
    const std::vector<std::uint8_t> master = rom(k32xMaster, megadrive::Mega32x::kMasterBytes);
    const std::vector<std::uint8_t> slave = rom(k32xSlave, megadrive::Mega32x::kSlaveBytes);
    x32_ = std::make_unique<megadrive::Mega32x>(megadrive::Mega32x::Roms{vectors, master, slave}, cartridge_,
                                                model_.pal, synth_);
    vdp_.mark_backdrop();
  }
  // The CD's 4M are the first while no cartridge is in, else the second.
  [[nodiscard]] bool in_mega_cd(std::uint32_t address) const {
    return (address & 0xC00000) == (cartridge_.present() ? 0x400000U : 0U);
  }
  // The 32X's picture, and its two windows to the cartridge. Its vectors for the 68000 are seen with a cartridge only:
  // with a CD's game the first 4M are the CD's.
  [[nodiscard]] bool is_32x(std::uint32_t address) const { return x32_ && address >= 0x800000; }
  // Sega's cartridge with 128K for what the CD's games keep: its size at 400001h, the RAM from 600001h, a switch at
  // 700001h. It leaves the CD in its place.
  std::uint16_t read_extra_ram(std::uint32_t address, std::uint16_t open) const {
    constexpr std::uint16_t kSizeCode = 4; // 8K, doubled so often
    if (extra_ram_.empty() || address < 0x400000 || address >= 0x800000) {
      return open;
    }
    if (address >= 0x700000) {
      return extra_open_ ? 1 : 0;
    }
    return address < 0x600000 ? kSizeCode : extra_ram_[address >> 1 & (kExtraRamBytes - 1)];
  }
  void write_extra_ram(std::uint32_t address, std::uint8_t value) {
    if (extra_ram_.empty() || address < 0x600000 || address >= 0x800000) {
      return;
    }
    if (address >= 0x700000) {
      extra_open_ = (value & 1) != 0;
    } else if (extra_open_) {
      extra_ram_[address >> 1 & (kExtraRamBytes - 1)] = value;
    }
  }

  // What the batteries keep, in cartridges and in the CD unit.
  void connect_batteries() {
    batteries_.remove();
    std::span<const std::uint8_t> second = megadrive::locked_part(image_);
    if (second.empty() && !image_.empty() && megadrive::find_game(image_).board == Board::LockOn) {
      second = locked_image_;
    }
    if (const auto memory = cartridge_.kept(); !memory.empty()) {
      batteries_.insert(sha1_hex(std::as_bytes(std::span(image_))), memory);
    } else if (const auto other = locked_.kept(); !other.empty()) {
      batteries_.insert(sha1_hex(std::as_bytes(second)), other);
    }
    if (memory_) {
      memory_->connect();
    }
    if (memory_cartridge_) {
      memory_cartridge_->connect();
    }
  }
  // The CD unit's own memory, or the cartridge's.
  static KeptMemory::Format cd_memory_format(std::size_t size) {
    return {[size](auto file) { return devices::mega_cd_backup_of(file, size); },
            [](auto file, const auto& name, auto memory) {
              const std::string extension = file_extension(name);
              const bool same = file.size() == memory.size() && !extension.empty();
              return MediaBay::Written{
                  {memory.begin(), memory.end()}, same ? extension : "brm", !file.empty() && !same};
            }};
  }

  void insert(bool restored) {
    const megadrive::Game game = image_.empty() ? megadrive::Game{} : megadrive::find_game(image_);
    cartridge_.insert(image_, game);
    // Sonic & Knuckles takes the other slot's cartridge, or the one that is in its own file.
    std::span<const std::uint8_t> second = megadrive::locked_part(image_);
    if (second.empty() && game.board == Board::LockOn) {
      second = locked_image_;
    }
    locked_.insert(second, second.empty() ? megadrive::Game{} : megadrive::find_game(second));
    connect_batteries();
    cartridge_domain_.rebind(image_);
    cartridge_ram_domain_.rebind(cartridge_.kept().empty() ? locked_.kept() : cartridge_.kept());
    const megadrive::Header header = megadrive::read_header(image_);
    plug(header);
    if (!restored) {
      tell_of_region(header);
      power_on(); // it goes in with the power off
    }
  }

  void tell_of_region(const megadrive::Header& header) {
    using megadrive::Header;
    const unsigned own = model_.pal ? Header::kEurope : model_.abroad ? Header::kAmerica : Header::kJapan;
    if (message_ && header.regions != 0 && (header.regions & own) == 0) {
      message_((header.regions & Header::kEurope) != 0    ? "This cartridge is for the European console."
               : (header.regions & Header::kAmerica) != 0 ? "This cartridge is for the American console."
                                                          : "This cartridge is for the Japanese console.");
    }
  }

  // A Mega-CD's ROM compares the start of a game's code with its own region's, and takes a disc of another for one of
  // music. That code jumps over itself, further in America's than in Europe's; for the rest the header has to do.
  void tell_of_region(const devices::optical::CdImage& disc) {
    using megadrive::Header;
    constexpr std::size_t kJump = 0x20A;
    constexpr unsigned kAmericasJump = 0x057A;
    constexpr unsigned kEuropesJump = 0x0564;
    std::array<std::uint8_t, devices::optical::kDataSectorBytes> sector{};
    if (!message_ || !disc.read_data(0, sector) ||
        !std::string_view(reinterpret_cast<const char*>(sector.data()), 4).starts_with("SEGA")) {
      return; // music, or no game of Sega's
    }
    const unsigned jump = sector[kJump] << 8 | sector[kJump + 1];
    const unsigned regions = jump == kAmericasJump  ? unsigned{Header::kAmerica}
                             : jump == kEuropesJump ? unsigned{Header::kEurope}
                                                    : megadrive::read_header(sector).regions;
    const unsigned own = model_.pal ? Header::kEurope : model_.abroad ? Header::kAmerica : Header::kJapan;
    if (regions != 0 && (regions & own) == 0) {
      const std::string_view of = (regions & Header::kEurope) != 0    ? "European"
                                  : (regions & Header::kAmerica) != 0 ? "American"
                                                                      : "Japanese";
      message_(std::format("This disc is for the {} Mega-CD, and this one doesn't start it. Choose the {} model.", of, of));
    }
  }

  // The controllers that were chosen, or that the cartridge's header asks for.
  void plug(const megadrive::Header& header) {
    const auto has = [&](char letter) { return header.devices.find(letter) != std::string::npos; };
    const bool six = has('6');
    const bool mouse = has('M') && !has('J') && !six;
    const DeviceChoice pad = {"", "", mouse ? PortDevice::Mouse : PortDevice::Pad, six};
    const DeviceChoice team = {"", "", PortDevice::Team, six};
    DeviceChoice first = chosen_[0].value_or(has('4') ? team : pad);
    // Of the games for guns only some say so.
    const bool menacer = has('G') || header.title.starts_with("MENACER") || header.title.starts_with("T2 ; THE ARCADE");
    const bool justifier = header.title.starts_with("LETHAL ENFORCERS");
    const PortDevice usual = menacer ? PortDevice::Menacer : justifier ? PortDevice::Justifier : PortDevice::Pad;
    DeviceChoice second = chosen_[1].value_or(DeviceChoice{"", "", usual, six});
    if (model_.pads_only) {
      first = {"", "", PortDevice::Pad, true};
    }
    if (first.device == PortDevice::FourWay) {
      second.device = PortDevice::FourWaySelect;
    }
    if (first.device == PortDevice::Team && second.device == PortDevice::Team) {
      second.device = PortDevice::Pad;
    }
    const bool many = first.device == PortDevice::Team || first.device == PortDevice::FourWay;
    ports_[0].plug(first.device, {&players_[0], &players_[1], &players_[2], &players_[3]}, first.six);
    megadrive::Player& next = players_[many ? 4 : 1];
    ports_[1].plug(second.device,
                   second.device == PortDevice::Team
                       ? std::array<megadrive::Player*, 4>{&players_[1], &players_[2], &players_[3], &players_[4]}
                       : std::array<megadrive::Player*, 4>{&next, &next, &next, &next},
                   second.six);
    ports_[0].set_selector(&ports_[1]);
    gun_port_ = nullptr;
    for (megadrive::Port& port : ports_) {
      port.set_hands(&hands_);
      if (port.device() == PortDevice::Menacer || port.device() == PortDevice::Justifier) {
        gun_port_ = &port;
      }
    }
    sights_ = {};
    for (megadrive::Pad& each : cartridge_pads_) {
      each = {};
      each.set_six(six);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    sound_ram_.fill(0);
    vdp_.power_on();
    cartridge_.power_on();
    locked_.power_on();
    for (megadrive::Port& port : ports_) {
      port.power_on();
    }
    licensed_.fill(!licence_check_);
    rom_shown_ = tmss_rom_.empty();
    ram_refresh_ = cartridge_refresh_ = 0;
    extra_open_ = false;
    if (cd_) {
      cd_->begin_frame(clock_ - frame_cycle_);
      cd_->power_on(clock_);
    }
    if (x32_) {
      x32_->begin_frame((clock_ - frame_cycle_) * kCpuClocks);
      x32_->power_on(clock_ * kCpuClocks);
    }
    start();
  }
  void reset_line() override {
    vdp_.reset();
    cartridge_.reset();
    if (cd_) {
      cd_->reset(clock_);
    }
    if (x32_) {
      x32_->reset(clock_ * kCpuClocks);
    }
    start();
  }
  void start() {
    vdp_time_ = z80_time_ = clock_ * kCpuClocks;
    bus_free_ = 0;
    stalled_ = false;
    stolen_ = 0;
    z80_runs_ = false;
    z80_held_ = false;
    z80_bank_ = 0;
    z80_.ResetLine();
    z80_.FlagI = false;
    play_to(clock_ * kCpuClocks);
    music_.reset();
    tones_.reset(false);
    level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- time: the video chip and the Z80 follow the 68000, the one that is behind first ----
  void run_others(std::int64_t end) {
    for (;;) {
      if (vdp_time_ <= z80_time_) {
        if (vdp_time_ > end) {
          return;
        }
        step_video();
      } else {
        if (z80_time_ > end) {
          return;
        }
        z80_time_ += kZ80Clocks;
        if (z80_runs_ && !z80_held_) {
          z80_.ExecuteOne();
        }
      }
    }
  }
  void step_video() {
    vdp_time_ += vdp_.step();
    if (gun_port_ != nullptr) {
      look_with_guns();
    }
  }
  // A gun's spot is a disc; on each of its lines the gun sees light some time after the beam has passed its middle.
  void look_with_guns() {
    constexpr int kLate = 24; // dots after the middle, when the line has been drawn there
    constexpr int kLastDot = 312;
    constexpr int kNarrow = 256; // such a picture has longer dots
    const bool menacer = gun_port_->device() == PortDevice::Menacer;
    // Where the lines of the spot are, from the one aimed at. A Menacer is heard at the eighth.
    const int first = menacer ? -8 : -1;
    const int end = menacer ? 8 : 2;
    const int row = vdp_.picture_row();
    for (std::size_t gun = 0; gun < (menacer ? 1U : 2U); ++gun) {
      Sight& sight = sights_[gun];
      if (sight.due >= 0 && vdp_time_ >= sight.due) {
        sight.due = -1;
        if (gun_port_->light(static_cast<int>(gun), vdp_time_ / kCpuClocks)) {
          vdp_.external_latch();
        }
      }
      const int away = row - hands_[gun].aim_y() * vdp_.picture_height() / (megadrive::GunHand::kAimMost + 1);
      if (row == sight.last_row || away < first || away >= end || row < 0 || row >= vdp_.picture_height()) {
        continue;
      }
      const auto dots = vdp_.picture_dots();
      const int dot_clocks = dots.size() > kNarrow ? 8 : 10;
      const int x = hands_[gun].aim_x() * static_cast<int>(dots.size()) / (megadrive::GunHand::kAimMost + 1);
      if (vdp_.dot() < std::min(x + kLate, kLastDot)) {
        continue;
      }
      sight.last_row = row;
      if (sees_light(dots, x)) {
        sight.due = vdp_time_ + (x - vdp_.dot()) * dot_clocks + (menacer ? kMenacerDelay : kJustifierDelay);
      }
    }
  }
  [[nodiscard]] static bool sees_light(std::span<const std::uint32_t> dots, int x) {
    constexpr int kReach = 6;
    constexpr unsigned kBright = 8; // of 255: T2 is played on a dark blue ground
    const int last = std::min(x + kReach, static_cast<int>(dots.size()) - 1);
    for (int at = std::max(x - kReach, 0); at <= last; ++at) {
      const std::uint32_t colour = dots[static_cast<std::size_t>(at)];
      const unsigned light = (colour >> 16 & 0xFF) * 299 + (colour >> 8 & 0xFF) * 587 + (colour & 0xFF) * 114;
      if (light >= kBright * 1000) {
        return true;
      }
    }
    return false;
  }

  void set_level() {
    if (const int level = vdp_.interrupt_level(); level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // The 68000 waits while the video chip copies, and for the cycles that the Z80 took.
  void take_bus() {
    if (stolen_ >= kCpuClocks) {
      const int cycles = stolen_ / kCpuClocks;
      stolen_ -= cycles * kCpuClocks;
      cpu_.sync(cycles);
    }
    while (has_to_wait()) {
      if (vdp_.frame_ready()) {
        stalled_ = true; // a copy can take many frames: the rest of the wait comes after this instruction
        return;
      }
      cpu_.sync(1);
    }
  }
  [[nodiscard]] bool has_to_wait() const { return vdp_.holds_bus() || clock_ * kCpuClocks < bus_free_; }

  // The memories have to be refreshed: an access that comes then is held up.
  static int refresh_wait(int& count, int first, int period, int most) {
    count %= period;
    return count < first ? 0 : std::min(most, period - count);
  }
  void wait_for_cartridge() {
    constexpr int kPeriod = 128;
    if (const int wait = refresh_wait(cartridge_refresh_, 121, kPeriod, 2); wait != 0) {
      cpu_.sync(wait);
      cartridge_refresh_ -= kPeriod;
    }
  }
  void wait_for_ram() {
    constexpr int kPeriod = 132;
    if (const int wait = refresh_wait(ram_refresh_, 113, kPeriod, 3); wait != 0) {
      cpu_.sync(wait);
      ram_refresh_ = 0;
    }
  }

  // ---- the bus, for whoever has it ----
  std::uint16_t read_cartridge(std::uint32_t address, std::uint16_t open) {
    if (!rom_shown_ && address < 0x400000) {
      const std::size_t at = address % kTmssSize;
      return static_cast<std::uint16_t>(tmss_rom_[at] << 8 | tmss_rom_[at + 1]);
    }
    if (cd_) {
      if (in_mega_cd(address)) {
        return cd_->read(address & 0x3FFFFE, open, clock_);
      }
      if (!cartridge_.present() && !is_32x(address)) {
        return read_extra_ram(address, open);
      }
    }
    if (x32_) {
      return x32_->read(address, open, clock_ * kCpuClocks);
    }
    if (cartridge_.has_pads() && is_cartridge_pads(address)) {
      return read_cartridge_pads();
    }
    if (megadrive::Svp* const svp = cartridge_.svp()) {
      svp->run_to(clock_);
    }
    return cartridge_.read(address, open);
  }

  std::uint16_t read_bus(std::uint32_t address, int lanes, std::uint16_t open) {
    if (address < 0xA00000) {
      return read_cartridge(address, open);
    }
    if (address >= kRam) {
      return ram_[address >> 1 & (kRamWords - 1)];
    }
    if (address < 0xA10000) {
      if (!has_z80_bus()) {
        return open;
      }
      cpu_.sync(1);
      const std::uint8_t value =
          read_sound_space(static_cast<std::uint16_t>((address & 0x7FFF) | (lanes == 1 ? 1 : 0)));
      return static_cast<std::uint16_t>(value << 8 | value);
    }
    if (address < 0xC00000) {
      return read_registers(address, lanes, open);
    }
    return read_video(address, open);
  }

  void write_bus(std::uint32_t address, std::uint16_t value, int lanes) {
    if (address >= kRam) {
      const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
      std::uint16_t& word = ram_[address >> 1 & (kRamWords - 1)];
      word = static_cast<std::uint16_t>((word & ~mask) | (value & mask));
    } else if (address < 0xA00000) {
      if (cd_ && in_mega_cd(address)) {
        cd_->write(address & 0x3FFFFE, value, lanes, clock_);
        return;
      }
      if (cd_ && !cartridge_.present() && !is_32x(address)) {
        write_extra_ram(address, static_cast<std::uint8_t>(value));
        return;
      }
      if (x32_) {
        x32_->write(address, value, lanes, clock_ * kCpuClocks);
        return;
      }
      if (cartridge_.has_pads() && is_cartridge_pads(address)) {
        for (megadrive::Pad& pad : cartridge_pads_) {
          pad.set_th((value & 1) != 0, clock_);
        }
        return;
      }
      if (megadrive::Svp* const svp = cartridge_.svp()) {
        svp->run_to(clock_);
      }
      cartridge_.write(address, value, lanes);
    } else if (address < 0xA10000) {
      if (has_z80_bus()) {
        cpu_.sync(1);
        // Of a word the upper byte arrives.
        write_sound_space(static_cast<std::uint16_t>((address & 0x7FFF) | (lanes == 1 ? 1 : 0)),
                          static_cast<std::uint8_t>(lanes == 1 ? value : value >> 8));
      }
    } else if (address < 0xC00000) {
      write_registers(address, value, lanes);
    } else {
      write_video(address, value, lanes);
    }
  }

  // ---- the registers at A10000h ----
  static constexpr std::uint32_t kPortRegisters = 0xA10000;
  static constexpr std::uint32_t kBusRequest = 0xA11100;
  static constexpr std::uint32_t kSoundReset = 0xA11200;
  static constexpr std::uint32_t kMegaCd = 0xA12000;
  static constexpr std::uint32_t kLicence = 0xA14000;
  static constexpr std::uint32_t kLicenceMap = 0xA14100;
  static constexpr std::uint32_t kBlock = 0xFFFF00;

  std::uint16_t read_registers(std::uint32_t address, int lanes, std::uint16_t open) {
    if ((address & kBlock) == kPortRegisters) {
      if (lanes == 2) {
        return static_cast<std::uint16_t>(open << 8);
      }
      const std::uint8_t value = read_port_register(address >> 1 & 0xF);
      return static_cast<std::uint16_t>(value << 8 | value);
    }
    if ((address & kBlock) == kBusRequest) {
      return static_cast<std::uint16_t>((open & ~0x0100) | (has_z80_bus() ? 0 : 0x0100));
    }
    if (cd_ && (address & kBlock) == kMegaCd) {
      return cd_->read_register(address, clock_);
    }
    if (x32_ && megadrive::Mega32x::has_register(address)) {
      return x32_->read_register(address, open, clock_ * kCpuClocks);
    }
    if (megadrive::Svp* const svp = cartridge_.svp()) {
      svp->run_to(clock_);
    }
    return cartridge_.read_register(address, open);
  }

  // The version, then for the three ports: the data, the control, and three registers each of the serial line.
  std::uint8_t read_port_register(std::uint32_t number) {
    constexpr std::uint8_t kNoExpansion = 0x20;
    if (number == 0) {
      return static_cast<std::uint8_t>((model_.later ? 1 : 0) | (cd_ ? 0 : kNoExpansion) | (model_.pal ? 0x40 : 0) |
                                       (model_.abroad ? 0x80 : 0));
    }
    if (number <= 3) {
      polled_ = true;
      return ports_[number - 1].read_data(clock_);
    }
    if (number <= 6) {
      return ports_[number - 4].control();
    }
    const megadrive::Port& port = ports_[(number - 7) / 3];
    switch ((number - 7) % 3) {
    case 0:
      return port.serial_out;
    case 1:
      return 0;
    default:
      return port.serial_control;
    }
  }

  void write_registers(std::uint32_t address, std::uint16_t value, int lanes) {
    const auto low = static_cast<std::uint8_t>(value);
    if ((address & kBlock) == kPortRegisters) {
      if ((lanes & 1) != 0) {
        write_port_register(address >> 1 & 0xF, low);
      }
    } else if ((address & kBlock) == kBusRequest) {
      if ((lanes & 2) != 0) {
        z80_held_ = (value & 0x100) != 0;
      }
    } else if ((address & kBlock) == kSoundReset) {
      if ((lanes & 2) != 0) {
        set_z80_reset((value & 0x100) == 0);
      }
    } else if (cd_ && (address & kBlock) == kMegaCd) {
      cd_->write_register(address, value, lanes, clock_);
    } else if (x32_ && megadrive::Mega32x::has_register(address)) {
      x32_->write_register(address, value, lanes, clock_ * kCpuClocks);
    } else if (address == kLicence || address == kLicence + 2) {
      constexpr std::array<std::uint16_t, 2> kName = {0x5345, 0x4741}; // SEGA
      const std::size_t half = address >> 1 & 1;
      if (licence_check_ && lanes == 3) {
        licensed_[half] = value == kName[half];
      }
    } else if (address == kLicenceMap) {
      if (!tmss_rom_.empty() && (lanes & 1) != 0) {
        rom_shown_ = (value & 1) != 0;
      }
    } else {
      if (megadrive::Svp* const svp = cartridge_.svp()) {
        svp->run_to(clock_);
      }
      cartridge_.write_register(address, value, lanes);
    }
  }
  void write_port_register(std::uint32_t number, std::uint8_t value) {
    if (number == 0) {
      return;
    }
    if (number <= 3) {
      ports_[number - 1].write_data(value, clock_);
    } else if (number <= 6) {
      ports_[number - 4].write_control(value, clock_);
    } else {
      constexpr std::uint8_t kWritable = 0xF8;
      megadrive::Port& port = ports_[(number - 7) / 3];
      if ((number - 7) % 3 == 0) {
        port.serial_out = value;
      } else if ((number - 7) % 3 == 2) {
        port.serial_control = value & kWritable;
      }
    }
  }

  // Two more pads in Codemasters' cartridges: the third's lines are the lower byte.
  static constexpr bool is_cartridge_pads(std::uint32_t address) { return address == 0x38FFFE || address == 0x3FFFFE; }
  std::uint16_t read_cartridge_pads() {
    polled_ = true;
    const std::uint8_t third = cartridge_pads_[0].lines(players_[2].held(), clock_);
    const std::uint8_t fourth = cartridge_pads_[1].lines(players_[3].held(), clock_);
    return static_cast<std::uint16_t>(fourth << 8 | third | (cartridge_pads_[0].th() ? 0x40 : 0));
  }

  // ---- the video chip's ports ----
  std::uint16_t read_video(std::uint32_t address, std::uint16_t open) {
    if ((address & 0x0700E0) != 0 || !is_licensed()) {
      return open; // the console would stop here
    }
    switch (address >> 2 & 7) {
    case 0:
      vdp_.ask_data();
      wait_while([this] { return !vdp_.data_ready(); });
      return vdp_.read_data();
    case 1:
      return static_cast<std::uint16_t>((open & ~unsigned{Vdp::kStatusBits}) | vdp_.read_status());
    case 2:
    case 3:
      return vdp_.read_counters();
    default:
      return open;
    }
  }
  void write_video(std::uint32_t address, std::uint16_t value, int lanes) {
    if ((address & 0x0700E0) != 0 || !is_licensed()) {
      return;
    }
    switch (address >> 2 & 7) {
    case 0:
      wait_while([this] { return vdp_.queue_full(); });
      vdp_.write_data(value);
      break;
    case 1:
      vdp_.write_control(value);
      break;
    case 4:
    case 5:
      if ((lanes & 1) != 0) {
        play_to(z80_has_bus_ ? z80_time_ : clock_ * kCpuClocks);
        tones_.write_byte(static_cast<std::uint8_t>(value));
      }
      break;
    case 6:
      vdp_.write_test_address(value);
      break;
    case 7:
      vdp_.write_test_data(value);
      break;
    default:
      break;
    }
    set_level();
  }
  [[nodiscard]] bool is_licensed() const { return licensed_[0] && licensed_[1]; }

  // Whoever asked waits for the chip. A read that was never set up would wait for ever.
  template <class Busy>
  void wait_while(Busy busy) {
    constexpr int kMost = 20'000;
    for (int count = 0; count < kMost && busy(); ++count) {
      if (z80_has_bus_) {
        step_video();
        z80_time_ = std::max(z80_time_, vdp_time_);
      } else {
        cpu_.sync(1);
      }
    }
  }

  // For the video chip.
  std::uint16_t vdp_read(std::uint32_t address) {
    address &= kAddressMask & ~1U;
    if (address >= kRam) {
      return ram_[address >> 1 & (kRamWords - 1)];
    }
    if (address < 0xA00000) {
      if (cd_ && in_mega_cd(address)) {
        return cd_->read_copying(address & 0x3FFFFE, clock_);
      }
      if (megadrive::Svp* const svp = cartridge_.svp()) {
        svp->run_to(clock_);
        return cartridge_.read_copying(address);
      }
      return read_cartridge(address, kNothing);
    }
    return kNothing;
  }
  void vdp_sound_interrupt(bool on) { z80_.FlagI = on; }
  void vdp_line_blank(bool on) {
    if (on && x32_) {
      x32_->end_line(vdp_.line(), vdp_time_);
    }
  }

  // ---- the Z80's side ----
  [[nodiscard]] bool has_z80_bus() const { return z80_runs_ && z80_held_; }
  void set_z80_reset(bool on) {
    if (on == !z80_runs_) {
      return;
    }
    z80_runs_ = !on;
    if (on) {
      play_to(clock_ * kCpuClocks);
      music_.reset();
    } else {
      z80_.ResetLine();
    }
  }

  std::uint8_t read_sound_space(std::uint16_t address) {
    if (address < 0x4000) {
      return sound_ram_[address % kSoundRamSize];
    }
    if (address < 0x6000) {
      play_music();
      return music_.status();
    }
    return 0xFF;
  }
  void write_sound_space(std::uint16_t address, std::uint8_t value) {
    if (address < 0x4000) {
      sound_ram_[address % kSoundRamSize] = value;
    } else if (address < 0x6000) {
      play_music();
      const int bank = address >> 1 & 1;
      if ((address & 1) == 0) {
        music_.write_address(bank, value);
      } else {
        music_.write_data(bank, value);
      }
    } else if (address < 0x6100) {
      z80_bank_ = static_cast<std::uint16_t>(z80_bank_ >> 1 | (value & 1) << 8);
    } else if (address >= 0x7F00) {
      write_outside(0xC00000U | (address & 0xFFU), value);
    }
  }

  // The Z80 takes the 68000's bus for a byte.
  void take_bus_for_z80() {
    constexpr int kOwnWait = 3;
    constexpr int kTheOthersWait = 68;
    z80_time_ += std::int64_t{kOwnWait} * kZ80Clocks;
    while (vdp_.holds_bus() && !vdp_.frame_ready()) {
      step_video();
      z80_time_ = std::max(z80_time_, vdp_time_);
      bus_free_ = vdp_time_;
    }
    stolen_ += kTheOthersWait;
  }
  std::uint8_t read_outside(std::uint32_t address) {
    take_bus_for_z80();
    const bool there = address < 0xA00000 || (address >= 0xA10000 && address < 0xA20000) ||
                       (address >= 0xC00000 && address < 0xC00100);
    if (!there) { // nor can it read the 68000's RAM
      return 0xFF;
    }
    z80_has_bus_ = true;
    const std::uint16_t word = read_bus(address & ~1U, (address & 1) != 0 ? 1 : 2, 0);
    z80_has_bus_ = false;
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }
  void write_outside(std::uint32_t address, std::uint8_t value) {
    take_bus_for_z80();
    const bool there = address < 0xA00000 || (address >= 0xA10000 && address < 0xA20000) ||
                       (address >= 0xC00000 && address < 0xC00100) || address >= kRam;
    if (there) {
      z80_has_bus_ = true;
      write_bus(address & ~1U, static_cast<std::uint16_t>(value << 8 | value), (address & 1) != 0 ? 1 : 2);
      z80_has_bus_ = false;
    }
  }

  std::uint8_t z80_read(std::uint16_t address) {
    if (address >= 0x8000) {
      return read_outside(static_cast<std::uint32_t>(z80_bank_) << 15 | (address & 0x7FFFU));
    }
    return address >= 0x7F00 ? read_outside(0xC00000U | (address & 0xFFU)) : read_sound_space(address);
  }
  void z80_write(std::uint16_t address, std::uint8_t value) {
    if (address >= 0x8000) {
      write_outside(static_cast<std::uint32_t>(z80_bank_) << 15 | (address & 0x7FFFU), value);
    } else {
      write_sound_space(address, value);
    }
  }

  // ---- the sound ----
  [[nodiscard]] std::int64_t frame_start() const { return clock_ - frame_cycle_; }
  // Up to the one that writes, but never past the 68000, where a frame may end.
  void play_music() {
    music_.run_to(std::min(clock_, z80_held_ ? clock_ : z80_time_ / kCpuClocks), synth_, frame_start());
  }
  void play_to(std::int64_t end) {
    end = std::min(end, clock_ * kCpuClocks);
    if (end == clock_ * kCpuClocks) {
      music_.run_to(clock_, synth_, frame_start());
    }
    while (tone_time_ + kToneClocks <= end) {
      tone_time_ += kToneClocks;
      const std::int64_t time = tone_time_ / kCpuClocks - frame_start();
      tones_.tick(false, 0, synth_, static_cast<std::uint32_t>(std::max<std::int64_t>(time, 0)));
    }
  }

  // The console's own low pass before the loudspeaker: one pole at 2.84 kHz.
  void filter() {
    constexpr int kPart = 21'880; // of 65536: 1 - exp(-2 pi 2840 / 44100)
    constexpr int kScale = 256;
    const std::span<const std::int16_t> made = MachineBase::audio().samples;
    heard_.assign(made.begin(), made.end());
    if (!filters_) {
      return;
    }
    for (std::size_t index = 0; index < heard_.size(); ++index) {
      std::int32_t& level = filtered_[index & 1];
      const std::int64_t rest = std::int64_t{heard_[index]} * kScale - level;
      level += static_cast<std::int32_t>(rest * kPart / 65'536);
      heard_[index] = static_cast<std::int16_t>(std::clamp(level / kScale, -32'768, 32'767));
    }
  }

  // ---- the picture ----
  void paint() {
    if (cd_ && model_.laser()) {
      paint_before_laser();
      return;
    }
    view_ = x32_ ? megadrive::arrange_picture(vdp_, model_.pal, border_, picture_,
                                              [this](int line) { return std::as_const(*x32_).line(line); })
                 : megadrive::arrange_picture(vdp_, model_.pal, border_, picture_);
    show_on_television();
  }

  // One crystal makes the colour carrier and the dots: with 320 of them on a line eight cycles to fifteen, in PAL two
  // to three; with 256 two to three, in PAL five to six. Where a picture has lines of both, its finer dots are a
  // quarter of the one and a fifth of the other, and come to the same.
  void show_on_television() {
    if (!composite_) {
      return;
    }
    using Signal = devices::RgbTelevision::Signal;
    const Signal signal = view_.width >= megadrive::kFineWidth
                              ? (model_.pal ? Signal{true, 1, 6} : Signal{false, 2, 15})
                          : view_.width >= Vdp::kWideDots ? (model_.pal ? Signal{true, 2, 3} : Signal{false, 8, 15})
                                                          : (model_.pal ? Signal{true, 5, 6} : Signal{false, 2, 3});
    view_.pixels = television_.show(view_.pixels, view_.width, view_.height, view_.pitch, signal);
    view_.pitch = view_.width;
  }

  void paint_before_laser() {
    const devices::optical::LaserPicture laser = cd_->laser_picture();
    if (laser.width != 0) {
      view_ = megadrive::arrange_before_laser(vdp_, border_, picture_, laser);
      return;
    }
    view_ = megadrive::arrange_picture(vdp_, model_.pal, border_, picture_);
    for (std::uint32_t& dot : picture_) {
      dot |= 0xFF000000U; // the chip marks its backdrop
    }
    show_on_television();
  }

  const Model& model_;
  const bool licence_check_;
  std::vector<std::uint8_t> tmss_rom_;
  Processor cpu_{*this};
  SoundCpu z80_;
  Vdp vdp_;
  Ym2612 music_;
  devices::Sn76489 tones_;
  std::vector<std::uint8_t> image_;        // the cartridge's
  std::vector<std::uint8_t> locked_image_; // the second slot's
  Cartridge cartridge_;
  Cartridge locked_;
  std::unique_ptr<megadrive::MegaCd> cd_;
  std::unique_ptr<megadrive::Mega32x> x32_;
  static constexpr std::size_t kExtraRamBytes = 0x20000;
  std::vector<std::uint8_t> extra_ram_;
  bool extra_open_ = false;
  CartridgeBatteries batteries_{"MegaDrive-cartridges"};
  std::array<megadrive::Player, 5> players_;
  std::array<megadrive::GunHand, 2> hands_;
  // What a gun looks at: the next line of its spot, and when the console hears of the one before.
  struct Sight {
    int last_row = -1;
    std::int64_t due = -1;
  };
  std::array<Sight, 2> sights_{};
  megadrive::Port* gun_port_ = nullptr; // the one with a light gun
  std::array<megadrive::Port, 3> ports_{};
  std::array<megadrive::Pad, 2> cartridge_pads_{};
  std::array<std::optional<DeviceChoice>, 2> chosen_;
  std::array<std::uint16_t, kRamWords> ram_{};
  std::array<std::uint8_t, kSoundRamSize> sound_ram_{};

  // In the crystal's clocks: up to where each has run.
  std::int64_t vdp_time_ = 0;
  std::int64_t z80_time_ = 0;
  std::int64_t tone_time_ = 0;
  std::int64_t bus_free_ = 0; // when a copy ended that the Z80 has waited for
  bool stalled_ = false;      // the 68000 still has to wait for the bus
  int stolen_ = 0;            // by the Z80, from the 68000
  int ram_refresh_ = 0;       // cycles since the last
  int cartridge_refresh_ = 0;
  int level_ = 0;            // the interrupts'
  bool z80_runs_ = false;    // it isn't held in reset
  bool z80_held_ = false;    // the 68000 wants its bus
  bool z80_has_bus_ = false; // the other way round, for one access
  std::uint16_t z80_bank_ = 0;
  bool rom_shown_ = true; // the cartridge, and not the licence check's ROM
  std::array<bool, 2> licensed_{};

  bool filters_ = true;
  bool border_ = false;
  std::array<std::int32_t, 2> filtered_{};
  std::vector<std::int16_t> heard_;
  std::vector<std::uint32_t> picture_;
  VideoView view_{};
  bool composite_ = false;
  devices::RgbTelevision television_;

  ImageSlot cartridge_slot_;
  ImageSlot locked_slot_;
  std::optional<KeptMemory> memory_, memory_cartridge_; // for saved games, with a CD unit
  DiscSlot disc_slot_;
  LaserDiscSlot laser_slot_;
  std::optional<std::size_t> turn_button_;
  bool turning_ = false;
  SlotBay bay_;
  MessageSink message_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  WordDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain sound_domain_{"Sound RAM", std::span<std::uint8_t>(sound_ram_)};
  WordDomain picture_domain_{"VRAM", vdp_.video_ram()};
  WordDomain colour_domain_{"Colour RAM", vdp_.colour_ram()};
  WordDomain scroll_domain_{"Scroll RAM", vdp_.scroll_ram()};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", std::span<std::uint8_t>{}};
  std::optional<WordDomain> program_domain_;
  std::optional<WordDomain> word_domain_;
  std::optional<WordDomain> x32_domain_;
  std::optional<WordDomain> buffer_domain_;
  std::optional<ByteSpanDomain> sample_domain_;
  std::optional<ByteSpanDomain> backup_domain_;
  std::optional<WordDomain> palette_domain_;
};

std::uint8_t SoundLink::FetchMemory(std::uint16_t address) { return machine_->z80_read(address); }
std::uint8_t SoundLink::ReadMemory(std::uint16_t address) { return machine_->z80_read(address); }
void SoundLink::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->z80_write(address, value); }

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}

std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = board(*this).bus_read(address, odd ? 1 : 2);
  return static_cast<std::uint8_t>(odd ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address, 3); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  // a byte goes out on both halves of the bus
  board(*this).bus_write(address, static_cast<std::uint16_t>((value << 8) | value), (address & 1) != 0 ? 1 : 2);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).bus_write(address, value, 3); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
bool Moira::acceptsTasWrite(std::uint32_t /*address*/) const { return board(*this).takes_locked_write(); }
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* /*vector*/) const {
  board(*this).acknowledge(level);
  return IrqMode::AUTO;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_ACCEPTS_TAS_WRITE
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class MegaDriveFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"megadrive",
                                "",
                                "Mega Drive",
                                "Sega Mega Drive and Genesis",
                                "ares team, jsgroth, Fabio Priuli, Vas Crabb, MetalliC, Vitrine contributors",
                                "Sega's console of 1988 with a 68000: the Mega Drives of Japan and Europe, the "
                                "Geneses of America, the Mega Jet and the Nomad, and those with a Mega-CD or a 32X.",
                                "Sega",
                                1988};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model == "nomad"; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return flat_screen(model) ? emu::LcdDots::Dark : emu::LcdDots::None;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const Model& model : kModels) {
        const bool cd = model.bios != nullptr;
        ModelParts part{model.value,
                        model.pal ? "Motorola 68000, 7.60 MHz; Zilog Z80, 3.55 MHz"
                                  : "Motorola 68000, 7.67 MHz; Zilog Z80, 3.58 MHz",
                        model.video,
                        model.later ? "Yamaha YM3438, SN76489 in the video chip"
                                    : "Yamaha YM2612, SN76489 in the video chip",
                        "64K, 64K for the picture, 8K for the sound",
                        "cartridge"};
        if (cd) {
          part.processor = model.pal ? "Motorola 68000, 7.60 MHz; Motorola 68000, 12.5 MHz; Zilog Z80, 3.55 MHz"
                                     : "Motorola 68000, 7.67 MHz; Motorola 68000, 12.5 MHz; Zilog Z80, 3.58 MHz";
          part.sound = model.later ? "Yamaha YM3438, SN76489 in the video chip, Ricoh RF5C164, CD"
                                   : "Yamaha YM2612, SN76489 in the video chip, Ricoh RF5C164, CD";
          part.memory = "64K, 64K for the picture, 8K for the sound; the CD's 512K, 256K, 64K for samples, 8K kept";
          part.media = model.laser() ? "LaserDisc, CD, cartridge" : "CD, cartridge";
        }
        if (model.with_32x) {
          part.processor = model.pal
                               ? "Motorola 68000, 7.60 MHz; two Hitachi SH7604 (SH-2), 22.8 MHz; Zilog Z80, 3.55 MHz"
                               : "Motorola 68000, 7.67 MHz; two Hitachi SH7604 (SH-2), 23.0 MHz; Zilog Z80, 3.58 MHz";
          part.video = "Sega 315-5660; the 32X's own picture of 32,768 colours";
          part.sound = "Yamaha YM3438, SN76489 in the video chip, pulses of the 32X";
          part.memory = "64K, 64K for the picture, 8K for the sound; the 32X's 256K, 256K for its picture";
        }
        if (cd && model.with_32x) {
          part.processor = model.pal ? "Motorola 68000, 7.60 MHz; Motorola 68000, 12.5 MHz; two Hitachi SH7604 (SH-2), "
                                       "22.8 MHz; Zilog Z80, 3.55 MHz"
                                     : "Motorola 68000, 7.67 MHz; Motorola 68000, 12.5 MHz; two Hitachi SH7604 (SH-2), "
                                       "23.0 MHz; Zilog Z80, 3.58 MHz";
          part.sound = "Yamaha YM3438, SN76489 in the video chip, Ricoh RF5C164, CD, pulses of the 32X";
          part.memory =
              "64K, 64K for the picture, 8K for the sound; the CD's 512K, 256K, 64K for samples, 8K kept; the "
              "32X's 256K, 256K for its picture";
        }
        parts.push_back(part);
      }
      return parts;
    }();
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
                      "Many games look at the console's region, and start on their own only. America and Japan have 60 "
                      "pictures a second, Europe 50.",
                      "genesis", std::move(models));
      std::vector<SettingOption> first = {{"Automatic", "What the game asks for"}};
      std::vector<SettingOption> second = {{"Automatic", "A control pad as the first"}};
      for (std::size_t index = 0; index < kDevices.size(); ++index) {
        first.push_back({kDevices[index].value, kDevices[index].label});
        if (index < kSecondPortDevices || kDevices[index].device == PortDevice::None) {
          second.push_back({kDevices[index].value, kDevices[index].label});
        }
      }
      schema.add_enum("port1", "Controller 1",
                      "What is in the first controller port. With an adapter for four pads there, the second port is "
                      "player 5's.",
                      "Automatic", std::move(first));
      schema.add_enum("port2", "Controller 2", "What is in the second controller port.", "Automatic",
                      std::move(second));
      schema.add_bool(
          "tmss", "Licence check",
          "The later models show Sega's licence screen, and keep the picture off until a game has given its "
          "maker's name. Some early games don't, and stop there.",
          false);
      schema.add_bool("cd_ram", "Backup RAM cartridge",
                      "Models with a CD drive: 128K more for what the games keep, in the cartridge slot.", false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("border", "Border", "The picture with its border, in the colour that the game chose.", false);
      schema.add_enum("signal", "Signal",
                      "The picture as the console makes it, or as a television shows it by the aerial or video lead: "
                      "colours smear a little, and fine patterns blend into the shades and the see-through water that "
                      "many games draw with them.",
                      "Clean", {{"Clean", "Clean"}, {"Composite", "Composite (a TV)"}});
      schema.add_bool("filter", "Low-pass filter", "The consoles take the edge off their sound.", true);
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      schema.add_int("fm", "FM level", "The YM2612's part, in percent.", 100, 0, 100);
      schema.add_int("tones", "Tone level", "The tone generator's part, in percent.", 100, 0, 100);
      schema.add_int("cd", "CD level", "The disc's sound and the Mega-CD's samples, in percent.", 100, 0, 100);
      schema.add_int("pulses", "32X level", "The 32X's part, in percent.", 100, 0, 100);
      schema.add_bool(
          "recompiler", "32X recompiler",
          "Translates the programs of the 32X's two processors into this computer's own instructions, which "
          "is faster. What the console does stays the same.",
          true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kTmssRom,
         "Mega Drive: the licence check's ROM",
         false,
         {{"453fca4e1db6fae4a10657c4451bccbb71955628", 0x4000, "tmss_usa.bin"}}},
        {"megadrive.megacd",
         "Mega-CD, Europe: the boot ROM",
         false,
         {{"f891e0ea651e2232af0c5c4cb46a0cae2ee8f356", megadrive::MegaCd::kBiosBytes,
           "megacd_model1_bios_1_00_e.bin"}}},
        {"megadrive.segacd",
         "Sega CD: the boot ROM",
         false,
         {{"f4f315adcef9b8feb0364c21ab7f0eaf5457f3ed", megadrive::MegaCd::kBiosBytes, "mpr-15045b.bin"}}},
        {"megadrive.megacd_jp",
         "Mega-CD, Japan: the boot ROM",
         false,
         {{"204758d5a64c24e96e1a9fe6bd82e1878fef7ade", megadrive::MegaCd::kBiosBytes, "mpr-14837.bin"},
          {"bbf729a1aaa1667b783749299e1ad932aaf5f253", megadrive::MegaCd::kBiosBytes, "mpr-14088h.bin"},
          {"4846f448160059a7da0215a5df12ca160f26dd69", megadrive::MegaCd::kBiosBytes, "epr-14088e.bin"},
          {"d60cb5a53f26d6b13e354bc149217587f2301718", megadrive::MegaCd::kBiosBytes, "mpr-14088c.bin"},
          {"27d11c3836506f01ee81cd142c0cd8b51abebbd2", megadrive::MegaCd::kBiosBytes, "epr-14088b.bin"},
          {"e13666c76fa0a2e94e2f651b26b0fd625bf55f07", megadrive::MegaCd::kBiosBytes, "epr-14088d.bin"},
          {"f30d109d1c2f7c9feaf38600c65834261db73d1f", megadrive::MegaCd::kBiosBytes, "100c.bin"},
          {"e4193c6ae44c3cea002707d2a88f1fbcced664de", megadrive::MegaCd::kBiosBytes, "epr-14536h.bin"}}},
        {"megadrive.segacd2",
         "Sega CD, second model: the boot ROM",
         false,
         {{"328a3228c29fba244b9db2055adc1ec4f7a87e6b", megadrive::MegaCd::kBiosBytes, "mpr-15764-t.bin"},
          {"5a8c4b91d3034c1448aac4b5dc9a6484fce51636", megadrive::MegaCd::kBiosBytes, "us_scd2_930314.bin"},
          {"5adb6c3af218c60868e6b723ec47e36bbdf5e6f0", megadrive::MegaCd::kBiosBytes, "segacd_model2_bios_2_00w_u.bin"},
          {"bd3ee0c8ab732468748bf98953603ce772612704", megadrive::MegaCd::kBiosBytes,
           "segacd_model2_bios_2_00_u.bin"}}},
        {"megadrive.megacd2",
         "Mega-CD II, Europe: the boot ROM",
         false,
         {{"aa4bb1803b06714fbc04d8a209161876796dd511", megadrive::MegaCd::kBiosBytes, "mpr-15811-t.bin"},
          {"67bf3970ca5a05fd5ce3d6c446789c5d971b98a4", megadrive::MegaCd::kBiosBytes, "mpr-15512a.bin"},
          {"939f173cadc41e996a3c34498da1bf55e7e18ff8", megadrive::MegaCd::kBiosBytes, "mpr-15512.bin"}}},
        {"megadrive.megacd2_jp",
         "Mega-CD 2, Japan: the boot ROM",
         false,
         {{"4d1251a6973d932e734ae5e8c6b9b55eb40e4143", megadrive::MegaCd::kBiosBytes, "mpr-15398.bin"}}},
        {"megadrive.wondermega",
         "Wondermega: the boot ROM",
         false,
         {{"3fc9358072f74bd24e3e297ea11b2bf15a7af891", megadrive::MegaCd::kBiosBytes, "g301.bin"}}},
        {"megadrive.wondermega2",
         "Wondermega M2: the boot ROM",
         false,
         {{"b3f32e409bd5508c89ed8be33d41a58d791d0e5d", megadrive::MegaCd::kBiosBytes,
           "wondermega_m2_bios_2_00_j.bin"}}},
        {"megadrive.xeye",
         "X'Eye: the boot ROM",
         false,
         {{"651f14d5a5e0ecb974a60c0f43b1d2006323fb09", megadrive::MegaCd::kBiosBytes, "g304.bin"}}},
        {"megadrive.cdx",
         "CDX: the boot ROM",
         false,
         {{"2b125c0545afa089b617f2558e686ea723bdc06e", megadrive::MegaCd::kBiosBytes, "segacdx_bios_2_21_u.bin"}}},
        {"megadrive.multimega",
         "Multi-Mega: the boot ROM",
         false,
         {{"75548ac9aaa6e81224499f9a1403b2b42433f5b7", megadrive::MegaCd::kBiosBytes, "opr-16140.bin"},
          {"73fc9c014ad803e9e7d8076b3642a8a5224b3e51", megadrive::MegaCd::kBiosBytes, "multimega_bios_2_21_e.bin"}}},
        {"megadrive.csdg1m",
         "CSD-G1M: the boot ROM",
         false,
         {{"219d284dcf63ce366a4dc6d1ff767a0d2eea283d", megadrive::MegaCd::kBiosBytes, "mpr-15768-t.bin"}}},
        {kLaserBios,
         "LaserActive, Sega's module, America: the boot ROM",
         false,
         {{"aa811861f8874775075bd3f53008c8aaf59b07db", megadrive::MegaCd::kBiosBytes, "laseractive_bios_1_04_u.bin"},
          {"8af162223bb12fc19b414f126022910372790103", megadrive::MegaCd::kBiosBytes, "laseractive_bios_1_02_u.bin"}}},
        {kLaserBiosJapan,
         "LaserActive, Sega's module, Japan: the boot ROM",
         false,
         {{"f7101b40cae0484a0f43f3bbee2d55033ff1e3ec", megadrive::MegaCd::kBiosBytes, "laseractive_bios_1_05_j.bin"},
          {"26237b333db4a4c6770297fa5e655ea95840d5d9", megadrive::MegaCd::kBiosBytes, "laseractive_bios_1_02_j.bin"},
          {"bc746df0c5d2b779ca41a94954b60d6ac6a7c2a3", megadrive::MegaCd::kBiosBytes, "laseractive_bios_1_01_j.bin"}}},
        {k32xVectors,
         "32X: the 68000's vectors",
         false,
         {{"dbebd76a448447cb6e524ac3cb0fd19fc065d944", megadrive::Mega32x::kVectorBytes, "32x_g_bios.bin"}}},
        {k32xMaster,
         "32X: the first SH-2's boot ROM",
         false,
         {{"1e5b0b2441a4979b6966d942b20cc76c413b8c5e", megadrive::Mega32x::kMasterBytes, "32x_m_bios.bin"},
          {"ed73a47f186b373b8eff765f84ef26c3d9ef6cb0", megadrive::Mega32x::kMasterBytes, "32x_m_bios_sdk.bin"}}},
        {k32xSlave,
         "32X: the second SH-2's boot ROM",
         false,
         {{"4103668c1bbd66c5e24558e73d4f3f92061a109a", megadrive::Mega32x::kSlaveBytes, "32x_s_bios.bin"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys{{"Disc Side", "Backspace"}};
    constexpr std::array<std::array<const char*, 3>, 12> kPad = {{{"Up", "Up", "Up"},
                                                                  {"Down", "Down", "Down"},
                                                                  {"Left", "Left", "Left"},
                                                                  {"Right", "Right", "Right"},
                                                                  {"A", "Z, Mouse Left", "X"},
                                                                  {"B", "X, Mouse Middle", "A"},
                                                                  {"C", "C, Mouse Right", "B"},
                                                                  {"X", "A", "LB"},
                                                                  {"Y", "S", "Y"},
                                                                  {"Z", "D", "RB"},
                                                                  {"Start", "Return", "Start"},
                                                                  {"Mode", "Tab", "Back"}}};
    constexpr std::size_t kCross = 4;
    for (int player = 1; player <= 4; ++player) {
      const std::string pad = "Pad" + std::to_string(player) + " ";
      for (std::size_t index = 0; index < kPad.size(); ++index) {
        std::string binding = player == 1 ? std::string(kPad[index][1]) + ", " : std::string();
        binding += pad + kPad[index][2];
        if (index < kCross) {
          binding += ", " + pad + "LStick" + kPad[index][2];
        }
        keys["P" + std::to_string(player) + " " + kPad[index][0]] = binding;
      }
    }
    keys["Gun 1 Trigger"] = "Mouse Left";
    keys["Gun 1 B"] = "Mouse Right";
    keys["Gun 1 C"] = "Mouse Middle";
    keys["Gun 1 Start"] = "Space";
    return keys;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace genesis

const emu::CoreFactory& megadrive_factory() {
  static const genesis::MegaDriveFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
