// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Bandai RX-78 GUNDAM of 1983: a Z80 with a monitor in 8K of ROM, a picture of six planes, an SN76489A, two
// joysticks and slots for cartridges. BASIC is a cartridge too, with the socket for a cassette recorder on it.
//
//   &0000  ROM, 8K                       &B000  RAM (12K of it is BASIC's cartridge's)
//   &2000  the cartridge                 &EC00  the picture's planes, 5K, one behind the other
//   &6000  the RAM expansion, 20K, or a cartridge made for this place
//
//   port &E2, &E3  the printer           port &F4        the keyboard's rows
//   port &F0       tape                  port &F5-&FC    colours
//   port &F1, &F2  the planes accessed   port &FE        the planes shown
//   port &F3       interrupts            port &FF        the SN76489A
//
// Written from the machine's ROM, its cartridges and MAME's driver (src/mame/bandai/rx78.cpp, BSD-3-Clause, Angelo
// Salese, Robbbert), which documents the maps and the picture. See docs/rx78.md.

#include "cores/rx78/rx78.h"

#include "cores/rx78/keyboard.h"
#include "cores/rx78/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/tape/formats/tape_formats.h"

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
namespace {

using namespace vitrine::emu;

// One crystal of 28.63636 MHz (8 x 315/88), by MAME: a seventh of it for the CPU and an eighth for the sound chip.
constexpr int kClockHz = 28'636'364;
constexpr int kCycle = 7;
constexpr int kSoundTick = 8 * 16; // the SN76489A divides its own clock by 16
constexpr int kFrameTicks = rx78::Video::kFrameCycles * kCycle;

constexpr std::size_t kRomSize = 0x2000;
constexpr std::uint16_t kCartridge = 0x2000;
constexpr std::uint16_t kExpansion = 0x6000;
constexpr std::uint16_t kRam = 0xB000;
constexpr std::uint16_t kPlanes = 0xEC00;
constexpr std::size_t kCartridgeRoom = kRam - kCartridge;
constexpr std::size_t kChipSize = 0x2000;
constexpr std::uint8_t kStartsItself = 0x01; // a cartridge's first byte: the ROM jumps to it

// Port &F3, written. What it does is worked out from the ROM and the cartridges, all of which end an interrupt by
// writing it with bit 6 low and then high; see docs/rx78.md.
constexpr std::uint8_t kSource = 0x03;
constexpr std::uint8_t kKeysInterrupt = 0x08;
constexpr std::uint8_t kPending = 0x40; // written low, it clears the interrupt; read, it tells of one
constexpr std::uint8_t kInterrupts = 0x80;
constexpr std::array<int, 4> kFramesPerInterrupt = {0, 1, 8, 64};

constexpr std::uint8_t kTapeBit = 0x01;
constexpr std::uint8_t kPrinterStrobe = 0x80;

constexpr std::int64_t kLoaderWindow = kClockHz / 50;

class Rx78;

struct Link {
  Rx78* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {} // the program clears it, at port &F3
};
using Cpu = devices::Z80<Link>;

// The ROM's wait for the tape's next rise, and its two for a fall, which count down in DE: at zero one gives up and the
// other looks at the keyboard and starts again.
constexpr std::array<std::uint8_t, 5> kWaitRise = {0xDB, 0xF0, 0x0F, 0x30, 0xFB};
constexpr std::array<std::uint8_t, 10> kWaitFall = {0xDB, 0xF0, 0x0F, 0x30, 0x07, 0x1B, 0x7A, 0xB3, 0x20, 0xF6};
constexpr std::array<std::uint8_t, 10> kWaitFallOrKey = {0xDB, 0xF0, 0x0F, 0x30, 0x0C, 0x1B, 0x7A, 0xB3, 0x20, 0xF6};
constexpr int kFallCycles = 11 + 4 + 7 + 6 + 4 + 4 + 12;
constexpr std::array<Z80TapeSkip::PollLoop, 3> kPollLoops = {
    {{.code = kWaitRise, .cycles = 11 + 4 + 12, .fetches = 3},
     // E's passes only: the CPU runs the one that takes the borrow from D
     {.code = kWaitFall, .cycles = kFallCycles, .fetches = 7, .counter = Cpu::E, .step = -1, .ends_at_zero = true},
     {.code = kWaitFallOrKey, .cycles = kFallCycles, .fetches = 7, .counter = Cpu::E, .step = -1, .ends_at_zero = true}}};

// A cartridge as the CPU sees it.
struct Placed {
  std::uint16_t address = kCartridge;
  std::vector<std::uint8_t> bytes;
};

// How many of a program's calls and jumps go to each of the two places a cartridge can be.
bool made_for_expansion(std::span<const std::uint8_t> bytes) {
  constexpr std::uint8_t kCall = 0xCD;
  constexpr std::uint8_t kJump = 0xC3;
  int low = 0;
  int high = 0;
  for (std::size_t at = 0; at + 2 < bytes.size(); ++at) {
    if (bytes[at] != kCall && bytes[at] != kJump) {
      continue;
    }
    const std::size_t target = static_cast<std::size_t>(bytes[at + 1] | bytes[at + 2] << 8);
    low += target >= kCartridge && target < kCartridge + bytes.size() ? 1 : 0;
    high += target >= kExpansion && target < kExpansion + bytes.size() ? 1 : 0;
  }
  return high > low;
}

// Puts an image where its cartridge has it. A larger one read chip by chip has its halves the other way round, or its
// first 8K at the end, because the cartridge inverts an address line: the byte the ROM looks for shows it.
Placed place_cartridge(std::span<const std::uint8_t> image) {
  Placed placed;
  placed.bytes.assign(image.begin(), image.end());
  if (image.size() > kChipSize && image[0] != kStartsItself && image[kChipSize] == kStartsItself) {
    std::ranges::rotate(placed.bytes, placed.bytes.begin() + kChipSize);
  }
  if (placed.bytes.size() <= kRam - kExpansion && made_for_expansion(placed.bytes)) {
    placed.address = kExpansion;
  }
  return placed;
}

void check_cartridge(std::span<const std::uint8_t> image, const std::string& name) {
  if (image.size() < 16 || image.size() > kCartridgeRoom) {
    throw std::runtime_error(name + ": an RX-78 cartridge has at most 36K.");
  }
  if (image[0] != kStartsItself && (image.size() <= kChipSize || image[kChipSize] != kStartsItself)) {
    throw std::runtime_error(name + ": not a whole RX-78 cartridge. One of two chips needs both files joined, the one "
                                    "that begins with the byte 01 first.");
  }
}

class Rx78 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Rx78(const CoreCreateParams& params)
      : MachineBase("Bandai RX-78", kClockHz, kFrameTicks), expanded_(params.sync_settings.get_bool("expansion")),
        accelerate_(params.sync_settings.get_bool("accelerate")), cpu_(Link{this}), controls_(controller_),
        cartridge_slot_({"cartridge", "Cartridge", {"bin", "rom"}, false}, check_cartridge,
                        [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                          fit_cartridge(image, restored);
                        }),
        cassette_(
            {},
            [](std::span<const std::uint8_t>, std::string_view) -> std::vector<devices::TapeBlock> {
              throw devices::TapeFormatError("The RX-78 takes tapes as WAV or CSW.");
            },
            clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_firmware(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    sound_.set_variant(0x0009, 16, false); // the SN76489A's noise: 16 bits, taps 0 and 3

    add_domain(ram_domain_);
    add_domain(planes_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    fit_cartridge({}, false);
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.sample(input);
    cassette_.sample(input);
    printer_.begin_frame();
    video_.begin_frame();
    while (frame_cycle_ < frame_cycles_) {
      cpu_.FlagI = (interrupt_port_ & kInterrupts) != 0 && (pending_ || keys_interrupt());
      cpu_.ExecuteOne();
      advance_clock(kCycle);
      if (!picture_ended_ && frame_cycle_ >= kPictureEnd) {
        end_picture();
      }
    }
    picture_ended_ = false;
    video_.draw_to(rx78::Video::kFrameCycles);
    run_sound(frame_cycles_);
    sound_ticks_ -= frame_cycles_;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // A dot is as long as a cycle of the CPU: one and a half times as wide as a line is high.
    return {video_.pixels(),
            rx78::Video::kWidth,
            rx78::Video::kHeight,
            rx78::Video::kWidth,
            rx78::Video::kWidth * 3,
            rx78::Video::kHeight * 2,
            1};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    cartridge_slot_.sync_state(archive);
    sync_base(archive);
    archive.section("rx78", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("row", row_);
      archive.sync("interrupt_port", interrupt_port_);
      archive.sync("frames", frames_);
      archive.sync("pending", pending_);
      archive.sync("picture_ended", picture_ended_);
      archive.sync("sound_ticks", sound_ticks_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  static constexpr int kPictureEnd = rx78::Video::kPictureEnd * rx78::Video::kLineCycles * kCycle;

  void load_firmware(const CoreCreateParams& params) {
    const auto rom = params.firmware ? params.firmware("rx78.rom") : std::nullopt;
    if (!rom || rom->size() != rom_.size()) {
      throw std::runtime_error("The RX-78 needs its ROM (rx78.rom): see the firmware manager.");
    }
    std::ranges::copy(*rom, rom_.begin());
    if (params.sync_settings.get_bool("basic")) {
      const auto basic = params.firmware ? params.firmware("rx78.basic") : std::nullopt;
      if (basic && basic->size() == kBasicSize) {
        basic_.assign(basic->begin(), basic->end());
      }
    }
  }

  // BASIC's cartridge is in the slot while no other is.
  void fit_cartridge(std::span<const std::uint8_t> image, bool restored) {
    cartridge_ = place_cartridge(image.empty() ? std::span<const std::uint8_t>(basic_) : image);
    if (!restored) {
      power_on();
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.draw_to(picture_cycle());
    video_.power_on();
    run_sound(frame_cycle_);
    sound_.reset(false);
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    row_ = 0;
    interrupt_port_ = 0;
    pending_ = false;
    frames_ = 0;
  }

  // ---- interrupts ----
  void end_picture() {
    picture_ended_ = true;
    const int frames = kFramesPerInterrupt[interrupt_port_ & kSource];
    ++frames_;
    if (frames != 0 && frames_ >= frames) {
      frames_ = 0;
      pending_ = true;
    }
  }
  [[nodiscard]] bool keys_interrupt() const {
    return (interrupt_port_ & kKeysInterrupt) != 0 && controls_.row(row_) != 0;
  }
  void write_interrupts(std::uint8_t value) {
    if ((value & kPending) == 0) {
      pending_ = false;
    }
    if (((value ^ interrupt_port_) & kSource) != 0) {
      frames_ = 0;
    }
    interrupt_port_ = value;
  }

  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, kCycle}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
  }

  // ---- memory ----
  [[nodiscard]] bool in_cartridge(std::uint16_t address) const {
    return address >= cartridge_.address &&
           static_cast<std::size_t>(address - cartridge_.address) < cartridge_.bytes.size();
  }
  [[nodiscard]] bool in_ram(std::uint16_t address) const {
    return address < kPlanes && address >= (expanded_ ? kExpansion : kRam) && !in_cartridge(address);
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSize) {
      return rom_[address];
    }
    if (address >= kPlanes) {
      return video_.read(static_cast<std::size_t>(address - kPlanes));
    }
    if (in_cartridge(address)) {
      return cartridge_.bytes[static_cast<std::size_t>(address - cartridge_.address)];
    }
    return in_ram(address) ? ram_[static_cast<std::size_t>(address - kExpansion)] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kPlanes) {
      video_.write(static_cast<std::size_t>(address - kPlanes), value);
    } else if (in_ram(address)) {
      ram_[static_cast<std::size_t>(address - kExpansion)] = value;
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address >= kPlanes) {
      video_.draw_to(picture_cycle());
    }
    poke(address, value);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0xE2:
      return 0xFE; // bit 0: the printer is never busy
    case 0xF0: {
      const bool ear = cassette_.ear();
      tape_skip_.seen(ear);
      return static_cast<std::uint8_t>(~kTapeBit | (ear ? 0 : kTapeBit));
    }
    case 0xF3:
      return static_cast<std::uint8_t>((interrupt_port_ & ~kPending) | (pending_ ? kPending : 0));
    case 0xF4:
      polled_ = true;
      return controls_.row(row_);
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port >= 0xF5 && port <= 0xFE) {
      video_.draw_to(picture_cycle());
    }
    switch (port) {
    case 0xE2:
      printer_.strobe((value & kPrinterStrobe) == 0);
      break;
    case 0xE3:
      printer_.data(value);
      break;
    case 0xF0: {
      const bool out = (value & kTapeBit) == 0;
      cassette_.output(out);
      tape_sound_.set_level(synth_, sound_time(), out);
      break;
    }
    case 0xF1:
      video_.set_read_plane(value);
      break;
    case 0xF2:
      video_.set_written_planes(value);
      break;
    case 0xF3:
      write_interrupts(value);
      break;
    case 0xF4:
      row_ = value & 0x0F;
      break;
    case 0xFB:
      video_.set_layers(value);
      break;
    case 0xFC:
      video_.set_background(value);
      break;
    case 0xFE:
      video_.set_shown_planes(value);
      break;
    case 0xFF:
      run_sound(frame_cycle_);
      sound_.write_byte(value);
      break;
    default:
      if (port >= 0xF5 && port < 0xF5 + rx78::Video::kPlanes) {
        video_.set_plane_colour(static_cast<std::size_t>(port - 0xF5), value);
      }
      break;
    }
  }

  [[nodiscard]] int picture_cycle() const { return std::min(frame_cycle_, frame_cycles_) / kCycle; }

  // Runs the sound chip up to this moment of the frame.
  void run_sound(int until) {
    while (sound_ticks_ + kSoundTick <= until) {
      sound_ticks_ += kSoundTick;
      const int at = std::clamp(sound_ticks_, 0, frame_cycles_ - 1);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controls_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rx78"}; }

  static constexpr std::size_t kBasicSize = 0x4000;

  const bool expanded_;
  const bool accelerate_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::vector<std::uint8_t> basic_;
  Placed cartridge_;
  std::array<std::uint8_t, kPlanes - kExpansion> ram_{};

  Cpu cpu_;
  rx78::Video video_;
  rx78::Controls controls_;
  ImageSlot cartridge_slot_;
  Cassette cassette_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Sn76489 sound_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::uint8_t row_ = 0;
  std::uint8_t interrupt_port_ = 0;
  int frames_ = 0; // since the last interrupt of the slower sources
  bool pending_ = false;
  bool picture_ended_ = false; // in this frame
  int sound_ticks_ = 0;        // of the frame, to which the sound chip has run

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain planes_domain_{"VRAM", video_.memory()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kExpansion) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kExpansion) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }

class Rx78Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"rx78",
                                "",
                                "RX-78",
                                "Bandai RX-78 GUNDAM",
                                "Vitrine contributors",
                                "Bandai's home computer of 1983, named after the robot: a Z80, six planes in 27 "
                                "colours, an SN76489A and games on cartridge.",
                                "Bandai",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4.09 MHz", "six planes of 192x184, 30K", "Texas Instruments SN76489A",
         "15K with BASIC's cartridge, 20K more in the expansion", "cartridges, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The only one.", "rx78", {{"rx78", "RX-78 GUNDAM"}});
      schema.add_bool("basic", "BS-BASIC when the slot is empty",
                      "BASIC was sold as a cartridge, with the cassette recorder's socket on it. It is in the slot "
                      "while no other cartridge is, if its ROM is among the firmware. Off, or without the ROM, the "
                      "machine starts in its monitor.",
                      true);
      schema.add_bool("expansion", "20K RAM expansion", "The memory sold for BASIC.", true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The SN76489A.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"rx78.rom", "RX-78 monitor", true, {{"ba39e73e6eb7cbb8906fff1f81a98964cd62af0d", 0x2000, "RX-78 monitor"}}},
        {"rx78.basic",
         "BS-BASIC V1.0 cartridge",
         false,
         {{"6ebbff7eb718822cad3c1216882df5d9f2d3a03f", 0x4000, "BS-BASIC V1.0 cartridge"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return rx78::Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Rx78>(params); }
};

} // namespace

const emu::CoreFactory& rx78_factory() {
  static const Rx78Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
