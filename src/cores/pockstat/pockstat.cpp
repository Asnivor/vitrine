// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Sony's PocketStation, sold in Japan from 1999: a memory card for the PlayStation with a display of 32 by 32 dots,
// five buttons and a small loudspeaker. By itself it is a clock and runs the programs that games put on it. The facts
// are from Martin Korth's PSX specifications. See docs/pockstat.md.
//
//   00000000  2K of RAM, and after a reset the ROM until the program sends it away
//   02000000  the flash memory as its registers map it, the blocks of a file one after another
//   04000000  the ROM, 16K
//   06000000  the flash memory's registers, and its few words apart from the card's 128K
//   08000000  the flash memory as it is
//   0A000000  interrupts     0A800000  three timers   0B000000  the clock's speed    0B800000  time and date
//   0C000000  the console    0C800000  infrared       0D000000  the display          0D800000  sound and the rest

#include "cores/pockstat/pockstat.h"

#include "common/sha1.h"
#include "cores/shared/arm7_debug.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/psx_card_file.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/cpu/arm/arm7tdmi.h"
#include "devices/storage/memory_card/psx/psx_card.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

struct Button {
  const char* control;
  const char* binding;
};
constexpr std::array<Button, 5> kButtons = {{{"P1 Fire", "Z, Pad1 A"}, // as the interrupts' bits have them
                                             {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
                                             {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
                                             {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
                                             {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"}}};
constexpr std::uint32_t kButtonBits = 0x1F;

// A tick is what all speeds have in common: the crystal's 32768 Hz times 244 and 31.
constexpr int kCrystal = 32768;
constexpr int kTicksPerSecond = kCrystal * 244 * 31;
constexpr int kFrameTicks = kTicksPerSecond / 60;
// How long a cycle is at the speeds 1 to 8: 63 kHz to 1 MHz are the crystal's 31 times over and its parts, 2 to 8 MHz
// its 61 times.
constexpr std::array<int, 9> kCycleTicks = {3904, 3904, 1952, 976, 488, 244, 124, 62, 31};

constexpr std::size_t kRamSize = 0x800;
constexpr std::size_t kRomSize = 0x4000;
constexpr std::size_t kBlockSize = 0x2000;

// Time and date in decimal digits, counted by the clock and set by the program a digit's pair at a time.
class Calendar {
public:
  static constexpr std::uint32_t kPaused = 1;

  void reset() { *this = {}; }
  [[nodiscard]] std::uint32_t time() const { return time_; }
  [[nodiscard]] std::uint32_t date() const { return date_; }
  [[nodiscard]] std::uint32_t mode() const { return mode_; }
  void set_mode(std::uint32_t value) { mode_ = value & 0xF; }
  [[nodiscard]] bool paused() const { return (mode_ & kPaused) != 0; }

  void second() {
    if (advance(time_, 0, 0x00, 0x60) && advance(time_, 8, 0x00, 0x60) && advance(time_, 16, 0x00, 0x24)) {
      advance(time_, 24, 1, 8);
      if (advance(date_, 0, 1, digits(days()) + 1) && advance(date_, 8, 1, 0x13)) {
        advance(date_, 16, 0x00, 0xA0);
      }
    }
  }
  // What the program chose goes up by one, and nothing else, at the next pulse however often it asks before: the ROM
  // waits for a pulse, looks, and asks twice.
  void ask_to_adjust() { asked_ = paused(); }
  void adjust() {
    if (!std::exchange(asked_, false) || !paused()) {
      return;
    }
    switch (mode_ >> 1) {
    case 0:
      advance(time_, 0, 0x00, 0x60);
      break;
    case 1:
      advance(time_, 8, 0x00, 0x60);
      break;
    case 2:
      advance(time_, 16, 0x00, 0x24);
      break;
    case 3:
      advance(time_, 24, 1, 8);
      break;
    case 4:
      advance(date_, 0, 1, 0x32);
      break;
    case 5:
      advance(date_, 8, 1, 0x13);
      break;
    case 6:
      advance(date_, 16, 0x00, 0xA0);
      break;
    default:
      break;
    }
  }
  void sync_state(StateArchive& archive) {
    archive.sync("mode", mode_);
    archive.sync("time", time_);
    archive.sync("date", date_);
    if (archive.section_version() >= 2) {
      archive.sync("asked", asked_);
    }
  }

private:
  static constexpr std::uint32_t digits(std::uint32_t number) { return number / 10 * 16 + number % 10; }
  // True: it went past `end`, and back to `first`.
  static bool advance(std::uint32_t& of, int shift, std::uint32_t first, std::uint32_t end) {
    std::uint32_t value = (of >> shift & 0xFF) + 1;
    if ((value & 0xF) == 0xA) {
      value += 6;
    }
    const bool past = value >= end;
    of = (of & ~(0xFFU << shift)) | (past ? first : value) << shift;
    return past;
  }
  [[nodiscard]] std::uint32_t days() const {
    const auto number = [&](int shift) { return (date_ >> (shift + 4) & 0xF) * 10 + (date_ >> shift & 0xF); };
    const std::uint32_t month = number(8);
    if (month == 2) {
      return number(16) % 4 == 0 ? 29 : 28;
    }
    return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
  }

  std::uint32_t mode_ = 0;
  std::uint32_t time_ = 0x06000000; // a Friday
  std::uint32_t date_ = 0x00990101;
  bool asked_ = false;
};

class Console final : public MachineBase {
  using Cpu = devices::Arm7Tdmi<Console>;
  friend Cpu;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("PocketStation", kTicksPerSecond, kFrameTicks), rom_(rom(params)),
        slot_({"flash", "Memory card", extensions(), false}, check_psx_card,
              [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
                insert(image, name, restored);
              }),
        debug_(cpu_, clock_, [this](std::uint32_t address, unsigned bytes) { return peek(address, bytes); }) {
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      buttons_[index] = controller_.add_button(kButtons[index].control, "Player 1");
    }
    add_power_buttons();
    slot_.holds_cards({[this](auto file, const auto& name) { return psx_card_as_file(file, name, flash_); },
                       [this] { return batteries_.changed(flash_); }, [this] { batteries_.kept_elsewhere(flash_); },
                       [] { return psx_card_as_file({}, {}, devices::blank_psx_card()); }});
    bay_.attach(slot_);
    add_domain(ram_domain_);
    add_domain(display_domain_);
    add_domain(flash_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({}, {}, false);
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    std::uint32_t down = 0;
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      down |= input.pressed(buttons_[index]) ? 1U << index : 0U;
    }
    set_inputs((inputs_ & ~kButtonBits) | down);
    while (frame_cycle_ < kFrameTicks) {
      if (asleep_) {
        advance(std::min(kFrameTicks - frame_cycle_, clock_edge_));
        continue;
      }
      const bool interrupt = cpu_.accept();
      debug_.instruction(cpu_.pc(), interrupt);
      cpu_.execute();
    }
    take_picture();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return {pixels_.data(), kDots, kDots, kDots, kDots, kDots}; }

  void put_settings(const SettingsValues& settings) override {
    slow_ = settings.get_bool("slow_lcd");
    const bool panel = settings.get_bool("lcd_colours");
    paper_ = kOpaque | (panel ? 0xB4B8AAU : 0xFFFFFFU);
    ink_ = kOpaque | (panel ? 0x24282CU : 0x000000U);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pockstat", 2, [&] {
      slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cpu_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("flash", std::span(flash_));
      archive.sync_array("display", std::span(display_));
      archive.sync("rom_at_zero", rom_at_zero_);
      archive.sync("last_arm_fetch", last_arm_fetch_);
      archive.sync("last_ram_read", last_ram_read_);
      archive.sync("bank_flags", bank_flags_);
      archive.sync_array("banks", std::span(banks_));
      archive.sync("wait1", wait1_);
      archive.sync("wait2", wait2_);
      archive.sync("unlock", unlock_);
      archive.sync("flash_ready", flash_ready_);
      archive.sync("inputs", inputs_);
      archive.sync("latch", latch_);
      archive.sync("mask", mask_);
      for (Timer& timer : timers_) {
        archive.sync("reload", timer.reload);
        archive.sync("mode", timer.mode);
        archive.sync("left", timer.left);
      }
      archive.sync("speed", speed_);
      archive.sync("asleep", asleep_);
      calendar_.sync_state(archive);
      archive.sync("clock_edge", clock_edge_);
      archive.sync("lcd_mode", lcd_mode_);
      archive.sync("lcd_calibration", lcd_calibration_);
      archive.sync("ports", ports_);
      archive.sync("dac_control", dac_control_);
      archive.sync("dac", dac_);
      archive.sync("sound", sound_);
      archive.sync_array("pixels", std::span(pixels_));
    });
    map_banks();
    update_interrupts();
  }

private:
  static constexpr int kDots = 32;
  static constexpr std::uint32_t kOpaque = 0xFF000000;

  // The interrupts' bits.
  static constexpr std::uint32_t kClockInterrupt = 1U << 9;
  static constexpr std::array<std::uint32_t, 3> kTimerInterrupt = {1U << 7, 1U << 8, 1U << 13};
  static constexpr std::uint32_t kFast = 1U << 6 | 1U << 13; // these go to the FIQ
  static constexpr std::uint32_t kAllInterrupts = 0x3FFF;

  struct Timer {
    std::uint32_t reload = 0;
    std::uint32_t mode = 0;
    std::int32_t left = 0; // cycles
    [[nodiscard]] bool runs() const { return (mode & 4) != 0; }
    [[nodiscard]] int cycles() const {
      constexpr std::array<int, 4> kCycles = {2, 32, 512, 2};
      return kCycles[mode & 3];
    }
  };

  static std::vector<std::string> extensions() {
    auto all = kPsxCardExtensions;
    all.emplace_back("bin"); // a program by itself
    return all;
  }
  static std::vector<std::uint8_t> rom(const CoreCreateParams& params) {
    const bool first = params.sync_settings.get_string("rom") == "061";
    auto data = params.firmware ? params.firmware(first ? "pockstat.bios" : "pockstat.bios_110") : std::nullopt;
    if (!data || data->size() != kRomSize) {
      throw std::runtime_error("The PocketStation needs its ROM of 16K: see the firmware manager.");
    }
    return std::move(*data);
  }

  void power_on() override {
    ram_.fill(0);
    display_.fill(0);
    calendar_.reset();
    clock_edge_ = kTicksPerSecond / 2;
    reset_line();
  }
  void reset_line() override {
    rom_at_zero_ = true;
    last_arm_fetch_ = last_ram_read_ = 0;
    bank_flags_ = 0;
    banks_.fill(0);
    map_banks();
    wait1_ = wait2_ = 0;
    unlock_ = 0;
    flash_ready_ = 0;
    latch_ = mask_ = 0;
    timers_ = {};
    speed_ = 5;
    asleep_ = false;
    lcd_mode_ = lcd_calibration_ = 0;
    ports_ = 0;
    dac_control_ = dac_ = 0;
    update_sound();
    update_interrupts();
    cpu_.reset();
  }

  void insert(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    batteries_.remove();
    original_ = image.empty() ? devices::blank_psx_card() : devices::psx_card_with(image, name);
    std::ranges::copy(original_, flash_.begin());
    batteries_.add(image.empty() ? "empty" : sha1_hex(std::as_bytes(image)), flash_, original_);
    if (!restored) {
      power_on();
    }
  }

  // ---- time ----
  void advance(int ticks) {
    advance_clock(ticks);
    clock_edge_ -= ticks;
    while (clock_edge_ <= 0) {
      const bool high = (inputs_ & kClockInterrupt) != 0;
      clock_edge_ += kTicksPerSecond / (calendar_.paused() ? 4096 : 1) / 2;
      set_inputs(inputs_ ^ kClockInterrupt);
      if (!high) {
        if (calendar_.paused()) {
          calendar_.adjust();
        } else {
          calendar_.second();
        }
      }
    }
  }
  void cycles(int count) {
    advance(count * kCycleTicks[speed_]);
    for (std::size_t index = 0; index < timers_.size(); ++index) {
      Timer& timer = timers_[index];
      if (!timer.runs()) {
        continue;
      }
      timer.left -= count;
      if (timer.left <= 0) {
        const int period = static_cast<int>(timer.reload + 1) * timer.cycles();
        do {
          timer.left += period;
        } while (timer.left <= 0);
        latch_ |= kTimerInterrupt[index];
        update_interrupts();
      }
    }
  }

  // ---- interrupts ----
  // What rises is kept until the program has seen to it. A button isn't kept, and asks only while its interrupt is
  // wanted: the ROM leaves its frame's interrupt at once when it finds one here.
  [[nodiscard]] std::uint32_t requests() const { return latch_ | (inputs_ & mask_ & kButtonBits); }
  void set_inputs(std::uint32_t levels) {
    latch_ |= levels & ~inputs_ & ~kButtonBits;
    inputs_ = levels;
    update_interrupts();
  }
  void update_interrupts() {
    const std::uint32_t wanted = requests() & mask_;
    cpu_.set_irq((wanted & ~kFast) != 0);
    cpu_.set_fiq((wanted & kFast) != 0);
    if (wanted != 0) {
      asleep_ = false;
    }
  }

  // ---- memory ----
  // Which block is where: the registers say for each block where it goes.
  void map_banks() {
    mapped_.fill(kNoBlock);
    for (std::size_t block = banks_.size(); block-- > 0;) {
      if ((bank_flags_ >> block & 1) != 0) {
        mapped_[banks_[block] & 0xF] = static_cast<std::uint8_t>(block);
      }
    }
  }
  static std::uint32_t from(std::span<const std::uint8_t> memory, std::size_t at, unsigned bytes) {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < bytes; ++index) {
      value |= std::uint32_t{memory[at + index]} << (index * 8);
    }
    return value;
  }
  static void into(std::span<std::uint8_t> memory, std::size_t at, std::uint32_t value, unsigned bytes) {
    for (unsigned index = 0; index < bytes; ++index) {
      memory[at + index] = static_cast<std::uint8_t>(value >> (index * 8));
    }
  }
  // The memories alone; none: nobody is there, or a register is.
  [[nodiscard]] std::optional<std::uint32_t> memory(std::uint32_t address, unsigned bytes) const {
    switch (address >> 24) {
    case 0x00:
      return rom_at_zero_ ? from(rom_, address % kRomSize, bytes) : from(ram_, address % kRamSize, bytes);
    case 0x02: {
      const std::uint32_t block = (address & 0xFFFFFF) / kBlockSize;
      if (block >= mapped_.size() || mapped_[block] == kNoBlock) {
        return std::nullopt;
      }
      return from(flash_, mapped_[block] * kBlockSize + address % kBlockSize, bytes);
    }
    case 0x04:
      return from(rom_, address % kRomSize, bytes);
    case 0x08:
      return from(flash_, address % devices::kPsxCardSize, bytes);
    default:
      return std::nullopt;
    }
  }
  [[nodiscard]] std::uint32_t peek(std::uint32_t address, unsigned bytes) const {
    return memory(address & ~(bytes - 1), bytes).value_or(0);
  }
  [[nodiscard]] static bool is_ram(std::uint32_t address) { return address >> 24 == 0; }
  // One more for the flash memory and the ROM when the program says that the processor is too quick for them.
  [[nodiscard]] int slow(std::uint32_t address) const {
    const std::uint32_t region = address >> 24;
    return (wait2_ & 0x10) != 0 && (region == 0x02 || region == 0x08) ? 1 : 0;
  }

  // ---- the processor's side (devices::Arm7Tdmi) ----
  std::uint32_t arm7_fetch(std::uint32_t address, bool thumb, bool /*sequential*/) {
    cycles(is_ram(address) || thumb ? 1 + slow(address) : 2 + slow(address));
    const auto value = memory(address, thumb ? 2 : 4);
    if (!value) {
      cpu_.abort();
      return 0;
    }
    if (!thumb) {
      last_arm_fetch_ = address;
    }
    return *value;
  }
  std::uint32_t arm7_read(std::uint32_t address, unsigned bytes, bool /*sequential*/) {
    const std::uint32_t region = address >> 24;
    cycles(region == 0x00 || region == 0x06 ? 1 + static_cast<int>(wait2_ >> 5 & 1) : 2 + slow(address));
    if (const auto value = memory(address, bytes)) {
      if (region == 0x00) {
        if (bytes == 4) {
          last_ram_read_ = *value;
        }
        return *value;
      }
      return bytes == 1 ? undriven(address) : *value;
    }
    if (region < 0x06 || region == 0x07 || region == 0x09 || region > 0x0D) {
      cpu_.abort();
      return 0;
    }
    if (address >= 0x06000300 && address < 0x06000400) {
      if (bytes == 1) {
        return undriven(address);
      }
      const std::size_t at = (address & 0xFF) / 2;
      const auto half = [&](std::size_t index) {
        return std::uint32_t{index < kExtra.size() ? kExtra[index] : 0xFFFFU};
      };
      return bytes == 2 ? half(at) : half(at) | half(at + 1) << 16;
    }
    return read_register(address & ~3U) >> (address & 3) * 8;
  }
  // The flash memory and the ROM don't answer for a byte alone: what comes is left over from other accesses. In Thumb
  // code its lower half is from the last ARM instruction's fetch. After an interrupt that would be the end of the ROM's
  // handler, whose word can't be right: Rockman 2 to 5 take such a byte for an address, write there, and would destroy
  // the ROM's jumps in RAM. What a real one has then isn't known; this is what the end of a ROM call leaves, which does
  // no harm.
  [[nodiscard]] std::uint32_t undriven(std::uint32_t address) const {
    std::uint32_t fetched = cpu_.prefetched();
    if (cpu_.thumb()) {
      constexpr std::uint32_t kAfterException = 0x0688;
      constexpr std::uint32_t kReturn = 0x0E508000, kFromException = 0x08508000; // LDM with the PC and the flags
      const bool exception = (peek(last_arm_fetch_ - 8, 4) & kReturn) == kFromException;
      fetched = fetched << 16 | (exception ? kAfterException : peek(last_arm_fetch_, 4) & 0xFFFF);
    }
    constexpr std::uint32_t kKept = 0xFFFFFFD0;
    return (fetched | (last_ram_read_ & kKept)) >> (address & 3) * 8 & 0xFF;
  }
  void arm7_write(std::uint32_t address, std::uint32_t value, unsigned bytes, bool /*sequential*/) {
    const std::uint32_t region = address >> 24;
    cycles(region == 0x00 || region == 0x06 ? 1 + static_cast<int>(wait2_ >> 5 & 1) : 2 + slow(address));
    switch (region) {
    case 0x00:
      into(ram_, address % kRamSize, value, bytes);
      return;
    case 0x02:
    case 0x04:
      return;
    case 0x08:
      write_flash(address % devices::kPsxCardSize, value, bytes);
      return;
    case 0x06:
    case 0x0A:
    case 0x0B:
    case 0x0C:
    case 0x0D:
      if (address >= 0x0D000100 && address < 0x0D000180) {
        into(display_, address & 0x7F, value, bytes);
        return;
      }
      write_register(address & ~3U, value << (address & 3) * 8);
      return;
    default:
      cpu_.abort();
      return;
    }
  }
  void arm7_idle(int count) { cycles(count); }

  // Three words to two addresses open it for 128 bytes.
  void write_flash(std::uint32_t at, std::uint32_t value, unsigned bytes) {
    constexpr std::uint32_t kFirstKey = 0x55AA, kSecondKey = 0x2A54;
    constexpr int kOpen = 3;
    constexpr std::int64_t kWriting = 4000; // cycles
    if (unlock_ < kOpen) {
      constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, kOpen> kKeys = {
          {{kFirstKey, 0xFFAA}, {kSecondKey, 0xFF55}, {kFirstKey, 0xFFA0}}};
      const auto& [key_at, key] = kKeys[static_cast<std::size_t>(unlock_)];
      unlock_ = at == key_at && (value & 0xFFFF) == key ? unlock_ + 1 : 0;
      return;
    }
    if ((wait2_ & 0x20) != 0) {
      into(flash_, at, value, bytes);
      flash_ready_ = clock_ + kWriting * kCycleTicks[speed_];
    }
  }

  [[nodiscard]] std::uint32_t read_register(std::uint32_t address) {
    switch (address) {
    case 0x06000000:
      return 1; // the ROM's menu waits for this bit
    case 0x06000008:
      return bank_flags_;
    case 0x0600000C:
      return wait1_;
    case 0x06000010:
      return (wait2_ & ~4U) | (clock_ >= flash_ready_ ? 4 : 0);
    case 0x0A000000:
      return requests();
    case 0x0A000004:
      polled_ = true;
      return inputs_;
    case 0x0B000000:
      return speed_ | 0x10; // it changes at once
    case 0x0B800000:
      return calendar_.mode();
    case 0x0B80000C:
      return calendar_.date();
    case 0x0D000000:
      return lcd_mode_;
    case 0x0D000004:
      return lcd_calibration_;
    case 0x0D80000C:
      return ports_; // bit 4 would say that it sits in a console: programs then turn the picture round, or leave
    case 0x0D800010:
      return dac_control_;
    case 0x0D800014:
      return dac_;
    default:
      break;
    }
    if (address >= 0x06000100 && address < 0x06000140) {
      return banks_[(address & 0x3F) / 4];
    }
    if (address >= 0x0D000100 && address < 0x0D000180) {
      return from(display_, address & 0x7C, 4);
    }
    switch (address >> 20) {
    case 0x0A0:
      return mask_;
    case 0x0A8: {
      const std::uint32_t index = address >> 4 & 0xF;
      if (index >= timers_.size()) {
        return timers_[0].reload;
      }
      const Timer& timer = timers_[index];
      switch (address & 0xC) {
      case 0x4:
        return static_cast<std::uint32_t>(std::max(timer.left - 1, 0) / timer.cycles());
      case 0x8:
        return timer.mode;
      default:
        return timer.reload;
      }
    }
    case 0x0B8:
      return calendar_.time();
    default:
      return 0;
    }
  }

  void write_register(std::uint32_t address, std::uint32_t value) {
    switch (address) {
    case 0x06000000:
      if ((value & 3) == 3) {
        rom_at_zero_ = false;
      }
      return;
    case 0x06000008:
      bank_flags_ = value & 0xFFFF;
      map_banks();
      return;
    case 0x0600000C:
      wait1_ = value;
      return;
    case 0x06000010:
      wait2_ = value;
      unlock_ = 0;
      return;
    case 0x0A000008:
      mask_ |= value & kAllInterrupts;
      update_interrupts();
      return;
    case 0x0A00000C:
      mask_ &= ~value;
      update_interrupts();
      return;
    case 0x0A000010:
      latch_ &= ~value;
      update_interrupts();
      return;
    case 0x0B000000:
      speed_ = std::clamp(value & 0xF, 1U, 8U);
      return;
    case 0x0B000004:
      if ((value & 1) != 0 && (requests() & mask_) == 0) {
        asleep_ = true;
      }
      return;
    case 0x0B800000:
      calendar_.set_mode(value);
      clock_edge_ = std::min(clock_edge_, kTicksPerSecond / (calendar_.paused() ? 4096 : 1) / 2);
      return;
    case 0x0B800004:
      calendar_.ask_to_adjust();
      return;
    case 0x0D000000:
      lcd_mode_ = value;
      return;
    case 0x0D000004:
      lcd_calibration_ = value;
      return;
    case 0x0D800004:
      ports_ |= value & 0x7F; // a set bit is a thing that is off
      update_sound();
      return;
    case 0x0D800008:
      ports_ &= ~value;
      update_sound();
      return;
    case 0x0D800010:
      dac_control_ = value;
      update_sound();
      return;
    case 0x0D800014:
      dac_ = value & 0xFFFF;
      update_sound();
      return;
    default:
      break;
    }
    if (address >= 0x06000100 && address < 0x06000140) {
      banks_[(address & 0x3F) / 4] = value & 0xF;
      map_banks();
    } else if (address >= 0x0A800000 && address < 0x0A800030) {
      Timer& timer = timers_[address >> 4 & 3];
      switch (address & 0xC) {
      case 0x4:
        timer.left = static_cast<std::int32_t>((value & 0xFFFF) + 1) * timer.cycles();
        break;
      case 0x8: {
        const auto count = static_cast<std::int32_t>(std::max(timer.left - 1, 0) / timer.cycles());
        timer.mode = value & 7;
        timer.left = (count + 1) * timer.cycles();
        break;
      }
      default:
        timer.reload = value & 0xFFFF;
        break;
      }
    }
  }

  void update_sound() {
    const bool on = (dac_control_ & 1) != 0 && (ports_ & 0x20) == 0;
    const std::int32_t wanted = on ? static_cast<std::int16_t>(dac_) / 4 : 0;
    if (wanted != sound_) {
      synth_.add_delta(sound_time(), wanted - sound_, wanted - sound_);
      sound_ = wanted;
    }
  }

  void take_picture() {
    constexpr int kSpeed = 4; // sixteenths of its way that a dot goes in a picture
    constexpr std::uint32_t kOn = 0x40, kTurned = 0x80;
    // The first row and how many, by the draw mode.
    constexpr std::array<std::pair<int, int>, 8> kRows = {
        {{0, 32}, {0, 8}, {8, 8}, {16, 8}, {24, 8}, {0, 16}, {8, 16}, {16, 16}}};
    const auto [first, count] = kRows[lcd_mode_ & 7];
    for (int y = 0; y < kDots; ++y) {
      const bool shown = (lcd_mode_ & kOn) != 0 && y >= first && y < first + count;
      const std::uint32_t row = from(display_, static_cast<std::size_t>(y) * 4, 4);
      for (int x = 0; x < kDots; ++x) {
        const std::uint32_t wanted = shown && (row >> x & 1) != 0 ? ink_ : paper_;
        const int at = y * kDots + x;
        std::uint32_t& pixel =
            pixels_[static_cast<std::size_t>((lcd_mode_ & kTurned) != 0 ? kDots * kDots - 1 - at : at)];
        pixel = slow_ ? slow_dot(pixel, wanted, kSpeed) : wanted;
      }
    }
  }

  static constexpr std::uint8_t kNoBlock = 0xFF;
  // The flash memory's words apart: a serial number and the display's calibration, as one unit has them.
  static constexpr std::array<std::uint16_t, 8> kExtra = {0x6BE7, 0x426C, 0x05CA, 0xFFFF,
                                                          0x001A, 0xFFFF, 0x0010, 0xFFFF};

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, devices::kPsxCardSize> flash_{};
  std::array<std::uint8_t, 0x80> display_{};
  std::vector<std::uint8_t> original_;
  Cpu cpu_{*this};
  std::array<std::size_t, kButtons.size()> buttons_{};

  bool rom_at_zero_ = true;
  std::uint32_t last_arm_fetch_ = 0; // its address
  std::uint32_t last_ram_read_ = 0;
  std::uint32_t bank_flags_ = 0;
  std::array<std::uint32_t, 16> banks_{};
  std::array<std::uint8_t, 16> mapped_{};
  std::uint32_t wait1_ = 0;
  std::uint32_t wait2_ = 0;
  std::int32_t unlock_ = 0;
  std::int64_t flash_ready_ = 0;

  std::uint32_t inputs_ = 0;
  std::uint32_t latch_ = 0;
  std::uint32_t mask_ = 0;
  std::array<Timer, 3> timers_{};
  std::uint32_t speed_ = 5;
  bool asleep_ = false;
  Calendar calendar_;
  std::int32_t clock_edge_ = kTicksPerSecond / 2; // until the clock's signal changes

  std::uint32_t lcd_mode_ = 0;
  std::uint32_t lcd_calibration_ = 0;
  std::uint32_t ports_ = 0;
  std::uint32_t dac_control_ = 0;
  std::uint32_t dac_ = 0;
  std::int32_t sound_ = 0;

  bool slow_ = true;
  std::uint32_t paper_ = 0;
  std::uint32_t ink_ = 0;
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(kDots * kDots, kOpaque);

  CartridgeBatteries batteries_{"PocketStation"};
  ImageSlot slot_;
  SlotBay bay_;
  Arm7Debug<Cpu> debug_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain display_domain_{"Display RAM", std::span<std::uint8_t>(display_)};
  ByteSpanDomain flash_domain_{"Flash", std::span<std::uint8_t>(flash_)};
};

class PockstatFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "pockstat",
        "",
        "PocketStation",
        "Sony PocketStation (SCPH-4000)",
        "Vitrine contributors",
        "The PlayStation's memory card with a display, sold in Japan from 1999: a clock, and the "
        "small programs that came with games such as Final Fantasy VIII.",
        "Sony",
        1999};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "ARM7TDMI, 63 kHz to 8 MHz", "liquid crystal display of 32 by 32 dots",
                                             "a converter that the program feeds", "2K, 128K of flash memory",
                                             "its flash memory, a PlayStation memory card"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("rom", "ROM", "The version of the console's own software.", "061",
                      {{"061", "061 (the first)"}, {"110", "110 (later)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("lcd_colours", "Panel's colours", "The grey of a panel without a light. Without it, white.",
                      true);
      schema.add_bool("slow_lcd", "Slow LCD", "The panel is slow: what moves leaves a trail.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"pockstat.bios",
         "PocketStation ROM, version 061",
         true,
         {{"6ae880493ddde880827d1e9f08e9cb2c38f9f2ec", kRomSize, "kernel.bin", KnownDump::Status::Ideal}}},
        {"pockstat.bios_110",
         "PocketStation ROM, version 110",
         false,
         {{"b29a77bd9f91ce72582015ee6f6b6a740f1cc505", kRomSize, "J110-Vita.bin", KnownDump::Status::Acceptable}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Button& button : kButtons) {
      keys[button.control] = button.binding;
    }
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& pockstat_factory() {
  static const PockstatFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
