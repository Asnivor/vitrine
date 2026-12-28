// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Bit Corporation Bit 90 of 1983, from Taiwan: a computer built round a ColecoVision's parts, whose cartridges it
// plays. A Z80A, a TMS9929A with 16K of its own, an SN76489A, a BASIC in 24K of ROM and 2K of RAM.
//
//   &0000  8K of ROM: the start-up picture and the ColecoVision's routines (U4), or the first part of BASIC (U3)
//   &2000  8K of ROM: the rest of BASIC (U2)
//   &4000  open, to the expansion socket
//   &6000  the 2K of RAM, four times over
//   &8000  the cartridge, 32K, or the memory card's RAM once port &4F has been written
//
//   ports, decoded by A5-A7
//   &80  write: the controllers' keypads   read: U4 at &0000, or U3 with A3 high
//   &A0  the TMS9929A, A0 its MODE
//   &C0  write: the controllers' sticks    read: the keys of the line chosen
//   &E0  write: A2 high, the SN76489A; low, the key line in bits 4 to 7 and the tape's output in bits 0 and 1
//        read: a controller, A1 choosing which; bit 7 of the second is the tape
//   &48, &4A  the printer card             &4E, &4F  the memory card, off and on
//
// Written from Bit Corporation's own circuit diagrams, the machine's ROMs and MAME's driver
// (src/mame/coleco/coleco.cpp, BSD-3-Clause, Mike Balfour, Ben Bruscella, Sean Young and Frank Palazzolo). See
// docs/bit90.md.

#include "cores/bit90/bit90.h"

#include "cores/bit90/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::Tms9918;

constexpr int kClockHz = 10'738'635 / 3;                       // the picture's crystal over three
constexpr int kFrameCycles = 313 * Tms9918::kLineDots * 2 / 3; // three of the VDP's dots to two cycles
constexpr int kSoundTick = 16;
constexpr int kSoundWait = 32; // cycles the SN76489A holds the CPU to take a byte

constexpr std::size_t kChip = 0x2000;
constexpr std::size_t kInnerRam = 0x800;
constexpr std::size_t kCardSpace = 0x8000;
constexpr std::uint16_t kRamBase = 0x6000;
constexpr std::uint16_t kCardBase = 0x8000;
constexpr std::uint8_t kFloating = 0xFF;

constexpr std::uint8_t kPrinterStrobe = 0x01; // low when active
constexpr std::uint8_t kTapeIn = 0x80;
constexpr std::uint8_t kTapeHigh = 0x02; // the upper of the two bits that make the output's four levels

// BASIC's waits for the tape (&1EF0 and &1EF8 of U3), the second of which measures in E.
constexpr std::array<std::uint8_t, 4> kWaitEdge = {0xDB, 0xFF, 0xAA, 0xFA};
constexpr std::array<std::uint8_t, 5> kMeasure = {0x1C, 0xDB, 0xFF, 0xAA, 0xF2};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
};
struct RomSet {
  const char* value;
  const char* label;
  std::array<Rom, 3> chips; // U4, U3 and U2
};
constexpr std::array<RomSet, 2> kRomSets = {
    {{"3.1",
      "BASIC 3.1",
      {{{"bit90.u4", "Bit 90 U4 (start-up and ColecoVision routines)", "43328257136aff5a4984cceafdb5601200ac24b4"},
        {"bit90.u3", "Bit 90 U3 (BASIC 3.1, first part)", "78bc7f0fe4f5eb114773d654c92598512481abec"},
        {"bit90.u2", "Bit 90 U2 (BASIC 3.1, second part)", "6644c217860aa9940bef7c6aeb50768810d9035b"}}}},
     {"3.0",
      "BASIC 3.0",
      {{{"bit90.30_u4", "Bit 90 U4, version 3.0", "6d296b09b661babd4c2ef6993f8e768a67932388"},
        {"bit90.30_u3", "Bit 90 U3 (BASIC 3.0, first part)", "25cac13627c0916d3ed2b92f0b2218b405de5be4"},
        {"bit90.30_u2", "Bit 90 U2 (BASIC 3.0, second part)", "c7dd96a1944fac40cbae20630f303a69de7e6313"}}}}}};

// A controller: its stick and first button on one side of the switch, its keypad and second button on the other.
constexpr std::array<const char*, 5> kStickNames = {"Up", "Right", "Down", "Left", "B1"};
constexpr std::array<std::uint8_t, 5> kStickBits = {0x01, 0x02, 0x04, 0x08, 0x40};
constexpr std::uint8_t kSecondButton = 0x40;
constexpr std::uint8_t kPadIdle = 0x7F;
constexpr std::array<const char*, 12> kPadKeys = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#"};
constexpr std::array<std::uint8_t, 12> kPadCodes = {0x0A, 0x0D, 0x07, 0x0C, 0x02, 0x03,
                                                    0x0E, 0x05, 0x01, 0x0B, 0x06, 0x09};

struct Controller {
  std::array<std::size_t, kStickNames.size()> stick{};
  std::size_t second = 0;
  std::array<std::size_t, kPadKeys.size()> keys{};
  std::uint8_t stick_lines = kPadIdle;
  std::uint8_t pad_lines = kPadIdle;
};

std::vector<devices::TapeBlock> no_other_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Bit 90's tapes are WAV or CSW recordings");
}

class Bit90;

struct Link {
  Bit90* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return kFloating; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// Their cycles count the wait of each opcode fetch.
constexpr std::array<Z80TapeSkip::PollLoop, 2> kPollLoops = {
    {{kWaitEdge, 12 + 5 + 11, 3, -1, true}, {kMeasure, 5 + 12 + 5 + 11, 4, Cpu::E, true, 1, 1}}};

class Bit90 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Bit90(const CoreCreateParams& params)
      : MachineBase("Bit 90", kClockHz, kFrameCycles), cpu_(Link{this}), vdp_(Tms9918::Model::Tms9929A),
        keyboard_(controller_, bit90::keyboard_rows()), reset_key_(keyboard_.key_index("Key Rst")),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"col", "rom", "bin"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kCardSpace) {
                throw std::runtime_error("A cartridge holds up to 32K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.assign(image.begin(), image.end());
              if (!restored && running_) {
                power_on(); // it goes in with the power off
              }
            }),
        cassette_({}, no_other_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_roms(params);
    accelerate_ = params.sync_settings.get_bool("accelerate");
    const std::string card = params.sync_settings.get_string("ram_card");
    card_ram_.resize(card == "32k" ? kCardSpace : card == "16k" ? kCardSpace / 2 : 0);
    sound_.set_variant(0x0009, 16, false); // an SN76489A

    for (std::size_t player = 0; player < controllers_.size(); ++player) {
      add_controller(controllers_[player], "P" + std::to_string(player + 1) + " ");
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(bus_);
    if (!card_ram_.empty()) {
      card_domain_.rebind(std::span<std::uint8_t>(card_ram_));
      add_domain(card_domain_);
    }
    add_domain(picture_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
    running_ = true;
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    cassette_.sample(input);
    keyboard_.sample(input);
    for (Controller& controller : controllers_) {
      sample(controller, input);
    }
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_down_) {
      reset_line();
    }
    reset_key_down_ = reset;
    while (frame_cycle_ < kFrameCycles) {
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
      if (dot() >= next_picture_event_) {
        run_picture();
      }
    }
    vdp_.run_to(dot());
    run_sound();
    sound_done_ -= kFrameCycles;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Tms9918::kVisibleWidth;
    const int height = vdp_.visible_lines();
    return {vdp_.pixels(), kWidth, height, kWidth, kWidth * 16 / 7, height * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    vdp_.set_palette(settings.get_string("palette") == "Datasheet" ? Tms9918::Palette::Datasheet
                                                                   : Tms9918::Palette::Memu);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("bit90", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cassette_.sync_state(archive);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("card_ram", std::span(card_ram_));
      archive.sync("basic_low", basic_low_);
      archive.sync("card_on", card_on_);
      archive.sync("sticks", sticks_);
      archive.sync("latch", latch_);
      archive.sync("reset_key_down", reset_key_down_);
      archive.sync("stall", stall_);
      archive.sync("sound_done", sound_done_);
    });
    if (archive.is_reading()) {
      next_picture_event_ = vdp_.next_event();
      interrupt_ = vdp_.interrupt();
    }
  }

private:
  void load_roms(const CoreCreateParams& params) {
    const std::string version = params.sync_settings.get_string("basic");
    const auto set = std::find_if(kRomSets.begin(), kRomSets.end(),
                                  [&](const RomSet& candidate) { return candidate.value == version; });
    for (const Rom& rom : (set != kRomSets.end() ? *set : kRomSets.front()).chips) {
      const auto image = params.firmware ? params.firmware(rom.id) : std::nullopt;
      if (!image || image->size() != kChip) {
        throw std::runtime_error(std::string("The Bit 90 needs its ROM (") + rom.id + "): see the firmware manager.");
      }
      rom_.insert(rom_.end(), image->begin(), image->end());
    }
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    std::fill(card_ram_.begin(), card_ram_.end(), std::uint8_t{0});
    vdp_.run_to(dot());
    vdp_.power_on();
    run_sound();
    sound_.reset(false);
    reset_line();
  }
  void reset_line() override {
    vdp_.run_to(dot());
    vdp_.reset();
    basic_low_ = false;
    card_on_ = false;
    latch_ = 0;
    stall_ = 0;
    cpu_.ResetLine();
    picture_changed();
  }

  // ---- time ----
  [[nodiscard]] std::int64_t dot() const { return clock_ * 3 / 2; }

  void run_picture() {
    vdp_.run_to(dot());
    picture_changed();
  }
  void picture_changed() {
    next_picture_event_ = vdp_.next_event();
    const bool interrupt = vdp_.interrupt();
    if (interrupt != interrupt_) {
      interrupt_ = interrupt;
      cpu_.SetNonMaskableInterrupt(interrupt);
    }
  }

  void run_sound() {
    for (; sound_done_ + kSoundTick <= frame_cycle_; sound_done_ += kSoundTick) {
      const int at = std::clamp(sound_done_ + kSoundTick, 0, kFrameCycles - 1);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
    }
  }

  // ---- the CPU ----
  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_}, pc, [this](std::uint16_t at) { return peek(at); });
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < 2 * kChip) {
      const std::size_t chip = address >= kChip ? 2 : basic_low_ ? 1 : 0;
      return rom_[chip * kChip + address % kChip];
    }
    if (address < kRamBase) {
      return kFloating;
    }
    if (address < kCardBase) {
      return ram_[address % kInnerRam];
    }
    const std::size_t at = address - kCardBase;
    if (at < cartridge_.size()) {
      return cartridge_[at];
    }
    return card_on_ && at < card_ram_.size() ? card_ram_[at] : kFloating;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kCardBase) {
      const std::size_t at = address - kCardBase;
      if (card_on_ && at < card_ram_.size()) {
        card_ram_[at] = value;
      }
    } else if (address >= kRamBase) {
      ram_[address % kInnerRam] = value;
    }
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint8_t port) {
    constexpr std::uint8_t kPrinterReady = 0xFE;
    switch (port & 0xE0) {
    case 0x40:
      return port == 0x48 ? kPrinterReady : kFloating;
    case 0x80:
      basic_low_ = (port & 0x08) != 0;
      return kFloating;
    case 0xA0: {
      const std::uint8_t value = (port & 1) != 0 ? vdp_.read_status(dot()) : vdp_.read_data(dot());
      picture_changed();
      return value;
    }
    case 0xC0: {
      polled_ = true;
      const std::size_t line = latch_ >> 4;
      return static_cast<std::uint8_t>(line < 8 ? ~keyboard_.line(line) : kFloating);
    }
    case 0xE0:
      return read_controller((port >> 1) & 1u);
    default:
      return kFloating;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port & 0xE0) {
    case 0x40:
      write_card(port, value);
      break;
    case 0x80:
      sticks_ = false;
      break;
    case 0xA0:
      if ((port & 1) != 0) {
        vdp_.write_control(value, dot());
      } else {
        vdp_.write_data(value, dot());
      }
      picture_changed();
      break;
    case 0xC0:
      sticks_ = true;
      break;
    case 0xE0:
      if ((port & 0x04) != 0) {
        run_sound();
        sound_.write_byte(value);
        stall_ += kSoundWait;
      } else {
        latch_ = value;
        const bool level = (value & kTapeHigh) != 0;
        cassette_.output(level);
        tape_sound_.set_level(synth_, sound_time(), level);
      }
      break;
    default:
      break;
    }
  }

  // The cards in the expansion socket.
  void write_card(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case 0x48:
      printer_.data(value);
      break;
    case 0x4A:
      printer_.strobe((value & kPrinterStrobe) == 0);
      break;
    case 0x4E:
    case 0x4F:
      card_on_ = (port & 1) != 0;
      break;
    default:
      break;
    }
  }

  // ---- the controllers and the tape ----
  void add_controller(Controller& controller, const std::string& player) {
    for (std::size_t index = 0; index < kStickNames.size(); ++index) {
      controller.stick[index] = controller_.add_button(player + kStickNames[index], "Controllers");
    }
    controller.second = controller_.add_button(player + "B2", "Controllers");
    for (std::size_t index = 0; index < kPadKeys.size(); ++index) {
      controller.keys[index] = controller_.add_button(player + "Keypad " + kPadKeys[index], "Keypads");
    }
  }

  static void sample(Controller& controller, const InputFrame& input) {
    controller.stick_lines = kPadIdle;
    controller.pad_lines = kPadIdle;
    const auto close = [](std::uint8_t& lines, std::uint8_t bits) { lines = static_cast<std::uint8_t>(lines & ~bits); };
    for (std::size_t index = 0; index < kStickNames.size(); ++index) {
      if (input.pressed(controller.stick[index])) {
        close(controller.stick_lines, kStickBits[index]);
      }
    }
    if (input.pressed(controller.second)) {
      close(controller.pad_lines, kSecondButton);
    }
    for (std::size_t index = 0; index < kPadKeys.size(); ++index) {
      if (input.pressed(controller.keys[index])) {
        close(controller.pad_lines, static_cast<std::uint8_t>(~kPadCodes[index] & 0x0F));
      }
    }
  }

  std::uint8_t read_controller(std::size_t player) {
    polled_ = true;
    const Controller& controller = controllers_[player];
    const std::uint8_t lines = sticks_ ? controller.stick_lines : controller.pad_lines;
    const bool tape = player == 1 && cassette_.playing() && cassette_.ear();
    if (player == 1) {
      tape_skip_.seen(tape);
    }
    return static_cast<std::uint8_t>(lines | (tape ? kTapeIn : 0));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"bit90"}; }

  Cpu cpu_;
  Tms9918 vdp_;
  MatrixKeyboard keyboard_;
  std::size_t reset_key_;
  std::array<Controller, 2> controllers_;
  ImageSlot cartridge_slot_;
  Cassette cassette_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Sn76489 sound_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> rom_; // U4, U3 and U2
  std::array<std::uint8_t, kInnerRam> ram_{};
  std::vector<std::uint8_t> card_ram_;
  std::vector<std::uint8_t> cartridge_;

  bool basic_low_ = false; // U3 at &0000 in the place of U4
  bool card_on_ = false;
  bool sticks_ = false; // the controllers show their sticks, not their keypads
  std::uint8_t latch_ = 0;
  bool reset_key_down_ = false;
  bool interrupt_ = false; // follows the VDP's
  bool running_ = false;   // a cartridge put in now switches the power
  int stall_ = 0;          // cycles the CPU still waits
  int sound_done_ = 0;     // cycles of this frame the sound chip has run
  std::int64_t next_picture_event_ = 0;

  bool accelerate_ = true;

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain card_domain_{"Memory card", std::span<std::uint8_t>{}};
  ByteSpanDomain picture_domain_{"VRAM", std::span<std::uint8_t>(vdp_.vram())};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

// Every opcode fetch waits a cycle, as in the ColecoVision.
std::uint8_t Link::FetchMemory(std::uint16_t address) {
  ++machine_->stall_;
  return machine_->peek(address);
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }

class Bit90Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"bit90",
                                "",
                                "Bit 90",
                                "Bit Corporation Bit 90",
                                "Vitrine contributors",
                                "Taiwan's Bit 90: a computer with a BASIC of its own round a ColecoVision's parts, "
                                "which plays the ColecoVision's cartridges.",
                                "Bit Corporation",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "TI TMS9929A", "SN76489A", "2K (34K with the memory card)",
         "ColecoVision cartridge, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Bit 90 as sold in Europe.", "bit-90", {{"bit-90", "Bit 90"}});
      std::vector<SettingOption> versions;
      for (const RomSet& set : kRomSets) {
        versions.push_back({set.value, set.label});
      }
      schema.add_enum("basic", "BASIC", "The version of the ROMs. Version 3.0 writes to all 32 columns.", "3.1",
                      std::move(versions));
      schema.add_enum("ram_card", "Memory card",
                      "The card in the expansion socket, which BASIC uses. Without one a program has less than 1K.",
                      "32k", {{"none", "None"}, {"16k", "16K"}, {"32k", "32K"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "BASIC's waiting loops are cut short while a tape plays; the memory loaded is identical. Off, a "
                      "tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("palette", "Colours", "The chip's colours as measured, or as its data manual gives them.", "Memu",
                      {{"Memu", "Measured"}, {"Datasheet", "Data manual"}});
      schema.add_int("volume", "Sound volume", "The SN76489A.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomSet& set : kRomSets) {
        for (const Rom& rom : set.chips) {
          list.push_back({rom.id, rom.label, &set == &kRomSets.front(), {{rom.sha1, kChip, rom.label}}});
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(bit90::keyboard_rows());
    for (const char* player : {"1", "2"}) {
      const std::string control = std::string("P") + player + " ";
      const std::string pad = std::string("Pad") + player + " ";
      for (const char* way : {"Up", "Down", "Left", "Right"}) {
        bindings[control + way] = pad + way + ", " + pad + "LStick" + way;
      }
      bindings[control + "B1"] = pad + "A";
      bindings[control + "B2"] = pad + "B";
    }
    for (std::size_t digit = 0; digit < 10; ++digit) {
      bindings[std::string("P1 Keypad ") + kPadKeys[digit]] = std::string("Keypad ") + kPadKeys[digit];
    }
    bindings["P1 Keypad *"] = "Keypad *";
    bindings["P1 Keypad #"] = "Keypad Enter";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Bit90>(params);
  }
};

} // namespace

const emu::CoreFactory& bit90_factory() {
  static const Bit90Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
