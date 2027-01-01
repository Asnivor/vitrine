// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Bryan McPhail, Ernesto Corvi, Andrew Prime, Zsolt Vasvari, Fabio Priuli
// Copyright (c) 2022-2026 Rupert Carmichael
// Derived from: MAME @ db241df3f0 src/mame/snk/neogeo.cpp, src/devices/bus/neogeo_ctrl/joystick.cpp,
// src/devices/bus/neogeo_ctrl/mahjong.cpp
// Derived from: Geolith @ bb25aaaa35 src/geo_m68k.c, src/geo_z80.c
// Modifications: Copyright (C) 2026 Vitrine contributors

// SNK's Neo Geo of 1990, the "Advanced Entertainment System": the arcade board of the same name for the home. A 68000
// at 12 MHz with 64K of RAM, a Z80 with 2K for the sound, a YM2610, and a video chip that knows sprites only.
//
//   000000h  the cartridge's first megabyte; its vectors are the console's ROM's until that has started
//   100000h  64K of RAM, over and over
//   200000h  another megabyte of the cartridge
//   300000h  the controllers, the Z80's mailbox, the switches, the video chip's registers
//   400000h  the colours, one bank of two
//   800000h  the memory card, on the odd addresses
//   C00000h  the console's ROM, 128K, over and over
//
// Time is in cycles of the 68000: three of them are one of the Z80, two of the sound chip's clocks as well. See
// docs/neogeo.md.

#include "cores/neogeo/neogeo.h"

#include "Moira.h"
#include "common/sha1.h"
#include "cores/neogeo/cartridge.h"
#include "cores/neogeo/rom_set.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/kept_memory.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ym2610/ym2610.h"
#include "devices/video/snk_lspc/snk_lspc.h"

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
namespace aes {

using namespace vitrine::emu;
using devices::SnkLspc;
using devices::Ym2610;
using neogeo::Cartridge;

constexpr int kClockHz = 12'000'000;
constexpr int kZ80Cycles = 3;
constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRamWords = 0x8000;
constexpr std::size_t kSoundRamSize = 0x800;
constexpr std::size_t kCardSize = 0x800;
constexpr std::size_t kRomSize = 0x20000;

struct Model {
  const char* value;
  const char* name;
  const char* rom;
  const char* rom_name;
  const char* sha1;
};
constexpr std::array<Model, 2> kModels = {
    {{"export", "Neo Geo (America and Europe)", "neogeo.export", "neo-epo.bin",
      "1b3b22092f30c4d1b2c15f04d1670eb1e9fbea07"},
     {"japan", "Neo Geo (Japan)", "neogeo.japan", "neo-po.bin", "4e4a440cae46f3889d20234aebd7f8d5f522e22c"}}};
constexpr const char* kUniverseRom = "neogeo.universe";

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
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
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using SoundCpu = devices::Z80<SoundLink>;

// One player's: the joystick with its buttons, and the controller for the Mahjong games.
constexpr std::array<const char*, 10> kStick = {"Up", "Down", "Left", "Right", "A", "B", "C", "D", "Start", "Select"};
constexpr std::size_t kStickLines = 8;
constexpr std::array<const char*, 21> kMahjong = {"A",   "B",   "C",   "D",   "E",     "F",     "G",
                                                  "H",   "I",   "J",   "K",   "L",     "M",     "N",
                                                  "Pon", "Chi", "Kan", "Ron", "Reach", "Start", "Select"};
constexpr std::size_t kMahjongRow = 7;
constexpr std::size_t kMahjongRows = 3;
constexpr std::size_t kMahjongStart = 19;

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
  friend struct SoundLink;

public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, kClockHz, SnkLspc::kFrameCycles), z80_(SoundLink{this}), music_(3, 2),
        chosen_controller_(params.sync_settings.get_string("controller")),
        has_card_(params.sync_settings.get_bool("memory_card")),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"neo"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { neogeo::NeoFile::parse(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) { insert(image, restored); },
            neogeo::neo_from_set) {
    load_rom(model, params);
    for (std::size_t player = 0; player < sticks_.size(); ++player) {
      for (std::size_t index = 0; index < kStick.size(); ++index) {
        sticks_[player][index] =
            controller_.add_button("P" + std::to_string(player + 1) + " " + kStick[index], "Controls");
      }
    }
    for (std::size_t index = 0; index < kMahjong.size(); ++index) {
      mahjong_[index] = controller_.add_button(std::string("Mahjong ") + kMahjong[index], "Mahjong controller");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    if (has_card_) {
      bay_.attach(memory_card_.slot());
    }
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(sound_domain_);
    add_domain(picture_domain_);
    add_domain(colour_domain_);
    add_domain(card_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({}, true);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_controls(input);
    while (clock_ < frame_end_) {
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    frame_end_ += SnkLspc::kFrameCycles;
    play_to(clock_);
    look_at_sides();
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    // A dot is 1/6 of a microsecond, a square one with the lines doubled 1/12.27
    constexpr int kShown = 654;
    VideoView view{picture_.pixels().data(), SnkLspc::kWidth, SnkLspc::kHeight,
                   SnkLspc::kWidth,          kShown,          SnkLspc::kHeight * 2};
    if (crops_sides_ && wide_ == 0)
      view.used = view.unframed = {kSide, 0, SnkLspc::kWidth - 2 * kSide, SnkLspc::kHeight};
    return view;
  }

  void put_settings(const SettingsValues& settings) override {
    crops_sides_ = settings.get_string("borders") == "crop";
    constexpr int kFull = 75;
    constexpr int kMusic = 250; // the two parts as they are mixed on the board, in 256ths
    constexpr int kTones = 215;
    const auto volume = static_cast<int>(settings.get_int("volume"));
    music_.set_gain(volume * kMusic / kFull, volume * kTones / kFull);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("neogeo", 2, [&] {
      cartridge_slot_.sync_state(archive);
      if (archive.section_version() >= 2) {
        memory_card_.slot().sync_state(archive);
      }
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      z80_.sync_state(archive);
      picture_.sync_state(archive);
      music_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("sound_ram", std::span(sound_ram_));
      archive.sync_array("card", std::span(card_));
      archive.sync_array("sound_banks", std::span(sound_banks_));
      archive.sync("switches", switches_);
      archive.sync("strobes", strobes_);
      archive.sync("command", command_);
      archive.sync("answer", answer_);
      archive.sync("command_waits", command_waits_);
      archive.sync("command_interrupts", command_interrupts_);
      archive.sync("level", level_);
      archive.sync("z80_time", z80_time_);
      archive.sync("frame_end", frame_end_);
    });
  }

  // ---- the 68000's bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, upper one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask & ~1U;
    const std::uint16_t open = cpu_.getIRC();
    switch (address >> 20) {
    case 0x0:
      if (address < kVectors && !switched(kCartridgeVectors)) {
        return rom_[address >> 1];
      }
      cpu_.sync(kProgramWait);
      return cartridge_.is_there() ? cartridge_.read_fixed(address) : open;
    case 0x1:
      debug_.ram_access(address, false);
      return ram_[address >> 1 & (kRamWords - 1)];
    case 0x2:
      cpu_.sync(kProgramWait);
      return cartridge_.is_there() ? cartridge_.read_bank(address, lanes) : open;
    case 0x3:
      return read_registers(address, open);
    case 0x4:
    case 0x5:
    case 0x6:
    case 0x7:
      return picture_.read_color(address >> 1);
    case 0x8:
    case 0x9:
    case 0xA:
    case 0xB:
      cpu_.sync(kCardWait);
      return static_cast<std::uint16_t>(0xFF00 | (has_card_ ? card_[address >> 1 & (kCardSize - 1)] : 0xFF));
    case 0xC:
      return rom_[address >> 1 & (rom_.size() - 1)];
    default:
      return open;
    }
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask & ~1U;
    switch (address >> 20) {
    case 0x1: {
      debug_.ram_access(address, true);
      const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
      std::uint16_t& word = ram_[address >> 1 & (kRamWords - 1)];
      word = static_cast<std::uint16_t>((word & ~mask) | (value & mask));
      break;
    }
    case 0x2:
      cpu_.sync(kProgramWait);
      if (cartridge_.is_there()) {
        cartridge_.write_bank(address, value, lanes);
      }
      break;
    case 0x3:
      write_registers(address, value, lanes);
      break;
    case 0x4:
    case 0x5:
    case 0x6:
    case 0x7: // a byte arrives in both halves
      picture_.write_color(address >> 1, value);
      break;
    case 0x8:
    case 0x9:
    case 0xA:
    case 0xB:
      cpu_.sync(kCardWait);
      if (has_card_ && (lanes & 1) != 0 && card_is_open()) {
        card_[address >> 1 & (kCardSize - 1)] = static_cast<std::uint8_t>(value & 0xFF);
      }
      break;
    default:
      break;
    }
  }

  void advance(int cycles) {
    advance_clock(cycles);
    picture_.run(cycles);
    set_level();
    while (z80_time_ <= clock_) {
      z80_time_ += kZ80Cycles;
      if (chip_time(z80_time_) >= music_.next_event()) {
        play_to(z80_time_);
      }
      z80_.ExecuteOne();
    }
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    const std::uint32_t even = address & ~1U;
    std::uint16_t word = 0xFFFF;
    switch (address >> 20) {
    case 0x0:
      word = even < kVectors && !switched(kCartridgeVectors) ? rom_[even >> 1] : cartridge_.read_fixed(even);
      break;
    case 0x1:
      word = ram_[even >> 1 & (kRamWords - 1)];
      break;
    case 0x2:
      word = cartridge_.peek_bank(even);
      break;
    case 0x4:
      word = picture_.read_color(even >> 1);
      break;
    case 0x8:
      word = static_cast<std::uint16_t>(0xFF00 | card_[even >> 1 & (kCardSize - 1)]);
      break;
    case 0xC:
      word = rom_[even >> 1 & (rom_.size() - 1)];
      break;
    default:
      break;
    }
    return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >> 20 == 1) {
      put_byte(ram_[address >> 1 & (kRamWords - 1)], address, value);
    }
  }

private:
  static constexpr int kSide = 8;
  static constexpr int kWideFrames = 600;

  // Whether the game draws in the outermost dots. Its lowest lines don't count: some that cover the sides forget these.
  void look_at_sides() {
    constexpr int kLowest = 8;
    constexpr std::uint32_t kBright = 0xF0F0F0;
    wide_ = std::max(wide_ - 1, 0);
    if (wide_ > kWideFrames / 2)
      return; // not every frame: it makes no difference
    const auto lit = [](std::uint32_t pixel) { return (pixel & kBright) != 0; };
    for (int y = 0; y < SnkLspc::kHeight - kLowest; ++y) {
      const auto row =
          std::span(picture_.pixels()).subspan(static_cast<std::size_t>(y) * SnkLspc::kWidth, SnkLspc::kWidth);
      if (std::ranges::any_of(row.first(kSide), lit) || std::ranges::any_of(row.last(kSide), lit)) {
        wide_ = kWideFrames;
        return;
      }
    }
  }

  static constexpr std::uint32_t kVectors = 0x80;
  static constexpr int kProgramWait = 1;
  static constexpr int kCardWait = 2;

  // The latch at 3A0000h.
  enum Switch : unsigned {
    kShadow = 0,
    kCartridgeVectors = 1,
    kCardLocked = 2,
    kCardOpened = 3,
    kSecondColors = 7,
  };
  [[nodiscard]] bool switched(Switch which) const { return (switches_ >> which & 1) != 0; }
  [[nodiscard]] bool card_is_open() const { return !switched(kCardLocked) && switched(kCardOpened); }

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
      return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
    }
    void poke(std::uint64_t address, std::uint8_t value) override { put_byte(words_[address / 2], address, value); }

  private:
    std::string name_;
    std::span<std::uint16_t> words_;
  };

  // ---- what is in it ----
  void load_rom(const Model& model, const CoreCreateParams& params) {
    const bool universe = params.sync_settings.get_string("rom") == "universe";
    const char* const id = universe ? kUniverseRom : model.rom;
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error(std::string("The ") + model.name + " needs " +
                               (universe ? "the Universe BIOS" : "its ROM") + " (" + id +
                               "): see the firmware manager.");
    }
    rom_.resize(kRomSize / 2);
    for (std::size_t at = 0; at < rom_.size(); ++at) {
      rom_[at] = static_cast<std::uint16_t>((*rom)[at * 2] | (*rom)[at * 2 + 1] << 8);
    }
  }

  // The slot keeps the image for as long as it is in.
  void insert(std::span<const std::uint8_t> image, bool restored) {
    batteries_.remove();
    memory_card_.connect();
    cartridge_.insert(image);
    picture_.set_graphics(cartridge_.graphics(), cartridge_.characters(), cartridge_.fix_banks());
    play_to(clock_);
    music_.set_samples(cartridge_.samples_a(), cartridge_.samples_b());
    if (const auto memory = cartridge_.kept(); !memory.empty()) {
      batteries_.add(sha1_hex(std::as_bytes(image)), memory);
    }
    has_mahjong_ = chosen_controller_ == "mahjong" || (chosen_controller_ == "auto" && cartridge_.wants_mahjong());
    if (!restored) {
      power_on(); // it goes in with the power off
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    sound_ram_.fill(0);
    picture_.power_on();
    cartridge_.power_on();
    frame_end_ = clock_ + SnkLspc::kFrameCycles;
    start();
  }
  void reset_line() override {
    picture_.reset();
    start();
  }
  void start() {
    static constexpr std::array<std::uint8_t, 4> kFirstBanks = {0x1E, 0x0E, 0x06, 0x02};
    switches_ = 0;
    set_switch(kShadow, false);
    set_switch(kSecondColors, false);
    strobes_ = 0;
    command_ = answer_ = 0;
    command_waits_ = command_interrupts_ = false;
    sound_banks_ = kFirstBanks;
    z80_time_ = clock_;
    z80_.ResetLine();
    play_to(clock_);
    music_.reset();
    z80_.FlagI = false;
    z80_.SetNonMaskableInterrupt(false);
    level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
    set_level();
  }

  void set_level() {
    if (const int level = picture_.interrupt_level(); level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // ---- the controllers ----
  void read_controls(const InputFrame& input) {
    for (std::size_t player = 0; player < sticks_.size(); ++player) {
      unsigned held = 0;
      for (std::size_t index = 0; index < kStick.size(); ++index) {
        held |= input.pressed(sticks_[player][index]) ? 1U << index : 0U;
      }
      held_[player] = held;
    }
    if (has_mahjong_) {
      mahjong_rows_.fill(0);
      for (std::size_t index = 0; index < kMahjongStart; ++index) {
        if (input.pressed(mahjong_[index])) {
          mahjong_rows_[index / kMahjongRow] |= static_cast<std::uint8_t>(1U << index % kMahjongRow);
        }
      }
      held_[0] = (input.pressed(mahjong_[kMahjongStart]) ? 1U << kStickLines : 0U) |
                 (input.pressed(mahjong_[kMahjongStart + 1]) ? 2U << kStickLines : 0U);
    }
  }
  // The lines of a port, nought for what is held. Of the console's three outputs to it, the third takes D away.
  std::uint8_t read_port(std::size_t player) {
    polled_ = true;
    const unsigned outputs = strobes_ >> (player * 3) & 7U;
    unsigned held = held_[player] & 0xFFU;
    if (player == 0 && has_mahjong_) {
      held = 0;
      for (std::size_t row = 0; row < kMahjongRows; ++row) {
        held |= (outputs >> row & 1) != 0 ? mahjong_rows_[row] : 0U;
      }
    } else if ((outputs & 4) != 0) {
      held |= 0x80;
    }
    return static_cast<std::uint8_t>(~held & 0xFF);
  }

  // ---- 300000h: what is one byte has nothing on the other half ----
  std::uint16_t read_registers(std::uint32_t address, std::uint16_t open) {
    constexpr unsigned kNoCard = 0x30;
    const unsigned other = open & 0xFFU;
    switch (address >> 17 & 7) {
    case 0:
      return static_cast<std::uint16_t>(read_port(0) << 8 | other);
    case 1:
      return static_cast<std::uint16_t>(answer_ << 8);
    case 2:
      return static_cast<std::uint16_t>(read_port(1) << 8 | other);
    case 4: {
      polled_ = true;
      const unsigned buttons = (held_[0] >> kStickLines & 3) | (held_[1] >> kStickLines & 3) << 2;
      const unsigned status = (~buttons & 0x0F) | (has_card_ ? 0U : kNoCard);
      return static_cast<std::uint16_t>(status << 8 | other);
    }
    case 6:
      return picture_.read(address >> 1 & 7);
    default:
      return open;
    }
  }

  void write_registers(std::uint32_t address, std::uint16_t value, int lanes) {
    switch (address >> 17 & 7) {
    case 1:
      if ((lanes & 2) != 0) {
        command_ = static_cast<std::uint8_t>(value >> 8);
        command_waits_ = true;
        call_z80();
      }
      break;
    case 4:
      if ((lanes & 1) != 0 && (address & 0x70) == 0) {
        strobes_ = static_cast<std::uint8_t>(value & 0x3F);
      }
      break;
    case 5:
      if ((lanes & 1) != 0) {
        set_switch(address >> 1 & 7, (address >> 4 & 1) != 0);
      }
      break;
    case 6:
      if ((lanes & 2) != 0) { // a byte to the even address arrives in both halves
        picture_.write(address >> 1 & 7, value);
        set_level();
      }
      break;
    default:
      break;
    }
  }

  void set_switch(unsigned which, bool on) {
    switches_ = static_cast<std::uint8_t>((switches_ & ~(1U << which)) | (on ? 1U : 0U) << which);
    if (which == kShadow) {
      picture_.set_shadow(on);
    } else if (which == kSecondColors) {
      picture_.select_color_bank(!on);
    }
  }

  // ---- the Z80's side ----
  // Its interrupt is an edge: a command that waits, and the permission.
  void call_z80() { z80_.SetNonMaskableInterrupt(command_waits_ && command_interrupts_); }

  [[nodiscard]] std::uint8_t sound_program(std::size_t address) const {
    const auto program = cartridge_.sound_program();
    return program.empty() ? std::uint8_t{0xFF} : program[address % program.size()];
  }
  [[nodiscard]] std::uint8_t z80_peek(std::uint16_t address) const {
    if (address < 0x8000) {
      return sound_program(address);
    }
    if (address >= 0xF800) {
      return sound_ram_[address & (kSoundRamSize - 1)];
    }
    // Windows of 16K at 8000h, 8K at C000h, 4K at E000h and 2K at F000h
    const std::size_t window = address < 0xC000 ? 3U : address < 0xE000 ? 2U : address < 0xF000 ? 1U : 0U;
    const std::size_t size = std::size_t{0x800} << window;
    return sound_program(sound_banks_[window] * size + (address & (size - 1)));
  }
  void z80_write(std::uint16_t address, std::uint8_t value) {
    if (address >= 0xF800) {
      sound_ram_[address & (kSoundRamSize - 1)] = value;
    }
  }

  std::uint8_t z80_in(std::uint16_t port) {
    switch (port >> 2 & 3) {
    case 0:
      if ((port & 3) == 0) {
        command_waits_ = false;
        call_z80();
        return command_;
      }
      return 0xFF;
    case 1:
      play_to(z80_time_);
      return music_.read(port & 3);
    case 2: // the bank's number is on the upper half of the address
      sound_banks_[port & 3] = static_cast<std::uint8_t>(port >> 8);
      return 0xFF;
    default:
      return 0xFF;
    }
  }
  void z80_out(std::uint16_t port, std::uint8_t value) {
    switch (port >> 2 & 3) {
    case 0:
      if ((port & 3) == 0) {
        command_waits_ = false;
        call_z80();
      }
      break;
    case 1:
      play_to(z80_time_);
      music_.write(port & 3, value);
      z80_.FlagI = music_.interrupt();
      break;
    case 2:
      command_interrupts_ = (port & 0x10) == 0;
      call_z80();
      break;
    default:
      answer_ = value;
      break;
    }
  }

  // ---- the sound ----
  static std::int64_t chip_time(std::int64_t time) { return time * 2 / 3; }
  void play_to(std::int64_t time) {
    // The Z80 may be a step ahead of the frame's end.
    music_.run_to(chip_time(std::min(time, clock_)), synth_, clock_ - frame_cycle_);
    z80_.FlagI = music_.interrupt();
  }

  std::vector<std::uint16_t> rom_;
  std::array<std::uint16_t, kRamWords> ram_{};
  std::array<std::uint8_t, kSoundRamSize> sound_ram_{};
  std::array<std::uint8_t, kCardSize> card_{};
  Processor cpu_{*this};
  SoundCpu z80_;
  SnkLspc picture_;
  bool crops_sides_ = true; // a cosmetic setting
  int wide_ = kWideFrames;  // for how many frames more the sides count as used; no state has it
  Ym2610 music_;
  Cartridge cartridge_{ram_};
  CartridgeBatteries batteries_{"NeoGeo-card", "card", kCardSize};
  const std::string chosen_controller_;
  const bool has_card_;
  bool has_mahjong_ = false;

  std::array<std::array<std::size_t, kStick.size()>, 2> sticks_{};
  std::array<std::size_t, kMahjong.size()> mahjong_{};
  std::array<unsigned, 2> held_{}; // the stick's eight lines, then Start and Select
  std::array<std::uint8_t, kMahjongRows> mahjong_rows_{};

  std::array<std::uint8_t, 4> sound_banks_{}; // the smallest window's first
  std::uint8_t switches_ = 0;
  std::uint8_t strobes_ = 0;
  std::uint8_t command_ = 0;
  std::uint8_t answer_ = 0;
  bool command_waits_ = false;
  bool command_interrupts_ = false;
  int level_ = 0;
  std::int64_t z80_time_ = 0;
  std::int64_t frame_end_ = 0;

  ImageSlot cartridge_slot_;
  KeptMemory memory_card_{{"card", "Memory card", {"mem", "mc", "srm", "sav", "bin"}, false},
                          batteries_,
                          "card",
                          std::span(card_),
                          std::vector<std::uint8_t>(kCardSize),
                          plain_memory(kCardSize, "mem")};
  SlotBay bay_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  WordDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain sound_domain_{"Sound RAM", std::span<std::uint8_t>(sound_ram_)};
  WordDomain picture_domain_{"VRAM", picture_.memory()};
  WordDomain colour_domain_{"Colour RAM", picture_.colors()};
  ByteSpanDomain card_domain_{"Memory card", std::span<std::uint8_t>(card_)};
};

std::uint8_t SoundLink::FetchMemory(std::uint16_t address) { return machine_->z80_peek(address); }
std::uint8_t SoundLink::ReadMemory(std::uint16_t address) { return machine_->z80_peek(address); }
void SoundLink::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->z80_write(address, value); }
std::uint8_t SoundLink::ReadHardware(std::uint16_t port) { return machine_->z80_in(port); }
void SoundLink::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->z80_out(port, value); }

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
IrqMode Moira::readIrqVector(std::uint8_t /*level*/, std::uint8_t* /*vector*/) const { return IrqMode::AUTO; }

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class NeoGeoFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"neogeo",
                                "",
                                "Neo Geo",
                                "SNK Neo Geo AES",
                                "Bryan McPhail, Ernesto Corvi, Andrew Prime, Zsolt Vasvari, S. Smith, David Haywood, "
                                "Fabio Priuli, Rupert Carmichael, Vitrine contributors",
                                "SNK's console of 1990, which has the arcade's own games on its large cartridges.",
                                "SNK",
                                1990};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const Model& model : kModels) {
        parts.push_back({model.value, "Motorola 68000, 12 MHz; Zilog Z80, 4 MHz",
                         "SNK LSPC, 320 by 224 dots, 4096 of 65536 colours", "Yamaha YM2610",
                         "64K, 68K for the picture, 2K for the sound", "cartridge, memory card"});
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
                      "The same cartridges run in both. Most games are in English on the one and in Japanese on the "
                      "other, and some change more than that.",
                      "export", std::move(models));
      schema.add_enum(
          "rom", "Console's ROM",
          "The Universe BIOS is a replacement by Razoola with cheats, and with a choice of region and of the "
          "arcade's rules in its menu: hold A, B and C while the console starts.",
          "own", {{"own", "The model's own"}, {"universe", "Universe BIOS"}});
      schema.add_enum(
          "controller", "Controller 1", "SNK sold a controller with 21 buttons for its Mahjong games.", "auto",
          {{"auto", "What the game was made for"}, {"joystick", "Joystick"}, {"mahjong", "Mahjong controller"}});
      schema.add_bool("memory_card", "Memory card",
                      "A card of 2K is in the slot. Games keep their scores and stages on it.", true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      schema.add_enum(
          "borders", "Borders",
          "Many games leave a strip of 8 dots black at the left and right of the picture, which the cabinet's "
          "or the television's frame hid, and some of them not quite down to the bottom. Crop: without these "
          "strips, in the games that have them. Show: everything that the console sends. Recorded video keeps "
          "the whole picture.",
          "crop", {{"crop", "Crop"}, {"show", "Show"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Model& model : kModels) {
        list.push_back({model.rom,
                        std::string(model.name) + ": the console's ROM",
                        list.empty(),
                        {{model.sha1, kRomSize, model.rom_name}}});
      }
      list.push_back({kUniverseRom,
                      "Neo Geo: the Universe BIOS",
                      false,
                      {{"938a0bda7d9a357240718c2cec319878d36b8f72", kRomSize, "uni-bios_4_0.rom"},
                       {"0ad92efb0c2338426635e0159d1f60b4473d0785", kRomSize, "uni-bios_3_3.rom"},
                       {"c92f18c3f1edda543d264ecd0ea915240e7c8258", kRomSize, "uni-bios_3_2.rom"},
                       {"29329a3448c2505e1ff45ffa75e61e9693165153", kRomSize, "uni-bios_3_1.rom"},
                       {"97a5eff3b119062f10e31ad6f04fe4b90d366e7f", kRomSize, "uni-bios_3_0.rom"},
                       {"5b02900a3ccf3df168bdcfc98458136fd2b92ac0", kRomSize, "uni-bios_2_3.rom"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    constexpr std::array<std::array<const char*, 2>, kStick.size()> kKeys = {{{"Up", "Up"},
                                                                              {"Down", "Down"},
                                                                              {"Left", "Left"},
                                                                              {"Right", "Right"},
                                                                              {"Z", "A"},
                                                                              {"X", "B"},
                                                                              {"A", "X"},
                                                                              {"S", "Y"},
                                                                              {"Return", "Start"},
                                                                              {"Tab", "Back"}}};
    constexpr std::size_t kCross = 4;
    for (std::size_t player = 0; player < 2; ++player) {
      const std::string number = std::to_string(player + 1);
      const std::string pad = "Pad" + number + " ";
      for (std::size_t index = 0; index < kKeys.size(); ++index) {
        std::string binding = player == 0 ? std::string(kKeys[index][0]) + ", " : std::string();
        binding += pad + kKeys[index][1];
        if (index < kCross) {
          binding += ", " + pad + "LStick" + kKeys[index][1];
        }
        keys["P" + number + " " + kStick[index]] = binding;
      }
    }
    // The letters are the tiles; the rest is on the ones after them.
    constexpr std::size_t kLetters = 14;
    constexpr std::array<const char*, kMahjong.size() - kLetters> kOthers = {"P", "Q", "R", "S", "T", "Return", "Tab"};
    for (std::size_t index = 0; index < kMahjong.size(); ++index) {
      keys[std::string("Mahjong ") + kMahjong[index]] = index < kLetters ? kMahjong[index] : kOthers[index - kLetters];
    }
    return keys;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace aes

const emu::CoreFactory& neogeo_factory() {
  static const aes::NeoGeoFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
