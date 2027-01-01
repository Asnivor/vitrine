// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Multitech's Micro-Professor MPF-II (1982) and the TK2000 that Microdigital made of it in Brazil (1984): a 6502 with
// Applesoft BASIC and the Apple II's high-resolution picture, and nothing else in the Apple's places. Letters are drawn
// into that picture, the keyboard is a matrix that the ROM scans, and the I/O has addresses of its own:
//
//   0000  RAM: the picture is at 2000 or A000     C030  the loudspeaker turned over
//   C000  the keyboard's line, and the printer    C050  eight switches (Switch, below)
//   C010  its contacts; the tape in bit 7         C080  the 128K model's memory
//   C020  the tape output turned over             C090  the disk card's registers, with its ROM at C100
//                                                 C100  ROM, or the RAM under it
//
// Written from Microdigital's technical manual, Multitech's user's manual, the ROMs and facts in MAME's driver
// (src/mame/apple/tk2000.cpp, BSD-3-Clause). See docs/mpf2.md.

#include "cores/mpf2/mpf2.h"

#include "cores/apple2/video.h"
#include "cores/apple3/disk_drives.h"
#include "cores/mpf2/keyboard.h"
#include "cores/mpf2/printer.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/ct2_tape/ct2_tape.h"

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
using apple2::kClocksPerLine;
using apple2::kCyclesPerLine;
using apple2::kLines;
using apple2::kVisibleLines;

constexpr const char* kMultitech = "MPF-II";
constexpr const char* kMicrodigital = "TK2000";

// The crystals: four times the colour carrier of NTSC, and of Brazil's PAL-M.
constexpr double kNtscCrystal = 14'318'181.8;
constexpr double kPalMCrystal = 14'302'446.0;
constexpr int cpu_hz(double crystal) {
  return static_cast<int>(crystal * kCyclesPerLine / kClocksPerLine + 0.5); // one cycle of a line is longer
}
constexpr int kFrameCycles = static_cast<int>(kCyclesPerLine * kLines);
constexpr unsigned kCycleClocks = 14;
constexpr unsigned kLongCycleClocks = 16; // a line's first
constexpr unsigned kFirstColumnCycle = 25;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kSmallRam = 0x4000;
constexpr std::size_t kExtraRam = 0x10000; // the 128K model's
constexpr std::size_t kRomSize = 0x4000;
constexpr std::size_t kPromSize = 256;
constexpr std::uint16_t kIoBase = 0xC000;
constexpr std::uint16_t kIoEnd = 0xC100;
constexpr std::uint16_t kBankedBase = 0xD000; // the extra memory's
constexpr std::uint16_t kUpperBase = 0xE000;
constexpr std::uint16_t kSecondPage = 0x8000; // what turns 2000 into A000

constexpr unsigned kDiskPorts = 0x90;
constexpr unsigned kDiskPortsEnd = 0xA0;
constexpr unsigned kExtraPorts = 0x80;
constexpr unsigned kExtraPortsEnd = 0x8C;
constexpr unsigned kDrives = 2;

// The switches at C050: an even address turns one off, the odd one after it on.
enum Switch : unsigned { kMonochrome, kMotorA, kPage2, kMotorB, kStrobe, kRamOverRom, kSpare, kControl, kSwitches };

constexpr std::uint8_t kEarBit = 0x80;
constexpr std::uint8_t kNoContact = 0x3F; // the bits that are contacts

// The ROM's wait for the tape's next half wave: DEY; LDA $C010; EOR $2F; BPL back.
constexpr std::uint16_t kTapeWait = 0xFCFD;
constexpr std::array<std::uint8_t, 8> kTapeWaitCode = {0x88, 0xAD, 0x10, 0xC0, 0x45, 0x2F, 0x10, 0xF8};
constexpr std::uint16_t kLastLevel = 0x2F;
constexpr int kTapeWaitCycles = 13; // the branch goes back over the end of a page

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
  std::size_t size;
};
constexpr Rom kMultitechRom = {"mpf2.rom", "MPF-II BASIC and monitor", "92378b0db561632b58a9b36a85f8fb00796198bb",
                               kRomSize};
constexpr Rom kMicrodigitalRom = {"mpf2.tk2000", "TK2000 BASIC and monitor", "bb37844c31616046630868a4399ee3d55d6df277",
                                  kRomSize};
constexpr Rom kDiskRom = {"mpf2.disk2", "Disk card's start-up program (Apple 341-0027)",
                          "d4181c9f046aafc3fb326b381baac809d9e38d16", kPromSize};
constexpr Rom kSequencer = {"mpf2.disk2_sequencer", "Disk card's sequencer (Apple 341-0028)",
                            "e5c38009b679757b410809bc09a85008ab83212b", kPromSize};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::ct2_tape_blocks(image);
}

class Mpf2;

struct Link {
  Mpf2& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

class Mpf2 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Mpf2(const CoreCreateParams& params)
      : MachineBase(is_tk2000(params) ? "Microdigital TK2000" : "Multitech MPF-II",
                    cpu_hz(is_tk2000(params) ? kPalMCrystal : kNtscCrystal), kFrameCycles),
        tk2000_(is_tk2000(params)), cpu_(link_, devices::M6502Variant::Nmos6502),
        keyboard_(controller_, mpf2::keyboard_rows(tk2000_)), cassette_({"ct2"}, read_tape, clock_, clock_hz_),
        cassette2_({"ct2"}, read_tape, clock_, clock_hz_, 2), drives_(kDrives, "Disk drive 1"),
        tape_light_(cassette_, cassette2_, drives_),
        printer_(!tk2000_ && params.sync_settings.get_string("printer") == "mpf2"),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_rom(params, tk2000_ ? kMicrodigitalRom : kMultitechRom, rom_, true);
    const std::string& ram = sync.get_string("ram");
    ram_mask_ = ram == "16" && !tk2000_ ? kSmallRam - 1 : kRamSize - 1;
    extra_fitted_ = ram == "128" && tk2000_;
    disk_card_ = sync.get_string("disk_card");
    if (!load_rom(params, kDiskRom, disk_rom_, false)) {
      disk_card_ = "none";
    }
    std::array<std::uint8_t, kPromSize> sequencer{};
    if (load_rom(params, kSequencer, sequencer, false)) {
      drives_.set_sequencer(sequencer);
    }
    remote_lead_ = sync.get_bool("remote");
    accelerate_ = sync.get_bool("accelerate") &&
                  std::equal(kTapeWaitCode.begin(), kTapeWaitCode.end(), rom_.begin() + (kTapeWait - kIoBase));

    add_joystick();
    cassette_.add_buttons(controller_);
    cassette2_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    drives_.attach(bay_);
    cassette2_.set_slot_number(bay_.attach(cassette2_));
    cassette2_.motor(false);

    add_domain(ram_domain_);
    add_domain(bus_);
    if (extra_fitted_) {
      add_domain(extra_domain_);
    }
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(tape_light_);
    offer<DriveActivity>(drives_);
    offer<DiskInfo>(drives_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    if (starting_) {
      starting_ = false;
      card_in_ = disk_card_ == "fitted" || (disk_card_ == "auto" && drives_.holds_disk(0));
    }
    keyboard_.sample(input);
    read_joystick(input);
    cassette_.sample(input);
    cassette2_.sample(input);
    printer_.begin_frame();
    while (frame_cycle_ < kFrameCycles) {
      run_line(static_cast<unsigned>(frame_cycle_) / kCyclesPerLine, flags.render_video);
    }
    if (flags.render_video) {
      video_.render();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    video_.settings(settings.get_string("colour"));
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("mpf2", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      if (extra_fitted_) {
        archive.sync_array("extra", std::span(extra_));
        archive.sync("extra_read", extra_read_);
        archive.sync("extra_write", extra_write_);
        archive.sync("extra_armed", extra_armed_);
        archive.sync("extra_second", extra_second_);
        archive.sync("extra_block", extra_block_);
        extra_block_ &= 3;
      }
      archive.sync_array("switches", std::span(switches_));
      archive.sync("line_out", line_out_);
      archive.sync("speaker_level", speaker_level_);
      archive.sync("tape_level", tape_level_);
      archive.sync("starting", starting_);
      archive.sync("card_in", card_in_);
      cpu_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      if (archive.section_version() >= 2) {
        cassette2_.sync_state(archive);
      }
      printer_.sync_state(archive);
      drives_.sync_state(archive);
    });
  }

private:
  static bool is_tk2000(const CoreCreateParams& params) {
    return params.sync_settings.get_string("model") == kMicrodigital;
  }

  static bool load_rom(const CoreCreateParams& params, const Rom& rom, std::span<std::uint8_t> out, bool required) {
    const auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
    if (data && data->size() == rom.size) {
      std::ranges::copy(*data, out.begin());
      return true;
    }
    if (required) {
      throw std::runtime_error(std::string("The machine needs its firmware (") + rom.label +
                               "): see the firmware manager.");
    }
    return false;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    extra_.fill(0);
    speaker_level_ = false;
    tape_level_ = false;
    starting_ = true;
    clear_latches();
    cpu_.power_on();
  }
  void reset_line() override {
    clear_latches();
    cpu_.reset_now();
  }
  void clear_latches() {
    switches_.fill(false);
    line_out_ = 0;
    extra_read_ = extra_write_ = extra_armed_ = extra_second_ = false;
    extra_block_ = 0;
    drives_.reset();
    constexpr unsigned kSecondDrive = 1; // what port 11 chooses
    drives_.choose(kSecondDrive);
    move_tape();
  }

  // ---- the joystick, whose contacts are the arrows' and the full stop's ----
  struct Stick {
    const char* control;
    int line;
    int bit;
  };
  static constexpr std::array<Stick, 5> kStick = {{
      {"P1 Left", 3, 0},
      {"P1 Right", 4, 0},
      {"P1 Down", 5, 0},
      {"P1 Up", 6, 0},
      {"P1 Fire", mpf2::kFireLine, mpf2::kFireBit},
  }};
  void add_joystick() {
    for (std::size_t index = 0; index < kStick.size(); ++index) {
      stick_buttons_[index] = controller_.add_button(kStick[index].control, "Joystick");
    }
  }
  void read_joystick(const InputFrame& input) {
    stick_.fill(0);
    for (std::size_t index = 0; index < kStick.size(); ++index) {
      if (input.pressed(stick_buttons_[index])) {
        stick_[static_cast<std::size_t>(kStick[index].line)] |= static_cast<std::uint8_t>(1 << kStick[index].bit);
      }
    }
  }

  // ---- a line of the picture ----
  void run_line(unsigned line, bool draw) {
    video_.start_line();
    for (unsigned cycle = 0; cycle < kCyclesPerLine; ++cycle) {
      if (draw && line < kVisibleLines && cycle >= kFirstColumnCycle) {
        video_.burst(!switches_[kMonochrome]);
        video_.cell(line, cycle - kFirstColumnCycle, scanned(line, cycle), 0, false, true, false, false, false, false,
                    {});
      }
      if (!reset_held_) {
        if (accelerate_ && cassette_.playing() && !cassette2_.playing() && cpu_.sync() && cpu_.address() == kTapeWait) {
          skip_waiting();
        }
        debug_.tick();
      }
      if (card_in_) {
        drives_.tick(cycle == 0 ? kLongCycleClocks : kCycleClocks);
      }
      advance_clock(1);
    }
  }
  // The byte that the picture is reading, which is what an address without anything at it answers with.
  [[nodiscard]] std::uint8_t scanned(unsigned line, unsigned cycle) const {
    const std::uint16_t address = apple2::scanner_address(line, cycle, true, false, false);
    return ram_[(switches_[kPage2] ? address | kSecondPage : address) & ram_mask_];
  }
  [[nodiscard]] std::uint8_t floating() const {
    const auto now = static_cast<unsigned>(frame_cycle_);
    return scanned(now / kCyclesPerLine % kLines, now % kCyclesPerLine);
  }

  // ---- the tape in a hurry ----
  // At the start of an instruction. The ROM counts in Y the passes it waits for the signal to turn: those that can't
  // see it turn are taken out of the tape, and counted.
  void skip_waiting() {
    if (cassette_.ear() != ((ram_[kLastLevel] & kEarBit) != 0) || switches_[kRamOverRom]) {
      return;
    }
    const std::int64_t passes = (cassette_.deck().cycles_to_next_edge(clock_) - 1) / kTapeWaitCycles;
    if (passes > 0) {
      cassette_.deck().advance(clock_, passes * kTapeWaitCycles);
      cpu_.Y = static_cast<std::uint8_t>(cpu_.Y - passes);
    }
  }

  // ---- memory ----
  // Where an address of the extra memory is in it: three pieces for each of its four blocks, two of them at D000.
  [[nodiscard]] std::size_t extra_at(std::uint16_t address) const {
    constexpr std::size_t kBlock = 0x4000;
    constexpr std::size_t kPiece = 0x1000;
    const std::size_t block = extra_block_ * kBlock;
    if (address >= kUpperBase) {
      return block + 2 * kPiece + (address - kUpperBase);
    }
    return block + (extra_second_ ? kPiece : 0) + (address - kBankedBase);
  }
  // The disk card holds the machine's own memory off with a line of the connector.
  [[nodiscard]] bool card_rom(std::uint16_t address) const { return card_in_ && (address >> 8) == (kIoEnd >> 8); }

  [[nodiscard]] std::uint8_t memory(std::uint16_t address) const {
    if (address < kIoBase) {
      return ram_[address & ram_mask_];
    }
    if (card_rom(address)) {
      return disk_rom_[address & (kPromSize - 1)];
    }
    if (extra_read_ && address >= kBankedBase) {
      return extra_[extra_at(address)];
    }
    if (switches_[kRamOverRom]) {
      return ram_[address & ram_mask_];
    }
    return rom_[address - kIoBase];
  }
  void store(std::uint16_t address, std::uint8_t value) {
    if (address < kIoBase) {
      ram_[address & ram_mask_] = value;
    } else if (address < kIoEnd || card_rom(address)) {
      return;
    } else if (extra_write_ && address >= kBankedBase) {
      extra_[extra_at(address)] = value;
    } else if (switches_[kRamOverRom]) {
      ram_[address & ram_mask_] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kIoBase && address < kIoEnd) {
      return address == 0xC010 ? contacts() : floating();
    }
    return memory(address);
  }
  void poke(std::uint16_t address, std::uint8_t value) { store(address, value); }

  std::uint8_t read(std::uint16_t address) {
    if (address >= kIoBase && address < kIoEnd) {
      return input_output(address & 0xFF, false, 0);
    }
    debug_.ram_access(address, false);
    return memory(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kIoBase && address < kIoEnd) {
      debug_.port_write(address, value);
      static_cast<void>(input_output(address & 0xFF, true, value));
      return;
    }
    debug_.ram_access(address, true);
    store(address, value);
  }

  // ---- C000 to C0FF ----
  std::uint8_t input_output(unsigned port, bool writing, std::uint8_t value) {
    if (port >= kDiskPorts && port < kDiskPortsEnd && card_in_) {
      return drives_.access(port - kDiskPorts, writing, value);
    }
    if (port >= kExtraPorts && port < kExtraPortsEnd && extra_fitted_) {
      choose_extra(port - kExtraPorts);
      return floating();
    }
    switch (port >> 4) {
    case 0:
      if (writing) {
        line_out_ = value;
        printer_.data(value);
      }
      break;
    case 1:
      if (!writing) {
        polled_ = polled_ || line_out_ != 0 || switches_[kControl];
        const bool tape = (cassette_.playing() && cassette_.ear()) || (cassette2_.playing() && cassette2_.ear());
        tape_sound_.set_level(synth_, sound_time(), tape);
        return static_cast<std::uint8_t>(contacts() | (tape ? kEarBit : 0));
      }
      break;
    case 2:
      tape_level_ = !tape_level_;
      cassette_.output(tape_level_);
      cassette2_.output(tape_level_);
      break;
    case 3:
      speaker_level_ = !speaker_level_;
      speaker_.set_level(synth_, sound_time(), speaker_level_);
      break;
    case 5:
      set_switch((port >> 1) & 7, (port & 1) != 0);
      break;
    default:
      break;
    }
    return floating();
  }
  // The contacts closed on every line that is high. Bit 6 would be the printer's BUSY, and it is always ready.
  [[nodiscard]] std::uint8_t contacts() const {
    std::uint32_t down = switches_[kControl] ? keyboard_.line(mpf2::kControlLine) : 0;
    for (std::size_t line = 0; line < stick_.size(); ++line) {
      if (((line_out_ >> line) & 1) != 0) {
        down |= keyboard_.line(line) | stick_[line];
      }
    }
    return static_cast<std::uint8_t>(down & kNoContact);
  }
  void set_switch(unsigned index, bool on) {
    switches_[index] = on;
    if (index == kStrobe) {
      printer_.strobe(!on);
    } else if (index == kMotorA || index == kMotorB) {
      move_tape();
    }
  }
  void move_tape() {
    if (remote_lead_ && tk2000_) {
      cassette_.motor(switches_[kMotorA]);
    }
    cassette2_.motor(switches_[kMotorB]);
  }
  // C080 to C08B, as the manual's table has them: which of ROM and extra memory is read, whether that memory is written
  // (two accesses are needed), its piece at D000 and its block.
  void choose_extra(unsigned port) {
    if ((port & 0xC) == 4) {
      extra_block_ = port & 3;
      return;
    }
    const unsigned mode = port & 3;
    extra_second_ = (port & 8) != 0;
    extra_read_ = mode == 1 || mode == 2;
    const bool writes = (mode & 1) != 0;
    extra_write_ = writes && (extra_write_ || extra_armed_);
    extra_armed_ = writes;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    KeyCap reset;
    reset.control = "Reset";
    reset.label = "RESET";
    reset.modifier = true;
    auto rows = keyboard_.layout();
    auto& first = rows.front().keys;
    reset.width = 1.3f;
    if (tk2000_) {
      first.insert(first.begin(), reset); // the real one wants both pressed
      KeyCap repeat;
      repeat.label = "REPEAT";
      repeat.modifier = true;
      repeat.width = 1.7f;
      first.push_back(repeat);
      reset.width = 1.7f;
    }
    first.push_back(reset);
    return rows;
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {tk2000_ ? "tk2000" : "mpf2"}; }

  bool tk2000_;
  Link link_{*this};
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  Cassette cassette2_; // moves only while MOTOR B is on; both recorders share the machine's two signals
  apple3::DiskDrives drives_;
  class TapeLight final : public emu::DriveLight {
  public:
    TapeLight(Cassette& first, Cassette& second, apple3::DiskDrives& drives)
        : first_(first), second_(second), drives_(drives) {}
    [[nodiscard]] bool light_on() const override {
      return drives_.light_on() || first_.light_on() || second_.light_on();
    }
    [[nodiscard]] std::string light_label() const override {
      if (drives_.light_on()) {
        return "Disk";
      }
      return second_.light_on() && !first_.light_on() ? "Tape 2" : "Tape";
    }

  private:
    Cassette& first_;
    Cassette& second_;
    apple3::DiskDrives& drives_;
  };
  TapeLight tape_light_;
  SlotBay bay_;
  mpf2::PrinterPort printer_;
  apple2::Video video_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_in"};

  std::array<std::uint8_t, kRamSize> ram_{}; // C000 to C0FF of it can't be reached
  std::array<std::uint8_t, kExtraRam> extra_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kPromSize> disk_rom_{};
  std::size_t ram_mask_ = kRamSize - 1;
  std::array<bool, kSwitches> switches_{};
  std::array<std::size_t, kStick.size()> stick_buttons_{};
  std::array<std::uint8_t, 8> stick_{};
  std::string disk_card_;
  std::uint8_t line_out_ = 0;
  bool speaker_level_ = false;
  bool tape_level_ = false;
  bool starting_ = true; // power has just come on
  bool card_in_ = false; // the disk card is
  bool remote_lead_ = false;
  bool accelerate_ = true;
  bool extra_fitted_ = false;
  bool extra_read_ = false;
  bool extra_write_ = false;
  bool extra_armed_ = false;
  bool extra_second_ = false;
  std::uint32_t extra_block_ = 0;

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain extra_domain_{"Expansion RAM", std::span(extra_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine.read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine.write(address, value); }

class Mpf2Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mpf2",
                                "",
                                "Micro-Professor MPF-II",
                                "Multitech MPF-II",
                                "Vitrine contributors",
                                "Multitech's small home computer with the Apple II's BASIC and high-resolution "
                                "picture, and the TK2000 that Microdigital made of it in Brazil.",
                                "Multitech",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1.02 MHz", "discrete logic, 280x192 dots, six colours", "beeper", "64K",
         "cassette, 5.25-inch disk (Disk II)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Multitech's machine, or Microdigital's from Brazil.", kMultitech,
                      {{kMultitech, "Multitech MPF-II"}, {kMicrodigital, "Microdigital TK2000"}});
      schema.add_enum("ram", "Memory", "The first MPF-IIs had 16K. The TK2000 II was sold with 128K as well.", "64",
                      {{"16", "16K"}, {"64", "64K"}, {"128", "128K"}});
      schema.option_models("ram", "16", {kMultitech});
      schema.option_models("ram", "128", {kMicrodigital});
      schema.add_enum("disk_card", "Disk interface",
                      "The makers' card for a Disk II drive. Automatic: it is fitted when a disk is in drive 1 as the "
                      "power comes on.",
                      "auto", {{"auto", "Automatic"}, {"fitted", "Fitted"}, {"none", "None"}});
      schema
          .add_enum(
              "printer", "Printer",
              "Multitech's own prints the MPF-II's letters and pictures as dots. A printer of characters gets the "
              "same bytes, for a program that has its own codes.",
              "mpf2", {{"mpf2", "Multitech's dot printer"}, {"parallel", "Printer of characters"}})
          .for_models({kMultitech});
      schema
          .add_bool("remote", "The recorder's motor lead",
                    "Plugged into MOTOR A: the tape then only moves after the MOTOR command has started it.", false)
          .for_models({kMicrodigital});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM's waits are cut short while a tape plays; the memory loaded is identical. Off, a tape "
                      "loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("colour", "Colour", "Composite colour or a monochrome display.", "NTSC",
                      {{"NTSC", "Colour"}, {"Green", "Green"}, {"Amber", "Amber"}, {"White", "White"}});
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal as the machine reads it.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : {kMultitechRom, kMicrodigitalRom, kDiskRom, kSequencer}) {
        list.push_back({rom.id, rom.label, rom.id == kMultitechRom.id, {{rom.sha1, rom.size, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(mpf2::keyboard_rows(true));
    bindings["Reset"] = "Ctrl+Pause";
    bindings["P1 Fire"] = "Pad1 A";
    for (const std::string direction : {"Left", "Right", "Up", "Down"}) {
      bindings["P1 " + direction] = "Pad1 " + direction + ", Pad1 LStick" + direction;
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Mpf2>(params); }
};

} // namespace

const emu::CoreFactory& mpf2_factory() {
  static const Mpf2Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
