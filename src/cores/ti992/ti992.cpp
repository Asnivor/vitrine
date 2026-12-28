// SPDX-License-Identifier: GPL-2.0-or-later AND LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Raphael Nabet, Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/mame/ti/ti99_2.cpp and src/devices/bus/ti99/internal/992board.cpp (the memory map, the wait,
// and
//   the serial bus's switches)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Texas Instruments' TI-99/2 (1983), a TI-99/4A cut down to compete with the Sinclair ZX81: a TMS9995, 4K of RAM, BASIC
// and a black and white picture that takes the processor's time. It was announced but never sold. See docs/ti992.md.

#include "cores/ti992/ti992.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/ti99/cassette.h"
#include "cores/ti992/keyboard.h"
#include "cores/ti992/picture.h"
#include "cores/ti998/slots.h"
#include "cores/tutor/tms9995_debug.h"
#include "devices/bus/hexbus/hexbus.h"
#include "devices/cpu/tms9900/tms9995.h"
#include "devices/storage/drives/hx5102/hx5102.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using ti992::Picture;

constexpr int kTwiceDotHz = 10'738'635;         // the crystal
constexpr int kClockHz = (kTwiceDotHz + 1) / 4; // the processor's cycles
constexpr std::int64_t kTapeHz = 3'000'000;     // the recorder's time, the TI-99/4A's
constexpr int kFrameCycles = Picture::kLines * Picture::kLineCycles;

constexpr std::size_t kRomBytes = 0x2000;
constexpr std::size_t kMaxRoms = 4;
constexpr std::size_t kRamBytes = 0x9000; // its own 4K below F000h, and 32K more under it on a card

struct RomFile {
  const char* id;
  const char* label;
  const char* sha1;
};
// The three of the first version, and the four of the second, whose last is another page for 4000h.
constexpr std::array<RomFile, 3> kRoms24{{
    {"ti992.24k_0", "TI-99/2 24K ROM 0", "71d9048fed0317cfcc4cd966dcbc3bc163080cf9"},
    {"ti992.24k_1", "TI-99/2 24K ROM 1", "931931d61732bacdab1da227c01b8045ca860f0b"},
    {"ti992.24k_2", "TI-99/2 24K ROM 2", "91624a16aa2c62c7ebc23128308709efdebddca3"},
}};
constexpr std::array<RomFile, 4> kRoms32{{
    {"ti992.32k_0", "TI-99/2 32K ROM 0", "ef2e0c5f0492d7d024ebfe3fad29c2b57ea849e1"},
    {"ti992.32k_1", "TI-99/2 32K ROM 1", "32ed98481998be295e637eaa2117337cfa4a7984"},
    {"ti992.32k_2", "TI-99/2 32K ROM 2", "d43e0952538e66e2cedc307b71b65cb388cbe8e3"},
    {"ti992.32k_3", "TI-99/2 32K ROM 3", "e01892b1b110d7d592a7e7f1f39f9f46ea0818db"},
}};

bool is_24k(const CoreCreateParams& params) { return params.sync_settings.get_string("model") == "24k"; }

class Ti992;

struct Link {
  Ti992* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool cru_read(int bit);
  void cru_write(int bit, bool level);
  void external(int /*opcode*/) {}
};
using Cpu = devices::Tms9995<Link>;

class Ti992 final : public MachineBase, private devices::Hexbus::Listener {
  friend struct Link;

public:
  explicit Ti992(const CoreCreateParams& params)
      : MachineBase("TI-99/2", kClockHz, kFrameCycles), link_{this}, cpu_(link_), banked_(!is_24k(params)),
        ram_start_(params.sync_settings.get_string("memory") == "36K" ? 0x6000 : 0xE000),
        picture_(is_24k(params) ? 0x70 : 0x7F), keyboard_(controller_, ti992::keyboard_rows()), tape_(recorder_),
        debug_(
            cpu_, clock_, [this](std::uint16_t address) { return peek(address); },
            [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(ram_).subspan(ram_start_ - kRamStart)),
        rom_domain_("ROM", std::span(rom_), false) {
    if (banked_) {
      load_roms(params, kRoms32);
    } else {
      load_roms(params, kRoms24);
    }
    hexbus_.connect(kOwnPlace, *this);
    if (params.sync_settings.get_string("disk_drive") == "HX5102") {
      fit_drive(params);
    }
    recorder_.configure(bay_.attach(tape_), controller_);
    for (ti998::DiskSlot& slot : disks_) {
      bay_.attach(slot);
    }
    add_power_buttons();
    offer_services();
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    recorder_.buttons(input);
    while (frame_cycle_ < kFrameCycles) {
      run_picture(clock_);
      if (hold_until_ > clock_) {
        advance_clock(static_cast<int>(hold_until_ - clock_));
        continue;
      }
      debug_.instruction();
      advance_clock(cpu_.step());
      run_drive(clock_);
    }
    run_picture(clock_ - frame_cycle_ + kFrameCycles - 1);
    recorder_.advance(tape_time(clock_));
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Picture::kWidth;
    constexpr int kHeight = Picture::kHeight;
    return {picture_.pixels(), kWidth, kHeight, kWidth, kWidth * 16 / 7, kHeight * 2};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(kTwiceDotHz), static_cast<std::uint64_t>(4 * kFrameCycles)};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("ti992", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("line", line_);
      archive.sync("next_line", next_line_);
      archive.sync("hold_until", hold_until_);
      archive.sync("rows", rows_);
      archive.sync("picture_on", picture_on_);
      archive.sync("data", own_.data);
      archive.sync("available", own_.available);
      archive.sync("handshake", own_.handshake);
      archive.sync("released", released_);
      archive.sync("drive_cycle", drive_cycle_);
      archive.sync("drive_cycles", drive_cycles_);
      if (archive.is_reading()) {
        hexbus_.restore(kOwnPlace, own_);
      }
      cpu_.sync_state(archive);
      recorder_.sync_state(archive);
      if (drive_) {
        drive_->sync_state(archive);
      }
    });
    for (ti998::DiskSlot& slot : disks_) {
      slot.sync_state(archive);
    }
  }

private:
  static constexpr std::size_t kOwnPlace = 0; // on the Hexbus
  static constexpr std::size_t kDrivePlace = 1;
  static constexpr std::uint16_t kRamStart = 0x6000;
  static constexpr std::uint16_t kRamEnd = 0xF000;

  static std::vector<std::uint8_t> load(const CoreCreateParams& params, const std::string& id) {
    auto image = params.firmware ? params.firmware(id) : std::nullopt;
    if (!image || image->size() != kRomBytes) {
      throw std::runtime_error("The TI-99/2 needs its ROMs (" + id + "): see the firmware manager.");
    }
    return std::move(*image);
  }
  void load_roms(const CoreCreateParams& params, std::span<const RomFile> files) {
    auto out = rom_.begin();
    for (const RomFile& file : files) {
      out = std::ranges::copy(load(params, file.id), out).out;
    }
  }
  void fit_drive(const CoreCreateParams& params) {
    std::vector<std::uint8_t> rom = load(params, "ti992.hx5102_1");
    const std::vector<std::uint8_t> second = load(params, "ti992.hx5102_2");
    rom.insert(rom.end(), second.begin(), second.end());
    drive_ = std::make_unique<devices::Hx5102>(std::move(rom), hexbus_, kDrivePlace);
    for (std::size_t number = 0; number < devices::Hx5102::kDrives; ++number) {
      const std::string name = std::to_string(number + 1);
      disks_.emplace_back("disk" + name, "Disk drive " + name, drive_->drive(number));
    }
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<TapeDeckStatus>(recorder_);
    offer<OnScreenKeyboard>(screen_keyboard_);
    offer_debugger(debug_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    std::ranges::fill(cpu_.memory(), std::uint8_t{0});
    line_ = 0;
    next_line_ = clock_ - frame_cycle_;
    hold_until_ = clock_;
    drive_cycle_ = clock_;
    drive_cycles_ = 0;
    if (drive_) {
      drive_->power_on();
    }
    reset_line();
  }
  void reset_line() override {
    rows_ = kAllRows;
    picture_on_ = true;
    release_bus();
    recorder_.reset();
    recorder_.motor(true, tape_time(clock_)); // the machine has no say in it
    cpu_.reset();
  }

  // ---- time ----
  static std::int64_t tape_time(std::int64_t cycle) { return cycle * 4 * kTapeHz / kTwiceDotHz; }
  // Within an instruction.
  [[nodiscard]] std::int64_t now() const { return clock_ + cpu_.elapsed(); }

  // Each line of the picture as it comes.
  void run_picture(std::int64_t cycle) {
    while (next_line_ <= cycle) {
      const int held = picture_.draw(line_, picture_on_, [this](std::uint16_t address) { return memory(address); });
      hold_until_ = std::max(hold_until_, next_line_ + held);
      constexpr int kInterruptLine = Picture::kTop + Picture::kTextLines + 1;
      if (line_ == kInterruptLine) {
        cpu_.set_interrupt4(true);
        cpu_.set_interrupt4(false);
      }
      next_line_ += Picture::kLineCycles;
      line_ = (line_ + 1) % Picture::kLines;
    }
  }
  // The processor waits for the picture's circuit to give the memory back.
  void take_bus() {
    run_picture(now());
    if (hold_until_ > now()) {
      cpu_.stall(static_cast<int>(hold_until_ - now()));
    }
  }
  void run_drive(std::int64_t cycle) {
    if (!drive_) {
      return;
    }
    drive_cycles_ += (cycle - drive_cycle_) * devices::Hx5102::kClockHz;
    drive_cycle_ = cycle;
    while (drive_cycles_ >= kClockHz) {
      drive_cycles_ -= std::int64_t{kClockHz} * drive_->step();
    }
  }

  // ---- memory ----
  // What is outside the processor's chip.
  [[nodiscard]] std::uint8_t memory(std::uint16_t address) const {
    if (address < kRomEnd) {
      const bool second_page = address >= kPagedRom && banked_ && (rows_ & 1) != 0;
      return rom_[second_page ? address + kRomBytes : address];
    }
    return address >= ram_start_ && address < kRamEnd ? ram_[address - kRamStart] : std::uint8_t{0};
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return Cpu::on_chip(address) ? cpu_.peek_on_chip(address) : memory(address);
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (Cpu::on_chip(address)) {
      cpu_.poke_on_chip(address, value);
    } else if (address >= ram_start_ && address < kRamEnd) {
      ram_[address - kRamStart] = value;
    }
  }
  std::uint8_t read(std::uint16_t address) {
    take_bus();
    cpu_.stall(1); // READY is low as the processor starts, which gives every access a wait
    debug_.ram_access(address, false);
    return memory(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    take_bus();
    cpu_.stall(1);
    debug_.ram_access(address, true);
    poke(address, value);
  }

  // ---- the serial I/O bus: the keyboard at E000h, the Hexbus and the recorder at E800h ----
  enum Page { kKeyboard = 0xE000 >> 11, kDevices = 0xE800 >> 11 };
  enum DeviceBit { kHandshake = 4, kAvailable = 5, kInhibit = 6, kTape = 7 };

  bool cru_read(int bit) {
    const int line = bit & 7;
    switch (bit >> 10) {
    case kKeyboard: {
      polled_ = true;
      std::uint32_t down = 0;
      for (std::size_t row = 0; row < kKeyRows; ++row) {
        down |= (rows_ >> row & 1) == 0 ? keyboard_.line(row) : 0;
      }
      return (down >> line & 1) == 0;
    }
    case kDevices: {
      if (line == kTape) {
        return recorder_.input(tape_time(now()));
      }
      run_drive(now());
      const devices::Hexbus::Lines lines = hexbus_.lines();
      switch (line) {
      case kHandshake:
        return !lines.handshake;
      case kAvailable:
        return !lines.available;
      case kInhibit:
        return released_ && lines.handshake;
      default:
        return (lines.data >> line & 1) != 0;
      }
    }
    default:
      return false;
    }
  }
  void cru_write(int bit, bool level) {
    const int line = bit & 7;
    if (bit >> 10 == kKeyboard) {
      constexpr int kPictureOn = 7;
      if (line == kPictureOn) {
        run_picture(now());
        picture_on_ = level;
      } else if (line < static_cast<int>(kKeyRows)) {
        rows_ = static_cast<std::uint8_t>(level ? rows_ | 1U << line : rows_ & ~(1U << line));
      }
    } else if (bit >> 10 == kDevices) {
      if (line == kTape) {
        recorder_.output(level, tape_time(now()));
        return;
      }
      run_drive(now());
      switch (line) {
      case kHandshake:
        own_.handshake = !level;
        hexbus_.drive(kOwnPlace, own_);
        released_ = false;
        if (!hexbus_.lines().handshake) {
          handshake_ended();
        }
        break;
      case kAvailable:
        own_.available = !level;
        hexbus_.drive(kOwnPlace, own_);
        break;
      case kInhibit:
        if (level) {
          release_bus();
        }
        break;
      default: // seen by the others with the next handshake
        own_.data = static_cast<std::uint8_t>(level ? own_.data | 1U << line : own_.data & ~(1U << line));
        break;
      }
    }
  }
  void release_bus() {
    own_ = {};
    hexbus_.drive(kOwnPlace, own_);
    released_ = !hexbus_.lines().handshake;
  }
  // The circuit takes a handshake up by itself, and the program lets it go.
  void hexbus_changed(const devices::Hexbus::Lines& lines) override {
    if (!own_.available) {
      return;
    }
    if (lines.handshake) {
      own_.handshake = true;
      hexbus_.drive(kOwnPlace, own_);
    } else {
      handshake_ended();
    }
  }
  // The line has gone high, which also writes ones into the data's latch.
  void handshake_ended() {
    released_ = true;
    own_.data = 15;
    hexbus_.drive(kOwnPlace, own_);
  }

  // The keyboard on the screen.
  struct ScreenKeyboard final : OnScreenKeyboard {
    explicit ScreenKeyboard(const MatrixKeyboard& keys) : keys_(keys) {}
    [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"ti99"}; }
    [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
    const MatrixKeyboard& keys_;
  };

  static constexpr std::uint16_t kPagedRom = 0x4000;
  static constexpr std::uint16_t kRomEnd = 0x6000;
  static constexpr std::size_t kKeyRows = 6;
  static constexpr std::uint8_t kAllRows = (1U << kKeyRows) - 1;

  Link link_;
  Cpu cpu_;
  const bool banked_; // the second version, with its fourth ROM
  const std::uint16_t ram_start_;
  std::array<std::uint8_t, kRomBytes * kMaxRoms> rom_{};
  std::array<std::uint8_t, kRamBytes> ram_{};
  Picture picture_;
  MatrixKeyboard keyboard_;
  ScreenKeyboard screen_keyboard_{keyboard_};
  ti99::Cassette recorder_;
  ti998::TapeSlot tape_;
  devices::Hexbus hexbus_;
  std::unique_ptr<devices::Hx5102> drive_;
  std::deque<ti998::DiskSlot> disks_;
  SlotBay bay_;

  int line_ = 0; // the next of the picture's
  std::int64_t next_line_ = 0;
  std::int64_t hold_until_ = 0;
  std::int64_t drive_cycle_ = 0;
  std::int64_t drive_cycles_ = 0; // what the drive is behind by, in shares of a cycle
  std::uint8_t rows_ = kAllRows;  // of the keyboard, a 0 for one that is looked at
  bool picture_on_ = true;
  devices::Hexbus::Lines own_;
  bool released_ = true; // the handshake has been let go since the last one

  tutor::Tms9995Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain rom_domain_;
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
bool Link::cru_read(int bit) { return machine_->cru_read(bit); }
void Link::cru_write(int bit, bool level) { machine_->cru_write(bit, level); }

class Ti992Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "ti992",
        "",
        "TI-99/2",
        "Texas Instruments TI-99/2",
        "Vitrine contributors",
        "The TI-99/4A cut down to compete with the Sinclair ZX81: 4K, black and white, no sound. Announced, never "
        "sold.",
        "Texas Instruments",
        1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "TI TMS9995, 10.7 MHz", "Gate array, 32x24 text, black and white", "none", "4K", "cassette, disk"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "32k", {{"32k", "TI-99/2 (32K ROM)"}, {"24k", "TI-99/2 (24K ROM)"}});
      schema.add_enum("memory", "Memory", "Its own 4K, or with 32K more on a card.", "4K",
                      {{"4K", "4K"}, {"36K", "36K"}});
      schema.add_enum("disk_drive", "Hexbus disk drive", "Texas Instruments' HX5102, with its second drive.", "HX5102",
                      {{"None", "None"}, {"HX5102", "HX5102"}});
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const RomFile& file, bool required) {
        list.push_back({file.id, file.label, required, {{file.sha1, kRomBytes, file.label}}});
      };
      for (const RomFile& file : kRoms32) {
        add(file, true);
      }
      for (const RomFile& file : kRoms24) {
        add(file, false);
      }
      add({"ti992.hx5102_1", "HX5102 disk drive ROM 1", "1532f6f23e0104326c21909cb0ec46936242a12a"}, false);
      add({"ti992.hx5102_2", "HX5102 disk drive ROM 2", "2f1d01378943436f0abd5b20710f6c8c175fde13"}, false);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(ti992::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Ti992>(params);
  }
};

} // namespace

const emu::CoreFactory& ti992_factory() {
  static const Ti992Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
