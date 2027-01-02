// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/sfc/cpu/, ares/sfc/system/ (the map, who runs when), Copyright (c) 2004-2025
// ares team, Near et al

// Nintendo's Super Famicom of 1990, the Super Nintendo outside Japan: a 65C816 with DMA in the 5A22, 128K of RAM, two
// picture chips with 64K, and a sound unit with a processor and 64K of its own.
//
//   000000h  in the banks 00h to 3Fh and 80h to BFh: 8K of the RAM; 2100h the registers of the picture chips, 2140h the
//            ports of the sound unit, 2180h one into the RAM; 4000h the 5A22's own; the rest is the cartridge's
//   7E0000h  the RAM
//
// Time is the console's crystal. The processor leads; the picture chips and the sound unit follow when it looks at them
// or changes something, and when a picture ends. See docs/snes.md.

#include "cores/snes/snes.h"

#include "common/sha1.h"
#include "cores/shared/barcode_keys.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/w65816_debug.h"
#include "cores/snes/cartridge.h"
#include "cores/snes/controllers.h"
#include "cores/snes/msu1.h"
#include "devices/soc/s_cpu/s_cpu.h"
#include "devices/soc/snes_sound/snes_sound.h"
#include "devices/video/snes_ppu/snes_ppu.h"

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
namespace snes {

using namespace vitrine::emu;
using devices::SnesBeam;
using devices::SnesPpu;
using devices::SnesSound;

constexpr int kNtscCrystal = 21'477'273;
constexpr int kPalCrystal = 21'281'370;
constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRamSize = 0x20000;
constexpr std::size_t kLowRam = 0x2000; // that is in every bank
constexpr const char* kBootRom = "snes.ipl";
constexpr const char* kSufamiRom = "snes.sufami";
constexpr const char* kSatellaviewRom = "snes.bsx";
constexpr const char* kSuperGameBoyRom = "snes.sgb";
constexpr const char* kSuperGameBoy2Rom = "snes.sgb2";

struct Model {
  const char* value;
  const char* name;
  bool pal;
  bool abroad; // not Japan
  bool one_chip;
};
constexpr std::array<Model, 5> kModels = {{{"snes", "Super Nintendo (America)", false, true, false},
                                           {"snes_pal", "Super Nintendo (Europe)", true, true, false},
                                           {"sfc", "Super Famicom (Japan)", false, false, false},
                                           {"snes2", "Super Nintendo, New-Style (America)", false, true, true},
                                           {"sfcjr", "Super Famicom Jr. (Japan)", false, false, true}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

// What can be chosen for a controller port.
struct DeviceChoice {
  const char* value;
  const char* label;
  PortDevice device;
  bool two;
  bool either; // for the first port too
};
constexpr std::array<DeviceChoice, 9> kDevices = {
    {{"Pad", "Controller", PortDevice::Pad, false, true},
     {"Mouse", "Super NES Mouse", PortDevice::Mouse, false, true},
     {"Multitap", "Super Multitap, with four controllers", PortDevice::Multitap, false, true},
     {"TwinTap", "Twin Tap, with two one-button units", PortDevice::TwinTap, false, true},
     {"SuperScope", "Super Scope", PortDevice::SuperScope, false, false},
     {"Justifier", "Justifier (Konami's light gun)", PortDevice::Justifier, false, false},
     {"Justifiers", "Two Justifiers", PortDevice::Justifier, true, false},
     {"Barcodes", "Barcode Battler II with its interface", PortDevice::Barcodes, false, true},
     {"None", "Nothing", PortDevice::None, false, true}}};

std::optional<DeviceChoice> chosen_device(std::string_view value) {
  const auto found = std::ranges::find(kDevices, value, &DeviceChoice::value);
  return found != kDevices.end() ? std::optional(*found) : std::nullopt;
}

// The programs of the cartridges' own processors, which most images don't have. They are taken in the form of MAME's.
struct ChipRom {
  Chip chip;
  const char* id;
  const char* name;
  const char* sha1;
  std::uint64_t size;
  const char* file;
};
constexpr std::uint64_t kDspSize = 10'240;
constexpr std::uint64_t kSetaSize = 69'632;
constexpr std::array<ChipRom, 10> kChipRoms = {
    {{Chip::Dsp1, "snes.dsp1", "Super Nintendo: the DSP-1's program (Super Mario Kart, Pilotwings)",
      "3a218b0e4572a8eba6d0121b17fdac9529609220", kDspSize, "dsp1b.bin"},
     {Chip::Dsp2, "snes.dsp2", "Super Nintendo: the DSP-2's program (Dungeon Master)",
      "06dd9fcb118d18f6bbe234e013cb8780e06d6e63", kDspSize, "dsp2.bin"},
     {Chip::Dsp3, "snes.dsp3", "Super Nintendo: the DSP-3's program (SD Gundam GX)",
      "1b133741fad810eb7320c21ecfdd427d25a46da1", kDspSize, "dsp3.bin"},
     {Chip::Dsp4, "snes.dsp4", "Super Nintendo: the DSP-4's program (Top Gear 3000)",
      "76fd25f7dc26c3b3f7868a3aa78c7684068713e5", kDspSize, "dsp4.bin"},
     {Chip::St010, "snes.st010", "Super Nintendo: the ST010's program (F1 ROC II)",
      "cc1984e989cb94e3dcbb5f99e085b5414e18a017", kSetaSize, "st010.bin"},
     {Chip::St011, "snes.st011", "Super Nintendo: the ST011's program (Hayazashi Nidan Morita Shougi)",
      "1375b8c1efc8cae4962b57dfe22f6b78e1ddacc8", kSetaSize, "st011.bin"},
     {Chip::St018, "snes.st018", "Super Nintendo: the ST018's program (Hayazashi Nidan Morita Shougi 2)",
      "91383b92745cc7cc4f15409ac5bc2c2f699a43f1", ArmBoard::kRomSize, "st018.bin"},
     {Chip::Cx4, "snes.cx4", "Super Nintendo: the Cx4's table (Mega Man X2 and X3)",
      "a002f4efba42775a31185d443f3ed1790b0e949a", devices::Hg51b::kTableSize, "cx4.bin"},
     {Chip::SuperGameBoy, "snes.sgb_boot",
      "Super Game Boy: the Game Boy's boot ROM (without it, the cartridge starts at once)",
      "aa2f50a77dfb4823da96ba99309085a3c6278515", SuperGameBoyBoard::kBootRom, "sgb_boot.bin"},
     {Chip::SuperGameBoy2, "snes.sgb2_boot",
      "Super Game Boy 2: the Game Boy's boot ROM (without it, the cartridge starts at once)",
      "93407ea10d2f30ab96a314d8eca44fe160aea734", SuperGameBoyBoard::kBootRom, "sgb2_boot.bin"}}};

const ChipRom* find_chip_rom(Chip chip) {
  const auto found = std::ranges::find(kChipRoms, chip, &ChipRom::chip);
  return found != kChipRoms.end() ? &*found : nullptr;
}

// Games that can't be played with a controller, by the title in their header, and what they want.
struct Wanted {
  std::string_view title;
  const char* first;
  const char* second;
};
constexpr std::array<Wanted, 1> kWanted = {{{"MARIOPAINT", "Mouse", "Pad"}}};

class Machine final : public MachineBase {
  using Processor = devices::SCpu<Machine>;
  friend class devices::SCpu<Machine>;

public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, model.pal ? kPalCrystal : kNtscCrystal,
                    (model.pal ? SnesBeam::kPalLines : SnesBeam::kNtscLines) * SnesBeam::kLineClocks),
        model_(model), ppu_(model.pal), cpu_(*this, model.pal), hands_(controller_),
        barcodes_(controller_, params.message), chosen_{chosen_device(params.sync_settings.get_string("port1")),
                                                        chosen_device(params.sync_settings.get_string("port2"))},
        cartridge_slot_(
            {"cartridge", "Cartridge", {"sfc", "smc", "swc", "fig", "bin"}, false}, check_image,
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              auto pack = Msu1Pack::open(image);
              const auto rom = pack ? pack->rom : image;
              image_.assign(rom.begin(), rom.end());
              msu_.insert(pack ? std::move(*pack) : Msu1Pack{});
              insert(restored);
            },
            Msu1Pack::bundle),
        small_slot_({"small",
                     "Small cartridge (Super Game Boy, Sufami Turbo A, Satellaview)",
                     {"gb", "gbc", "sgb", "st", "bs"},
                     false},
                    check_small,
                    [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
                      small_is_game_boy_ = !image.empty() && is_game_boy(image, name);
                      small_images_[0].assign(image.begin(), image.end());
                      insert(restored);
                    }),
        second_slot_({"small2", "Second small cartridge (Sufami Turbo B)", {"st"}, false}, check_small,
                     [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                       small_images_[1].assign(image.begin(), image.end());
                       insert(restored);
                     }),
        base_(params.sync_settings.get_string("super_game_boy") == "sgb2" ? kSuperGameBoy2Rom : kSuperGameBoyRom),
        message_(params.message), firmware_(params.firmware) {
    add_power_buttons();
    if (params.firmware) {
      if (const auto rom = params.firmware(kBootRom); rom) {
        sound_.set_boot_rom(*rom);
      }
    }
    bay_.attach(cartridge_slot_);
    bay_.attach(small_slot_);
    bay_.attach(second_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(sound_domain_);
    add_domain(picture_domain_);
    add_domain(color_domain_);
    add_domain(object_domain_);
    add_domain(cartridge_domain_);
    add_domain(cartridge_ram_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert(true);
    power_on();
  }

  // ---- emu::Core ----
  // The mean of the two fields: in NTSC one of them has a line that is four clocks shorter.
  [[nodiscard]] Rational refresh_rate() const override {
    const auto frame = static_cast<std::uint64_t>(frame_cycles_);
    const auto crystal = static_cast<std::uint64_t>(clock_hz_);
    return model_.pal ? Rational{crystal, frame} : Rational{crystal * 2, frame * 2 - 4};
  }

  // A frame ends where the picture does, so that what is held is new when the console reads the controllers just after.
  // A single instruction can start a copy that takes several pictures' time: those are given out one by one.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    hands_.sample(input);
    if (ports_[0].reads_cards() || ports_[1].reads_cards()) {
      if (const auto card = barcodes_.sample(input)) {
        ports_[ports_[1].reads_cards() ? 1 : 0].send(*card);
      }
    }
    renders_ = flags.render_video;
    if (ended_ != 0) {
      paint();
    }
    while (ended_ == 0) {
      watch();
      cpu_.execute();
    }
    const std::int64_t end = ends_.front();
    std::ranges::rotate(ends_, ends_.begin() + 1);
    --ended_;
    const std::int64_t start = clock_ - frame_cycle_;
    play(start, end);
    return end_frame(flags, static_cast<int>(end - start));
  }

  [[nodiscard]] VideoView video() const override { return view_; }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    cartridge_.set_volume(volume_);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("snes", 2, [&] {
      cartridge_slot_.sync_state(archive);
      small_slot_.sync_state(archive);
      second_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      cpu_.sync_state(archive);
      ppu_.sync_state(archive);
      sound_.sync_state(archive);
      hands_.sync_state(archive);
      barcodes_.sync_state(archive);
      for (Port& port : ports_) {
        port.sync_state(archive);
      }
      archive.sync_array("ram", std::span(ram_));
      archive.sync("ram_address", ram_address_);
      archive.sync("picture_time", picture_time_);
      archive.sync("sound_start", sound_start_);
      archive.sync("picture_ended", picture_ended_);
      archive.sync("sees_light", sees_light_);
      archive.sync("ended", ended_);
      ended_ = std::min<std::uint8_t>(ended_, static_cast<std::uint8_t>(ends_.size()));
      archive.sync_array("ends", std::span(ends_));
      archive.sync_array("levels", std::span(levels_));
      archive.sync("levels_msu_left", msu_levels_[0]);
      archive.sync("levels_msu_right", msu_levels_[1]);
      msu_.sync_state(archive);
      sync_waiting(archive);
    });
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (const auto place = ram_place(address)) {
      return ram_[*place];
    }
    return is_console(address) ? std::uint8_t{0xFF} : cartridge_.peek(address);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (const auto place = ram_place(address)) {
      ram_[*place] = value;
    }
  }

private:
  using Bytes = std::span<std::uint8_t>;

  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1ULL; }
    [[nodiscard]] Endian endian() const override { return Endian::Little; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };
  // A memory of words, the low byte first.
  class WordDomain final : public MemoryDomain {
  public:
    WordDomain(std::string name, std::span<std::uint16_t> words) : name_(std::move(name)), words_(words) {}
    [[nodiscard]] std::string_view name() const override { return name_; }
    [[nodiscard]] std::uint64_t size() const override { return words_.size() * 2; }
    [[nodiscard]] Endian endian() const override { return Endian::Little; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return static_cast<std::uint8_t>(words_[address / 2] >> (address % 2 * 8));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      std::uint16_t& word = words_[address / 2];
      word = static_cast<std::uint16_t>(address % 2 != 0 ? (word & 0x00FF) | value << 8 : (word & 0xFF00) | value);
    }

  private:
    std::string name_;
    std::span<std::uint16_t> words_;
  };

  // ---- the cartridge ----
  static void check_image(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (const auto pack = Msu1Pack::open(image)) {
      image = pack->rom;
    }
    if (image.size() < Cartridge::kSmallest || image.size() > Cartridge::kLargest) {
      throw std::runtime_error("a Super Nintendo cartridge has 32K to 16M");
    }
  }

  // By its logo, or by its file's name for those without.
  [[nodiscard]] static bool is_game_boy(std::span<const std::uint8_t> image, const std::string& name) {
    constexpr std::array<std::uint8_t, 4> kLogo = {0xCE, 0xED, 0x66, 0x66};
    constexpr std::size_t kLogoPlace = 0x104;
    std::string end = name.substr(std::min(name.find_last_of('.'), name.size()));
    std::ranges::transform(end, end.begin(), [](char letter) {
      return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    return end == ".gb" || end == ".gbc" || end == ".sgb" ||
           (image.size() >= kLogoPlace + kLogo.size() &&
            std::ranges::equal(image.subspan(kLogoPlace, kLogo.size()), kLogo));
  }

  static void check_small(std::span<const std::uint8_t> image, const std::string& name) {
    if (is_game_boy(image, name)) {
      devices::GameBoyCartridge::check(image);
      return;
    }
    if (image.size() < Cartridge::kSmallest || image.size() > devices::BsMemory::kLargest) {
      throw std::runtime_error("a small cartridge for the Super Nintendo has 32K to 4M");
    }
  }

  // Without a cartridge, a small one brings the one that it goes into, if we have its ROM.
  [[nodiscard]] std::vector<std::uint8_t> with_base() const {
    const auto& small = small_images_[0].empty() ? small_images_[1] : small_images_[0];
    if (!image_.empty() || small.empty() || !firmware_) {
      return image_;
    }
    return firmware_(is_sufami(small)     ? kSufamiRom
                     : small_is_game_boy_ ? base_
                                          : kSatellaviewRom)
        .value_or(std::vector<std::uint8_t>());
  }

  void insert(bool restored) {
    batteries_.remove();
    const std::vector<std::uint8_t> image = with_base();
    cartridge_.insert(image, chip_rom(image), {small_images_[0], small_images_[1]});
    const auto name = [](std::span<const std::uint8_t> bytes) { return sha1_hex(std::as_bytes(bytes)); };
    if (const auto memory = cartridge_.kept(); !memory.empty()) {
      batteries_.add(name(cartridge_.rom()), memory);
    }
    for (std::size_t slot = 0; slot < small_images_.size(); ++slot) {
      if (const auto memory = cartridge_.small_ram(slot); !memory.empty()) {
        batteries_.add(name(small_images_[slot]), memory);
      }
    }
    if (const auto memory = cartridge_.pack(); !memory.empty()) {
      const std::vector<std::uint8_t> fresh(memory.begin(), memory.end());
      batteries_.add(name(small_images_[0]), memory, fresh);
    }
    cartridge_domain_.rebind(cartridge_.rom());
    cartridge_ram_domain_.rebind(cartridge_.ram());
    plug();
    if (!restored) {
      tell_of_cartridge();
      power_on(); // it goes in with the power off
    }
  }

  // The program of the cartridge's chip, if its header tells of one.
  std::vector<std::uint8_t> chip_rom(std::span<const std::uint8_t> image) const {
    const auto* const chip = find_chip_rom(read_header(without_copier(image)).chip);
    if (chip == nullptr || !firmware_) {
      return {};
    }
    return firmware_(chip->id).value_or(std::vector<std::uint8_t>());
  }

  void tell_of_cartridge() {
    const Header& header = cartridge_.header();
    if (!message_) {
      return;
    }
    const std::vector<std::uint8_t>& small = small_images_[0].empty() ? small_images_[1] : small_images_[0];
    if (!small.empty() && !cartridge_.is_there()) {
      message_(is_sufami(small)     ? "This goes into the Sufami Turbo, whose ROM isn't there: sufami.sfc."
               : small_is_game_boy_ ? "This goes into the Super Game Boy, whose ROM isn't there: " +
                                          std::string(base_ == kSuperGameBoyRom ? "sgb.sfc." : "sgb2.sfc.")
                                    : "This goes into the Satellaview's cartridge, whose ROM isn't there: bsx.sfc.");
      return;
    }
    if (!header.found) {
      return;
    }
    if (!small.empty() && (cartridge_.small_slots() == 0 || cartridge_.takes_game_boy() != small_is_game_boy_)) {
      message_("This cartridge has no slot for that small one.");
    } else if (cartridge_.takes_game_boy()) {
      return; // it goes into every console
    } else if (cartridge_.lacks_chip()) {
      const ChipRom* const chip = find_chip_rom(header.chip);
      message_(std::string("This cartridge's chip, the ") + chip_name(header.chip) + ", " +
               (chip != nullptr ? "needs its ROM: " + std::string(chip->file) + "." : "isn't there yet."));
    } else if (header.pal != model_.pal) {
      message_(header.pal ? "This cartridge is for the European console."
                          : "This cartridge is for the American and the Japanese console.");
    }
  }

  void plug() {
    DeviceChoice first = kDevices.front();
    DeviceChoice second = kDevices.front();
    const auto wanted = std::ranges::find(kWanted, std::string_view(cartridge_.header().title), &Wanted::title);
    if (wanted != kWanted.end()) {
      first = *chosen_device(wanted->first);
      second = *chosen_device(wanted->second);
    }
    first = chosen_[0].value_or(first);
    second = chosen_[1].value_or(second);
    const auto& all = hands_.players;
    const bool many = first.device == PortDevice::Multitap;
    ports_[0].plug(first.device, {&all[0], &all[1], &all[2], &all[3]}, hands_.mice[0], hands_, first.two);
    const Player* const next = &all[many ? 4 : 1];
    ports_[1].plug(second.device,
                   many ? std::array{next, next, next, next} : std::array{next, &all[2], &all[3], &all[4]},
                   hands_.mice[first.device == PortDevice::Mouse ? 1 : 0], hands_, second.two);
  }

  // Tells the debugger of the next instruction.
  void watch() {
    const auto& core = cpu_.core();
    if (core.interrupt_due()) {
      interrupted_ = true;
    } else if (!core.waiting() && !core.stopped()) {
      debug_.instruction(static_cast<std::uint32_t>(core.pbr) << 16 | core.pc, interrupted_);
      interrupted_ = false;
    }
  }

  // ---- on and off ----
  void power_on() override {
    constexpr std::uint8_t kFresh = 0x55;
    ram_.fill(kFresh);
    ram_address_ = 0;
    cartridge_.power_on();
    for (Port& port : ports_) {
      port.power_on();
    }
    ppu_.power_on();
    sound_.power_on();
    msu_.power_on(music_time(clock_));
    sound_start_ = clock_;
    cpu_.power_on();
    start();
  }
  void reset_line() override {
    follow_with_picture();
    follow_with_sound();
    ram_address_ = 0;
    ppu_.reset();
    sound_.reset();
    msu_.power_on(music_time(clock_));
    cpu_.reset();
    start();
  }
  void start() {
    picture_time_ = clock_;
    picture_ended_ = false;
    sound_.samples().clear();
    if (ended_ != 0) { // in the middle of a long copy: what it still owed is gone
      ended_ = 0;
      frame_cycle_ = 0;
    }
  }

  // ---- what the 5A22 asks for ----
  [[nodiscard]] static std::optional<std::size_t> ram_place(std::uint32_t address) {
    if ((address & 0xFE0000) == 0x7E0000) {
      return address & (kRamSize - 1);
    }
    return (address & 0x40E000) == 0 ? std::optional<std::size_t>(address & (kLowRam - 1)) : std::nullopt;
  }
  [[nodiscard]] static bool is_console(std::uint32_t address) {
    const std::uint32_t place = address & 0x40FFFF;
    return (place >= 0x2100 && place < 0x2184) || (place >= 0x4000 && place < 0x4400);
  }

  std::uint8_t read(std::uint32_t address, std::uint8_t open) {
    if (const auto place = ram_place(address)) {
      debug_.ram_access(address, false);
      return ram_[*place];
    }
    if (is_console(address)) {
      return read_console(address & 0xFF, open);
    }
    if (Msu1::answers(address) && msu_.is_there()) {
      msu_.run_to(music_time(clock_), sound_.dsp().muted());
      return msu_.read(address & 7);
    }
    return cartridge_.read(address, open);
  }
  void write(std::uint32_t address, std::uint8_t value) {
    if (const auto place = ram_place(address)) {
      debug_.ram_access(address, true);
      ram_[*place] = value;
    } else if (is_console(address)) {
      write_console(address & 0xFF, value);
    } else if (Msu1::answers(address) && msu_.is_there()) {
      msu_.run_to(music_time(clock_), sound_.dsp().muted());
      msu_.write(address & 7, value);
    } else {
      cartridge_.write(address, value);
    }
  }

  std::uint8_t read_console(unsigned number, std::uint8_t open) {
    constexpr unsigned kSound = 0x40;
    constexpr unsigned kRamPort = 0x80;
    if (number < kSound) {
      follow_with_picture();
      return ppu_.read(number, open, (cpu_.io_port() & 0x80) != 0);
    }
    if (number < kRamPort) {
      follow_with_sound();
      return sound_.read_port(number & 3);
    }
    if (number == kRamPort) {
      const std::uint8_t value = ram_[ram_address_];
      ram_address_ = (ram_address_ + 1) & (kRamSize - 1);
      return value;
    }
    return open;
  }
  void write_console(unsigned number, std::uint8_t value) {
    if (number < 0x40) {
      follow_with_picture();
      ppu_.write(number, value);
    } else if (number < 0x80) {
      follow_with_sound();
      sound_.write_port(number & 3, value);
    } else if (number == 0x80) {
      ram_[ram_address_] = value;
      ram_address_ = (ram_address_ + 1) & (kRamSize - 1);
    } else {
      const unsigned shift = (number - 0x81) * 8;
      ram_address_ = ((ram_address_ & ~(0xFFU << shift)) | static_cast<std::uint32_t>(value) << shift) & (kRamSize - 1);
    }
  }

  void advance(int clocks) {
    advance_clock(clocks);
    cartridge_.advance(clocks, cpu_.bus_address());
  }

  void watch_dma(unsigned number, std::uint8_t value) { cartridge_.watch_dma(number, value); }

  void begin_line(int line) {
    cartridge_.follow();
    if (sees_light_) {
      follow_with_picture();
    }
    if (line == 0) {
      picture_ended_ = false;
      sees_light_ = ports_[1].target(ppu_.end_line() - 1).there;
    } else if (!picture_ended_ && line >= ppu_.end_line()) {
      picture_ended_ = true;
      end_picture();
    }
  }
  [[nodiscard]] int end_line() const { return ppu_.end_line(); }
  bool interlaced() {
    follow_with_picture();
    return ppu_.interlaced();
  }
  [[nodiscard]] bool cartridge_interrupt() { return cartridge_.interrupts(); }

  void latch_pads(bool on) {
    for (Port& port : ports_) {
      port.latch(on);
    }
  }
  unsigned read_pad(int port) {
    constexpr std::array<std::uint8_t, 2> kSelects = {0x40, 0x80};
    const auto index = static_cast<std::size_t>(port);
    polled_ = true;
    return ports_[index].read((cpu_.io_port() & kSelects[index]) != 0);
  }
  // The picture chips hold the beam's place when the second port's line falls.
  void set_io_port(std::uint8_t before, std::uint8_t now) {
    if ((before & ~now & 0x80) != 0) {
      follow_with_picture();
      ppu_.latch_place();
    }
  }

  // ---- those that follow ----
  void follow_with_picture() {
    constexpr int kSeenAfter = 24; // dots from the line's begin to the first one's light
    auto clocks = static_cast<int>(clock_ - picture_time_);
    picture_time_ = clock_;
    if (sees_light_) {
      const Port::Target target = ports_[1].target(ppu_.end_line() - 1);
      const int until = (target.x + kSeenAfter) * 4 - ppu_.beam().clock();
      if (target.there && ppu_.beam().line() == target.y && until > 0 && until <= clocks) {
        ppu_.run(until);
        clocks -= until;
        if ((cpu_.io_port() & 0x80) != 0) {
          ppu_.latch_place();
        }
      }
    }
    ppu_.run(clocks);
  }

  [[nodiscard]] std::int64_t sound_time(std::int64_t clock) const {
    const auto [units, clocks] = sound_ratio();
    return (clock - sound_start_) * units / clocks;
  }
  [[nodiscard]] std::pair<std::int64_t, std::int64_t> sound_ratio() const {
    return model_.pal ? std::pair<std::int64_t, std::int64_t>{68'352, 709'379}
                      : std::pair<std::int64_t, std::int64_t>{31'328, 328'125};
  }
  // The MSU-1's samples that have begun by then.
  [[nodiscard]] std::int64_t music_time(std::int64_t clock) const { return clock * Msu1::kRate / clock_hz_; }
  void follow_with_sound() { sound_.run_to(sound_time(clock_)); }

  void end_picture() {
    follow_with_picture();
    follow_with_sound();
    if (ended_ < ends_.size()) {
      ends_[ended_++] = clock_;
    }
    if (ended_ == 1) {
      paint();
    }
  }

  // The samples of a frame, as steps.
  void play(std::int64_t start, std::int64_t end) {
    constexpr int kFull = 75;
    const auto [units, clocks] = sound_ratio();
    std::vector<SnesSound::Sample>& samples = sound_.samples();
    const auto place = [](std::int64_t time) { return static_cast<std::uint32_t>(std::max<std::int64_t>(time, 0)); };
    std::size_t played = 0;
    for (; played < samples.size(); ++played) {
      const std::int64_t time = sound_start_ + samples[played].time * clocks / units;
      if (time >= end) {
        break;
      }
      std::array<std::int32_t, 2> next{};
      for (std::size_t side = 0; side < next.size(); ++side) {
        next[side] = samples[played].level[side] * volume_ / kFull;
      }
      synth_.add_delta(place(time - start), next[0] - levels_[0], next[1] - levels_[1]);
      levels_ = next;
    }
    samples.erase(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(played));
    if (auto* const steps = cartridge_.sound_steps()) {
      const auto later = std::ranges::find_if(
          *steps, [&](const SuperGameBoyBoard::Step& step) { return sound_start_ + step.time >= end; });
      for (auto step = steps->begin(); step != later; ++step) {
        synth_.add_delta(place(sound_start_ + step->time - start), step->left, step->right);
      }
      steps->erase(steps->begin(), later);
    }
    if (msu_.is_there() || !msu_.steps().empty()) {
      play_music(start, end);
    }
  }

  void play_music(std::int64_t start, std::int64_t end) {
    constexpr int kFull = 75;
    msu_.run_to(music_time(end), sound_.dsp().muted());
    auto& steps = msu_.steps();
    const auto time = [&](const Msu1::Step& step) { return (step.sample * clock_hz_ + Msu1::kRate - 1) / Msu1::kRate; };
    const auto later = std::ranges::find_if(steps, [&](const Msu1::Step& step) { return time(step) >= end; });
    for (auto step = steps.begin(); step != later; ++step) {
      const std::array<std::int32_t, 2> next = {step->left * volume_ / kFull, step->right * volume_ / kFull};
      synth_.add_delta(static_cast<std::uint32_t>(std::max<std::int64_t>(time(*step) - start, 0)),
                       next[0] - msu_levels_[0], next[1] - msu_levels_[1]);
      msu_levels_ = next;
    }
    steps.erase(steps.begin(), later);
  }

  // The samples that belong to the next frame.
  void sync_waiting(StateArchive& archive) {
    constexpr std::uint32_t kMost = 0x10000;
    std::vector<SnesSound::Sample>& samples = sound_.samples();
    auto count = static_cast<std::uint32_t>(samples.size());
    archive.sync("samples", count);
    samples.resize(std::min(count, kMost));
    for (SnesSound::Sample& sample : samples) {
      archive.sync("time", sample.time);
      archive.sync("left", sample.level[0]);
      archive.sync("right", sample.level[1]);
    }
  }

  // 256 or 512 dots in a line, always as wide on the screen; each line is there twice, unless two fields are woven.
  void paint() {
    if (!renders_) {
      return;
    }
    const SnesPpu::Picture picture = ppu_.picture();
    view_ = {picture.pixels, picture.width,          picture.height,
             picture.width,  model_.pal ? 710 : 585, picture.woven ? picture.height : picture.height * 2};
  }

  const Model& model_;
  SnesPpu ppu_;
  SnesSound sound_;
  Cartridge cartridge_{clock_hz_, model_.pal};
  Processor cpu_;
  Hands hands_;
  BarcodeKeys barcodes_;
  std::array<Port, 2> ports_{};
  std::array<std::optional<DeviceChoice>, 2> chosen_;
  CartridgeBatteries batteries_{"SNES-cartridges"};

  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint32_t ram_address_ = 0;
  std::int64_t picture_time_ = 0; // up to which the picture chips have run
  std::int64_t sound_start_ = 0;  // when the sound unit was switched on
  bool picture_ended_ = false;    // this one's end has been told
  bool sees_light_ = false;       // a light gun points at this picture
  std::uint8_t ended_ = 0;        // pictures that ended and haven't been given out, and when
  std::array<std::int64_t, 16> ends_{};

  int volume_ = 75;
  std::array<std::int32_t, 2> levels_{};
  Msu1 msu_;
  std::array<std::int32_t, 2> msu_levels_{};
  bool renders_ = true;
  bool interrupted_ = false; // for the debugger
  VideoView view_{};

  // What is in the slots.
  std::vector<std::uint8_t> image_;
  std::array<std::vector<std::uint8_t>, 2> small_images_;
  ImageSlot cartridge_slot_;
  ImageSlot small_slot_;
  ImageSlot second_slot_;
  SlotBay bay_;
  bool small_is_game_boy_ = false;
  std::string_view base_; // the Super Game Boy that was chosen
  MessageSink message_;
  decltype(CoreCreateParams::firmware) firmware_;
  W65816Debug<devices::W65816<Processor>> debug_{cpu_.core(), [this](std::uint32_t address) { return peek(address); }};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", Bytes(ram_)};
  ByteSpanDomain sound_domain_{"Sound RAM", Bytes(sound_.memory())};
  WordDomain picture_domain_{"VRAM", ppu_.memory()};
  WordDomain color_domain_{"CGRAM", ppu_.colors()};
  ByteSpanDomain object_domain_{"OAM", ppu_.objects()};
  ByteSpanDomain cartridge_domain_{"Cartridge", Bytes{}, false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", Bytes{}};
};

class SnesFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"snes",
                                "",
                                "Super Nintendo",
                                "Nintendo Super Famicom and Super Nintendo",
                                "ares team, Near, Vitrine contributors",
                                "Nintendo's console of 1990 with a 65C816: the Super Famicom of Japan, the Super "
                                "Nintendo of America and Europe, and their later small models.",
                                "Nintendo",
                                1990};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const Model& model : kModels) {
        parts.push_back({model.value,
                         model.one_chip ? "Ricoh 5A22 (65C816, on one chip with the picture's), 3.58 MHz"
                         : model.pal    ? "Ricoh 5A22 (65C816), 3.55 MHz"
                                        : "Ricoh 5A22 (65C816), 3.58 MHz",
                         "Ricoh 5C77 and 5C78 (S-PPU1, S-PPU2)", "Sony SPC700, S-DSP",
                         "128K, 64K for the picture, 64K for the sound", "cartridge"});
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
                      "snes", std::move(models));
      std::vector<SettingOption> first = {{"Automatic", "What the game needs"}};
      std::vector<SettingOption> second = first;
      for (const DeviceChoice& choice : kDevices) {
        second.push_back({choice.value, choice.label});
        if (choice.either) {
          first.push_back({choice.value, choice.label});
        }
      }
      schema.add_enum(
          "port1", "Controller 1",
          "What is in the first controller port. With a Super Multitap there, the second port is player 5's.",
          "Automatic", std::move(first));
      schema.add_enum("port2", "Controller 2", "What is in the second controller port. The light guns work here only.",
                      "Automatic", std::move(second));
      schema.add_enum(
          "super_game_boy", "Super Game Boy",
          "Which one a Game Boy cartridge goes into. The first is a little too fast, the second has the Game "
          "Boy's right speed and other frames.",
          "sgb", {{"sgb", "Super Game Boy"}, {"sgb2", "Super Game Boy 2"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all = {
          {kBootRom,
           "Super Nintendo: the sound unit's boot ROM (without it, a program of ours does the same)",
           false,
           {{"97e352553e94242ae823547cd853eecda55c20f0", 64, "spc700.rom"}}},
          {kSufamiRom,
           "Super Nintendo: Bandai's Sufami Turbo, for its small cartridges",
           false,
           {{"ef86ea192eed03d5c413fdbbfd46043be1d7a127", 0x40000, "sufami.sfc"}}},
          {kSatellaviewRom,
           "Super Nintendo: the Satellaview's cartridge, for its memory packs",
           false,
           {{"604556b2e62860af18db5a77f2956ebc75450020", 0x100000, "bsx.sfc"}}},
          {kSuperGameBoyRom,
           "Super Nintendo: the Super Game Boy, for the Game Boy's cartridges",
           false,
           {{"973e10840db683cf3faf61bd443090786b3a9f04", 0x40000, "sgb.sfc"}}},
          {kSuperGameBoy2Rom,
           "Super Nintendo: the Super Game Boy 2, for the Game Boy's cartridges",
           false,
           {{"e5b2922ca137051059e4269b236d07a22c07bc84", 0x80000, "sgb2.sfc"}}}};
      for (const ChipRom& chip : kChipRoms) {
        FirmwareRequirement rom{chip.id, chip.name, false, {{chip.sha1, chip.size, chip.file}}};
        if (chip.chip == Chip::Dsp1) { // its first version, with a fault in one of the commands
          rom.known_dumps.push_back({"0a03ccb1fd2bea91151c745a4d1f217ae784f889", chip.size, "dsp1.bin"});
        }
        all.push_back(std::move(rom));
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    // By their places: the console's A is on the right, where a gamepad has its B.
    constexpr std::array<std::array<const char*, 3>, 12> kPad = {{{"Up", "Up", "Up"},
                                                                  {"Down", "Down", "Down"},
                                                                  {"Left", "Left", "Left"},
                                                                  {"Right", "Right", "Right"},
                                                                  {"B", "Z", "A"},
                                                                  {"A", "X", "B"},
                                                                  {"Y", "A", "X"},
                                                                  {"X", "S", "Y"},
                                                                  {"L", "Q", "LB"},
                                                                  {"R", "W", "RB"},
                                                                  {"Start", "Return", "Start"},
                                                                  {"Select", "Tab", "Back"}}};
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
    keys["P1 Mouse Left"] = "Mouse Left";
    keys["P1 Mouse Right"] = "Mouse Right";
    keys["Twin Tap 1"] = "1";
    keys["Twin Tap 2"] = "2";
    keys["Super Scope Trigger"] = "Mouse Left";
    keys["Super Scope Cursor"] = "Mouse Right";
    keys["Super Scope Turbo"] = "T";
    keys["Super Scope Pause"] = "P";
    keys["Justifier 1 Trigger"] = "Mouse Left";
    keys["Justifier 1 Start"] = "Mouse Right";
    BarcodeKeys::add_bindings(keys);
    return keys;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace snes

const emu::CoreFactory& snes_factory() {
  static const snes::SnesFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
