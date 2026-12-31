// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Bryan McPhail, Ernesto Corvi, Andrew Prime, Zsolt Vasvari, Fabio Priuli
// Derived from: neocd_libretro @ b1e04c738c src/{memory_cdintf,memory_mapped,memory,neogeocd}.cpp (LGPL-3.0; its files
// name no authors)
// Derived from: MAME @ db241df3f0 src/mame/snk/neogeo.cpp, src/devices/bus/neogeo_ctrl/joystick.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

// SNK's Neo Geo CD of 1994: the Neo Geo with 7M of RAM in place of a cartridge's ROMs, which it loads from discs.
//
//   000000h  2M of RAM; its first 128 bytes are the ROM's until a program is loaded
//   300000h  the controllers, the Z80's mailbox, the switches, the video chip's registers, as on the Neo Geo
//   400000h  the colours, one bank of two
//   800000h  8K of RAM with a battery, on the odd addresses
//   C00000h  the console's ROM, 512K
//   E00000h  a megabyte of the sprites', the samples', the Z80's or the characters' RAM
//   FF0000h  the disc drive, the DMA, the interrupts and the switches for all that
//
// Time is in cycles of the 68000: three of them are one of the Z80, two of the sound chip's clocks as well. See
// docs/neogeocd.md.

#include "cores/neogeocd/neogeocd.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/neogeocd/drive.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ym2610/ym2610.h"
#include "devices/storage/optical/lc8951/lc8951.h"
#include "devices/video/snk_lspc/snk_lspc.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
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
namespace neocd {

using namespace vitrine::emu;
using devices::Lc8951;
using devices::SnkLspc;
using devices::Ym2610;
using neogeocd::Drive;

constexpr int kClockHz = 12'084'000;
constexpr int kZ80Cycles = 3;
constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRamWords = 0x100000;
constexpr std::size_t kSpriteBytes = 0x400000;
constexpr std::size_t kSampleBytes = 0x100000;
constexpr std::size_t kCharacterBytes = 0x20000;
constexpr std::size_t kSoundBytes = 0x10000;
constexpr std::size_t kKeptBytes = 0x2000;
constexpr std::size_t kRomSize = 0x80000;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

struct Model {
  const char* value;
  const char* name;
  const char* rom;
  const char* rom_name;
  const char* sha1;
  bool cdz;
};
constexpr std::array<Model, 3> kModels = {
    {{"top", "Neo Geo CD (top loader)", "neogeocd.top", "top-sp1.bin", "235f4d1d74364415910f73c10ae5482d90b4274f",
      false},
     {"front", "Neo Geo CD (front loader)", "neogeocd.front", "front-sp1.bin",
      "53bc1f283cdf00fa2efbb79f2e36d4c8038d743a", false},
     {"cdz", "Neo Geo CDZ", "neogeocd.cdz", "neocd.bin", "7bb26d1e5d1e930515219cb18bcde5b7b23e2eda", true}}};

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

// One player's joystick.
constexpr std::array<const char*, 10> kStick = {"Up", "Down", "Left", "Right", "A", "B", "C", "D", "Start", "Select"};
constexpr std::size_t kStickLines = 8;

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
  friend struct SoundLink;

public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, kClockHz, SnkLspc::kFrameCycles), cdz_(model.cdz),
        region_(region_number(params.sync_settings.get_string("region"))), z80_(SoundLink{this}), music_(3, 2),
        disc_slot_("cdrom", "CD",
                   [this](const devices::optical::CdImage* disc, bool restored) { drive_.insert(disc, restored); }) {
    load_rom(model, params);
    for (std::size_t player = 0; player < sticks_.size(); ++player) {
      for (std::size_t index = 0; index < kStick.size(); ++index) {
        sticks_[player][index] =
            controller_.add_button("P" + std::to_string(player + 1) + " " + kStick[index], "Controls");
      }
    }
    add_power_buttons();
    bay_.attach(disc_slot_);
    batteries_.add("NeoGeoCD", kept_, {});
    picture_.set_graphics(sprites_, characters_, SnkLspc::FixBanks::None);
    music_.set_samples(samples_, samples_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(sound_domain_);
    add_domain(sprite_domain_);
    add_domain(character_domain_);
    add_domain(sample_domain_);
    add_domain(picture_domain_);
    add_domain(colour_domain_);
    add_domain(kept_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_controls(input);
    while (clock_ < frame_end_) {
      if (dma_cycles_ > 0) { // the 68000 is off the bus
        constexpr std::int64_t kStep = 256;
        const auto step = static_cast<int>(least(dma_cycles_, kStep, frame_end_ - clock_));
        dma_cycles_ -= step;
        advance(step);
      } else {
        debug_.instruction(cpu_.getPC(), false);
        cpu_.execute_instruction();
      }
      if (clock_ >= watchdog_at_) {
        reset_line();
      }
    }
    frame_end_ += SnkLspc::kFrameCycles;
    play_to(clock_);
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kShown = 654; // as the Neo Geo
    return {picture_.pixels().data(), SnkLspc::kWidth, SnkLspc::kHeight, SnkLspc::kWidth, kShown, SnkLspc::kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kFull = 75;
    constexpr int kMusic = 250; // the parts as they are mixed on the board, in 256ths
    constexpr int kTones = 215;
    constexpr int kDisc = 200;
    const auto volume = static_cast<int>(settings.get_int("volume"));
    music_.set_gain(volume * kMusic / kFull, volume * kTones / kFull);
    disc_gain_ = volume * kDisc / kFull;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("neogeocd", 1, [&] {
      disc_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      z80_.sync_state(archive);
      picture_.sync_state(archive);
      music_.sync_state(archive);
      drive_.sync_state(archive);
      decoder_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("sprites", std::span(sprites_));
      archive.sync_array("samples", std::span(samples_));
      archive.sync_array("characters", std::span(characters_));
      archive.sync_array("sound_ram", std::span(sound_ram_));
      archive.sync_array("kept", std::span(kept_));
      archive.sync_array("dma_program", std::span(dma_program_));
      archive.sync_array("to_drive", std::span(to_drive_));
      archive.sync_array("spoken", std::span(spoken_));
      archive.sync("switches", switches_);
      archive.sync("strobes", strobes_);
      archive.sync("command", command_);
      archive.sync("answer", answer_);
      archive.sync("command_waits", command_waits_);
      archive.sync("command_interrupts", command_interrupts_);
      archive.sync("waiting", waiting_);
      archive.sync("level", level_);
      archive.sync("disc_mask", disc_mask_);
      archive.sync("video_mask", video_mask_);
      archive.sync("free_register", free_register_);
      archive.sync("dma_first", dma_first_);
      archive.sync("dma_second", dma_second_);
      archive.sync("dma_length", dma_length_);
      archive.sync("dma_word", dma_word_);
      archive.sync("dma_cycles", dma_cycles_);
      archive.sync("area", area_);
      archive.sync("held_back", held_back_);
      archive.sync("sprite_bank", sprite_bank_);
      archive.sync("sample_bank", sample_bank_);
      archive.sync("sprites_off", sprites_off_);
      archive.sync("characters_off", characters_off_);
      archive.sync("z80_runs", z80_runs_);
      archive.sync("decoder_register", decoder_register_);
      archive.sync("decoder_line", decoder_line_);
      archive.sync("talks", talks_);
      archive.sync("command_at", command_at_);
      archive.sync("status_at", status_at_);
      archive.sync("strobe", strobe_);
      archive.sync("drive_time", drive_time_);
      archive.sync("block_end", block_end_);
      archive.sync("watchdog_at", watchdog_at_);
      archive.sync("sample_count", sample_count_);
      archive.sync("heard_left", heard_.left);
      archive.sync("heard_right", heard_.right);
      archive.sync("played_left", played_.left);
      archive.sync("played_right", played_.right);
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
    case 0x1:
      if (address < kVectors && !switched(kRamVectors)) {
        return rom_[address >> 1];
      }
      debug_.ram_access(address, false);
      return ram_[address >> 1];
    case 0x3:
      return read_registers(address, open);
    case 0x4:
      return picture_.read_color(address >> 1);
    case 0x8:
      return static_cast<std::uint16_t>(0xFF00 | kept_[address >> 1 & (kKeptBytes - 1)]);
    case 0xC:
      return rom_[address >> 1 & (rom_.size() - 1)];
    case 0xE:
      return read_window(address);
    case 0xF:
      return address >= kDiscRegisters ? read_disc_registers(address & 0x1FE, lanes) : open;
    default:
      return open;
    }
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask & ~1U;
    switch (address >> 20) {
    case 0x0:
    case 0x1: {
      if (address < kVectors && !switched(kRamVectors)) {
        break;
      }
      debug_.ram_access(address, true);
      const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
      std::uint16_t& word = ram_[address >> 1];
      word = static_cast<std::uint16_t>((word & ~mask) | (value & mask));
      break;
    }
    case 0x3:
      write_registers(address, value, lanes);
      break;
    case 0x4: // a byte arrives in both halves
      picture_.write_color(address >> 1, value);
      break;
    case 0x8:
      if ((lanes & 1) != 0) {
        kept_[address >> 1 & (kKeptBytes - 1)] = static_cast<std::uint8_t>(value & 0xFF);
      }
      break;
    case 0xE:
      write_window(address, value, lanes);
      break;
    case 0xF:
      if (address >= kDiscRegisters) {
        write_disc_registers(address & 0x1FE, value, lanes);
      }
      break;
    default:
      break;
    }
  }

  void advance(int cycles) {
    advance_clock(cycles);
    picture_.run(cycles);
    take_video_interrupts();
    while (std::min(next_talk(), block_end_) <= clock_) {
      if (block_end_ <= next_talk()) {
        const int ticks = decoder_.step_block();
        block_end_ = ticks != 0 ? block_end_ + period() * ticks / Lc8951::kBlockTicks : kNever;
        check_decoder();
      } else {
        talk();
      }
    }
    set_level();
    while (z80_time_ <= clock_) {
      z80_time_ += kZ80Cycles;
      if (chip_time(z80_time_) >= music_.next_event()) {
        play_to(z80_time_);
      }
      if (z80_runs_ && !held_back(kSound)) {
        z80_.ExecuteOne();
      }
    }
  }

  // Where the interrupt's routine is: each source has its own vector.
  [[nodiscard]] std::uint8_t vector() const {
    constexpr std::uint8_t kDecoderVector = 0x15;
    constexpr std::uint8_t kTalkVector = 0x16;
    constexpr std::uint8_t kTimerVector = 0x19;
    constexpr std::uint8_t kBlankVector = 0x1A;
    return (waiting_ & kTimer) != 0     ? kTimerVector
           : (waiting_ & kTalk) != 0    ? kTalkVector
           : (waiting_ & kDecoder) != 0 ? kDecoderVector
                                        : kBlankVector;
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    const std::uint32_t even = address & ~1U;
    std::uint16_t word = 0xFFFF;
    switch (address >> 20) {
    case 0x0:
    case 0x1:
      word = even < kVectors && !switched(kRamVectors) ? rom_[even >> 1] : ram_[even >> 1];
      break;
    case 0x4:
      word = picture_.read_color(even >> 1);
      break;
    case 0x8:
      word = static_cast<std::uint16_t>(0xFF00 | kept_[even >> 1 & (kKeptBytes - 1)]);
      break;
    case 0xC:
      word = rom_[even >> 1 & (rom_.size() - 1)];
      break;
    case 0xE:
      word = read_window(even);
      break;
    default:
      break;
    }
    return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >> 21 == 0) {
      put_byte(ram_[address >> 1], address, value);
    }
  }

private:
  static constexpr std::uint32_t kVectors = 0x80;
  static constexpr std::uint32_t kDiscRegisters = 0xFF0000;

  // The latch at 3A0000h.
  enum Switch : unsigned { kShadow = 0, kRamVectors = 1, kSecondColors = 7 };
  [[nodiscard]] bool switched(Switch which) const { return (switches_ >> which & 1) != 0; }

  // What waits for the 68000, each until it is acknowledged.
  enum Waiting : std::uint8_t { kBlank = 1, kDecoder = 2, kTalk = 4, kTimer = 8 };

  // The RAMs behind the window at E00000h, as the console numbers them.
  enum Area : std::uint8_t { kSprites = 0, kSamples = 1, kSound = 4, kCharacters = 5 };
  [[nodiscard]] bool held_back(Area area) const { return (held_back_ >> area & 1) != 0; }

  static int region_number(const std::string& name) { return name == "japan" ? 0 : name == "america" ? 1 : 2; }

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
    const auto rom = params.firmware ? params.firmware(model.rom) : std::nullopt;
    if (!rom || rom->size() < 2 || rom->size() > kRomSize || !std::has_single_bit(rom->size())) {
      throw std::runtime_error(std::string("The ") + model.name + " needs its ROM (" + model.rom +
                               "): see the firmware manager.");
    }
    rom_.resize(rom->size() / 2);
    for (std::size_t at = 0; at < rom_.size(); ++at) {
      rom_[at] = static_cast<std::uint16_t>((*rom)[at * 2] | (*rom)[at * 2 + 1] << 8);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    play_to(clock_);
    std::ranges::fill(ram_, std::uint16_t{0});
    for (auto* const memory : {&sprites_, &samples_, &characters_, &sound_ram_}) {
      std::ranges::fill(*memory, std::uint8_t{0});
    }
    picture_.power_on();
    drive_.power_on();
    drive_time_ = clock_;
    frame_end_ = clock_ + SnkLspc::kFrameCycles;
    start();
  }
  void reset_line() override {
    picture_.reset();
    start();
  }
  void start() {
    switches_ = 0;
    set_switch(kShadow, false);
    set_switch(kSecondColors, false);
    strobes_ = 0;
    command_ = answer_ = 0;
    command_waits_ = command_interrupts_ = false;
    waiting_ = 0;
    disc_mask_ = video_mask_ = 0;
    free_register_ = 0;
    stop_dma();
    area_ = kSprites;
    held_back_ = 0;
    sprite_bank_ = sample_bank_ = 0;
    sprites_off_ = characters_off_ = true;
    show_layers();
    picture_.set_picture(false);
    decoder_.reset();
    decoder_register_ = 0;
    decoder_line_ = false;
    block_end_ = kNever;
    talks_ = false;
    begin_talk();
    watchdog_at_ = kNever;
    z80_time_ = clock_;
    z80_.SetNonMaskableInterrupt(false);
    run_z80(false);
    level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
    set_level();
  }
  // While its reset line is down the Z80 stands, and the sound chip begins anew with it.
  void run_z80(bool on) {
    play_to(clock_);
    z80_runs_ = on;
    z80_.ResetLine();
    music_.reset();
    z80_.FlagI = false;
  }
  void feed_watchdog() {
    constexpr std::int64_t kPatience = std::int64_t{kClockHz} * 13'516'792 / 100'000'000; // as measured
    if (watchdog_at_ != kNever) {
      watchdog_at_ = clock_ + kPatience;
    }
  }

  // ---- the interrupts: one that isn't wanted as it comes is lost ----
  void set_level() {
    const int level = (waiting_ & kTimer) != 0 ? 3 : (waiting_ & (kDecoder | kTalk)) != 0 ? 2 : (waiting_ & kBlank);
    if (level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }
  void raise(Waiting which, bool wanted) {
    if (wanted) {
      waiting_ = static_cast<std::uint8_t>(waiting_ | which);
    }
  }
  void acknowledge(unsigned which) {
    waiting_ = static_cast<std::uint8_t>(waiting_ & ~which);
    set_level();
  }
  void take_video_interrupts() {
    constexpr unsigned kBlankWanted = 0x030;
    constexpr unsigned kTimerWanted = 0x300;
    if (const std::uint8_t come = picture_.take_interrupts(); come != 0) {
      raise(kBlank, (come & SnkLspc::kVblank) != 0 && (video_mask_ & kBlankWanted) == kBlankWanted);
      raise(kTimer, (come & SnkLspc::kTimer) != 0 && (video_mask_ & kTimerWanted) == kTimerWanted);
    }
  }
  void check_decoder() {
    constexpr unsigned kWanted = 0x500;
    const bool line = decoder_.interrupt();
    if (line && !decoder_line_) {
      raise(kDecoder, (disc_mask_ & kWanted) == kWanted);
    }
    decoder_line_ = line;
  }

  // ---- the drive ----
  // It talks 75 times in a second while the disc plays, a CDZ twice as often while it reads, and a little less often
  // when the disc stands.
  [[nodiscard]] std::int64_t period() const {
    constexpr std::int64_t kIdle = std::int64_t{kClockHz} * 10'000 / 646'466; // as measured
    return !drive_.playing() ? kIdle : cdz_ && drive_.reading_data() ? kSectorCycles / 2 : kSectorCycles;
  }
  [[nodiscard]] std::int64_t next_talk() const { return drive_time_ + period(); }
  void talk() {
    constexpr unsigned kWanted = 0x050;
    const std::int64_t length = period();
    drive_time_ += length;
    play_disc(drive_time_);
    drive_.tick();
    if (drive_.has_sector() && decoder_.decoding()) {
      decoder_.receive(drive_.sector());
      decoder_.block();
      check_decoder();
      block_end_ = drive_time_ + length * Lc8951::kInterruptTicks / Lc8951::kBlockTicks;
    }
    raise(kTalk, talks_ && (disc_mask_ & kWanted) == kWanted);
  }
  void begin_talk() {
    command_at_ = 0;
    status_at_ = drive_.status().size() - 1;
    strobe_ = true;
  }
  void step_talk(int what) {
    switch (what) {
    case 1:
      if (++command_at_ == to_drive_.size()) {
        command_at_ = 0;
        play_disc(clock_);
        drive_.command(to_drive_);
      }
      break;
    case 2:
      strobe_ = false;
      status_at_ = (status_at_ + 1) % drive_.status().size();
      if (status_at_ == 0) {
        spoken_ = drive_.status(); // all ten belong together
      }
      break;
    case 3:
      strobe_ = true;
      break;
    default:
      break;
    }
  }

  // ---- the DMA ----
  // What it does is told in nine words that it runs as a program. The ROMs have eleven of them, known by their first.
  enum class Transfer { None, Copy, CopyToBytes, FromDisc, FromDiscToBytes, Fill, Addresses, AddressesToBytes };
  [[nodiscard]] Transfer transfer() const {
    switch (dma_program_[0]) {
    case 0xFE3D:
    case 0xFE6D:
      return Transfer::Copy;
    case 0xE2DD:
    case 0xF2DD:
      return Transfer::CopyToBytes;
    case 0xFFC5:
    case 0xFF89:
      return Transfer::FromDisc;
    case 0xFC2D:
      return Transfer::FromDiscToBytes;
    case 0xFFCD:
    case 0xFFDD:
      return Transfer::Fill;
    case 0xFEF5:
      return Transfer::Addresses;
    case 0xCFFD:
      return Transfer::AddressesToBytes;
    default:
      return Transfer::None;
    }
  }
  void stop_dma() {
    dma_program_ = {};
    dma_first_ = dma_second_ = dma_length_ = 0;
    dma_word_ = 0;
    dma_cycles_ = 0;
  }
  void run_dma() {
    constexpr int kWordCycles = 16; // 1.5M in a second, measured on a front loader
    constexpr int kQuickWordCycles = 8;
    constexpr std::uint32_t kMost = 0x800000; // more than all there is
    const Transfer what = transfer();
    const std::uint32_t length = std::min(dma_length_, kMost);
    std::int64_t words = 0;
    std::uint32_t to = dma_first_;
    const auto put = [&](unsigned value) {
      bus_write(to, static_cast<std::uint16_t>(value & 0xFFFF), 3);
      to += 2;
      ++words;
    };
    switch (what) {
    case Transfer::Copy:
    case Transfer::CopyToBytes: {
      std::uint32_t from = dma_first_;
      to = dma_second_;
      for (std::uint32_t left = length; left > 0; --left, from += 2) {
        const std::uint16_t value = bus_read(from, 3);
        if (what == Transfer::CopyToBytes) {
          put(value >> 8);
        }
        put(value);
      }
      break;
    }
    case Transfer::FromDisc:
    case Transfer::FromDiscToBytes:
      if (!decoder_.transferring()) {
        break;
      }
      for (std::uint32_t left = length; left > 0 && decoder_.transferring(); --left) { // the decoder ends it as well
        const std::uint8_t high = decoder_.take_byte();
        const std::uint8_t low = decoder_.take_byte();
        if (what == Transfer::FromDiscToBytes) {
          put(high);
          put(low);
        } else {
          put(static_cast<unsigned>(high << 8 | low));
        }
        if (decoder_.count() <= 1) {
          decoder_.set_count(0);
          decoder_.end_transfer();
        } else {
          decoder_.set_count(decoder_.count() - 2);
        }
      }
      check_decoder();
      break;
    case Transfer::Fill:
      for (std::uint32_t left = length; left > 0; --left) {
        put(dma_word_);
      }
      break;
    case Transfer::Addresses:
      for (std::uint32_t left = length; left > 0; --left) {
        const std::uint32_t address = to;
        put(address >> 16);
        put(address);
      }
      break;
    case Transfer::AddressesToBytes:
      for (std::uint32_t left = length; left > 0; --left) {
        const std::uint32_t address = to;
        for (int shift = 24; shift >= 0; shift -= 8) {
          put(address >> shift);
        }
      }
      break;
    default:
      break;
    }
    dma_cycles_ = words * (cdz_ ? kQuickWordCycles : kWordCycles);
  }

  // ---- E00000h: the window ----
  // The sprites' RAM is as wide as the video chip reads it, four planes at once.
  [[nodiscard]] std::size_t sprite_place(std::uint32_t address) const {
    static constexpr std::array<std::uint8_t, 4> kPlanes = {2, 0, 3, 1};
    const std::size_t place = std::size_t{sprite_bank_ & 3U} << 20 | (address & 0xFFFFF);
    return (place & ~std::size_t{3}) | kPlanes[place & 3];
  }
  [[nodiscard]] std::size_t sample_place(std::uint32_t address) const {
    return std::size_t{sample_bank_ & 1U} << 19 | (address >> 1 & 0x7FFFF);
  }
  [[nodiscard]] std::uint16_t read_window(std::uint32_t address) const {
    if (!held_back(static_cast<Area>(area_ & 7))) {
      return 0xFFFF;
    }
    switch (area_) {
    case kSprites:
      return static_cast<std::uint16_t>(sprites_[sprite_place(address)] << 8 | sprites_[sprite_place(address | 1)]);
    case kSamples:
      return static_cast<std::uint16_t>(0xFF00 | samples_[sample_place(address)]);
    case kSound:
      return static_cast<std::uint16_t>(0xFF00 | sound_ram_[address >> 1 & (kSoundBytes - 1)]);
    case kCharacters:
      return static_cast<std::uint16_t>(0xFF00 | characters_[address >> 1 & (kCharacterBytes - 1)]);
    default:
      return 0xFFFF;
    }
  }
  void write_window(std::uint32_t address, std::uint16_t value, int lanes) {
    if (!held_back(static_cast<Area>(area_ & 7))) {
      return;
    }
    const auto low = static_cast<std::uint8_t>(value & 0xFF);
    if (area_ == kSprites) {
      if ((lanes & 2) != 0) {
        sprites_[sprite_place(address)] = static_cast<std::uint8_t>(value >> 8);
      }
      if ((lanes & 1) != 0) {
        sprites_[sprite_place(address | 1)] = low;
      }
    } else if ((lanes & 1) != 0) {
      if (area_ == kSamples) {
        samples_[sample_place(address)] = low;
      } else if (area_ == kSound) {
        sound_ram_[address >> 1 & (kSoundBytes - 1)] = low;
      } else if (area_ == kCharacters) {
        characters_[address >> 1 & (kCharacterBytes - 1)] = low;
      }
    }
  }
  void hold_back(int area, bool on) {
    play_to(clock_); // the samples may change now
    held_back_ = static_cast<std::uint8_t>((held_back_ & ~(1U << area)) | (on ? 1U : 0U) << area);
    show_layers();
  }
  void show_layers() { picture_.set_layers(!sprites_off_ && !held_back(kSprites), !characters_off_); }

  // ---- FF0000h ----
  std::uint16_t read_disc_registers(std::uint32_t address, int lanes) {
    constexpr unsigned kLidShut = 0x1000;
    switch (address) {
    case 0x004:
      return video_mask_;
    case 0x016:
      return free_register_;
    case 0x102: {
      if ((lanes & 1) == 0) {
        return 0;
      }
      const std::uint8_t value = decoder_.read(decoder_register_);
      count_register();
      check_decoder();
      return value;
    }
    case 0x11C: { // where it was sold, and the lid
      const bool shut = !drive_.open();
      return static_cast<std::uint16_t>((~region_ & 7) << 8 | (shut != cdz_ ? kLidShut : 0U));
    }
    case 0x160:
      return static_cast<std::uint16_t>((strobe_ ? 0x10 : 0) | spoken_[status_at_]);
    case 0x188:
      return turned(heard_.left);
    case 0x18A:
      return turned(heard_.right);
    default:
      return 0;
    }
  }
  // The sound of the disc as it goes to the converter, its lowest bit first.
  static std::uint16_t turned(int sample) {
    unsigned out = 0;
    for (int bit = 0; bit < 16; ++bit) {
      out |= static_cast<unsigned>(sample >> bit & 1) << (15 - bit);
    }
    return static_cast<std::uint16_t>(out);
  }
  void count_register() {
    decoder_register_ = static_cast<std::uint8_t>(decoder_register_ != 0 ? (decoder_register_ + 1) & 15 : 0);
  }

  void write_disc_registers(std::uint32_t address, std::uint16_t value, int lanes) {
    static constexpr std::array<int, 5> kHoldable = {kSprites, kSamples, -1, kSound, kCharacters};
    const auto upper = [&](std::uint32_t old) { return (old & 0xFFFF) | static_cast<std::uint32_t>(value) << 16; };
    const auto lower = [&](std::uint32_t old) { return (old & 0xFFFF0000U) | value; };
    if (address >= 0x07E && address <= 0x08E) {
      dma_program_[(address - 0x07E) / 2] = value;
      return;
    }
    switch (address) { // the words
    case 0x000:
      play_disc(clock_);
      drive_.stop();
      return;
    case 0x002:
      disc_mask_ = value;
      return;
    case 0x004:
      video_mask_ = value;
      return;
    case 0x064:
      dma_first_ = upper(dma_first_);
      return;
    case 0x066:
      dma_first_ = lower(dma_first_);
      return;
    case 0x068:
      dma_second_ = upper(dma_second_);
      return;
    case 0x06A:
      dma_second_ = lower(dma_second_);
      return;
    case 0x06C:
      dma_word_ = value;
      return;
    case 0x070:
      dma_length_ = upper(dma_length_);
      return;
    case 0x072:
      dma_length_ = lower(dma_length_);
      return;
    default:
      break;
    }
    if ((lanes & 1) == 0) {
      return;
    }
    const auto low = static_cast<std::uint8_t>(value & 0xFF);
    switch (address) { // the bytes, all on odd addresses
    case 0x00E:
      acknowledge(((low & 0x20) != 0 ? kDecoder : 0U) | ((low & 0x10) != 0 ? kTalk : 0U));
      break;
    case 0x016:
      free_register_ = low;
      break;
    case 0x060:
      if (low == 0x40) {
        run_dma();
      } else if (low == 0) {
        stop_dma();
      }
      break;
    case 0x100:
      decoder_register_ = low & 15;
      break;
    case 0x102:
      decoder_.write(decoder_register_, low);
      count_register();
      check_decoder();
      break;
    case 0x104:
      area_ = low;
      break;
    case 0x110:
      sprites_off_ = low != 0;
      show_layers();
      break;
    case 0x114:
      characters_off_ = low != 0;
      show_layers();
      break;
    case 0x118:
      picture_.set_picture(low != 0);
      break;
    case 0x120:
    case 0x122:
    case 0x126:
    case 0x128:
    case 0x140:
    case 0x142:
    case 0x146:
    case 0x148:
      hold_back(kHoldable[(address & 0x0F) / 2], (address & 0x40) == 0);
      break;
    case 0x162:
      to_drive_[command_at_] = low & 0x0F;
      break;
    case 0x164:
      step_talk(low);
      break;
    case 0x16E:
      watchdog_at_ = low != 0 ? kNever : 0;
      feed_watchdog();
      break;
    case 0x180:
      talks_ = low != 0;
      begin_talk();
      break;
    case 0x182:
      run_z80(low != 0);
      break;
    case 0x1A0:
      sprite_bank_ = low;
      break;
    case 0x1A2:
      sample_bank_ = low;
      break;
    default:
      break;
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
  }
  // The lines of a port, nought for what is held. Of the console's three outputs to it, the third takes D away.
  std::uint8_t read_port(std::size_t player) {
    polled_ = true;
    const unsigned outputs = strobes_ >> (player * 3) & 7U;
    const unsigned held = (held_[player] & 0xFFU) | ((outputs & 4) != 0 ? 0x80U : 0U);
    return static_cast<std::uint8_t>(~held & 0xFF);
  }

  // ---- 300000h: what is one byte has nothing on the other half ----
  std::uint16_t read_registers(std::uint32_t address, std::uint16_t open) {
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
      return static_cast<std::uint16_t>((~buttons & 0x0F) << 8 | other);
    }
    case 6:
      return picture_.read(address >> 1 & 7);
    default:
      return open;
    }
  }

  void write_registers(std::uint32_t address, std::uint16_t value, int lanes) {
    switch (address >> 17 & 7) {
    case 0:
      if ((lanes & 1) != 0) {
        feed_watchdog();
      }
      break;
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
        constexpr unsigned kAcknowledge = 6;
        const unsigned number = address >> 1 & 7;
        if (number == kAcknowledge) {
          acknowledge(((value & 4) != 0 ? kBlank : 0U) | ((value & 2) != 0 ? kTimer : 0U));
        } else {
          picture_.write(number, value);
        }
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

  // ---- the Z80's side: all of its memory is RAM ----
  // Its interrupt is an edge: a command that waits, and the permission.
  void call_z80() { z80_.SetNonMaskableInterrupt(command_waits_ && command_interrupts_); }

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
    play_disc(std::min(time, clock_));
  }
  void play_disc(std::int64_t end) {
    constexpr std::int64_t kSamples = Drive::kSamples;
    const auto time = [](std::int64_t count) {
      return count / kSamples * kSectorCycles + count % kSamples * kSectorCycles / kSamples;
    };
    const std::int64_t frame_start = clock_ - frame_cycle_;
    while (time(sample_count_) <= end) {
      if (drive_.silent() && played_.left == 0 && played_.right == 0 && heard_.left == 0 && heard_.right == 0) {
        while (time(sample_count_) <= end) {
          sample_count_ += std::max<std::int64_t>(1, (end - time(sample_count_)) / 300);
        }
        return;
      }
      constexpr int kWhole = 256;
      heard_ = drive_.sample();
      const Drive::Sample next{heard_.left * disc_gain_ / kWhole, heard_.right * disc_gain_ / kWhole};
      const std::int64_t at = std::max<std::int64_t>(0, time(sample_count_) - frame_start);
      synth_.add_delta(static_cast<std::uint32_t>(at), next.left - played_.left, next.right - played_.right);
      played_ = next;
      ++sample_count_;
    }
  }

  static constexpr std::int64_t kSectorCycles = kClockHz / 75;

  const bool cdz_;
  const int region_;
  std::vector<std::uint16_t> rom_;
  std::vector<std::uint16_t> ram_ = std::vector<std::uint16_t>(kRamWords);
  std::vector<std::uint8_t> sprites_ = std::vector<std::uint8_t>(kSpriteBytes);
  std::vector<std::uint8_t> samples_ = std::vector<std::uint8_t>(kSampleBytes);
  std::vector<std::uint8_t> characters_ = std::vector<std::uint8_t>(kCharacterBytes);
  std::vector<std::uint8_t> sound_ram_ = std::vector<std::uint8_t>(kSoundBytes);
  std::array<std::uint8_t, kKeptBytes> kept_{};
  Processor cpu_{*this};
  SoundCpu z80_;
  SnkLspc picture_;
  Ym2610 music_;
  Drive drive_;
  Lc8951 decoder_;
  CartridgeBatteries batteries_{"NeoGeoCD"};

  std::array<std::array<std::size_t, kStick.size()>, 2> sticks_{};
  std::array<unsigned, 2> held_{}; // the stick's eight lines, then Start and Select

  std::uint8_t switches_ = 0;
  std::uint8_t strobes_ = 0;
  std::uint8_t command_ = 0;
  std::uint8_t answer_ = 0;
  bool command_waits_ = false;
  bool command_interrupts_ = false;
  std::uint8_t waiting_ = 0;
  int level_ = 0;
  std::uint16_t disc_mask_ = 0;
  std::uint16_t video_mask_ = 0;
  std::uint8_t free_register_ = 0; // the ROM keeps a bit in it, for what isn't known

  std::array<std::uint16_t, 9> dma_program_{};
  std::uint32_t dma_first_ = 0;
  std::uint32_t dma_second_ = 0;
  std::uint32_t dma_length_ = 0;
  std::uint16_t dma_word_ = 0;
  std::int64_t dma_cycles_ = 0; // that the 68000 still has to wait

  std::uint8_t area_ = 0;
  std::uint8_t held_back_ = 0; // a bit for each area that the 68000 has for itself
  std::uint8_t sprite_bank_ = 0;
  std::uint8_t sample_bank_ = 0;
  bool sprites_off_ = true;
  bool characters_off_ = true;
  bool z80_runs_ = false;

  std::uint8_t decoder_register_ = 0;
  bool decoder_line_ = false;
  bool talks_ = false;
  bool strobe_ = true;
  std::size_t command_at_ = 0;
  std::size_t status_at_ = 0;
  Drive::Nibbles to_drive_{};
  Drive::Nibbles spoken_{};
  std::int64_t drive_time_ = 0; // when it talked last
  std::int64_t block_end_ = kNever;
  std::int64_t watchdog_at_ = kNever;
  std::int64_t sample_count_ = 0;
  Drive::Sample heard_;  // as it is on the disc
  Drive::Sample played_; // as loud as it is wanted
  int disc_gain_ = 0;
  std::int64_t z80_time_ = 0;
  std::int64_t frame_end_ = 0;

  DiscSlot disc_slot_;
  SlotBay bay_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  WordDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain sound_domain_{"Sound RAM", sound_ram_};
  ByteSpanDomain sprite_domain_{"Sprite RAM", sprites_};
  ByteSpanDomain character_domain_{"Character RAM", characters_};
  ByteSpanDomain sample_domain_{"Sample RAM", samples_};
  WordDomain picture_domain_{"VRAM", picture_.memory()};
  WordDomain colour_domain_{"Colour RAM", picture_.colors()};
  ByteSpanDomain kept_domain_{"Backup RAM", std::span<std::uint8_t>(kept_)};
};

std::uint8_t SoundLink::FetchMemory(std::uint16_t address) { return machine_->sound_ram_[address]; }
std::uint8_t SoundLink::ReadMemory(std::uint16_t address) { return machine_->sound_ram_[address]; }
void SoundLink::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->sound_ram_[address] = value; }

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
IrqMode Moira::readIrqVector(std::uint8_t /*level*/, std::uint8_t* vector) const {
  *vector = board(*this).vector();
  return IrqMode::USER;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class NeoGeoCdFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "neogeocd",
        "",
        "Neo Geo CD",
        "SNK Neo Geo CD",
        "The authors of NeoCD-Libretro, Bryan McPhail, Ernesto Corvi, Andrew Prime, Zsolt Vasvari, Vitrine "
        "contributors",
        "SNK's Neo Geo of 1994 with a CD drive in place of the cartridges.",
        "SNK",
        1994};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const Model& model : kModels) {
        parts.push_back({model.value, "Motorola 68000, 12 MHz; Zilog Z80, 4 MHz",
                         "SNK LSPC, 320 by 224 dots, 4096 of 65536 colours", "Yamaha YM2610, CD audio",
                         "2M, 4M for sprites, 1M for samples, 128K for characters, 64K for the sound",
                         model.cdz ? "CD-ROM, double speed" : "CD-ROM, single speed"});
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
      schema.add_enum("model", "Model", "The same discs run in all three. The CDZ of 1995 reads them twice as fast.",
                      "top", std::move(models));
      schema.add_enum("region", "Sold in",
                      "Games are in Japanese or in English by it, and some change more than that. Every disc runs in "
                      "every console.",
                      "europe", {{"japan", "Japan"}, {"america", "America"}, {"europe", "Europe"}});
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
      std::vector<FirmwareRequirement> list;
      for (const Model& model : kModels) {
        list.push_back({model.rom,
                        std::string(model.name) + ": the console's ROM",
                        list.empty(),
                        {{model.sha1, kRomSize, model.rom_name}}});
      }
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
    return keys;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace neocd

const emu::CoreFactory& neogeocd_factory() {
  static const neocd::NeoGeoCdFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
