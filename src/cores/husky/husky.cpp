// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes, Barry Rodewald
// Derived from: MAME @ db241df3f0
//               src/mame/husky/husky.cpp and hunter2.cpp (the memory's banks, the ports and the first display)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Husky (1981), a computer for work out of doors in a sealed metal case, and its successors, the Husky Hunters of
// 1983 and 1984, which run CP/M programs under their own DEMOS. An NSC800, a Z80 with three more interrupts; an NSC810
// with its ports and timers; an MM58174A clock. The memory is kept by batteries: programs and files stay in it.
//
//   Husky                                       Hunters
//   &0000-3FFF  four windows of 4K on the ROMs  &0000-7FFF, 8000-BFFF  ROM, or 48K of a bank of RAM
//   &4000-7FFF  RAM, the display at its start   &C000-FFFF             RAM
//   &8000-FFFF  a bank of RAM
//
//   &00-1F  the NSC810   &20-3F  the display   &40-5F  the clock   &80-9F  eight single outputs, &BB  interrupts
//   &60-7F  the Hunters' contrast   &E0  their bank
//
// See docs/husky.md.

#include "cores/husky/husky.h"

#include "cores/husky/keyboard.h"
#include "cores/husky/models.h"
#include "cores/husky/serial.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/calendar.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/nsc810/nsc810.h"
#include "devices/rtc/mm58174/mm58174.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/video/hd61830/hd61830.h"

#include <algorithm>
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

constexpr int kFramesPerSecond = 50;
constexpr std::size_t kKilobyte = 1024;

constexpr std::uint32_t kPaper = 0xFF97A292;
constexpr std::uint32_t kInk = 0xFF2C3440;
constexpr int kMargin = 4;

// The Husky's display: four lines of 32 characters of five dots by seven, each with a cursor line under it.
constexpr int kLines = 4;
constexpr int kColumns = 32;
constexpr int kCellWidth = 6;
constexpr int kCellHeight = 12;
constexpr int kCursorLine = 8;

constexpr int kHunterWidth = 240;
constexpr int kHunterHeight = 64;

constexpr int kFirstToneHz = 3200; // MAME's guess: nobody has measured it

// The interrupts' mask, port &BB, and where each goes.
constexpr std::uint8_t kRestartC = 0x02;
constexpr std::uint8_t kRestartB = 0x04;
constexpr std::uint8_t kRestartA = 0x08;
constexpr std::uint16_t kVectorA = 0x3C;
constexpr std::uint16_t kVectorB = 0x34;
constexpr std::uint16_t kVectorC = 0x2C;
constexpr std::uint16_t kNmiVector = 0x66;

class Husky;

struct Link {
  Husky* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback();
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Husky final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
  friend struct Link;

public:
  explicit Husky(const CoreCreateParams& params)
      : Husky(params, husky::find_model(params.sync_settings.get_string("model"))) {}

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    sent_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    watch_buttons(input);
    lcd_.count_picture();
    while (frame_cycle_ < frame_cycles()) {
      step();
    }
    clock_chip_.run_to(clock_);
    if (!powered_) {
      polled_ = true; // it waits for its power key
    }
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), width_, height_, width_, width_, height_, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    sync_machine(archive);
    archive.section("husky_serial", 1, [&] {
      archive.sync("send_held", send_held_);
      serial_slot_.sync_state(archive);
      sender_.sync_state(archive);
      listener_.sync_state(archive);
    });
  }

private:
  static constexpr std::size_t kSentRoom = 4096; // more than a frame's bytes at any rate

  Husky(const CoreCreateParams& params, const husky::Model& model)
      : MachineBase("Husky", model.clock_hz, model.clock_hz / kFramesPerSecond), model_(model), cpu_(Link{this}),
        keyboard_(controller_, model.first()), clock_chip_(model.clock_hz / 10),
        sender_(model.clock_hz, std::stoi(params.sync_settings.get_string("rate"))),
        serial_slot_(
            {"serial", "Computer on the serial port", {"hba", "com", "bas", "txt", "hex", "dat"}, true},
            [](std::span<const std::uint8_t>, const std::string&) {},
            [this](std::span<const std::uint8_t> file, const std::string&, bool) { sender_.insert(file); }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const auto& rom = husky::find_rom(model_, sync.get_string("rom"));
    for (const auto& chip : rom.chips) {
      if (chip.firmware == nullptr) {
        break;
      }
      const auto image = params.firmware ? params.firmware(chip.firmware) : std::nullopt;
      if (!image || image->size() != rom.chip_size) {
        throw std::runtime_error(std::string("The Husky needs its firmware (") + chip.firmware +
                                 "): see the firmware manager.");
      }
      rom_.insert(rom_.end(), image->begin(), image->end());
    }
    if (!model_.first()) {
      lcd_.set_font(std::span(rom_).subspan(rom.font, devices::Hd61830::kFontCharacters * devices::Hd61830::kFontRows));
    }
    const std::string kilobytes = sync.get_string("ram");
    ram_.assign(static_cast<std::size_t>(std::stoi(kilobytes)) * kKilobyte, 0);
    save_name_ = "Husky-" + std::string(model_.id) + "-" + std::string(rom.version) + "-" + kilobytes;
    const auto start = Calendar::from_text(sync.get_string("clock"));
    start_ = start ? *start : Calendar{};
    sent_.reserve(kSentRoom);

    width_ = (model_.first() ? kColumns * kCellWidth - 1 : kHunterWidth) + 2 * kMargin;
    height_ = (model_.first() ? kLines * kCellHeight : kHunterHeight) + 2 * kMargin;
    pixels_.assign(static_cast<std::size_t>(width_ * height_), kPaper);

    send_button_ = controller_.add_button("Send File", "Serial port");
    add_power_buttons();
    bay_.attach(serial_slot_);
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  [[nodiscard]] int frame_cycles() const { return model_.clock_hz / kFramesPerSecond; }

  // Everything but the frame's own and the serial cable.
  void sync_machine(StateArchive& archive) {
    archive.section("husky", 1, [&] {
      const std::size_t size = ram_.size();
      archive.sync_vector("ram", ram_);
      if (ram_.size() != size) {
        ram_.resize(size);
        throw StateError("state: the Husky has another amount of memory");
      }
      archive.sync("powered", powered_);
      archive.sync("power_released", power_released_);
      archive.sync("page", page_);
      archive.sync("mask", mask_);
      archive.sync("nmi_reads", nmi_reads_);
      archive.sync("tone", tone_);
      archive.sync("tone_phase", tone_phase_);
      archive.sync("cursor", cursor_);
      archive.sync("cursor_hidden", cursor_hidden_);
      cpu_.sync_state(archive);
      io_.sync_state(archive, "nsc810");
      clock_chip_.sync_state(archive, "clock");
      lcd_.sync_state(archive);
      beeper_.sync_state(archive);
    });
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
  }

  // ---- power ----
  // The batteries out and in again, and then its power key: the memory and the clock start afresh.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    const int weekday = start_.weekday == 0 ? 7 : start_.weekday; // the system's Monday is 1
    clock_chip_.run_to(clock_);
    clock_chip_.set_time(start_.year, start_.month, start_.day, weekday, start_.hour, start_.minute);
    wake();
  }
  void reset_line() override { wake(); }

  void wake() {
    powered_ = true;
    power_released_ = !keyboard_.power();
    page_ = 0;
    mask_ = 0;
    nmi_reads_ = 0;
    cursor_hidden_ = false;
    set_tone(false);
    lcd_.reset();
    io_.reset();
    cpu_.ResetLine();
    cpu_.SetInterruptMode(1); // the restarts work in every mode, and the system never uses INTR
  }
  void switch_off() {
    powered_ = false;
    power_released_ = false;
    set_tone(false);
    beeper_.set_level(synth_, sound_time(), false);
  }

  void watch_buttons(const InputFrame& input) {
    if (!keyboard_.power()) {
      power_released_ = true;
    } else if (!powered_ && power_released_) {
      wake();
    }
    const bool send = input.pressed(send_button_);
    if (send && !send_held_) {
      sender_.send();
    }
    send_held_ = send;
  }
  // The key that woke it does nothing more until it is let go.
  [[nodiscard]] bool power_key() const { return keyboard_.power() && power_released_; }

  // ---- the clock ----
  void step() {
    sender_.tick();
    if (powered_) {
      if ((io_.advance(1) & 1) != 0) {
        cpu_.SetNonMaskableInterrupt(false);
        cpu_.SetNonMaskableInterrupt(true);
      }
      offer_interrupts();
      cpu_.ExecuteOne();
      if (const auto byte = listener_.tick(); byte && sent_.size() < kSentRoom) {
        sent_.push_back(*byte);
      }
      if (tone_) {
        run_tone();
      }
    }
    advance_clock(1);
  }

  // Timer 1's output, the serial line and Clear To Send each have a restart of their own on the NSC800.
  void offer_interrupts() {
    std::uint16_t vector = 0;
    if ((mask_ & kRestartA) != 0 && io_.output(1)) {
      vector = kVectorA;
    } else if ((mask_ & kRestartB) != 0 && !sender_.level()) {
      vector = kVectorB;
    } else if ((mask_ & kRestartC) != 0 && sender_.attached()) {
      vector = kVectorC;
    }
    cpu_.FlagI = vector != 0;
    if (vector != 0) {
      cpu_.Regs[Cpu::IRQ_V] = vector;
    }
  }

  // The first Husky's beeper has an oscillator of its own.
  void set_tone(bool on) {
    if (tone_ && !on) {
      beeper_.set_level(synth_, sound_time(), false);
    }
    tone_ = on;
  }
  void run_tone() {
    tone_phase_ += kFirstToneHz;
    if (tone_phase_ >= model_.clock_hz) {
      tone_phase_ -= model_.clock_hz;
    }
    beeper_.set_level(synth_, sound_time(), tone_phase_ < model_.clock_hz / 2);
  }

  // ---- memory ----
  // Where in the RAM an address is, if it has any there.
  [[nodiscard]] std::optional<std::size_t> ram_at(std::uint16_t address) const {
    std::size_t at = 0;
    if (model_.first()) {
      constexpr std::uint16_t kFixed = 0x4000;
      constexpr std::uint16_t kBanked = 0x8000;
      if (address < kFixed) {
        return std::nullopt;
      }
      at = static_cast<std::size_t>(address - kFixed);
      if (address >= kBanked) {
        at += static_cast<std::size_t>(page_ & 3) * 0x8000;
      }
    } else {
      constexpr std::uint16_t kFixed = 0xC000;
      constexpr std::uint8_t kRam = 0x80;
      if (address >= kFixed) {
        at = static_cast<std::size_t>(address - kFixed);
      } else if ((page_ & kRam) != 0) {
        at = 0x4000 + static_cast<std::size_t>(page_ & 15) * 0xC000 + address;
      } else {
        return std::nullopt;
      }
    }
    return at < ram_.size() ? std::optional<std::size_t>(at) : std::nullopt;
  }

  [[nodiscard]] std::uint8_t read_rom(std::uint16_t address) const {
    std::size_t at = address;
    if (model_.first()) {
      // Four chips of 8K, one behind each window.
      constexpr std::uint16_t kEnd = 0x4000;
      if (address >= kEnd) {
        return 0xFF;
      }
      at = static_cast<std::size_t>(address >> 12) * 0x2000 + static_cast<std::size_t>(page_ & 1) * 0x1000 +
           (address & 0x0FFFu);
    } else {
      constexpr std::uint16_t kBanked = 0x8000;
      if ((page_ & 0x80) != 0 || address >= 0xC000) {
        return 0xFF; // there is RAM, or nothing
      }
      if (address >= kBanked) {
        at += static_cast<std::size_t>(page_ & 15) * 0x4000;
      }
    }
    return at < rom_.size() ? rom_[at] : 0xFF;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const auto at = ram_at(address);
    return at ? ram_[*at] : read_rom(address);
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (const auto at = ram_at(address)) {
      ram_[*at] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    // While the Hunter takes an NMI its board puts the ROM's jump there, whatever the bank.
    if (nmi_reads_ > 0 && address >= kNmiVector && address < kNmiVector + 3) {
      --nmi_reads_;
      return rom_[address];
    }
    return peek(address);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t address) {
    constexpr std::uint8_t kLcdData = 0x3E;
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    switch (port >> 5) {
    case 0: return io_.read(port, (port & 0x1F) < devices::Nsc810::kPorts ? pins(port & 0x1F) : std::uint8_t{0xFF});
    case 1:
      if (model_.first()) {
        return 0xFF;
      }
      return port == kLcdData ? lcd_.read_data() : devices::Hd61830::read_status();
    case 2:
      clock_chip_.run_to(clock_);
      return static_cast<std::uint8_t>(0xF0 | clock_chip_.read(port & 15));
    default: return 0xFF;
    }
  }

  [[nodiscard]] std::uint8_t pins(int port) { return model_.first() ? first_pins(port) : hunter_pins(port); }

  [[nodiscard]] std::uint8_t first_pins(int port) {
    constexpr std::uint8_t kReceived = 0x40;
    constexpr std::uint8_t kPowerKey = 0x80;
    constexpr std::uint8_t kBatteryGood = 0x04;
    constexpr std::uint8_t kNotClearToSend = 0x08;
    if (port == 2) {
      return static_cast<std::uint8_t>(0x23 | kBatteryGood | (sender_.attached() ? 0 : kNotClearToSend));
    }
    polled_ = true;
    const std::uint32_t columns = keyboard_.columns(static_cast<std::uint8_t>(io_.port(0) | 0xF0));
    if (port == 0) {
      return static_cast<std::uint8_t>(columns & 0xFF);
    }
    return static_cast<std::uint8_t>(((columns >> 8) & 0x3F) | (sender_.level() ? kReceived : 0) |
                                     (power_key() ? kPowerKey : 0));
  }

  [[nodiscard]] std::uint8_t hunter_pins(int port) {
    constexpr std::uint8_t kNotReady = 0x80; // the other computer's DTR
    constexpr std::uint8_t kReceived = 0x01;
    constexpr std::uint8_t kNoCarrier = 0x02;
    constexpr std::uint8_t kTransmitClock = 0x08; // no modem gives one
    constexpr std::uint8_t kNoPowerKey = 0x20;
    switch (port) {
    case 0:
      polled_ = true;
      return static_cast<std::uint8_t>(keyboard_.columns(static_cast<std::uint8_t>(io_.port(1) | 0x80)) & 0xFF);
    case 1: return sender_.attached() ? 0 : kNotReady;
    default:
      return static_cast<std::uint8_t>((sender_.level() ? kReceived : 0) | (sender_.attached() ? 0 : kNoCarrier) |
                                       kTransmitClock | (power_key() ? 0 : kNoPowerKey));
    }
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    constexpr std::uint8_t kInterruptMask = 0xBB;
    constexpr std::uint8_t kBank = 0xE0;
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    if (port == kInterruptMask) {
      mask_ = value;
      return;
    }
    switch (port >> 5) {
    case 0:
      io_.write(port, value);
      if (model_.first()) {
        set_tone((io_.port(2) & 1) == 0);
      }
      break;
    case 1: write_display(port, value); break;
    case 2:
      clock_chip_.run_to(clock_);
      clock_chip_.write(port & 15, value);
      break;
    case 4: write_output(port & 7, (value & 1) != 0); break;
    default:
      if (port == kBank && !model_.first()) {
        page_ = value;
      }
      break;
    }
  }

  void write_display(std::uint8_t port, std::uint8_t value) {
    constexpr std::uint8_t kLcdData = 0x20;
    constexpr std::uint8_t kLcdInstruction = 0x21;
    if (model_.first()) {
      cursor_ = value & 0x7F;
    } else if (port == kLcdData) {
      lcd_.write_data(value);
    } else if (port == kLcdInstruction) {
      lcd_.write_instruction(value);
    }
  }

  void write_output(int line, bool level) {
    enum Output { kPowerSave = 0, kTransmit = 1, kCursorOff = 2, kPowerHold = 3, kPage16 = 5, kPage17 = 6 };
    switch (line) {
    case kPowerSave:
      if (!model_.first()) {
        page_ = 0; // the ROM comes back with it, which the system's NMI routine relies on
      }
      break;
    case kTransmit: listener_.set_level(level, io_.period(0)); break;
    case kCursorOff:
      if (model_.first()) {
        cursor_hidden_ = level;
      }
      break;
    case kPowerHold:
      if (!level) {
        switch_off();
      }
      break;
    case kPage16:
      if (model_.first()) {
        page_ = static_cast<std::uint8_t>((page_ & ~1) | (level ? 1 : 0));
      }
      break;
    case kPage17:
      if (model_.first()) {
        page_ = static_cast<std::uint8_t>((page_ & ~2) | (level ? 2 : 0));
      } else {
        beeper_.set_level(synth_, sound_time(), level);
      }
      break;
    default: break; // the V24 inverter, Request To Send, Data Terminal Ready and the auxiliary supply
    }
  }

  // ---- the picture ----
  void draw() {
    std::fill(pixels_.begin(), pixels_.end(), kPaper);
    if (!powered_) {
      return;
    }
    if (model_.first()) {
      draw_characters();
      return;
    }
    for (int y = 0; y < kHunterHeight; ++y) {
      std::uint32_t* out = pixels_.data() + (kMargin + y) * width_ + kMargin;
      for (int x = 0; x < kHunterWidth; ++x) {
        if (lcd_.lit(x, y)) {
          out[x] = kInk;
        }
      }
    }
  }

  // The first Husky's display shows the start of its RAM, eight bytes to a character, the leftmost dot in bit 0.
  void draw_characters() {
    constexpr int kDotRows = 7;
    constexpr int kDots = 5;
    constexpr int kBytes = 8;
    for (int place = 0; place < kLines * kColumns; ++place) {
      std::uint32_t* out = pixels_.data() + (kMargin + place / kColumns * kCellHeight) * width_ + kMargin +
                           place % kColumns * kCellWidth;
      for (int y = 0; y < kDotRows; ++y) {
        const std::uint8_t dots = ram_[static_cast<std::size_t>(place * kBytes + y)];
        for (int x = 0; x < kDots; ++x) {
          if (((dots >> x) & 1) != 0) {
            out[y * width_ + x] = kInk;
          }
        }
      }
      if (!cursor_hidden_ && cursor_ == place) {
        std::fill_n(out + kCursorLine * width_, kDots, kInk);
      }
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {model_.first() ? "husky" : "hunter"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return sent_; }

  // The batteries keep the memory and the clock, off or on: it comes back as it was left.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::byte> kept;
    auto archive = StateArchive::writer(kept);
    const_cast<Husky*>(this)->sync_machine(archive); // a writer only reads
    std::vector<std::uint8_t> bytes(kept.size());
    std::transform(kept.begin(), kept.end(), bytes.begin(),
                   [](std::byte value) { return std::to_integer<std::uint8_t>(value); });
    return bytes;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    try {
      auto archive = StateArchive::reader(std::as_bytes(data));
      sync_machine(archive);
    } catch (const StateError&) {
      power_on();
    }
  }

  const husky::Model& model_;
  Cpu cpu_;
  husky::Keyboard keyboard_;
  devices::Nsc810 io_;
  devices::Mm58174 clock_chip_;
  devices::Hd61830 lcd_;
  devices::OneBitBeeper beeper_{"speaker"};
  husky::FileSender sender_;
  husky::SerialListener listener_;
  ImageSlot serial_slot_;
  SlotBay bay_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> sent_; // by the serial port, this frame
  std::string save_name_;
  Calendar start_;
  std::size_t send_button_ = 0;
  bool send_held_ = false;
  bool powered_ = true;
  bool power_released_ = true; // the power key, since the machine last went on or off
  std::uint8_t page_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t nmi_reads_ = 0; // of the jump at its vector still to come
  bool tone_ = false;
  std::int32_t tone_phase_ = 0;
  std::uint8_t cursor_ = 0; // the first Husky's
  bool cursor_hidden_ = false;

  int width_ = 0;
  int height_ = 0;
  std::vector<std::uint32_t> pixels_;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
}
void Link::NMICallback() { machine_->nmi_reads_ = machine_->model_.first() ? 0 : 3; }

class HuskyFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "husky",
        "",
        "Husky",
        "Husky Hunter",
        "Vitrine contributors",
        "Britain's rugged computers for work outdoors: the Husky of 1981 and the Hunters of 1983 and 1984, with BASIC, "
        "CP/M programs under DEMOS and files kept in memory. PWR (the End key) turns them on and off.",
        "Husky Computers",
        1981};
    return kInfo;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model"); }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "NSC800 (a Z80), 4 MHz", "HD61830, 240 x 64, 8 lines of 40 characters", "beeper", "208K",
         "files from a computer on the serial port"},
        {"HUSKY", "NSC800 (a Z80), 1 MHz", "LCD, 4 lines of 32 characters", "", "48K", ""},
        {"HUNTER2", "", "", "", "352K", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const auto& model : husky::models()) {
        models.push_back({std::string(model.id), std::string(model.label)});
      }
      schema.add_enum("model", "Model", "The machine.", "HUNTER2", std::move(models));
      std::vector<SettingOption> versions;
      for (const auto& rom : husky::roms()) {
        versions.push_back({std::string(rom.version), rom.label});
      }
      schema.add_enum("rom", "System ROM", "The version.", "9G08h", std::move(versions));
      for (const auto& rom : husky::roms()) {
        schema.option_models("rom", rom.version, {std::string(rom.model)});
      }
      const std::vector<std::string> first{"HUSKY"};
      const std::vector<std::string> hunters{"HUNTER", "HUNTER2"};
      std::vector<SettingOption> sizes;
      for (const char* size : {"16", "32", "48", "80", "96", "144", "208", "352", "496"}) {
        sizes.push_back({size, std::string(size) + "K"});
      }
      schema.add_enum("ram", "Memory", "The Hunters keep their files in it too.", "352", std::move(sizes));
      for (const char* size : {"16", "32", "48", "96"}) {
        schema.option_models("ram", size, first);
      }
      for (const char* size : {"208", "352", "496"}) {
        schema.option_models("ram", size, hunters);
      }
      schema.group("Clock and serial port");
      schema.add_string("clock", "Clock set to",
                        "What the clock says when the machine is first switched on: YYYY-MM-DD HH:MM:SS.",
                        "1985-01-01 12:00:00");
      schema.add_enum("rate", "The other computer's speed",
                      "Bits a second at which it sends its files. The Husky's own is chosen on it: COMS on a Hunter.",
                      "4800",
                      {{"300", "300"},
                       {"600", "600"},
                       {"1200", "1200"},
                       {"2400", "2400"},
                       {"4800", "4800"}});
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"rom", "ram"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    for (const auto& known : husky::models()) {
      if (known.id == model) {
        return {{"rom", std::string(known.default_rom)}, {"ram", std::string(known.ram)}};
      }
    }
    return {};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The beeper.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& rom : husky::roms()) {
        int number = 0;
        for (const auto& chip : rom.chips) {
          if (chip.firmware == nullptr) {
            break;
          }
          const std::string name =
              std::string(husky::find_model(rom.model).label) + ": " + rom.label + ", chip " + std::to_string(number++);
          list.push_back({chip.firmware, name, false, {{chip.sha1, rom.chip_size, name}}});
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = husky::Keyboard::bindings();
    bindings["Send File"] = "Page Down";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Husky>(params);
  }
};

} // namespace

const emu::CoreFactory& husky_factory() {
  static const HuskyFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
