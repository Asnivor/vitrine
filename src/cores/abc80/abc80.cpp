// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME src/mame/luxor/abc80.cpp, abc80.h (the memory and port maps, the PIO's and the sound latch's bits,
//               the sound chip's parts and the program file's layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Luxor ABC 80 (docs/abc80.md): a Z80 at 3 MHz with BASIC in 16K of ROM, a 40 by 24 picture of characters and
// blocks, an SN76477 and a cassette recorder whose signal interrupts the processor. Options on its bus: 16K more
// memory, Luxor's disk units with a DOS ROM, and the TKN80 card's 80 columns.
//
//   &0000-&3FFF  BASIC, four ROMs of 4K        &7C00-&7FFF  the picture
//   &5000-&57FF  extended BASIC (option)       &8000-&BFFF  the memory card
//   &5800-&5FFF  the TKN80's picture memory    &C000-&FFFF  RAM
//   &6000-&6FFF  DOS (option)

#include "cores/abc80/abc80.h"

#include "cores/abc80/keyboard.h"
#include "cores/abc80/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/luxor_drives.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76477/sn76477.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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

// The crystal's 11.9808 MHz, divided by four. A line is 384 dots of two to a cycle.
constexpr int kClockHz = 2'995'200;
constexpr int kLineCycles = 192;
constexpr int kCellCycles = 3;
constexpr int kFrameCycles = kLineCycles * abc80::Video::kLines;
constexpr int kBlankingInterrupt = 16 * kLineCycles; // how long the frame's NMI stays

constexpr std::size_t kRomPart = 0x1000;
constexpr std::uint16_t kExtendedBasic = 0x5000;
constexpr std::size_t kExtendedBasicSize = 0x800;
constexpr std::uint16_t kCardMemory = 0x5800;
constexpr std::size_t kCardMemorySize = 0x800;
constexpr std::uint16_t kDos = 0x6000;
constexpr std::uint16_t kPicture = 0x7C00;
constexpr std::size_t kPictureSize = 0x400;
constexpr std::uint16_t kExpansion = 0x8000;
constexpr std::uint16_t kInternal = 0xC000;
constexpr std::size_t kBank = 0x4000;
constexpr std::size_t kCardRomView = 0x400;

// Ports, of which bits 0, 1, 2 and 4 are decoded
constexpr std::uint8_t kPortMask = 0x17;
constexpr std::uint8_t kBusData = 0;
constexpr std::uint8_t kBusSelect = 1; // the status, read
constexpr std::uint8_t kBusCommand1 = 2;
constexpr std::uint8_t kBusCommand3 = 4;
constexpr std::uint8_t kSoundLatch = 6;
constexpr std::uint8_t kBusReset = 7;
constexpr std::uint8_t kNarrow = 3; // the TKN80's, read
constexpr std::uint8_t kWide = 4;
constexpr std::uint8_t kPioPorts = 0x10;

// The PIO's port B
constexpr std::uint8_t kSerialIdle = 0x07;
constexpr std::uint8_t kMotor = 0x20;
constexpr std::uint8_t kTapeOut = 0x40; // high, it holds the input's latch set
constexpr std::uint8_t kTapeLatch = 0x80;
constexpr std::uint8_t kKeyboardInterrupts = 0x80; // in the PIO's control register

constexpr std::int64_t kKeyGap = kClockHz / 500;
constexpr int kSoundScale = 20'000;

// A program put straight into memory waits until BASIC is up. BASIC's pointers to it:
constexpr int kProgramWaitFrames = 150;
constexpr std::uint16_t kProgramStart = 0xFE1C;
constexpr std::uint16_t kProgramEnd = 0xFE1E;
constexpr std::uint16_t kVariables = 0xFE20;
constexpr std::size_t kProgramBlock = 253;
constexpr std::uint8_t kEndOfBlock = 0;
constexpr std::uint8_t kEndOfProgram = 1;

constexpr std::uint32_t kWhite = 0xFFFFFFFFU;
constexpr std::uint32_t kGreen = 0xFF33FF66U;
constexpr std::uint32_t kAmber = 0xFFFFB000U;

constexpr double kilohm(double value) { return value * 1e3; }
constexpr double microfarad(double value) { return value * 1e-6; }
constexpr double nanofarad(double value) { return value * 1e-9; }
constexpr double picofarad(double value) { return value * 1e-12; }

std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("Not an ABC 80 tape: a recording as WAV or CSW");
}

std::vector<std::uint8_t> need_firmware(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error("The ABC 80 needs its firmware " + id + ": see the firmware manager.");
  }
  return std::move(*data);
}

abc80::Video::Roms video_roms(const CoreCreateParams& params) {
  using abc80::Video;
  return {need_firmware(params, "abc80.hsync", Video::kHorizontalProm),
          need_firmware(params, "abc80.vsync", Video::kVerticalProm), need_firmware(params, "abc80.line", Video::kLineProm),
          need_firmware(params, "abc80.attribute", Video::kAttributeProm),
          need_firmware(params, "abc80.characters", Video::kCharacterRom)};
}

std::unique_ptr<LuxorDrives> make_drives(const CoreCreateParams& params) {
  const auto unit = LuxorDrives::unit_named(params.sync_settings.get_string("disk"));
  auto rom = unit ? LuxorDrives::find_rom("abc80", params) : std::vector<std::uint8_t>{};
  return std::make_unique<LuxorDrives>(unit, std::move(rom), kClockHz, "abc80-");
}

class Abc80;

struct Link {
  Abc80* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Abc80 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Abc80(const CoreCreateParams& params)
      : MachineBase("Luxor ABC 80", kClockHz, kFrameCycles), cpu_(Link{this}), keyboard_(controller_),
        cassette_({}, no_other_tapes, clock_, kClockHz), drives_(make_drives(params)),
        light_(cassette_, *drives_), program_slot_(
                                         {"program", "Program (straight into memory)", {"bac"}, false},
                                         [](std::span<const std::uint8_t> image, const std::string&) {
                                           if (image.size() < 2) {
                                             throw std::runtime_error("Not an ABC 80 program");
                                           }
                                         },
                                         [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                                           set_program(image, restored);
                                         }),
        picture_memory_(params.sync_settings.get_bool("tkn80") ? kCardMemorySize : kPictureSize, 0),
        video_(video_roms(params), picture_memory_), debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    card_ = sync.get_bool("tkn80");
    accelerate_ = sync.get_bool("accelerate_loaders");
    memory_card_ = sync.get_string("ram") == "32";
    ram_.resize(memory_card_ ? 2 * kBank : kBank);
    load_roms(params);
    wire_pio();
    fit_sound();

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    drives_->attach(bay_);
    bay_.attach(program_slot_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    picture_domain_.rebind(std::span<std::uint8_t>(picture_memory_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(light_);
    if (drives_->card() != nullptr) {
      offer<DriveActivity>(*drives_);
      offer<DiskInfo>(*drives_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    cassette_.sample(input);
    keyboard_.sample(input, clock_, kKeyGap);
    show_key();
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }

    video_.begin_frame();
    cpu_.SetNonMaskableInterrupt(true);
    run_until(kBlankingInterrupt);
    cpu_.SetNonMaskableInterrupt(false);
    run_until(kFrameCycles);
    video_.run_to(abc80::Video::kLines, 0);
    run_sound();
    catch_up_card();
    // The keyboard interrupts: with that allowed, the machine is looking at it whether a key goes down or not.
    polled_ = polled_ || ((pio_.control_read() & kKeyboardInterrupts) != 0 && cpu_.IFF1());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    using abc80::Video;
    // The 354 dots last as long as 436 square ones of a PAL picture.
    constexpr int kVirtualWidth = 436;
    return {video_.pixels(), video_.width(), Video::kHeight, video_.width(), kVirtualWidth, Video::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_output_scale(static_cast<int>(settings.get_int("volume")) * kSoundScale / 100);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    const std::string& colour = settings.get_string("colour");
    video_.set_colour(colour == "Green" ? kGreen : colour == "Amber" ? kAmber : kWhite);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("abc80", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync_vector("picture", picture_memory_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      archive.sync("motor", motor_);
      archive.sync("tape_level", tape_level_);
      archive.sync("tape_latch", tape_latch_);
      archive.sync("program_wait", program_wait_);
      cpu_.sync_state(archive);
      pio_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      keyboard_.sync_state(archive);
      video_.sync_state(archive);
      cassette_.sync_state(archive);
      drives_->sync_state(archive);
      program_slot_.sync_state(archive);
    });
  }

private:
  // ---- what is fitted ----
  void load_roms(const CoreCreateParams& params) {
    const auto& sync = params.sync_settings;
    const std::string version = sync.get_string("rom");
    // The second version changed one ROM only.
    const std::string base = version == "11273" ? "11273" : "9913";
    for (const std::string& id : {"abc80.basic0_" + base, "abc80.basic1_" + base, "abc80.basic2_" + base,
                                  "abc80.basic3_" + version}) {
      const auto part = need_firmware(params, id, kRomPart);
      rom_.insert(rom_.end(), part.begin(), part.end());
    }
    if (sync.get_bool("extended_basic")) {
      extended_basic_ = need_firmware(params, "abc80.abc80l", kExtendedBasicSize);
    }
    if (drives_->card() != nullptr) {
      dos_ = need_firmware(params, "abc80." + sync.get_string("dos"), kRomPart);
    }
    if (card_) {
      card_rom_ = need_firmware(params, "abc80.tkn80", kRomPart);
      card_view_ = version == "11273" ? 2 * kCardRomView : 0;
    }
  }

  void wire_pio() {
    pio_.in_pa = [this] {
      polled_ = true;
      return keyboard_.port();
    };
    pio_.in_pb = [this] { return port_b(); };
    pio_.out_pb = [this](std::uint8_t value) { write_port_b(value); };
    pio_.int_callback = [this](bool state) { cpu_.FlagI = state; };
  }

  void fit_sound() {
    sound_.set_host_clock(kClockHz);
    sound_.reset();
    sound_.noise_clock_res_w(kilohm(47));
    sound_.noise_filter_res_w(kilohm(330));
    sound_.noise_filter_cap_w(picofarad(390));
    sound_.decay_res_w(kilohm(47));
    sound_.attack_decay_cap_w(microfarad(10));
    sound_.attack_res_w(kilohm(2.2));
    sound_.amplitude_res_w(kilohm(33));
    sound_.feedback_res_w(kilohm(10));
    sound_.vco_voltage_w(0);
    sound_.vco_cap_w(nanofarad(10));
    sound_.vco_res_w(kilohm(100));
    sound_.pitch_voltage_w(0);
    sound_.slf_cap_w(microfarad(1));
    sound_.slf_res_w(kilohm(220));
    sound_.one_shot_cap_w(microfarad(0.1));
    sound_.one_shot_res_w(kilohm(330));
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(picture_memory_.begin(), picture_memory_.end(), std::uint8_t{0});
    program_wait_ = program_.empty() ? 0 : kProgramWaitFrames;
    keyboard_.reset();
    video_.power_on();
    write_sound(0);
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    pio_.reset();
    last_fetch_ = 0;
    vector_ = 0;
    tape_latch_ = true;
    motor_ = false;
    cassette_.motor(false);
    reset_card();
  }

  // ---- the processor ----
  void run_until(int cycle) {
    while (frame_cycle_ < cycle) {
      if (keyboard_.raise_strobe(clock_)) {
        show_key();
      }
      cpu_.ExecuteOne();
      advance_clock(1);
    }
  }

  void instruction_start(std::uint16_t pc) {
    if (!motor_ || !cassette_.playing()) {
      return;
    }
    look_at_tape();
    if (accelerate_) {
      Z80TapeSkip::delay_loop(cpu_, cassette_.deck(), {clock_, 1}, pc,
                              [this](std::uint16_t address) { return peek(address); });
    }
  }

  std::uint8_t fetch(std::uint16_t address) {
    const std::uint8_t opcode = peek(address);
    if (last_fetch_ == 0xED && opcode == 0x4D) {
      pio_.reti();
    }
    last_fetch_ = opcode;
    return opcode;
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < rom_.size()) {
      if (card_ && video_.wide() && (address & 0xDC00) == 0) {
        // the first quarter of the first and third ROMs is the card's while it shows 80 columns
        const std::size_t view = card_view_ + (address >= 0x2000 ? kCardRomView : 0);
        return card_rom_[view + (address & (kCardRomView - 1))];
      }
      return rom_[address];
    }
    if (address >= kInternal) {
      return ram_[static_cast<std::size_t>(address - kInternal)];
    }
    if (address >= kExpansion) {
      return memory_card_ ? ram_[kBank + static_cast<std::size_t>(address - kExpansion)] : 0xFF;
    }
    if (address >= kPicture) {
      return picture_memory_[picture_offset(address)];
    }
    if (address >= kDos && static_cast<std::size_t>(address - kDos) < dos_.size()) {
      return dos_[static_cast<std::size_t>(address - kDos)];
    }
    if (card_ && address >= kCardMemory && address < kDos) {
      return picture_memory_[static_cast<std::size_t>(address - kCardMemory)];
    }
    if (address >= kExtendedBasic && static_cast<std::size_t>(address - kExtendedBasic) < extended_basic_.size()) {
      return extended_basic_[static_cast<std::size_t>(address - kExtendedBasic)];
    }
    return 0xFF;
  }
  // The card shows the upper half of its memory where the machine's own was.
  [[nodiscard]] std::size_t picture_offset(std::uint16_t address) const {
    return picture_memory_.size() - kPictureSize + static_cast<std::size_t>(address - kPicture);
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kInternal) {
      ram_[static_cast<std::size_t>(address - kInternal)] = value;
    } else if (address >= kExpansion) {
      if (memory_card_) {
        ram_[kBank + static_cast<std::size_t>(address - kExpansion)] = value;
      }
    } else if (address >= kPicture) {
      picture_memory_[picture_offset(address)] = value;
    } else if (card_ && address >= kCardMemory && address < kDos) {
      picture_memory_[static_cast<std::size_t>(address - kCardMemory)] = value;
    }
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address < kExpansion) {
      draw_to_beam();
    }
    poke(address, value);
  }

  void draw_to_beam() { video_.run_to(frame_cycle_ / kLineCycles, (frame_cycle_ % kLineCycles) / kCellCycles); }

  // ---- ports ----
  std::uint8_t read_port(std::uint8_t port) {
    const auto low = static_cast<std::uint8_t>(port & kPortMask);
    if (low >= kPioPorts) {
      return pio_.read_alt(low & 3);
    }
    if (card_ && (low == kNarrow || low == kWide)) {
      draw_to_beam();
      video_.set_wide(low == kWide);
      return 0xFF;
    }
    devices::Luxor5521046* card = drives_->card();
    if (card == nullptr) {
      return 0xFF;
    }
    catch_up_card();
    switch (low) {
    case kBusData:
      return card->bus_input();
    case kBusSelect:
      return card->bus_status();
    case kBusReset:
      card->reset();
      return 0xFF;
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const auto low = static_cast<std::uint8_t>(port & kPortMask);
    if (low >= kPioPorts) {
      pio_.write_alt(low & 3, value);
      return;
    }
    if (low == kSoundLatch) {
      write_sound(value);
      return;
    }
    devices::Luxor5521046* card = drives_->card();
    if (card == nullptr) {
      return;
    }
    catch_up_card();
    switch (low) {
    case kBusData:
      card->bus_output(value);
      break;
    case kBusSelect:
      card->bus_select(value);
      break;
    case kBusCommand1:
      card->bus_command1();
      break;
    case kBusCommand3:
      card->bus_command3();
      break;
    default:
      break;
    }
  }

  void catch_up_card() {
    if (drives_->card() != nullptr) {
      drives_->card()->run_to(clock_);
    }
  }
  void reset_card() {
    if (drives_->card() != nullptr) {
      catch_up_card();
      drives_->card()->reset();
    }
  }

  void show_key() { pio_.port_a_write(keyboard_.port()); }

  // ---- the cassette ----
  [[nodiscard]] std::uint8_t port_b() const {
    return static_cast<std::uint8_t>(kSerialIdle | (tape_latch_ ? kTapeLatch : 0));
  }

  void write_port_b(std::uint8_t value) {
    const bool motor = (value & kMotor) != 0;
    if (motor != motor_) {
      motor_ = motor;
      cassette_.motor(motor);
    }
    cassette_.output((value & kTapeOut) == 0);
    if ((value & kTapeOut) != 0 && !tape_latch_) {
      tape_latch_ = true;
      pio_.port_b_write(port_b());
    }
  }

  // Either edge of the tape's signal clears the latch, which interrupts.
  void look_at_tape() {
    const bool level = cassette_.ear();
    if (level == tape_level_) {
      return;
    }
    tape_level_ = level;
    if (!accelerate_) {
      tape_sound_.set_level(synth_, sound_time(), level);
    }
    if (tape_latch_) {
      tape_latch_ = false;
      pio_.port_b_write(port_b());
    }
  }

  // ---- the sound ----
  void run_sound() {
    sound_.run_to(static_cast<std::uint64_t>(clock_), static_cast<std::uint64_t>(clock_ - frame_cycle_), synth_);
  }

  void write_sound(std::uint8_t value) {
    run_sound();
    const auto bit = [value](int number) { return (value >> number) & 1; };
    constexpr double kHighVoltage = 2.5;
    sound_.enable_w(bit(0) == 0 ? 1 : 0);
    sound_.vco_voltage_w(bit(1) != 0 ? kHighVoltage : 0.0);
    sound_.vco_w(bit(2));
    sound_.mixer_b_w(bit(3));
    sound_.mixer_a_w(bit(4));
    sound_.mixer_c_w(bit(5));
    sound_.envelope_2_w(bit(6));
    sound_.envelope_1_w(bit(7));
  }

  // ---- a program put straight into memory ----
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    program_.assign(image.begin(), image.end());
    if (!restored) {
      program_wait_ =
          program_.empty() ? 0 : static_cast<int>(std::max<std::int64_t>(1, kProgramWaitFrames - clock_ / kFrameCycles));
    }
  }

  // A program file is blocks of 253 bytes, the first with a type byte before it. A line begins with its length and is
  // never split; a length of 0 ends the block, whose rest is left over from others, and 1 the program.
  void load_program() {
    auto address = static_cast<std::uint16_t>(peek(kProgramStart) | (peek(kProgramStart + 1) << 8));
    bool ended = false;
    for (std::size_t block = 0; !ended && block < program_.size(); block += kProgramBlock) {
      const std::size_t end = std::min(block + kProgramBlock, program_.size());
      std::size_t position = block == 0 ? 1 : block;
      while (position < end) {
        const std::uint8_t length = program_[position];
        ended = length == kEndOfProgram;
        if (length == kEndOfBlock || ended || position + length > end) {
          break;
        }
        for (std::size_t index = 0; index < length; ++index) {
          poke(address, program_[position + index]);
          ++address;
        }
        position += length;
      }
    }
    poke(address, kEndOfProgram);
    poke_word(kProgramEnd, address);
    poke_word(kVariables, static_cast<std::uint16_t>(address + 1));
  }
  void poke_word(std::uint16_t address, std::uint16_t value) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
    poke(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"abc80"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return keyboard_.upper_case() ? std::vector<std::string>{"Key Upper Case"} : std::vector<std::string>{};
  }

  Cpu cpu_;
  devices::Z80Pio pio_;
  devices::Sn76477 sound_{kAudioSampleRate};
  devices::OneBitBeeper tape_sound_{"tape"};
  abc80::Keyboard keyboard_;
  Cassette cassette_;
  std::unique_ptr<LuxorDrives> drives_;
  TapeAndLuxorLight light_;
  ImageSlot program_slot_;
  SlotBay bay_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> extended_basic_;
  std::vector<std::uint8_t> dos_;
  std::vector<std::uint8_t> card_rom_;
  std::vector<std::uint8_t> ram_; // the machine's own, then the memory card's
  std::vector<std::uint8_t> picture_memory_;
  abc80::Video video_;

  std::vector<std::uint8_t> program_;
  int program_wait_ = 0; // frames until it goes into memory

  bool card_ = false;         // the TKN80
  bool memory_card_ = false;
  bool accelerate_ = true;
  std::size_t card_view_ = 0; // which of its two pairs of ROM quarters
  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = 0;
  bool motor_ = false;
  bool tape_level_ = false;
  bool tape_latch_ = true;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain picture_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kCardMemory) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kCardMemory) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }
void Link::IRQACKCallback() { machine_->vector_ = machine_->pio_.acknowledge(); }

class Abc80Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "Luxor ");
    const auto with_drives = [&](LuxorDrives::Unit unit, const char* label, const char* description) {
      const std::string name = LuxorDrives::unit_name(unit);
      presets.push_back({"abc80-" + name, label, description, {{"model", std::string("abc80")}, {"disk", name}}});
    };
    with_drives(LuxorDrives::Unit::Abc830, "Luxor ABC 80 with ABC 830 drives", "Two 5.25-inch drives of 160K, with DOS");
    with_drives(LuxorDrives::Unit::Abc832, "Luxor ABC 80 with ABC 832 drives", "Two 5.25-inch drives of 640K, with DOS");
    with_drives(LuxorDrives::Unit::Abc838, "Luxor ABC 80 with ABC 838 drives", "Two 8-inch drives of 1 MB, with DOS");
    presets.push_back({"abc80-tkn80",
                       "Luxor ABC 80 with the TKN80 card",
                       "80 columns, with ABC 830 drives",
                       {{"model", std::string("abc80")}, {"disk", std::string("abc830")}, {"tkn80", true}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"abc80",
                                "",
                                "ABC 80",
                                "Luxor ABC 80",
                                "Vitrine contributors",
                                "The Luxor ABC 80, Sweden's home, school and office computer: a Z80 with a fast BASIC, "
                                "Swedish letters, block graphics, an SN76477 sound chip, tape and disk.",
                                "Luxor",
                                1978};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3 MHz", "discrete logic and SN74S263, 40x24 characters", "Texas Instruments SN76477", "32K",
         "cassette, floppy disk (Luxor ABC 830, 832, 838)"},
    };
    return kParts;
  }

  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "abc80", {{"abc80", "ABC 80"}});
      schema.add_enum("ram", "Memory", "16K inside, and 16K more on a card.", "32", {{"16", "16K"}, {"32", "32K"}});
      schema.add_enum("rom", "BASIC version", "The number the machine's checksum program prints for its ROMs.", "9913",
                      {{"9913", "9913"}, {"10042", "10042"}, {"11273", "11273"}});
      schema.add_enum("disk", "Disk drives", "Luxor's unit of two drives on the ABC bus.", "none",
                      {{"none", "None"},
                       {"abc830", "ABC 830 (160K)"},
                       {"abc832", "ABC 832 (640K)"},
                       {"abc838", "ABC 838 (8-inch, 1 MB)"}});
      schema.add_enum("dos", "DOS (with disk drives)", "The ROM at &6000 that adds the disks to BASIC.", "ufd20",
                      {{"ufd20", "UFD-DOS 20"}, {"dosdd80", "ABC-DOS DD"}, {"abcdos", "ABC-DOS"}});
      schema.add_bool("extended_basic", "Extended BASIC", "The ABC 80 L's 2K ROM at &5000.", false);
      schema.add_bool("tkn80", "TKN80 card", "80 columns: a card with 2K of picture memory and changed ROMs.", false);
      schema.add_bool("accelerate_loaders", "Accelerate loaders",
                      "The waits between a tape's edges are cut short; every bit is still read from the signal and the "
                      "memory loaded is identical. Off, tapes load in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The SN76477.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal, heard while a tape loads in real time.", 10,
                     0, 100);
      schema.add_enum("colour", "Picture", "The monitor's phosphor. Luxor's own was white.", "White",
                      {{"White", "White"}, {"Green", "Green"}, {"Amber", "Amber"}});
      return schema;
    }();
    return kSettings;
  }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      using abc80::Video;
      struct File {
        const char* id;
        const char* label;
        std::uint64_t size;
        const char* sha1;
        bool required;
      };
      constexpr std::array<File, 18> kFiles = {{
          {"abc80.basic0_9913", "ABC 80 BASIC 9913, &0000", kRomPart, "9883396edd334835a844dcaa792d29599a8c67b9", true},
          {"abc80.basic1_9913", "ABC 80 BASIC 9913, &1000", kRomPart, "30968054bba7c2aecb4d54864b75a446c1b8fdb1", true},
          {"abc80.basic2_9913", "ABC 80 BASIC 9913, &2000", kRomPart, "5df45909c2c4296e5701c6c99dfaa9b10b3a729b", true},
          {"abc80.basic3_9913", "ABC 80 BASIC 9913, &3000", kRomPart, "28b6cf7f5a4f81e017c2af091c3719657f981710", true},
          {"abc80.basic3_10042", "ABC 80 BASIC 10042, &3000", kRomPart, "4262137cff9dfc82c5bd5727994ed5f9b7d22395",
           false},
          {"abc80.basic0_11273", "ABC 80 BASIC 11273, &0000", kRomPart, "9aee1d085122f4537c3e6ecdab9d799bd429ef52",
           false},
          {"abc80.basic1_11273", "ABC 80 BASIC 11273, &1000", kRomPart, "f7719f3af9173601a2aa23ae38ae00de1a387ad8",
           false},
          {"abc80.basic2_11273", "ABC 80 BASIC 11273, &2000", kRomPart, "3e5017e8cacad1f13215242f1bbd89d1d3eee131",
           false},
          {"abc80.basic3_11273", "ABC 80 BASIC 11273, &3000", kRomPart, "181db748cef22cdcccd311a60aa6189c85343db7",
           false},
          {"abc80.hsync", "ABC 80 horizontal PROM (K5)", Video::kHorizontalProm,
           "63e718a39537f37286ea183e6469808c271dbfa5", true},
          {"abc80.vsync", "ABC 80 vertical PROM (K2)", Video::kVerticalProm,
           "bcc1c4fafe68b3500b03de785ca32abd63cea252", true},
          {"abc80.attribute", "ABC 80 attribute PROM (J3)", Video::kAttributeProm,
           "2d3bdf2d3a2a88ddb1c0c637967e1b2b9541a928", true},
          {"abc80.line", "ABC 80 line PROM (K1)", Video::kLineProm, "96f37b0ca65aa8af4242bad38124f410b7f657fe", true},
          {"abc80.characters", "ABC 80 character generator (SN74S263)", Video::kCharacterRom,
           "354783c8f2865f73dc55918c9810c66f3aca751f", true},
          {"abc80.ufd20", "ABC 80 UFD-DOS 20", kRomPart, "403997a06cf6495b8fa13dc74eff6a64ef7aa53e", false},
          {"abc80.dosdd80", "ABC 80 ABC-DOS DD", kRomPart, "ae462633f3a9c142bb029beb14749a84681377fa", false},
          {"abc80.abcdos", "ABC 80 ABC-DOS", kRomPart, "a6b3a9587714f8db807c05bee6c71c0684363744", false},
          {"abc80.tkn80", "TKN80 card ROM", kRomPart, "b0263c65db39667a6fe62e61f73fe591ea10f14b", false},
      }};
      std::vector<FirmwareRequirement> list;
      for (const File& file : kFiles) {
        list.push_back({file.id, file.label, file.required, {{file.sha1, file.size, file.label}}});
      }
      list.push_back({"abc80.abc80l",
                      "ABC 80 L extended BASIC",
                      false,
                      {{"07ffbc1e9374e232f0dd9ff7ca49dd87aef6e915", kExtendedBasicSize, "ABC 80 L extended BASIC 3.0"}}});
      list.push_back(LuxorDrives::firmware("abc80", false));
      return list;
    }();
    return kFirmware;
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return abc80::Keyboard::bindings();
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Abc80>(params);
  }
};

} // namespace

const emu::CoreFactory& abc80_factory() {
  static const Abc80Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
