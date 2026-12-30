// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Hitachi Basic Master Level 3 and the S1. The Level 3 is a 6809 at 1 MHz with a 24K Microsoft BASIC, in 1980 the
// first home computer sold with that processor. This is the last of the line, the MB-6892 or Mark 5 of 1983, whose ROMs
// are the ones preserved.
//
//   0000  RAM; the picture at 0400 to 43FF, with a colour beside each byte
//   A000  BASIC, and RAM under it
//   FF00  the devices
//   FFF0  the processor's vectors
//
// The S1 of 1984 (s1_board.h) has a mapper, twice the speed, planes of dots behind the characters and an AY-3-8910
// beside the same devices, and a BASIC of its own.
//
// The MP-1802 disk interface puts a ROM of its own over BASIC's last part, from F800, and over the vectors.
//
// Written from Sasaji's notes on the Mark 5, from what the ROMs do and from facts in MAME's drivers
// (src/mame/hitachi/bml3.cpp and src/devices/bus/bml3). See docs/bml3.md.

#include "cores/bml3/bml3.h"

#include "cores/bml3/keyboard.h"
#include "cores/bml3/s1_board.h"
#include "cores/bml3/tape_line.h"
#include "cores/bml3/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/m6809_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/tape/formats/l3_tape/l3_tape.h"
#include "devices/storage/tape/formats/s1_tape/s1_tape.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using bml3::S1Board;
using devices::Ay3891x;

constexpr const char* kMark5 = "mb6892";
constexpr const char* kS1 = "mbs1";

// Everything runs from a crystal of 32.256 MHz. An S1's processor can go twice as fast, and its clock here does.
constexpr int kClockHz = 32'256'000 / 32;
constexpr int kS1Speed = 2;
constexpr int kCyclesPerLine = 64;
constexpr int kFrameCycles = kCyclesPerLine * 525 / 2;
constexpr int kLongestFrame = kFrameCycles * 5 / 4; // when the CRTC gives no sync
constexpr int kKeyCycles = kCyclesPerLine * 2;      // the keyboard's counter goes on every other line
constexpr int kSlowCycles = 8;                      // how often the cassette and the disks are brought up to date

constexpr std::uint16_t kPicture = 0x0400;
constexpr std::uint16_t kPictureEnd = kPicture + bml3::Video::kMemorySize;
constexpr std::uint16_t kRomBase = 0xA000;
constexpr std::uint16_t kSecondRom = 0xC000;
constexpr std::uint16_t kThirdRom = 0xE000;
constexpr std::uint16_t kUpperRom = 0xF000;
constexpr std::uint16_t kDiskRomBase = 0xF800;
constexpr std::uint16_t kDeviceBase = 0xFF00;
constexpr std::uint16_t kVectors = 0xFFF0;
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kDiskRomSize = 0x800;
constexpr std::size_t kDiskRomVectors = 0x7F0; // the part of it that lies over the processor's vectors
constexpr std::size_t kKanjiSize = 0x20000;

// The devices.
constexpr std::uint16_t kDiskController = 0xFF00;
constexpr std::uint16_t kDiskControl = 0xFF04;
constexpr std::uint16_t kKanjiHigh = 0xFF75;
constexpr std::uint16_t kKanjiLow = 0xFF76;
constexpr std::uint16_t kPia = 0xFFC0;
constexpr std::uint16_t kAcia = 0xFFC4;
constexpr std::uint16_t kCrtcSelect = 0xFFC6;
constexpr std::uint16_t kCrtcData = 0xFFC7;
constexpr std::uint16_t kBreak = 0xFFC8;
constexpr std::uint16_t kSwitches = 0xFFC9;
constexpr std::uint16_t kTimer = 0xFFCA;
constexpr std::uint16_t kMode = 0xFFD0;
constexpr std::uint16_t kMotor = 0xFFD2;
constexpr std::uint16_t kSpeaker = 0xFFD3;
constexpr std::uint16_t kTimerMask = 0xFFD4;
constexpr std::uint16_t kInterlace = 0xFFD6;
constexpr std::uint16_t kTapeSpeed = 0xFFD7;
constexpr std::uint16_t kColour = 0xFFD8;
constexpr std::uint16_t kKeyboard = 0xFFE0;
constexpr std::uint16_t kMusicData = 0xFFE4; // of the S1's AY-3-8910
constexpr std::uint16_t kMusicRegister = 0xFFE5;
constexpr std::uint16_t kUpperBanks = 0xFFE8;
constexpr std::uint16_t kPatternMode = 0xFFE9;
constexpr std::uint16_t kPatternColours = 0xFFEA;
constexpr std::uint16_t kSpeed = 0xFFEB; // of the S1

constexpr std::uint8_t kTopBit = 0x80;

// The PIA's port A: which ROM gives way, and to what.
constexpr std::uint8_t kFirstIsOther = 0x02;
constexpr std::uint8_t kSecondIsOther = 0x04;
constexpr std::uint8_t kThirdIsOther = 0x08;
constexpr std::uint8_t kFirstToRam = 0x40;
constexpr std::uint8_t kOthersToRam = 0x80;
constexpr std::uint8_t kUpperIsRam = 0x01; // of the upper banks' register
constexpr std::uint8_t kVectorsAreRam = 0x02;

// The mode register's other bits are the picture's.
constexpr std::uint8_t kSerialPort = 0x20; // the ACIA is the RS-232C's, not the cassette's

// The colour register.
constexpr std::uint8_t kColourKept = 0x80; // reading the picture leaves it alone

// The keyboard's register, as written and as read.
constexpr std::uint8_t kBreakInterrupts = 0x80;
constexpr std::uint8_t kKeyInterrupts = 0x40;
constexpr std::uint8_t kFirstKeysOnly = 0x08;
constexpr std::uint8_t kKeyFound = 0x80;
constexpr int kLastKey = 0x7F;
constexpr int kFirstKeys = 0x07;
constexpr int kEmptyScans = 2; // after the last key is let go, before the counter reports none

// The switches BASIC reads as it starts.
constexpr std::uint8_t kSwitchBasic = 0x01; // rather than a terminal
constexpr std::uint8_t kSwitchInterlace = 0x02;
constexpr std::uint8_t kSwitchWide = 0x04;

// The disk interface's register, as written and as read.
constexpr std::uint8_t kDrive = 0x03;
constexpr std::uint8_t kDriveMotor = 0x08;
constexpr std::uint8_t kSide = 0x10;
constexpr std::uint8_t kDoubleDensity = 0x20;
constexpr std::uint8_t kDiskSilent = 0x40;  // the controller doesn't interrupt
constexpr std::uint8_t kNoData = 0x80;      // the controller's DRQ, inverted
constexpr std::uint8_t kNotFinished = 0x41; // its INTRQ, inverted: bit 6 in MAME, bit 0 in Sasaji's notes

constexpr std::uint8_t kReceived = 0x01; // of the ACIA's status
constexpr int kHurriedHalfWaves = 64;    // of the tape at each look the program takes, when it is hurried

struct RomPart {
  const char* firmware;
  const char* label;
  std::size_t size;
  std::uint16_t address;
  const char* sha1;
  bool required;
};
constexpr std::array<RomPart, 3> kRoms = {{
    {"bml3.basic1", "Basic Master Level 3 BASIC, first part", kRomSize, kRomBase,
     "047948fac6808717c60a1d0ac9205a5725362430", true},
    {"bml3.basic2", "Basic Master Level 3 BASIC, second part", kRomSize, kSecondRom,
     "94cb616df4caa6415c5076f9acdf675acb7453e2", true},
    {"bml3.basic3", "Basic Master Level 3 BASIC, third part", kRomSize, kThirdRom,
     "edc732f1cd421e0cf45ffcfc71c5589958ceaae7", true},
}};
constexpr RomPart kFont{"bml3.font", "Basic Master Level 3 characters", bml3::Video::kFontSize, 0,
                        "dc411b447ca414e94843636d8b5f910c954581fb", true};
constexpr RomPart kDiskRom{"bml3.mp1802", "MP-1802 disk interface", kDiskRomSize, kDiskRomBase,
                           "92f7d1cebecafa7472e45c4999520de5c01c6dbc", false};
constexpr RomPart kS1Basic{"bml3.s1_basic", "Hitachi S1 BASIC", S1Board::kBasicSize, 0,
                           "81c926f9fa658012cd04b30176aad800db46594e", false};
constexpr RomPart kS1System{"bml3.s1_system", "Hitachi S1 system ROM", S1Board::kSystemSize, 0,
                            "18af24fa8f123960562fbe1c58e209d06d62c205", false};
constexpr RomPart kS1Vectors{"bml3.s1_vectors", "Hitachi S1 vectors", S1Board::kVectorsSize, 0,
                             "7e52264e0fdb5cb9a3489c70842f4d12146060ba", false};
constexpr RomPart kS1Font{"bml3.s1_font", "Hitachi S1 characters", bml3::Video::kFontSize, 0,
                          "a3abbdea9f6656bd795fd35ee806a54d7be35de0", false};
constexpr RomPart kKanji{"bml3.kanji", "MP-9740 kanji ROM", kKanjiSize, 0,
                         "65fead5d0d779b242f6e0ac25fcc9899dc343101", false};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  if (devices::is_s1_bits(image)) {
    return devices::read_s1_bits(image);
  }
  const std::string_view extension = name.substr(std::min(name.size(), name.rfind('.') + 1));
  if (extension == "l3c" || extension == "L3C") {
    return devices::read_s1_levels(image);
  }
  return devices::read_l3_tape(image);
}

FluxStationSetup disk_setup(int clock_hz) {
  FluxStationSetup setup;
  setup.clock_hz = clock_hz;
  setup.extensions = {"d88", "88d", "d77"};
  setup.written_as = "d88";
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return devices::flux_from_d88(image);
  };
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy525Pc360; };
  return setup;
}

constexpr std::array<const char*, 5> kStickContacts = {"Up", "Down", "Left", "Right", "Fire"};
constexpr std::array<int, 5> kStickBits = {0x01, 0x02, 0x04, 0x08, S1Board::kStickButton};
constexpr std::size_t kSticks = 2;

std::string stick_name(std::size_t stick, const char* contact) {
  return "P" + std::to_string(stick + 1) + " " + contact;
}

bool is_s1(const CoreCreateParams& params) { return params.sync_settings.get_string("model") == kS1; }

// The machine. Its one clock is the processor's; the picture has one character in each cycle, or two. An S1's clock is
// that of its processor at full speed, two to a microsecond.
class BasicMasterLevel3 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6809<BasicMasterLevel3>;
  friend Cpu;

public:
  explicit BasicMasterLevel3(const CoreCreateParams& params)
      : MachineBase(is_s1(params) ? "Hitachi S1" : "Hitachi Basic Master Level 3",
                    is_s1(params) ? kClockHz * kS1Speed : kClockHz,
                    is_s1(params) ? kFrameCycles * kS1Speed : kFrameCycles),
        speed_(clock_hz_ / kClockHz), cpu_(*this), keyboard_(controller_, bml3::keyboard_rows()),
        cassette_({"l3", "l3b", "l3c"}, read_tape, clock_, clock_hz_), tape_reader_(clock_hz_), tape_writer_(clock_hz_),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    if (is_s1(params)) {
      fit_s1(params);
    } else {
      for (const RomPart& part : kRoms) {
        const auto data = load_rom(params, part);
        std::copy(data.begin(), data.end(), rom_.begin() + part.address);
      }
      video_.load_font(load_rom(params, kFont));
    }
    kanji_ = load_rom(params, kKanji);
    const std::string disk = params.sync_settings.get_string("disk");
    if (disk == "both" || (disk == "mp1802" && !s1_)) {
      fit_disks(load_rom(params, kDiskRom));
    }
    if (params.sync_settings.get_string("columns") == "80") {
      switches_ |= kSwitchWide;
    }
    if (params.sync_settings.get_bool("interlace")) {
      switches_ |= kSwitchInterlace;
    }
    accelerate_ = params.sync_settings.get_bool("accelerate");

    break_ = keyboard_.key_index(bml3::kBreakKey);
    if (s1_) {
      for (std::size_t button = 0; button < stick_buttons_.size(); ++button) {
        const std::size_t contact = button % kStickContacts.size();
        const std::size_t stick = button / kStickContacts.size();
        stick_buttons_[button] = controller_.add_button(stick_name(stick, kStickContacts[contact]), "Joysticks");
      }
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (disks_) {
      disks_->attach(bay_);
      offer<DriveActivity>(*disks_);
      offer<DiskInfo>(*disks_);
      offer<DriveLight>(*disks_);
    } else {
      offer<DriveLight>(cassette_);
    }

    for (ByteSpanDomain& domain : memory_domains()) {
      memory_domains_.push_back(std::make_unique<ByteSpanDomain>(std::move(domain)));
      add_domain(*memory_domains_.back());
    }
    add_domain(bus_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    sample_sticks(input);
    const bool breaking = keyboard_.pressed(break_);
    if (breaking && !breaking_ && (keyboard_mode_ & kBreakInterrupts) != 0) {
      cpu_.nmi = true;
    }
    breaking_ = breaking;
    polled_ = (keyboard_mode_ & kKeyInterrupts) != 0; // the keyboard's own counter looks
    field_over_ = false;
    while (!field_over_ && frame_cycle_ < kLongestFrame * speed_) {
      if (reset_held_) {
        tick();
      } else {
        cpu_.step();
      }
    }
    catch_up_disks();
    const int cycles = frame_cycle_;
    if (s1_) {
      music_.end_frame(synth_, cycles);
    }
    return end_frame(flags, cycles);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    music_.set_volume(static_cast<int>(settings.get_int("music_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("bml3", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("colour", colour_);
      archive.sync("mode", mode_);
      archive.sync("upper_banks", upper_banks_);
      archive.sync("timer", timer_);
      archive.sync("timer_masked", timer_masked_);
      archive.sync("motor", motor_);
      archive.sync("keyboard_mode", keyboard_mode_);
      archive.sync("key", key_);
      archive.sync("key_found", key_found_);
      archive.sync("empty_scans", empty_scans_);
      archive.sync("key_wait", key_wait_);
      archive.sync("breaking", breaking_);
      archive.sync("kanji_address", kanji_address_);
      archive.sync("disk_silent", disk_silent_);
      archive.sync("disk_finished", disk_finished_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      pia_.sync_state(archive);
      acia_.sync_state(archive);
      tape_reader_.sync_state(archive);
      tape_writer_.sync_state(archive);
      speaker_.sync_state(archive);
      cassette_.sync_state(archive);
      if (disks_) {
        disks_->sync_state(archive);
      }
      if (s1_) {
        archive.sync("half_cycle", half_cycle_);
        s1_->sync_state(archive);
        music_.sync_state(archive);
      }
    });
  }

private:
  // An optional one that is missing comes back empty.
  [[nodiscard]] static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomPart& part) {
    auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
    if (data && data->size() == part.size) {
      return {data->begin(), data->end()};
    }
    if (part.required) {
      throw missing(part);
    }
    return {};
  }
  [[nodiscard]] static std::runtime_error missing(const RomPart& part) {
    return std::runtime_error(std::string("This machine needs its firmware (") + part.label +
                              "): see the firmware manager.");
  }

  void fit_s1(const CoreCreateParams& params) {
    const auto load = [&params](const RomPart& part) {
      auto data = load_rom(params, part);
      if (data.empty()) {
        throw missing(part);
      }
      return data;
    };
    s1_ = std::make_unique<S1Board>();
    s1_->load(load(kS1Basic), load(kS1System), load(kS1Vectors));
    video_.load_font(load(kS1Font));
    video_.use(s1_->picture);
    music_.set_variant(Ay3891x::Variant::AY_3_8910);
    music_.init_variable(kClockHz, clock_hz_);
    music_.set_pan(Ay3891x::Pan::Mono);
  }

  void fit_disks(const std::vector<std::uint8_t>& rom) {
    if (rom.empty() && !s1_) {
      return; // no ROM, no interface; the S1's own ROM starts its disks
    }
    if (!s1_) {
      const auto vectors = rom.begin() + kDiskRomVectors;
      std::copy(rom.begin(), rom.begin() + (kDeviceBase - kDiskRomBase), rom_.begin() + kDiskRomBase);
      std::copy(vectors, rom.end(), rom_.begin() + kVectors);
    }
    disks_ = std::make_unique<FluxStation>(disk_setup(clock_hz_));
    disks_->controller().set_1791(true);
    disks_->controller().set_inverted_bus(true);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    colour_ = 0;
    acia_.power_on();
    video_.power_on();
    if (s1_) {
      s1_->power_on();
    }
    reset_line();
    cpu_.power_on();
  }
  void reset_line() override {
    video_.reset();
    pia_.reset();
    if (s1_) {
      s1_->reset();
      music_.update(synth_, frame_cycle_);
      music_.reset();
    }
    half_cycle_ = false;
    mode_ = 0;
    upper_banks_ = 0;
    timer_ = false;
    timer_masked_ = true;
    motor_ = false;
    keyboard_mode_ = 0;
    key_ = 0;
    key_found_ = false;
    empty_scans_ = 0;
    key_wait_ = kKeyCycles;
    kanji_address_ = 0;
    cassette_.motor(false);
    tape_reader_.reset();
    if (disks_) {
      catch_up_disks();
      disks_->controller().reset();
      write_disk_control(0);
      disk_finished_ = false;
    }
    cpu_.reset();
  }

  // ---- time ----
  // One cycle of the processor, which every one of its accesses takes. An S1's fast ones are half a slow one.
  void tick() {
    if (s1_ && s1_->fast()) {
      advance_clock(1);
      half_cycle_ = !half_cycle_;
      if (half_cycle_) {
        return;
      }
    } else {
      advance_clock(speed_);
    }
    slow_tick();
  }
  void slow_tick() {
    if (video_.clock()) {
      field_over_ = true;
      timer_ = timer_ || !timer_masked_;
    }
    cpu_.firq = timer_;
    --key_wait_;
    if (key_wait_ == 0) {
      key_wait_ = kKeyCycles;
      if (!key_found_) {
        look_at_next_key();
      }
    }
    if (clock_ / speed_ % kSlowCycles == 0) {
      run_cassette();
      if (disks_ && (disks_->controller().busy() || disk_finished_)) {
        catch_up_disks();
      }
    }
  }

  // The counter runs through the keys and stops on one that is down until the processor has read its number. Once no
  // key is down it stops once more, at the end of its round, to say so.
  void look_at_next_key() {
    key_ = (key_ + 1) & ((keyboard_mode_ & kFirstKeysOnly) != 0 ? kFirstKeys : kLastKey);
    constexpr int kKeysInLine = 32;
    const std::uint32_t line = keyboard_.line(static_cast<std::size_t>(key_ / kKeysInLine));
    bool stops = ((line >> (key_ % kKeysInLine)) & 1) != 0;
    if (stops) {
      empty_scans_ = kEmptyScans;
    } else if (key_ == kLastKey && empty_scans_ > 0) {
      --empty_scans_;
      stops = empty_scans_ == 0;
    }
    if (stops) {
      key_found_ = true;
      cpu_.irq = (keyboard_mode_ & kKeyInterrupts) != 0;
    }
  }

  // ---- the cassette ----
  [[nodiscard]] bool tape_selected() const { return motor_ && (mode_ & kSerialPort) == 0; }
  void run_cassette() {
    if (!tape_selected()) {
      tape_writer_.rest(clock_);
      return;
    }
    if (cassette_.playing()) {
      receive(tape_reader_.run(cassette_.ear(), clock_));
    }
    tape_writer_.run(acia_, clock_);
    cassette_.output(tape_writer_.level());
  }
  void receive(std::optional<bool> bit) {
    if (bit) {
      acia_.receive_bit(*bit);
    }
  }
  [[nodiscard]] bool received() const { return (acia_.peek(0) & kReceived) != 0; }

  // The program looks for a byte that isn't there yet: the tape goes on to where it is.
  void hurry_tape() {
    devices::TapeDeck& deck = cassette_.deck();
    for (int number = 0; number < kHurriedHalfWaves && deck.playing() && !received(); ++number) {
      const bool level = deck.ear_bit(clock_);
      std::int64_t rest = 0;
      do {
        const std::int64_t step = deck.cycles_to_next_edge(clock_);
        if (step < 0) {
          return;
        }
        rest += step;
        deck.skip_edge(clock_, 0);
      } while (deck.playing() && deck.ear_bit(clock_) == level);
      receive(tape_reader_.skip(!level, rest, clock_));
    }
  }

  // ---- the disks ----
  void catch_up_disks() {
    if (!disks_) {
      return;
    }
    disks_->catch_up(clock_);
    const bool finished = disks_->controller().intrq();
    if (finished && !disk_finished_ && !disk_silent_) {
      cpu_.nmi = true;
    }
    disk_finished_ = finished;
  }
  void write_disk_control(std::uint8_t value) {
    const int drive = value & kDrive;
    disks_->controller().select(drive < FluxStation::kDrives ? drive : -1, (value & kSide) != 0 ? 1 : 0,
                                (value & kDoubleDensity) != 0);
    for (int index = 0; index < FluxStation::kDrives; ++index) {
      disks_->drive(index).motor_on = (value & kDriveMotor) != 0;
    }
    const bool silent = (value & kDiskSilent) != 0;
    if (disk_silent_ && !silent && disk_finished_) {
      cpu_.nmi = true;
    }
    disk_silent_ = silent;
  }

  // ---- memory ----
  [[nodiscard]] bool is_rom(std::uint16_t address) const {
    const std::uint8_t banks = pia_.a_output();
    if (address >= kVectors) {
      return (upper_banks_ & kVectorsAreRam) == 0;
    }
    if (address >= kUpperRom) {
      return (upper_banks_ & kUpperIsRam) == 0;
    }
    if (address >= kThirdRom) {
      return (banks & kThirdIsOther) != 0 || (banks & kOthersToRam) == 0;
    }
    if (address >= kSecondRom) {
      return (banks & kSecondIsOther) != 0 || (banks & kOthersToRam) == 0;
    }
    return address >= kRomBase && ((banks & kFirstIsOther) != 0 || (banks & kFirstToRam) == 0);
  }
  [[nodiscard]] static bool is_device(std::uint16_t address) { return address >= kDeviceBase && address < kVectors; }
  [[nodiscard]] static bool is_picture(std::uint16_t address) { return address >= kPicture && address < kPictureEnd; }

  // Without the effects that reading has.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (s1_) {
      return s1_->peek(s1_->place_of(address));
    }
    if (is_device(address)) {
      return 0xFF;
    }
    if (is_picture(address)) {
      return video_.memory[address - kPicture];
    }
    return is_rom(address) ? rom_[address] : ram_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (s1_) {
      s1_->poke(s1_->place_of(address), value);
      return;
    }
    if (is_device(address)) {
      return;
    }
    if (is_picture(address)) {
      video_.memory[address - kPicture] = value;
    } else {
      ram_[address] = value;
    }
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    tick();
    if (s1_) {
      return cpu_.data_cycle() ? read_s1(address) : peek(address);
    }
    if (is_device(address)) {
      return cpu_.data_cycle() ? read_device(address) : std::uint8_t{0xFF};
    }
    if (cpu_.data_cycle()) {
      debug_.ram_access(address, false);
      if (is_picture(address) && (colour_ & kColourKept) == 0) {
        colour_ = video_.colours[address - kPicture];
      }
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    tick();
    if (s1_) {
      write_s1(address, value);
      return;
    }
    if (is_device(address)) {
      debug_.port_write(address, value);
      write_device(address, value);
      return;
    }
    debug_.ram_access(address, true);
    if (video_.pattern_writing() && address >= kRomBase && address < kRomBase + bml3::Video::kPatternSize) {
      video_.write_pattern(address - kRomBase, value);
      return;
    }
    poke(address, value);
    if (is_picture(address)) {
      video_.colours[address - kPicture] = colour_ & bml3::Video::kColourBits;
    }
  }

  // The same through the S1's mapper.
  [[nodiscard]] static std::uint16_t device_at(std::uint32_t place) {
    return static_cast<std::uint16_t>(kDeviceBase | (place & 0xFF));
  }
  [[nodiscard]] std::uint8_t read_s1(std::uint16_t address) {
    const std::uint32_t place = s1_->place_of(address);
    switch (S1Board::region_of(place)) {
    case S1Board::Region::Devices:
      return read_device(device_at(place));
    case S1Board::Region::Registers: {
      const int number = static_cast<int>(place & 0xFF);
      polled_ = polled_ || S1Board::is_stick_register(number);
      return s1_->read_register(number);
    }
    case S1Board::Region::Planes:
      return s1_->picture.read_planes(place - S1Board::kPlanes);
    case S1Board::Region::Text:
      if ((colour_ & kColourKept) == 0) {
        colour_ = s1_->picture.text_colours[place % bml3::S1Picture::kTextSize];
      }
      break;
    default:
      break;
    }
    debug_.ram_access(address, false);
    return s1_->peek(place);
  }
  void write_s1(std::uint16_t address, std::uint8_t value) {
    const std::uint32_t place = s1_->place_of(address);
    const S1Board::Region region = S1Board::region_of(place);
    if (region == S1Board::Region::Devices) {
      debug_.port_write(address, value);
      write_device(device_at(place), value);
      return;
    }
    if (region == S1Board::Region::Registers) {
      debug_.port_write(address, value);
      s1_->write_register(static_cast<int>(place & 0xFF), value);
      return;
    }
    debug_.ram_access(address, true);
    const bool text = region == S1Board::Region::Text;
    if (region == S1Board::Region::Patterns || (text && video_.pattern_writing())) {
      video_.write_pattern(place % bml3::Video::kPatternSize, value);
      return;
    }
    s1_->poke(place, value);
    if (text) {
      s1_->picture.text_colours[place % bml3::S1Picture::kTextSize] = colour_ & bml3::Video::kColourBits;
    }
  }

  void instruction_start(std::uint16_t address) {
    debug_.instruction(address, interrupted_);
    interrupted_ = false;
  }
  void interrupt_taken(std::uint16_t /*vector*/) { interrupted_ = true; }

  [[nodiscard]] std::uint8_t read_device(std::uint16_t address) {
    if (disks_ && address >= kDiskController && address <= kDiskControl) {
      return read_disks(address);
    }
    if (address >= kPia && address < kAcia) {
      return pia_.read_access(address - kPia);
    }
    if (s1_ && address == kSpeed) {
      return s1_->speed();
    }
    if (s1_ && address == kMusicData) {
      return static_cast<std::uint8_t>(music_.read());
    }
    switch (address) {
    case kKanjiHigh:
    case kKanjiLow: {
      const std::size_t place = std::size_t{kanji_address_} * 2 + (address - kKanjiHigh);
      return place < kanji_.size() ? kanji_[place] : std::uint8_t{0xFF};
    }
    case kAcia:
      if (accelerate_ && tape_selected() && cassette_.playing() && !received()) {
        hurry_tape();
      }
      return acia_.read(0);
    case kAcia + 1:
      return acia_.read(1);
    case kCrtcData:
      return video_.read();
    case kBreak:
      polled_ = true;
      return breaking_ ? kTopBit : std::uint8_t{0};
    case kSwitches:
      return switches_;
    case kTimer: {
      const std::uint8_t value = timer_ ? kTopBit : std::uint8_t{0};
      timer_ = false;
      return value;
    }
    case kColour:
      return colour_;
    case kKeyboard: {
      polled_ = true;
      const auto value = static_cast<std::uint8_t>(key_ | (key_found_ ? kKeyFound : 0));
      key_found_ = false;
      cpu_.irq = false;
      return value;
    }
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::uint8_t read_disks(std::uint16_t address) {
    catch_up_disks();
    if (address != kDiskControl) {
      const std::uint8_t value = disks_->controller().read(address - kDiskController);
      disk_finished_ = disks_->controller().intrq();
      return value;
    }
    std::uint8_t value = 0;
    value |= disks_->controller().drq() ? 0 : kNoData;
    value |= disk_finished_ ? 0 : kNotFinished;
    return value;
  }

  void write_device(std::uint16_t address, std::uint8_t value) {
    if (disks_ && address >= kDiskController && address <= kDiskControl) {
      catch_up_disks();
      if (address == kDiskControl) {
        write_disk_control(value);
      } else {
        disks_->controller().write(address - kDiskController, value);
        catch_up_disks();
      }
      return;
    }
    if (address >= kPia && address < kAcia) {
      pia_.write(address - kPia, value);
      return;
    }
    if (s1_ && write_s1_device(address, value)) {
      return;
    }
    switch (address) {
    case kKanjiHigh:
      kanji_address_ = static_cast<std::uint16_t>((kanji_address_ & 0x00FF) | (value << 8));
      break;
    case kKanjiLow:
      kanji_address_ = static_cast<std::uint16_t>((kanji_address_ & 0xFF00) | value);
      break;
    case kAcia:
    case kAcia + 1:
      acia_.write(address - kAcia, value);
      break;
    case kCrtcSelect:
      video_.select(value);
      break;
    case kCrtcData:
      video_.write(value);
      break;
    case kMode:
      mode_ = value;
      video_.set_mode(value);
      break;
    case kMotor:
      motor_ = (value & kTopBit) != 0;
      cassette_.motor(motor_);
      break;
    case kSpeaker:
      speaker_.set_level(synth_, sound_time(), (value & kTopBit) != 0);
      break;
    case kTimerMask:
      timer_masked_ = (value & kTopBit) != 0;
      timer_ = timer_ && !timer_masked_;
      break;
    case kInterlace:
      video_.set_tall_characters((value & 0x08) != 0);
      break;
    case kTapeSpeed:
      tape_reader_.set_fast((value & 1) != 0);
      tape_writer_.set_fast((value & 1) != 0);
      break;
    case kColour:
      colour_ = value;
      break;
    case kKeyboard:
      keyboard_mode_ = value;
      break;
    case kUpperBanks:
      upper_banks_ = value;
      break;
    case kPatternMode:
      video_.set_pattern_writing((value & 1) != 0);
      break;
    case kPatternColours:
      video_.set_pattern_colours(value);
      break;
    default:
      break;
    }
  }

  // Whether it is one of the S1's own.
  bool write_s1_device(std::uint16_t address, std::uint8_t value) {
    switch (address) {
    case kMusicRegister:
      music_.select_register(value);
      return true;
    case kMusicData:
      music_.update(synth_, frame_cycle_);
      music_.write(value);
      return true;
    case kSpeed:
      s1_->set_speed(value);
      return true;
    default:
      return false;
    }
  }

  void sample_sticks(const InputFrame& input) {
    if (!s1_) {
      return;
    }
    for (std::size_t stick = 0; stick < kSticks; ++stick) {
      int contacts = 0;
      for (std::size_t contact = 0; contact < kStickBits.size(); ++contact) {
        const std::size_t button = stick * kStickBits.size() + contact;
        contacts |= input.pressed(stick_buttons_[button]) ? kStickBits[contact] : 0;
      }
      s1_->set_stick(stick, contacts);
    }
  }

  // Each machine's own, the main memory first.
  [[nodiscard]] std::vector<ByteSpanDomain> memory_domains() {
    std::vector<ByteSpanDomain> domains;
    const auto add = [&domains](const char* name, std::span<std::uint8_t> bytes, bool writable = true) {
      domains.emplace_back(name, bytes, writable);
    };
    if (s1_) {
      add("RAM", s1_->ram);
      add("Upper RAM", s1_->upper_ram);
      add("Text RAM", s1_->picture.text);
      add("Text colours", s1_->picture.text_colours);
      add("Blue plane", s1_->picture.planes[0]);
      add("Red plane", s1_->picture.planes[1]);
      add("Green plane", s1_->picture.planes[2]);
      add("ROM", s1_->rom, false);
    } else {
      add("RAM", ram_);
      add("Video RAM", video_.memory);
      add("Colour RAM", video_.colours);
      add("ROM", rom_, false);
    }
    return domains;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"bml3"}; }

  const int speed_; // of the clock, in cycles of the Level 3's
  Cpu cpu_;
  std::unique_ptr<S1Board> s1_; // on an S1
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  std::unique_ptr<FluxStation> disks_; // with the disk interface
  bml3::Video video_;
  bml3::TapeReader tape_reader_;
  bml3::TapeWriter tape_writer_;
  devices::Mc6821 pia_;
  devices::Mc6850 acia_;
  devices::OneBitBeeper speaker_{"speaker"};
  Ay3891x music_; // the S1's

  std::array<std::uint8_t, 0x10000> ram_{};
  std::vector<std::uint8_t> rom_ = std::vector<std::uint8_t>(0x10000, std::uint8_t{0xFF});
  std::vector<std::uint8_t> kanji_;

  bool accelerate_ = true;
  std::uint8_t switches_ = kSwitchBasic;
  std::size_t break_ = 0;
  std::array<std::size_t, kSticks * kStickContacts.size()> stick_buttons_{};
  bool half_cycle_ = false; // the first of an S1's two fast cycles has passed

  std::uint8_t colour_ = 0; // the colour that goes with the next byte written to the picture
  std::uint8_t mode_ = 0;
  std::uint8_t upper_banks_ = 0;
  bool timer_ = false; // its interrupt, once a field
  bool timer_masked_ = true;
  bool motor_ = false;
  std::uint8_t keyboard_mode_ = 0;
  int key_ = 0; // the keyboard's counter
  bool key_found_ = false;
  int empty_scans_ = 0;
  int key_wait_ = kKeyCycles;
  bool breaking_ = false;
  std::uint16_t kanji_address_ = 0;
  bool disk_silent_ = false;
  bool disk_finished_ = false; // the controller's INTRQ
  bool field_over_ = false;    // the picture's sync has come in this frame
  bool interrupted_ = false;   // the next instruction is an interrupt's first: only the debugger asks

  M6809Debug<Cpu> debug_;
  BusDomain bus_;
  std::vector<std::unique_ptr<ByteSpanDomain>> memory_domains_;
};

class BasicMasterLevel3Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"bml3",
                                "",
                                "Hitachi Basic Master Level 3",
                                "Hitachi Basic Master Level 3",
                                "Vitrine contributors",
                                "The first home computer with a 6809, from 1980. Vitrine has the last model, the Mark "
                                "5, and the S1 of 1984, which is twice as fast and has more colours and better sound.",
                                "Hitachi",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"mbs1", "Hitachi HD68B09E (Motorola 6809), 2 MHz",
         "HD46505 (Motorola 6845) and gate arrays, 640x200, 8 of 16 colours", "AY-3-8910, 1-bit speaker", "64K",
         "cassette"},
        {"mb6892", "Hitachi HD6809E (Motorola 6809), 1 MHz", "HD46505 (Motorola 6845), 640x200, 8 colours",
         "1-bit speaker", "64K", "cassette, 5.25\" disk (MP-1802)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The Mark 5, or the S1, in the mode of its own BASIC. The ROMs of the Mark 5's two forerunners "
                      "are not at hand.",
                      kMark5, {{kMark5, "Basic Master Level 3 Mark 5 (MB-6892)"}, {kS1, "S1 (MB-S1)"}});
      schema.add_enum("disk", "Disk interface",
                      "The MP-1802 with two drives of 320K. A Mark 5 needs its ROM for it, takes a second longer to "
                      "start, and has less memory for BASIC. An S1 with it waits for a disk of its own and never "
                      "comes to the BASIC in its ROM.",
                      "mp1802",
                      {{"none", "None"}, {"mp1802", "MP-1802 on a Level 3"}, {"both", "MP-1802 on an S1 too"}});
      schema.add_enum("columns", "Columns at the start", "The machine's MODE switch. WIDTH changes them in BASIC.",
                      "40", {{"40", "40"}, {"80", "80"}});
      schema.add_bool("interlace", "Interlace at the start",
                      "The MODE switch's other choice: 400 lines in two fields, with characters twice as fine. The "
                      "third number of SCREEN changes it in BASIC.",
                      false);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "A playing tape goes on to the next byte as soon as the program looks for it; the memory loaded "
                      "is identical. Off, a tape loads in real time, at 600 baud.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 75, 0, 100);
      schema.add_int("music_volume", "AY volume", "The S1's AY-3-8910.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const RomPart& part) {
        list.push_back({part.firmware, part.label, part.required, {{part.sha1, part.size, part.label}}});
      };
      for (const RomPart& part : kRoms) {
        add(part);
      }
      add(kFont);
      add(kDiskRom);
      add(kKanji);
      for (const RomPart& part : {kS1Basic, kS1System, kS1Vectors, kS1Font}) {
        add(part);
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(bml3::keyboard_rows());
    for (std::size_t stick = 0; stick < kSticks; ++stick) {
      const std::string pad = "Pad" + std::to_string(stick + 1) + " ";
      for (const char* direction : {"Up", "Down", "Left", "Right"}) {
        bindings[stick_name(stick, direction)] = pad + direction + ", " + pad + "LStick" + direction;
      }
      bindings[stick_name(stick, "Fire")] = pad + "A";
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<BasicMasterLevel3>(params);
  }
};

} // namespace

const emu::CoreFactory& bml3_factory() {
  static const BasicMasterLevel3Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
