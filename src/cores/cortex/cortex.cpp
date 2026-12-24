// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Powertran Cortex (Powertran Cybernetics with Electronics Today International, Andover, 1982): a TMS9995 kit
// designed by three engineers of Texas Instruments, with TI's chips for nearly everything.
//
//   &0000  the ROM, 24K, until a program turns it off, and RAM under it, which writes always reach
//   &8000  RAM, 28K
//   &F000  the processor's own memory
//   &F100  where the memory mapper's registers go, &F120 the video chip, &F140 the floppy controller
//
// The rest is bits of the processor's serial I/O bus, the CRU:
//   0      flags and the keyboard's code to read, controls to write
//   &40    a TMS9902 for the RS232 port, &C0 another for the cassette, &E0 the TMS9911 that moves the disks' data
//   &400   the Centronics port
//
// From the circuits in Electronics Today International, November 1982 to January 1983, and the source of the machine's
// ROM, both at powertrancortex.com; the keyboard's contacts are documented by MAME's driver. See docs/cortex.md.

#include "cores/cortex/cortex.h"

#include "cores/cortex/disk_unit.h"
#include "cores/cortex/keyboard.h"
#include "cores/cortex/tape_modem.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/tutor/tms9995_debug.h"
#include "devices/cpu/tms9900/tms9995.h"
#include "devices/io/kr2376/kr2376.h"
#include "devices/io/tms9902/tms9902.h"
#include "devices/io/tms9911/tms9911.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"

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
using devices::Tms9918;

constexpr int kClockHz = 3'000'000; // the processor's cycles, and what its CLKOUT gives the UARTs
// The TMS9929's 5.34375 MHz dots, 57 for each 32 of those: a frame of 313 lines is a whole number.
constexpr int kDotsPerCycles = 57;
constexpr int kCyclesPerDots = 32;
constexpr int kFrameCycles = 313 * Tms9918::kLineDots * kCyclesPerDots / kDotsPerCycles;
constexpr int kServiceCycles = 32; // how often the devices are brought up to date
constexpr int kOscillatorCycles = kClockHz / cortex::TapeModem::kOscillatorHz;

constexpr std::size_t kRomSpace = 0x8000;
constexpr std::size_t kEpromSize = 0x2000;
constexpr std::uint16_t kRamEnd = 0xF000;
constexpr std::uint16_t kMapper = 0xF100;
constexpr std::uint16_t kVideoData = 0xF120;
constexpr std::uint16_t kVideoControl = 0xF121;
constexpr std::uint16_t kDisk = 0xF140;
constexpr std::uint8_t kOpenBus = 0xFF;

// The keyboard's ninth line: what doesn't go through the encoder.
constexpr std::size_t kOtherKeys = 8;
constexpr std::uint32_t kShiftKey = 0x01;
constexpr std::uint32_t kControlKey = 0x02;
constexpr std::uint32_t kCapsKey = 0x04;
constexpr std::uint32_t kGraphKey = 0x08;
constexpr std::uint32_t kRepeatKey = 0x10;

struct Eprom {
  const char* firmware;
  const char* label;
  const char* sha1;
};
struct RomSet {
  const char* id;
  const char* label;
  std::array<Eprom, 3> eproms; // from &0000; a socket may be empty
};
constexpr std::array<RomSet, 2> kRomSets = {{
    {"basic",
     "Cortex BASIC 1.1",
     {{{"cortex.basic1", "Cortex BASIC, IC47", "340829dcb7a65f2e830fd5aff82a312e3ed7918f"},
       {"cortex.basic2", "Cortex BASIC, IC46", "00a42fe556d4ffe1f85b2ce369f544b07fbd06d9"},
       {"cortex.basic3", "Cortex BASIC, IC45", "4e20c3f0b7546b803da4805cd3b8616f96c3d923"}}}},
    {"forth",
     "Cortex FIG-Forth",
     {{{"cortex.forth1", "Cortex FIG-Forth, IC47", "0dcc7404c38aa0ae913101eb0aa98da82104b5d4"},
       {"cortex.forth2", "Cortex FIG-Forth, IC46", "0f1680e941ef60bb9bde9a4b843b78f30dff3202"},
       {nullptr, nullptr, nullptr}}}},
}};

const RomSet& rom_set(std::string_view id) {
  const auto found = std::ranges::find_if(kRomSets, [&](const RomSet& set) { return id == set.id; });
  return found != kRomSets.end() ? *found : kRomSets.front();
}

std::vector<devices::TapeBlock> no_tape_format(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("not a tape recording: the Cortex takes WAV and CSW files");
}

class Cortex;

struct Link {
  Cortex* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool cru_read(int bit);
  void cru_write(int bit, bool level);
  void external(int /*opcode*/) {} // CKON and CKOF turn the memory mapper on and off, which few machines had
};
using Cpu = devices::Tms9995<Link>;

class Cortex final : public MachineBase, private OnScreenKeyboard, private Printer, private devices::Tms9909::Dma {
  friend struct Link;

public:
  explicit Cortex(const CoreCreateParams& params)
      : MachineBase("Powertran Cortex", kClockHz, kFrameCycles), link_{this}, cpu_(link_),
        video_(Tms9918::Model::Tms9929A), keyboard_(controller_, cortex::keyboard_rows()),
        cassette_({}, no_tape_format, clock_, kClockHz), modem_(kClockHz), disks_(*this, kClockHz),
        double_density_boot_(params.sync_settings.get_string("boot_density") != "single"),
        debug_(
            cpu_, clock_, [this](std::uint16_t address) { return peek(address); },
            [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_firmware(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    disks_.attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printed_.clear();
    parallel_.begin_frame();
    keyboard_.sample(input);
    cassette_.sample(input);
    sample_keys();
    while (frame_cycle_ < kFrameCycles) {
      debug_.instruction();
      advance_clock(cpu_.step());
      if (clock_ >= next_service_) {
        service();
      }
    }
    video_.run_to(dot_of(clock_ - frame_cycle_ + kFrameCycles));
    collect_printing();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Tms9918::kVisibleWidth;
    const int height = video_.visible_lines();
    return {video_.pixels(), kWidth, height, kWidth, kWidth * 4 / 3, height};
  }

  void put_settings(const SettingsValues& settings) override {
    bell_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    video_.set_palette(settings.get_string("palette") == "datasheet" ? Tms9918::Palette::Datasheet
                                                                     : Tms9918::Palette::Memu);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("cortex", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("mapper", std::span(mapper_));
      archive.sync("controls", controls_);
      archive.sync("centronics", centronics_);
      archive.sync("next_service", next_service_);
      archive.sync("next_oscillation", next_oscillation_);
      archive.sync("caps_locked", caps_locked_);
      archive.sync("caps_held", caps_held_);
      archive.sync("strobe", strobe_);
      archive.sync("key_waiting", key_waiting_);
      archive.sync("key", key_);
      archive.sync("graph", graph_);
      archive.sync("repeat_frames", repeat_frames_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      encoder_.sync_state(archive);
      serial_.sync_state(archive);
      tape_uart_.sync_state(archive);
      modem_.sync_state(archive);
      dma_.sync_state(archive);
      disks_.sync_state(archive);
      cassette_.sync_state(archive);
      parallel_.sync_state(archive);
      bell_.sync_state(archive);
      tape_sound_.sync_state(archive);
    });
  }

private:
  // What the output bits of the first slot do. All are 0 after a reset.
  static constexpr std::uint8_t kKeyAcknowledge = 0x02; // while 0, no key
  static constexpr std::uint8_t kRomOff = 0x20;
  static constexpr std::uint8_t kBell = 0x40;

  void load_firmware(const CoreCreateParams& params) {
    rom_.fill(kOpenBus);
    std::size_t at = 0;
    for (const Eprom& eprom : rom_set(params.sync_settings.get_string("rom")).eproms) {
      if (eprom.firmware == nullptr) {
        continue;
      }
      const auto image = params.firmware ? params.firmware(eprom.firmware) : std::nullopt;
      if (!image || image->size() != kEpromSize) {
        throw std::runtime_error(std::string("The Powertran Cortex needs its firmware (") + eprom.firmware +
                                 "): see the firmware manager.");
      }
      std::ranges::copy(*image, rom_.begin() + static_cast<std::ptrdiff_t>(at));
      at += kEpromSize;
    }
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(disks_);
    offer<Printer>(*this);
    offer_debugger(debug_);
    vram_domain_.rebind(std::span<std::uint8_t>(video_.vram()));
    own_domain_.rebind(cpu_.memory());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(vram_domain_);
    add_domain(own_domain_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    mapper_.fill(0);
    std::ranges::fill(cpu_.memory(), std::uint8_t{0});
    video_.power_on();
    serial_.set_data_set_ready(true); // a printer is always there
    tape_uart_.set_data_set_ready(true);
    caps_locked_ = true; // BASIC knows only capitals
    caps_held_ = false;
    reset_line();
  }
  void reset_line() override {
    controls_ = 0;
    video_.reset();
    serial_.reset();
    tape_uart_.reset();
    dma_.reset();
    disks_.reset();
    encoder_.reset();
    strobe_ = false;
    key_waiting_ = false;
    repeat_frames_ = 0;
    cassette_.motor(false);
    set_bell(false);
    cpu_.reset();
    next_service_ = clock_;
    next_oscillation_ = clock_;
  }

  // ---- time ----
  static std::int64_t dot_of(std::int64_t clock) { return clock * kDotsPerCycles / kCyclesPerDots; }
  // Within an instruction.
  [[nodiscard]] std::int64_t dot() const { return dot_of(clock_ + cpu_.elapsed()); }

  void service() {
    next_service_ = clock_ + kServiceCycles;
    video_.run_to(dot_of(clock_));
    serial_.advance(clock_);
    tape_uart_.advance(clock_);
    while (next_oscillation_ <= clock_) {
      next_oscillation_ += kOscillatorCycles;
      modem_.oscillate(tape_uart_.output());
      cassette_.output(modem_.record());
      set_bell((controls_ & kBell) != 0 && modem_.tone());
    }
    if (cassette_.playing()) {
      const bool level = cassette_.ear();
      tape_uart_.set_input(modem_.playback(level, clock_));
      tape_sound_.set_level(synth_, sound_time(), level);
    } else {
      modem_.silence();
      tape_uart_.set_input(true);
    }
    disks_.catch_up(clock_);
    update_interrupts();
  }

  void update_interrupts() {
    cpu_.set_interrupt1(video_.interrupt());
    cpu_.set_interrupt4(key_waiting_ || disks_.controller().interrupt() || serial_.interrupt() ||
                        tape_uart_.interrupt());
  }

  void set_bell(bool level) { bell_.set_level(synth_, sound_time(), level); }

  // ---- the keyboard ----
  void sample_keys() {
    constexpr int kRepeatFrames = 5; // a guess: the circuit's rate isn't given
    const std::uint32_t others = keyboard_.line(kOtherKeys);
    const bool caps = (others & kCapsKey) != 0;
    if (caps && !caps_held_) {
      caps_locked_ = !caps_locked_;
    }
    caps_held_ = caps;
    graph_ = (others & kGraphKey) != 0;

    std::array<std::uint32_t, devices::Kr2376::kLines> lines{};
    for (std::size_t index = 0; index < lines.size(); ++index) {
      lines[index] = keyboard_.line(index);
    }
    const std::uint8_t before = encoder_.code();
    encoder_.scan(lines, (others & kShiftKey) != 0, (others & kControlKey) != 0, clock_, 0);
    const bool strobe = encoder_.strobe(clock_);
    const bool another = strobe && encoder_.code() != before;
    const bool repeating = strobe && (others & kRepeatKey) != 0;
    repeat_frames_ = repeating ? repeat_frames_ + 1 : 0;
    if ((strobe && !strobe_) || another || repeat_frames_ >= kRepeatFrames) {
      repeat_frames_ = 0;
      key_typed();
    }
    strobe_ = strobe;
  }

  // The encoder's top bit takes the place of bit 5 while Caps Lock is on, which makes small letters capitals.
  void key_typed() {
    constexpr int kKept = 0x5F;
    const int code = encoder_.code();
    const int case_bit = code >> (caps_locked_ ? 7 : 5) & 1;
    key_ = static_cast<std::uint8_t>((code & kKept) | case_bit << 5);
    key_waiting_ = (controls_ & kKeyAcknowledge) != 0;
    update_interrupts();
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (devices::Tms9995State::on_chip(address)) {
      return cpu_.peek_on_chip(address);
    }
    if (address < kRomSpace && (controls_ & kRomOff) == 0) {
      return rom_[address];
    }
    if (address < kRamEnd) {
      return ram_[address];
    }
    if (address >= kMapper && address < kMapper + mapper_.size()) {
      return mapper_[address - kMapper];
    }
    return kOpenBus;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (devices::Tms9995State::on_chip(address)) {
      cpu_.poke_on_chip(address, value);
    } else if (address < kRamEnd) {
      ram_[address] = value;
    } else if (address >= kMapper && address < kMapper + mapper_.size()) {
      mapper_[address - kMapper] = value;
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (address < kRamEnd) {
      debug_.ram_access(address, false);
      return peek(address);
    }
    if (address == kVideoData) {
      return video_.read_data(dot());
    }
    if (address == kVideoControl) {
      const std::uint8_t status = video_.read_status(dot());
      update_interrupts();
      return status;
    }
    if (is_disk(address)) {
      disks_.catch_up(clock_);
      return disks_.controller().read(address & 7);
    }
    return peek(address);
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kRamEnd) {
      debug_.ram_access(address, true);
      ram_[address] = value;
    } else if (address == kVideoData) {
      video_.write_data(value, dot());
    } else if (address == kVideoControl) {
      video_.write_control(value, dot());
    } else if (is_disk(address)) {
      disks_.catch_up(clock_);
      disks_.controller().write(address & 7, value);
      update_interrupts();
    } else {
      poke(address, value);
    }
  }
  static bool is_disk(std::uint16_t address) { return address >= kDisk && address < kDisk + 8; }

  // ---- the serial I/O bus ----
  // On the board, slots of 32 bits.
  static constexpr int kFlagsSlot = 0;
  static constexpr int kSerialSlot = 2;
  static constexpr int kTapeSlot = 6;
  static constexpr int kDmaSlot = 7;
  static constexpr int kOnBoard = 0x100;
  static constexpr int kCentronics = 0x400;

  bool cru_read(int bit) {
    constexpr int kBusy = kCentronics + 9;
    if (bit >= kOnBoard) {
      return bit != kBusy; // the printer is ready, and nothing else is there
    }
    const int in_slot = bit & 31;
    switch (bit >> 5) {
    case kFlagsSlot:
      return read_flag(in_slot);
    case kSerialSlot:
      serial_.advance(clock_);
      return serial_.read(in_slot);
    case kTapeSlot:
      tape_uart_.advance(clock_);
      return tape_uart_.read(in_slot);
    case kDmaSlot:
      return dma_.read(in_slot);
    default:
      return true;
    }
  }

  bool read_flag(int bit) {
    constexpr int kKeyboardData = 8;
    bit &= 15;
    if (bit >= kKeyboardData) {
      polled_ = true;
      const int code = key_ | (graph_ ? 0x80 : 0);
      return (code >> (bit - kKeyboardData) & 1) != 0;
    }
    switch (bit) {
    case 0:
      return strobe_;
    case 2:
      return false; // the first drive's size: 5.25 inches
    case 3:
      return double_density_boot_;
    case 4:
      disks_.catch_up(clock_);
      return !disks_.controller().interrupt();
    case 5:
      polled_ = true;
      return !key_waiting_;
    case 6:
      return !video_.interrupt();
    default:
      return true;
    }
  }

  void cru_write(int bit, bool level) {
    if (bit >= kOnBoard) {
      write_centronics(bit - kCentronics, level);
      return;
    }
    const int in_slot = bit & 31;
    switch (bit >> 5) {
    case kFlagsSlot:
      write_control(in_slot & 15, level);
      break;
    case kSerialSlot:
      serial_.advance(clock_);
      serial_.write(in_slot, level);
      break;
    case kTapeSlot:
      tape_uart_.advance(clock_);
      tape_uart_.write(in_slot, level);
      cassette_.motor(tape_uart_.request_to_send());
      break;
    case kDmaSlot:
      disks_.catch_up(clock_);
      dma_.write(in_slot, level);
      break;
    default:
      break;
    }
    update_interrupts();
  }

  void write_control(int bit, bool level) {
    if (bit > 7) {
      return;
    }
    const int mask = 1 << bit;
    controls_ = static_cast<std::uint8_t>(level ? controls_ | mask : controls_ & ~mask);
    if ((controls_ & kKeyAcknowledge) == 0) {
      key_waiting_ = false;
    }
  }

  void write_centronics(int bit, bool level) {
    constexpr int kStrobe = 8;
    if (bit >= 0 && bit < kStrobe) {
      const int mask = 1 << bit;
      centronics_ = static_cast<std::uint8_t>(level ? centronics_ | mask : centronics_ & ~mask);
      parallel_.data(centronics_);
    } else if (bit == kStrobe) {
      parallel_.strobe(level);
    }
  }

  // ---- devices::Tms9909::Dma, through the TMS9911's second channel ----
  bool to_memory(std::uint8_t value) override {
    const auto transfer = dma_.request(1);
    if (!transfer) {
      return false;
    }
    if (transfer->address < kRamEnd) {
      ram_[transfer->address] = value;
    }
    return true;
  }
  std::optional<std::uint8_t> from_memory() override {
    const auto transfer = dma_.request(1);
    if (!transfer) {
      return std::nullopt;
    }
    return devices::Tms9995State::on_chip(transfer->address) ? kOpenBus : peek(transfer->address);
  }

  // ---- services ----
  void collect_printing() {
    const auto parallel = parallel_.printed();
    const auto serial = serial_.take_sent();
    printed_.insert(printed_.end(), parallel.begin(), parallel.end());
    printed_.insert(printed_.end(), serial.begin(), serial.end());
  }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"cortex"}; }

  Link link_;
  Cpu cpu_;
  Tms9918 video_;
  MatrixKeyboard keyboard_;
  devices::Kr2376 encoder_{devices::Kr2376::Variant::Standard};
  devices::Tms9902 serial_;
  devices::Tms9902 tape_uart_;
  devices::Tms9911 dma_;
  Cassette cassette_;
  cortex::TapeModem modem_;
  cortex::DiskUnit disks_;
  SlotBay bay_;
  ParallelPrinter parallel_;
  std::vector<std::uint8_t> printed_;
  devices::OneBitBeeper bell_{"bell"};
  devices::OneBitBeeper tape_sound_{"tape"};

  std::array<std::uint8_t, kRomSpace> rom_{};
  std::array<std::uint8_t, kRamEnd> ram_{};
  std::array<std::uint8_t, 0x20> mapper_{};
  bool double_density_boot_;
  std::uint8_t controls_ = 0;
  std::uint8_t centronics_ = 0;
  std::int64_t next_service_ = 0;
  std::int64_t next_oscillation_ = 0;

  bool caps_locked_ = true;
  bool caps_held_ = false;
  bool strobe_ = false;
  bool key_waiting_ = false;
  bool graph_ = false;
  std::uint8_t key_ = 0;
  int repeat_frames_ = 0;

  tutor::Tms9995Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain vram_domain_{"Video RAM", {}};
  ByteSpanDomain own_domain_{"CPU RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
bool Link::cru_read(int bit) { return machine_->cru_read(bit); }
void Link::cru_write(int bit, bool level) { machine_->cru_write(bit, level); }

class CortexFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"cortex",
                                "",
                                "Powertran Cortex",
                                "Powertran Cortex",
                                "Vitrine contributors",
                                "The British 16-bit kit computer of Electronics Today International, with Texas "
                                "Instruments' TMS9995 and its disk systems, CDOS and MDEX.",
                                "Powertran",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"cortex", "TI TMS9995, 12 MHz", "TI TMS9929A, 256x192, 16 colours, sprites", "Bell", "64K, 16K video",
         "5.25-inch disks (TMS9909), cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "cortex", {{"cortex", "Powertran Cortex"}});
      std::vector<SettingOption> sets;
      for (const RomSet& set : kRomSets) {
        sets.push_back({set.id, set.label});
      }
      schema.add_enum("rom", "ROM", "What the machine starts.", "basic", std::move(sets));
      schema.add_enum("boot_density", "Boot disk's density",
                      "A link on the board that tells BASIC's BOOT command what disk to expect.", "double",
                      {{"single", "Single (FM)"}, {"double", "Double (MFM)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Bell volume", "The board's buzzer.", 60, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette as it plays.", 20, 0, 100);
      schema.add_enum("palette", "Palette", "How the video chip's colours are shown.", "measured",
                      {{"measured", "As measured"}, {"datasheet", "TI's data sheet"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomSet& set : kRomSets) {
        for (const Eprom& eprom : set.eproms) {
          if (eprom.firmware != nullptr) {
            const bool required = &set == &kRomSets.front();
            list.push_back({eprom.firmware, eprom.label, required, {{eprom.sha1, kEpromSize, eprom.label}}});
          }
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(cortex::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Cortex>(params);
  }
};

} // namespace

const emu::CoreFactory& cortex_factory() {
  static const CortexFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
