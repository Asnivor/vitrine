// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Paul Leaman
// Copyright (c) Jose Tejada Gomez, Andrea Bogazzi
// Derived from: MAME @ db241df3f0 src/mame/capcom/cps1.cpp, src/mame/capcom/cps1.h
// Derived from: jtcores @ b22b813d459f cores/cps1/hdl/jtcps1_sound.v, cores/cps1/cfg/audio.yaml
// Modifications: Copyright (C) 2026 Vitrine contributors

// Capcom's CPS Changer of 1994: a box with a power supply, a video encoder and sockets for Super Famicom controllers,
// into which a whole CPS-1 arcade board goes, in a case like a cartridge's. So this is a CPS-1 board. A 68000 with 64K
// and the picture's 192K:
//
//   000000h  the program, up to 4M
//   800000h  the controllers, the switches, the CPS-A's and the CPS-B's registers, two bytes for the Z80
//   900000h  192K, where the tables, the sprites and the colours are
//   F00000h  on the boards with QSound: the Z80's ROM, 8K shared with it, players 3 and 4, an EEPROM
//   FF0000h  64K of RAM
//
// and a Z80, either with 2K, a YM2151 and an MSM6295, or as a Kabuki with a QSound chip. Time is in 120ths of a
// microsecond, of which every clock on the board is a whole number, but for the 3.58 MHz of the first kind of sound.
// See docs/cpschanger.md.

#include "cores/cpschanger/cpschanger.h"

#include "Moira.h"
#include "common/sha1.h"
#include "cores/cpschanger/cartridge.h"
#include "cores/cpschanger/kabuki.h"
#include "cores/cpschanger/rom_set.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/z80/z80.h"
#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "devices/sound/msm6295/msm6295.h"
#include "devices/sound/qsound/qsound.h"
#include "devices/sound/ym2151/ym2151.h"
#include "devices/video/cps1/cps1_video.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace cps1 {

using namespace vitrine::emu;
using namespace vitrine::cores::cpschanger;
using devices::Cps1Video;

constexpr int kClockHz = 120'000'000;
constexpr int kDotTime = 15; // 8 MHz
constexpr int kLineTime = Cps1Video::kDots * kDotTime;
constexpr int kFrameTime = kLineTime * Cps1Video::kLines;
constexpr int kSlowCycle = 12; // of the 68000
constexpr int kFastCycle = 10;
constexpr int kKabukiCycle = 15;
// The first boards' Z80 and YM2151 have the colour carrier's crystal, 315/88 MHz: 21 of its cycles are 704 of ours.
constexpr std::int64_t kMusicTime = 704;
constexpr std::int64_t kMusicCycles = 21;
constexpr int kVoiceClock = 120;                  // the MSM6295's
constexpr int kFilterStep = 11;                   // of those; both of its rates are a multiple
constexpr int kQsoundTime = 4992;                 // 24038 Hz
constexpr std::int64_t kQsoundInterrupt = 480000; // 250 Hz
constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRamWords = 0x8000;
constexpr std::size_t kSoundRamSize = 0x800;
constexpr std::size_t kSharedSize = 0x1000;
constexpr std::size_t kFixedSize = 0x8000; // of the Z80's program, below its bank
constexpr std::size_t kBankSize = 0x4000;
constexpr const char* kQsoundRom = "cpschanger.qsound";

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
  void IRQACKCallback();
};
using SoundCpu = devices::Z80<SoundLink>;

// A Super Famicom's controller. Capcom's own six buttons: punches on the row above, kicks below.
constexpr std::size_t kPlayers = 4;
constexpr std::array<const char*, 12> kPad = {"Up", "Down", "Left", "Right", "Y",     "X",
                                              "L",  "B",    "A",    "R",     "Start", "Select"};
enum Held : unsigned {
  kUp = 1U << 0,
  kDown = 1U << 1,
  kLeft = 1U << 2,
  kRight = 1U << 3,
  kButton1 = 1U << 4,
  kButton2 = 1U << 5,
  kButton3 = 1U << 6,
  kButton4 = 1U << 7,
  kButton5 = 1U << 8,
  kButton6 = 1U << 9,
  kStart = 1U << 10,
  kSelect = 1U << 11,
};

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase, private SaveRam {
  friend struct SoundLink;

public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("CPS Changer", kClockHz, kFrameTime), z80_(SoundLink{this}),
        free_play_(params.sync_settings.get_bool("free_play")), message_(params.message),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"cps"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { CpsFile::parse(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) { insert(image, restored); },
            cps_from_set) {
    if (const auto rom = params.firmware ? params.firmware(kQsoundRom) : std::nullopt) {
      qsound_.set_rom(*rom);
      has_qsound_rom_ = true;
    }
    music_.set_synth_clock(kMusicTime, kMusicCycles);
    music_.set_mono(true);
    for (std::size_t player = 0; player < pads_.size(); ++player) {
      for (std::size_t index = 0; index < kPad.size(); ++index) {
        pads_[player][index] = controller_.add_button("P" + std::to_string(player + 1) + " " + kPad[index], "Controls");
      }
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(sound_domain_);
    add_domain(shared_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(*this);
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
    frame_end_ += kFrameTime;
    play_to(clock_);
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    // 384 dots at 8 MHz fill a 4:3 tube nearly.
    constexpr int kShown = 589;
    return {picture_.pixels().data(), Cps1Video::kWidth, Cps1Video::kHeight, Cps1Video::kWidth, kShown,
            Cps1Video::kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kFull = 75;
    volume_ = static_cast<int>(settings.get_int("volume")) * 256 / kFull;
    music_.set_gain(volume_ * 90 / 256); // 0.35 of each side
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("cpschanger", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      z80_.sync_state(archive);
      picture_.sync_state(archive);
      music_.sync_state(archive);
      voices_.sync_state(archive);
      qsound_.sync_state(archive);
      eeprom_.sync_state(archive);
      archive.sync_array("kept", std::span(kept_));
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("sound_ram", std::span(sound_ram_));
      archive.sync_array("shared", std::span(shared_));
      archive.sync("command", command_);
      archive.sync("fade", fade_);
      archive.sync("bank", bank_);
      archive.sync("line", line_);
      archive.sync("next_line", next_line_);
      archive.sync("stolen", stolen_);
      archive.sync("z80_time", z80_time_);
      archive.sync("z80_cycles", z80_cycles_);
      archive.sync("music_from", music_from_);
      archive.sync("filter_at", filter_at_);
      archive.sync("filter_steps", filter_steps_);
      archive.sync_array("filter", std::span(filter_));
      archive.sync("voice_level", voice_level_);
      archive.sync("qsound_at", qsound_at_);
      archive.sync("tick_at", tick_at_);
      archive.sync("left", left_);
      archive.sync("right", right_);
      archive.sync("frame_end", frame_end_);
    });
  }

  // ---- the 68000's bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, upper one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int /*lanes*/) {
    wait_for_bus();
    address &= kAddressMask & ~1U;
    if (address < 0x400000) {
      return program_word(address);
    }
    if (address >= 0xFF0000) {
      debug_.ram_access(address, false);
      return ram_[address >> 1 & (kRamWords - 1)];
    }
    if (address >= 0x900000 && address < 0x930000) {
      return picture_.memory()[(address - 0x900000) >> 1];
    }
    if (address >> 16 == 0x80) {
      return read_registers(address & 0xFFFF);
    }
    if (facts_->qsound && address >> 16 == 0xF0) {
      return static_cast<std::uint16_t>(0xFF00 | raw_sound_byte((address & 0xFFFF) >> 1));
    }
    if (facts_->qsound && address >> 16 == 0xF1) {
      return read_later_board(address & 0xFFFF);
    }
    return 0xFFFF;
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    wait_for_bus();
    address &= kAddressMask & ~1U;
    const auto mask = static_cast<std::uint16_t>(((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U));
    const auto put = [&](std::uint16_t& word) { word = static_cast<std::uint16_t>((word & ~mask) | (value & mask)); };
    if (address >= 0xFF0000) {
      debug_.ram_access(address, true);
      put(ram_[address >> 1 & (kRamWords - 1)]);
    } else if (address >= 0x900000 && address < 0x930000) {
      put(picture_.memory()[(address - 0x900000) >> 1]);
    } else if (address >> 16 == 0x80) {
      write_registers(address & 0xFFFF, value, mask);
    } else if (facts_->qsound && address >> 16 == 0xF1 && (lanes & 1) != 0) {
      const auto byte = static_cast<std::uint8_t>(value & 0xFF);
      const unsigned at = address & 0xFFFF;
      if (std::uint8_t* const shared = shared_byte(at)) {
        *shared = byte;
      } else if (at == 0xC006) {
        eeprom_.set_lines((byte & 0x80) != 0, (byte & 0x40) != 0, (byte & 1) != 0);
        keep_eeprom();
      }
    }
  }

  void advance(int cycles) {
    advance_clock(cycles * cycle_);
    while (next_line_ <= clock_) {
      stolen_ += picture_.begin_line(line_);
      if (line_ == Cps1Video::kLastLine) {
        cpu_.setIPL(kBlankLevel);
      }
      line_ = (line_ + 1) % Cps1Video::kLines;
      next_line_ += kLineTime;
    }
    run_z80();
  }

  void acknowledge() { cpu_.setIPL(0); }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    const std::uint32_t even = address & ~1U;
    std::uint16_t word = 0xFFFF;
    if (address < 0x400000) {
      word = program_word(even);
    } else if (address >= 0xFF0000) {
      word = ram_[even >> 1 & (kRamWords - 1)];
    } else if (address >= 0x900000 && address < 0x930000) {
      word = picture_.memory()[(even - 0x900000) >> 1];
    }
    return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >= 0xFF0000) {
      put_byte(ram_[address >> 1 & (kRamWords - 1)], address, value);
    }
  }

private:
  static constexpr std::uint8_t kBlankLevel = 2;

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
  // The slot keeps the image for as long as it is in.
  void insert(std::span<const std::uint8_t> image, bool restored) {
    batteries_.remove();
    play_to(clock_);
    cartridge_ = image.empty() ? CpsFile{} : CpsFile::parse(image);
    facts_ = &facts_of(cartridge_.game);
    cycle_ = facts_->fast ? kFastCycle : kSlowCycle;
    picture_.set_board(registers_of(cartridge_.chip), map_of(cartridge_.pal), cartridge_.graphics);
    voices_.set_samples(facts_->qsound ? std::span<const std::uint8_t>{} : cartridge_.samples);
    qsound_.set_samples(facts_->qsound ? cartridge_.samples : std::span<const std::uint8_t>{});
    if (facts_->key != nullptr && !cartridge_.sound_program.empty()) {
      decode_kabuki(cartridge_.sound_program.first(kFixedSize), *facts_->key, opcodes_, operands_);
    }
    if (facts_->qsound && !image.empty()) {
      constexpr std::array<std::uint8_t, 2 * devices::Nmc93c46::kWords> kErased = [] {
        std::array<std::uint8_t, 2 * devices::Nmc93c46::kWords> bytes{};
        bytes.fill(0xFF);
        return bytes;
      }();
      batteries_.add(sha1_hex(std::as_bytes(image)), kept_, kErased);
      load_eeprom();
      if (!has_qsound_rom_ && !restored && message_) {
        message_("This game has no sound without the QSound chip's ROM: see the firmware manager.");
      }
    }
    if (!restored) {
      power_on(); // it goes in with the power off
    }
  }

  // The EEPROM's contents are the battery's: it writes to `kept_`, and a file that is loaded comes there too.
  void keep_eeprom() {
    for (std::size_t word = 0; word < devices::Nmc93c46::kWords; ++word) {
      kept_[word * 2] = static_cast<std::uint8_t>(eeprom_.words()[word] >> 8);
      kept_[word * 2 + 1] = static_cast<std::uint8_t>(eeprom_.words()[word] & 0xFF);
    }
  }
  void load_eeprom() {
    std::array<std::uint16_t, devices::Nmc93c46::kWords> words{};
    for (std::size_t word = 0; word < words.size(); ++word) {
      words[word] = static_cast<std::uint16_t>(kept_[word * 2] << 8 | kept_[word * 2 + 1]);
    }
    eeprom_.set_words(words);
  }

  // ---- emu::SaveRam ----
  [[nodiscard]] std::string save_ram_name() const override { return batteries_.save_ram_name(); }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return batteries_.save_ram(); }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    batteries_.load_save_ram(data);
    load_eeprom();
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    sound_ram_.fill(0);
    shared_.fill(0);
    picture_.power_on();
    load_eeprom();
    line_ = 0;
    next_line_ = clock_;
    frame_end_ = clock_ + kFrameTime;
    start();
  }
  void reset_line() override { start(); }
  void start() {
    play_to(clock_);
    command_ = fade_ = 0xFF;
    bank_ = 0;
    stolen_ = 0;
    z80_time_ = clock_;
    music_from_ = clock_ - z80_cycles_ * kMusicTime / kMusicCycles;
    tick_at_ = clock_ + kQsoundInterrupt;
    z80_.ResetLine();
    z80_.FlagI = false;
    music_.reset();
    voices_.reset();
    qsound_.reset();
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // The CPS-A has the board's bus for itself for a part of every line.
  void wait_for_bus() {
    if (stolen_ >= cycle_) {
      const int cycles = stolen_ / cycle_;
      stolen_ -= cycles * cycle_;
      cpu_.sync(cycles);
    }
  }

  // ---- the controllers and the switches ----
  void read_controls(const InputFrame& input) {
    for (std::size_t player = 0; player < pads_.size(); ++player) {
      unsigned held = 0;
      for (std::size_t index = 0; index < kPad.size(); ++index) {
        held |= input.pressed(pads_[player][index]) ? 1U << index : 0U;
      }
      held_[player] = held;
    }
  }
  static unsigned if_held(unsigned held, unsigned which, unsigned bits) { return (held & which) != 0 ? bits : 0U; }
  static unsigned stick(unsigned held) {
    return if_held(held, kRight, 1) | if_held(held, kLeft, 2) | if_held(held, kDown, 4) | if_held(held, kUp, 8);
  }
  // Games with three buttons or fewer have the second and the third of them also where the thumb is.
  static unsigned three_buttons(unsigned held) {
    return if_held(held, kButton1, 0x10) | if_held(held, kButton2 | kButton4, 0x20) |
           if_held(held, kButton3 | kButton5, 0x40);
  }

  // Players 1 and 2, in a byte each. All are nought for what is held.
  std::uint16_t read_players() {
    polled_ = true;
    unsigned value = 0;
    for (std::size_t player = 0; player < 2; ++player) {
      const unsigned held = held_[player];
      unsigned byte = 0;
      switch (facts_->controls) {
      case Controls::Quiz:
        byte = if_held(held, kButton1, 0x10) | if_held(held, kButton2, 0x20) | if_held(held, kButton4, 0x40) |
               if_held(held, kButton5, 0x80);
        break;
      case Controls::Home:
        byte = stick(held) | (held & (kButton1 | kButton2 | kButton3 | kButton4));
        break;
      case Controls::SlamMasters:
        byte = stick(held) | three_buttons(held) | if_held(held_[player + 2], kButton3 | kButton5, 0x80);
        break;
      case Controls::SixButtons:
        byte = stick(held) | (held & (kButton1 | kButton2 | kButton3));
        break;
      default:
        byte = stick(held) | three_buttons(held);
        break;
      }
      value |= byte << player * 8;
    }
    return static_cast<std::uint16_t>(~value & 0xFFFF);
  }
  // Player 3's or 4's, with a coin of their own.
  std::uint8_t read_player(std::size_t player) {
    polled_ = true;
    const unsigned held = held_[player];
    return static_cast<std::uint8_t>(
        ~(stick(held) | (three_buttons(held) & 0x30) | if_held(held, kSelect, 0x40) | if_held(held, kStart, 0x80)) &
        0xFF);
  }
  std::uint8_t read_kicks() {
    polled_ = true;
    unsigned value = 0;
    for (std::size_t player = 0; player < 2; ++player) {
      value |= (held_[player] >> 7 & 7) << player * 4; // the fourth button to the sixth
    }
    return static_cast<std::uint8_t>(~value & 0xFF);
  }
  std::uint8_t read_system() {
    polled_ = true;
    unsigned value = if_held(held_[0], kStart, 0x10) | if_held(held_[1], kStart, 0x20);
    if (facts_->controls == Controls::Home) {
      value |= if_held(held_[0], kButton5, 0x01) | if_held(held_[1], kButton5, 0x02) |
               if_held(held_[0], kSelect, 0x04) | if_held(held_[1], kSelect, 0x08) | if_held(held_[0], kButton6, 0x40) |
               if_held(held_[1], kButton6, 0x80);
    } else { // Select puts a coin in
      value |= if_held(held_[0], kSelect, 0x01) | if_held(held_[1], kSelect, 0x02);
    }
    return static_cast<std::uint8_t>(~value & 0xFF);
  }
  [[nodiscard]] std::uint8_t switches(std::size_t bank) const {
    constexpr unsigned kFreePlay = 0x04;
    const unsigned value = facts_->switches[bank];
    return static_cast<std::uint8_t>(bank == 2 && free_play_ && facts_->has_free_play ? value & ~kFreePlay : value);
  }

  // ---- 800000h ----
  std::uint16_t read_registers(unsigned at) {
    if (at < 0x08) {
      return read_players();
    }
    if (at >= 0x18 && at < 0x20) {
      const unsigned which = (at - 0x18) >> 1;
      return static_cast<std::uint16_t>((which == 0 ? read_system() : switches(which - 1)) << 8 | 0xFF);
    }
    if (at >= 0x140 && at < 0x180) {
      const unsigned offset = at & 0x3E;
      if (offset == cartridge_.player3 && offset != 0) {
        const unsigned value = facts_->controls == Controls::SixButtons ? read_kicks() : read_player(2);
        return static_cast<std::uint16_t>(0xFF00 | value);
      }
      if (offset == cartridge_.player4 && offset != 0) {
        return static_cast<std::uint16_t>(0xFF00 | read_player(3));
      }
      return picture_.read_b(offset);
    }
    return 0xFFFF;
  }
  void write_registers(unsigned at, std::uint16_t value, std::uint16_t mask) {
    if (at >= 0x100 && at < 0x140) {
      if (mask == 0xFFFF) { // the CPS-A takes words only
        picture_.write_a(at & 0x3E, value);
      }
    } else if (at >= 0x140 && at < 0x180) {
      picture_.write_b(at & 0x3E, value, mask);
    } else if (at >= 0x180 && at < 0x190 && (mask & 0xFF) != 0) {
      (at < 0x188 ? command_ : fade_) = static_cast<std::uint8_t>(value & 0xFF);
    }
  }

  // ---- F10000h, on the boards with QSound ----
  std::uint8_t* shared_byte(unsigned at) {
    if (at >= 0x8000 && at < 0xA000) {
      return &shared_[(at >> 1) & (kSharedSize - 1)];
    }
    if (at >= 0xE000) {
      return &shared_[kSharedSize + ((at >> 1) & (kSharedSize - 1))];
    }
    return nullptr;
  }
  std::uint16_t read_later_board(unsigned at) {
    std::uint8_t value = 0xFF;
    if (const std::uint8_t* const shared = shared_byte(at)) {
      value = *shared;
    } else if (at == 0xC000) {
      value = facts_->controls == Controls::Home ? std::uint8_t{0xFF} : read_player(2);
    } else if (at == 0xC002) {
      value = facts_->controls == Controls::SlamMasters ? read_player(3) : std::uint8_t{0xFF};
    } else if (at == 0xC006) {
      value = eeprom_.output() ? 1 : 0;
    }
    return static_cast<std::uint16_t>(0xFF00 | value);
  }

  // ---- the ROMs ----
  [[nodiscard]] std::uint16_t program_word(std::uint32_t address) const {
    const auto program = cartridge_.program;
    return address + 1 < program.size() ? static_cast<std::uint16_t>(program[address] << 8 | program[address + 1])
                                        : std::uint16_t{0xFFFF};
  }
  [[nodiscard]] std::uint8_t raw_sound_byte(std::size_t at) const {
    const auto program = cartridge_.sound_program;
    return at < program.size() ? program[at] : std::uint8_t{0xFF};
  }
  [[nodiscard]] std::uint8_t banked_sound_byte(std::uint16_t address) const {
    const std::size_t at = kFixedSize + bank_ * kBankSize + (address & (kBankSize - 1));
    return raw_sound_byte(at);
  }

  // ---- the Z80's side ----
  void run_z80() {
    if (facts_->qsound) {
      while (z80_time_ <= clock_) {
        z80_time_ += kKabukiCycle;
        if (z80_time_ >= tick_at_) {
          tick_at_ += kQsoundInterrupt;
          z80_.FlagI = true;
        }
        z80_.ExecuteOne();
      }
      return;
    }
    while (z80_time_ <= clock_) {
      ++z80_cycles_;
      z80_time_ = music_from_ + z80_cycles_ * kMusicTime / kMusicCycles;
      if (z80_cycles_ >= music_.next_event()) {
        play_to(z80_time_);
      }
      z80_.ExecuteOne();
    }
  }

  std::uint8_t z80_fetch(std::uint16_t address) {
    return facts_->key != nullptr && address < kFixedSize ? opcodes_[address] : z80_read(address);
  }
  std::uint8_t z80_read(std::uint16_t address) {
    if (address < kFixedSize) {
      return facts_->key != nullptr ? operands_[address] : raw_sound_byte(address);
    }
    if (address < 0xC000) {
      return banked_sound_byte(address);
    }
    if (facts_->qsound) {
      if (address < 0xD000) {
        return shared_[address & (kSharedSize - 1)];
      }
      if (address >= 0xF000) {
        return shared_[kSharedSize + (address & (kSharedSize - 1))];
      }
      if (address == 0xD007) {
        play_to(z80_time_);
        return qsound_.status();
      }
      return 0xFF;
    }
    if (address >> 12 == 0xD) {
      return sound_ram_[address & (kSoundRamSize - 1)];
    }
    if (address >> 12 != 0xF) {
      return 0xFF;
    }
    switch (address >> 1 & 7) {
    case 0:
      play_to(z80_time_);
      return music_.status();
    case 1:
      play_to(z80_time_);
      return voices_.status();
    case 4:
      return command_;
    case 5:
      return fade_;
    default:
      return 0xFF;
    }
  }
  void z80_write(std::uint16_t address, std::uint8_t value) {
    if (facts_->qsound) {
      if (address >= 0xC000 && address < 0xD000) {
        shared_[address & (kSharedSize - 1)] = value;
      } else if (address >= 0xF000) {
        shared_[kSharedSize + (address & (kSharedSize - 1))] = value;
      } else if (address >= 0xD000 && address <= 0xD002) {
        play_to(z80_time_);
        qsound_.write(address & 3, value);
      } else if (address == 0xD003) {
        const std::size_t bank = value & 0x0F;
        bank_ = kFixedSize + bank * kBankSize < cartridge_.sound_program.size() ? bank : 0;
      }
      return;
    }
    if (address >> 12 == 0xD) {
      sound_ram_[address & (kSoundRamSize - 1)] = value;
    } else if (address >> 12 == 0xF) {
      play_to(z80_time_);
      switch (address >> 1 & 7) {
      case 0:
        if ((address & 1) == 0) {
          music_.write_address(value);
        } else {
          music_.write_data(value);
          z80_.FlagI = music_.interrupt();
        }
        break;
      case 1:
        voices_.write(value);
        break;
      case 2:
        bank_ = value & 1;
        break;
      case 3:
        voices_.set_fast((value & 1) != 0);
        break;
      default:
        break;
      }
    }
  }

  // ---- the sound ----
  // Up to `time`, which the Z80 may have a step ahead of the frame's end.
  void play_to(std::int64_t time) {
    if (facts_ == nullptr) {
      return;
    }
    time = std::min(time, clock_);
    if (facts_->qsound) {
      while (qsound_at_ < time) {
        qsound_.run_sample();
        put_sides(qsound_at_, qsound_.left() * volume_ / 256, qsound_.right() * volume_ / 256);
        qsound_at_ += kQsoundTime;
      }
      filter_at_ = std::max(filter_at_, qsound_at_);
      return;
    }
    qsound_at_ = std::max(qsound_at_, time);
    const std::int64_t frame_start = clock_ - frame_cycle_ - music_from_;
    music_.run_to((time - music_from_) * kMusicCycles / kMusicTime, synth_, frame_start);
    z80_.FlagI = music_.interrupt();
    while (filter_at_ < time) {
      play_voices();
      filter_at_ += static_cast<std::int64_t>(kFilterStep) * kVoiceClock;
    }
  }
  // The MSM6295 comes through a filter of two stages, some 4.1 kHz each, which is worked out in 65536ths.
  void play_voices() {
    constexpr int kStage = 16172; // 1 - exp(-2 pi 4100 / 90909)
    constexpr int kFraction = 8;
    constexpr int kGain = 1229; // 0.3 of what 16 bits would be, in 256ths
    if (filter_steps_ == 0) {
      filter_steps_ = voices_.sample_clocks() / kFilterStep;
      voice_level_ = voices_.sample();
    }
    --filter_steps_;
    std::int64_t input = std::int64_t{voice_level_} << kFraction;
    for (std::int32_t& stage : filter_) {
      stage += static_cast<std::int32_t>((input - stage) * kStage >> 16);
      input = stage;
    }
    const auto level = static_cast<int>((input * kGain * volume_) >> (16 + kFraction));
    put_sides(filter_at_, level, level);
  }
  void put_sides(std::int64_t time, int left, int right) {
    const std::int64_t at = std::max<std::int64_t>(0, time - (clock_ - frame_cycle_));
    synth_.add_delta(static_cast<std::uint32_t>(at), left - left_, right - right_);
    left_ = left;
    right_ = right;
  }

  std::array<std::uint16_t, kRamWords> ram_{};
  std::array<std::uint8_t, kSoundRamSize> sound_ram_{};
  std::array<std::uint8_t, 2 * kSharedSize> shared_{};
  std::array<std::uint8_t, kFixedSize> opcodes_{};
  std::array<std::uint8_t, kFixedSize> operands_{};
  Processor cpu_{*this};
  SoundCpu z80_;
  Cps1Video picture_;
  devices::Ym2151 music_;
  devices::Msm6295 voices_;
  devices::QSound qsound_;
  devices::Nmc93c46 eeprom_{devices::Nmc93c46::Organisation::kBytes};
  std::array<std::uint8_t, 2 * devices::Nmc93c46::kWords> kept_{};
  CartridgeBatteries batteries_{"CPSChanger"};
  const bool free_play_;
  bool has_qsound_rom_ = false;
  MessageSink message_;
  CpsFile cartridge_;
  const GameFacts* facts_ = nullptr;
  int cycle_ = kSlowCycle;
  int volume_ = 256;

  std::array<std::array<std::size_t, kPad.size()>, kPlayers> pads_{};
  std::array<unsigned, kPlayers> held_{};

  std::uint8_t command_ = 0xFF;
  std::uint8_t fade_ = 0xFF;
  std::size_t bank_ = 0;
  int line_ = 0;
  std::int64_t next_line_ = 0;
  int stolen_ = 0; // from the 68000, and not yet waited for
  std::int64_t z80_time_ = 0;
  std::int64_t z80_cycles_ = 0; // the first boards', which the YM2151 counts too
  std::int64_t music_from_ = 0; // when that count was nought
  std::int64_t filter_at_ = 0;
  int filter_steps_ = 0; // until the MSM6295's next sample
  std::array<std::int32_t, 2> filter_{};
  int voice_level_ = 0;
  std::int64_t qsound_at_ = 0;
  std::int64_t tick_at_ = 0;
  int left_ = 0;
  int right_ = 0;
  std::int64_t frame_end_ = 0;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  WordDomain ram_domain_{"RAM", ram_};
  WordDomain picture_domain_{"VRAM", picture_.memory()};
  ByteSpanDomain sound_domain_{"Sound RAM", std::span<std::uint8_t>(sound_ram_)};
  ByteSpanDomain shared_domain_{"QSound RAM", std::span<std::uint8_t>(shared_)};
};

std::uint8_t SoundLink::FetchMemory(std::uint16_t address) { return machine_->z80_fetch(address); }
std::uint8_t SoundLink::ReadMemory(std::uint16_t address) { return machine_->z80_read(address); }
void SoundLink::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->z80_write(address, value); }
void SoundLink::IRQACKCallback() {
  if (machine_->facts_->qsound) {
    machine_->z80_.FlagI = false;
  }
}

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
IrqMode Moira::readIrqVector(std::uint8_t /*level*/, std::uint8_t* /*vector*/) const {
  board(*this).acknowledge();
  return IrqMode::AUTO;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class CpsChangerFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "cpschanger",
        "",
        "CPS Changer",
        "Capcom CPS Changer",
        "Paul Leaman, Jose Tejada Gomez, Andrea Bogazzi, superctr, Valley Bell, Nicola Salmoria, "
        "Vitrine contributors",
        "Capcom's console of 1994, which takes the company's own arcade boards.",
        "Capcom",
        1994};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = {
        {"", "Motorola 68000, 10 or 12 MHz; Zilog Z80, 3.58 MHz, or Kabuki, 8 MHz",
         "Capcom CPS-A and CPS-B, 384 by 224 dots, 3072 of 65536 colours",
         "Yamaha YM2151 and Oki MSM6295, or Capcom QSound", "64K, 192K for the picture, 2K or 8K for the sound",
         "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_bool("free_play", "Free play",
                      "The arcade's games want coins, which Select puts in. With this, the older ones start without.",
                      false);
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
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kQsoundRom,
         "CPS Changer: the QSound chip's ROM, for the sound of Warriors of Fate and the Muscle Bombers",
         false,
         {{"555f50fe5cdf127619da7d854c03f4a244a0c501", devices::QSound::kRomSize, "dl-1425.bin"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    // The gamepad's buttons are where the Super Famicom's are.
    constexpr std::array<std::array<const char*, 2>, kPad.size()> kKeys = {{{"Up", "Up"},
                                                                            {"Down", "Down"},
                                                                            {"Left", "Left"},
                                                                            {"Right", "Right"},
                                                                            {"A", "X"},
                                                                            {"S", "Y"},
                                                                            {"D", "LB"},
                                                                            {"Z", "A"},
                                                                            {"X", "B"},
                                                                            {"C", "RB"},
                                                                            {"Return", "Start"},
                                                                            {"Tab", "Back"}}};
    constexpr std::size_t kCross = 4;
    for (std::size_t player = 0; player < kPlayers; ++player) {
      const std::string number = std::to_string(player + 1);
      const std::string pad = "Pad" + number + " ";
      for (std::size_t index = 0; index < kKeys.size(); ++index) {
        std::string binding = player == 0 ? std::string(kKeys[index][0]) + ", " : std::string();
        binding += pad + kKeys[index][1];
        if (index < kCross) {
          binding += ", " + pad + "LStick" + kKeys[index][1];
        }
        keys["P" + number + " " + kPad[index]] = binding;
      }
    }
    return keys;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace cps1

const emu::CoreFactory& cpschanger_factory() {
  static const cps1::CpsChangerFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
