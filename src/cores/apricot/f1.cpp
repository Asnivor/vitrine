// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/act/apricotf.cpp (the memory, the ports, the wiring and the display)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Apricot F1 and F2 (1984): the family's cheaper machines, with a colour display out of the main memory, Zilog's
// chips for the timers and the serial lines, and a keyboard without a wire. Its ports:
//
//   00  the printer's data          20  Z80 SIO: the keyboard and the loudspeaker (A), the serial port (B)
//   01  eight lines, by address     30  what a Z80 would fetch at the end of an interrupt, for the two chips
//   10  Z80 CTC                     40  WD2797: floppy disks
//
// The disk controller stops the processor through its TEST and NMI pins: there is no DMA. See docs/apricot.md.

#include "cores/apricot/f1.h"

#include "cores/apricot/f1_keyboard.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores::apricot {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 4'666'667; // 14 MHz / 3

// Lines of 896 dots at 14 MHz: 312 of them, or 260 when 200 are shown. A frame here is the longer one's.
constexpr int kLineDots = 896;
constexpr int kDotsPerClock = 3;
constexpr int kWidth = 640;
constexpr int kBlankDots = kLineDots - kWidth; // at the start of each line
constexpr int kHeight = 256;
constexpr int kLines = 312;
constexpr int kShortHeight = 200;
constexpr int kShortLines = 260;
constexpr int kFrameClocks = kLines * kLineDots / kDotsPerClock;
constexpr std::size_t kSharedBytes = 256 * 1024; // the memory that the display reads

constexpr std::uint32_t kPaletteStart = 0xE0000;
constexpr std::uint32_t kPaletteEnd = 0xE0020;
constexpr std::uint32_t kRomStart = 0xF8000;

constexpr int kKeyboardChannel = 0; // and the loudspeaker's
constexpr int kSerialChannel = 1;

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  std::vector<std::uint8_t> rom(kF1RomBytes);
  for (std::size_t half = 0; half < kF1Firmware.size(); ++half) {
    const auto data = params.firmware ? params.firmware(kF1Firmware[half]) : std::nullopt;
    if (!data || data->size() != kF1RomBytes / 2) {
      throw std::runtime_error(std::string("The Apricot F1 needs its firmware (") + kF1Firmware[half] +
                               "): see the firmware manager.");
    }
    for (std::size_t index = 0; index < data->size(); ++index) {
      rom[index * 2 + half] = (*data)[index];
    }
  }
  return rom;
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  constexpr std::size_t kKilobyte = 1024;
  const std::string kilobytes = params.sync_settings.get_string("memory");
  for (const std::size_t size : {std::size_t{384}, std::size_t{512}, std::size_t{640}, std::size_t{768}}) {
    if (kilobytes == std::to_string(size)) {
      return size * kKilobyte;
    }
  }
  return 256 * kKilobyte;
}

PcDriveSlot make_drive(const char* id, const char* label) {
  return PcDriveSlot({id, label, PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy35, "3.5inch",
                     kClockHz);
}

class ApricotF1 final : public MachineBase, private OnScreenKeyboard, private Printer {
public:
  explicit ApricotF1(const CoreCreateParams& params)
      : MachineBase("Apricot F1 Controller", kClockHz, kFrameClocks), ram_(ram_bytes(params)), rom_(load_rom(params)),
        keyboard_(controller_), drives_{make_drive("drive_a", "Drive A"), make_drive("drive_b", "Drive B")},
        unit_(*this) {
    add_power_buttons();
    const std::size_t floppy_drives = params.sync_settings.get_string("model") == "f2" ? 2 : 1;
    for (std::size_t index = 0; index < drives_.size(); ++index) {
      floppy_.drives[index] = &drives_[index].drive();
      if (index < floppy_drives) {
        reports_.attach(drives_[index]);
        media_.attach(drives_[index]);
      }
    }
    floppy_.paced_reads = true;
    floppy_.configure_timing(kClockHz);
    floppy_.set_rates(true, false);
    timers_.set_zero_count_listener(
        [](void* machine, int channel, std::int64_t cycle) {
          static_cast<ApricotF1*>(machine)->timer_pulse(channel, cycle * kClocksPerTimerClock);
        },
        this);

    ram_domain_.rebind(ram_);
    palette_domain_.rebind(palette_);
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(palette_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    picture_.assign(static_cast<std::size_t>(kWidth * kHeight), 0xFF000000);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 640;
    constexpr int kVirtualHeight = 480;
    return {picture_.data(), kWidth, height(), kWidth, kVirtualWidth, kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("apricot_f1", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("palette", std::span(palette_));
      archive.sync_array("lines", std::span(lines_));
      archive.sync("printer_data", printer_data_);
      archive.sync("acknowledge_until", acknowledge_until_);
      archive.sync("side", side_);
      archive.sync("line", line_);
      archive.sync("line_start", line_start_);
      archive.sync("short_picture", short_picture_);
      archive.sync("baud_pulses", baud_pulses_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("key_time", key_time_);
      archive.sync("speaker_bit", speaker_bit_);
      archive.sync("sound_level", sound_level_);
      archive.sync("interrupt_end", interrupt_end_);
      archive.sync("vector", vector_);
      archive.sync("vector_waits", vector_waits_);
      keyboard_.sync_state(archive);
      timers_.sync_state(archive);
      serial_.sync_state(archive);
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      unit_.sync_state(archive);
    });
  }

  // ---- the 8086's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool word) {
    const std::uint8_t low = peek(address);
    return static_cast<std::uint16_t>(word ? low | peek(address + 1) << 8 : low);
  }
  void write_memory(std::uint32_t address, std::uint16_t value, bool word) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
    if (word) {
      poke(address + 1, static_cast<std::uint8_t>(value >> 8));
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address % kF1RomBytes];
    }
    if (address >= kPaletteStart && address < kPaletteEnd) {
      return palette_[address - kPaletteStart];
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kPaletteStart && address < kPaletteEnd) {
      palette_[address - kPaletteStart] = value;
    }
  }
  // While a line is shown, the display leaves the processor one memory cycle in every 16 dots.
  [[nodiscard]] int memory_wait(std::uint32_t address) const {
    constexpr int kSlotDots = 16;
    if (address >= kSharedBytes || line_ >= height()) {
      return 0;
    }
    const std::int64_t dot = unit_.now() * kDotsPerClock - line_start_;
    if (dot < kBlankDots || dot >= kLineDots) {
      return 0;
    }
    const auto past = static_cast<int>(dot % kSlotDots);
    return past == 0 ? 0 : (kSlotDots - past + kDotsPerClock - 1) / kDotsPerClock;
  }
  [[nodiscard]] static int io_wait(std::uint16_t) { return 0; }

  std::uint16_t read_io(std::uint16_t port, bool word) {
    const int low = (port & 1) == 0 ? read_port(port) : 0xFF;
    update_lines();
    return static_cast<std::uint16_t>(word ? low | 0xFF00 : low);
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool word) {
    if ((port & 1) == 0) {
      write_port(port, static_cast<std::uint8_t>(value & 0xFF));
      if (word) {
        write_line(port, (value >> 8 & 1) != 0);
      }
    } else {
      write_line(port, (value & 1) != 0);
    }
    update_lines();
  }
  // The 8086 acknowledges in two cycles and takes the vector from the second, where a Z80 has only one: the chips
  // answer the first, and what they said is there for the second.
  std::uint8_t acknowledge_interrupt() {
    if (vector_waits_) {
      vector_waits_ = false;
      return vector_;
    }
    vector_waits_ = true;
    vector_ = 0xFF;
    if (serial_.interrupt_request()) {
      vector_ = serial_.acknowledge();
    } else if (timers_.interrupt_request()) {
      vector_ = timers_.acknowledge();
    }
    update_lines();
    return vector_;
  }

  void run_to(std::int64_t now) {
    if (now <= clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    run_video();
    run_timers();
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
      drive.drive().motor_on = lines_[kMotor] != 0 && drive.drive().disk != nullptr;
    }
    floppy_.clock(static_cast<int>(now - floppy_time_));
    floppy_time_ = now;
    run_keyboard();
    serial_.set_cts(kKeyboardChannel, now < acknowledge_until_);
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 32; // clocks: 7 us
    return clock_ + kSlice;
  }

private:
  static constexpr std::int64_t kClocksPerTimerClock = 2;

  // The eight lines by their addresses.
  enum Line : std::uint8_t { kDriveA, kHeadLoad, kMotor, kTall, kWide, kLight0, kLight1, kStrobe, kLineCount };

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    palette_.fill(0);
    keyboard_.power_on();
    reset_line();
  }

  void reset_line() override {
    lines_.fill(0);
    acknowledge_until_ = 0;
    interrupt_end_ = false;
    vector_waits_ = false;
    side_ = 0;
    speaker_bit_ = 0;
    timers_.reset();
    serial_.reset();
    serial_.set_dcd(kSerialChannel, false);
    serial_.set_cts(kSerialChannel, false);
    serial_.set_cts(kKeyboardChannel, false); // the printer isn't busy
    floppy_.reset();
    select_drive();
    update_lines();
    unit_.reset();
  }

  // ---- ports ----
  [[nodiscard]] int read_port(int port) {
    const int function = port >> 1 & 3;
    switch (port >> 3) {
    case 2: return timers_.read(function, clock_ / kClocksPerTimerClock);
    case 4: return serial_.read(function >> 1, (function & 1) != 0);
    case 8:
      switch (function) {
      case 0: return floppy_.read_status();
      case 1: return floppy_.read_track();
      case 2: return floppy_.read_sector();
      default: return floppy_.read_data();
      }
    default: return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    const int function = port >> 1 & 3;
    switch (port >> 3) {
    case 0:
      if (function == 0) {
        printer_data_ = value;
      }
      break;
    case 2: timers_.write(function, value, clock_ / kClocksPerTimerClock); break;
    case 4: serial_.write(function >> 1, (function & 1) != 0, value); break;
    case 6: end_interrupt(value); break;
    case 8: write_floppy(function, value); break;
    default: break;
    }
  }

  void write_floppy(int function, std::uint8_t value) {
    switch (function) {
    case 0:
      if (value >= 0x80 && (value & 0xF0) != 0xD0) {
        side_ = value >> 1 & 1; // the WD2797 gives the side from its command
        select_drive();
      }
      floppy_.write_command(value);
      break;
    case 1: floppy_.write_track(value); break;
    case 2: floppy_.write_sector(value); break;
    default: floppy_.write_data(value); break;
    }
  }

  // Zilog's chips watch a Z80's fetches for RETI, which is ED 4D. This processor has to say it to them.
  void end_interrupt(std::uint8_t value) {
    constexpr std::uint8_t kPrefix = 0xED;
    constexpr std::uint8_t kReturn = 0x4D;
    if (interrupt_end_ && value == kReturn) {
      if (serial_.ieo(true)) {
        timers_.reti();
      } else {
        serial_.reti();
      }
    }
    interrupt_end_ = value == kPrefix;
  }

  void write_line(int port, bool high) {
    constexpr int kLastPort = 0x0F;
    constexpr int kAcknowledgeClocks = 50;
    if (port > kLastPort) {
      return;
    }
    const auto line = static_cast<std::size_t>(port >> 1 & 7);
    if (line == kStrobe && high && lines_[kStrobe] == 0) {
      printed_.push_back(printer_data_);
      acknowledge_until_ = clock_ + kAcknowledgeClocks;
    }
    lines_[line] = high ? 1 : 0;
    if (line == kDriveA) {
      select_drive();
    }
  }

  void select_drive() { floppy_.set_system(lines_[kDriveA] != 0 ? 0 : 1, side_, true); }

  void update_lines() {
    unit_.cpu().set_intr(serial_.interrupt_request() || (serial_.ieo(true) && timers_.interrupt_request()));
    unit_.cpu().set_nmi(floppy_.int_request());
    unit_.cpu().set_busy(!floppy_.data_request());
  }

  // ---- the display ----
  // A table in memory says where each line starts. A word gives eight dots of two bits or, in 40 columns, four of four.
  void run_video() {
    while (line_start_ + kLineDots <= clock_ * kDotsPerClock) {
      if (line_ < height()) {
        draw_line(line_);
      }
      line_start_ += kLineDots;
      ++line_;
      if (line_ == height()) {
        timers_.pulse_trigger(kFrameTimer, clock_ / kClocksPerTimerClock);
      }
      if (line_ >= (short_picture_ ? kShortLines : kLines)) {
        line_ = 0;
        short_picture_ = lines_[kTall] == 0;
      }
    }
  }
  [[nodiscard]] int height() const { return short_picture_ ? kShortHeight : kHeight; }

  [[nodiscard]] int video_word(std::uint32_t address) const {
    const std::size_t at = address % kSharedBytes;
    return ram_[at] | ram_[at + 1] << 8;
  }

  // Each colour is a bit for each gun and one for all three.
  [[nodiscard]] std::uint32_t colour(int index) const {
    const int value = palette_[static_cast<std::size_t>(index) * 2];
    const int bright = value & 1;
    const auto gun = [&](int bit) {
      constexpr std::uint32_t kStep = 0x55;
      return static_cast<std::uint32_t>((value >> bit & 1) << 1 | bright) * kStep;
    };
    return 0xFF000000 | gun(1) << 16 | gun(2) << 8 | gun(3);
  }

  void draw_line(int line) {
    constexpr std::uint32_t kTable = 0x1E00;
    constexpr int kWords = kWidth / 8;
    const auto start = static_cast<std::uint32_t>(video_word(kTable + static_cast<std::uint32_t>(line) * 2)) * 2;
    std::array<std::uint32_t, 16> colours{};
    for (int index = 0; index < 16; ++index) {
      colours[static_cast<std::size_t>(index)] = colour(index);
    }
    std::uint32_t* out = &picture_[static_cast<std::size_t>(line * kWidth)];
    for (int column = 0; column < kWords; ++column) {
      const int data = video_word(start + static_cast<std::uint32_t>(column) * 2);
      if (lines_[kWide] != 0) {
        // The shift registers are wired for 40 columns, so a dot has the palette's address lines 3 and 1, and the dot
        // after it is on lines 2 and 0. Programs give the colours that differ only by those the same value.
        constexpr int kOwnLines = 0x8080;
        constexpr int kNextLines = 0x4040;
        for (int shifted = data, dot = 0; dot < 8; ++dot, shifted = (shifted & 0x7F7F) << 1) {
          const int own = shifted & kOwnLines;
          const int next = shifted & kNextLines;
          const int entry = (own >> 12 & 8) | (own >> 6 & 2) | (next >> 12 & 4) | (next >> 6 & 1);
          *out++ = colours[static_cast<std::size_t>(entry)];
        }
      } else {
        for (int bit = 6; bit >= 0; bit -= 2) {
          const std::uint32_t dot = colours[static_cast<std::size_t>((data >> (bit + 8) & 3) << 2 | (data >> bit & 3))];
          *out++ = dot;
          *out++ = dot;
        }
      }
    }
  }

  // ---- clocks ----
  static constexpr int kSerialTimer = 1;
  static constexpr int kSpeakerTimer = 2;
  static constexpr int kFrameTimer = 3;

  // Two of the timers count a clock of 14 MHz / 91.
  void run_timers() {
    constexpr std::int64_t kPulseDots = 91;
    while ((baud_pulses_ + 1) * kPulseDots <= clock_ * kDotsPerClock) {
      ++baud_pulses_;
      const std::int64_t cycle = baud_pulses_ * kPulseDots / kDotsPerClock / kClocksPerTimerClock;
      timers_.pulse_trigger(kSerialTimer, cycle);
      timers_.pulse_trigger(kSpeakerTimer, cycle);
    }
    timers_.run_to(clock_ / kClocksPerTimerClock);
  }

  void timer_pulse(int channel, std::int64_t time) {
    if (channel == kSerialTimer) {
      serial_.clock(kSerialChannel);
    } else if (channel == kSpeakerTimer) {
      serial_.clock(kKeyboardChannel);
      clock_speaker(time);
    }
  }

  // The loudspeaker is on the SIO's data line. Channel A is synchronous, so with nothing to send the chip repeats its
  // synchronising character, which the ROM has set to 01010101: a tone. A program can send other patterns as data. Two
  // modem lines set how loud it is.
  void clock_speaker(std::int64_t time) {
    constexpr int kSyncCharacter = 6;
    constexpr int kTransmitControl = 5;
    constexpr int kSoftest = 0x02; // RTS
    constexpr int kSofter = 0x80;  // DTR
    constexpr int kTransmits = 0x08;
    constexpr int kLoudest = 6000;
    const bool sending = serial_.tx_busy(kKeyboardChannel);
    speaker_bit_ = sending ? std::uint8_t{7} : static_cast<std::uint8_t>((speaker_bit_ + 1) & 7);
    const int control = serial_.wr(kKeyboardChannel, kTransmitControl);
    const bool pattern = sending ? serial_.synchronous_bit(kKeyboardChannel)
                                 : (serial_.wr(kKeyboardChannel, kSyncCharacter) >> speaker_bit_ & 1) != 0;
    const bool high = (control & kTransmits) == 0 || pattern;
    const int quieter = ((control & kSofter) != 0 ? 2 : 0) + ((control & kSoftest) != 0 ? 1 : 0);
    const int level = high ? 0 : (kLoudest >> quieter) * volume_ / 100;
    if (level != sound_level_) {
      const std::int64_t at = std::clamp<std::int64_t>(frame_cycle_ - (clock_ - time), 0, frame_cycles_ - 1);
      synth_.add_delta(static_cast<std::uint32_t>(at), level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  void run_keyboard() {
    constexpr std::int64_t kCrystalHz = 32'768;
    constexpr std::int64_t kCharacterClocks = std::int64_t{kClockHz} * 8 * 260 / 1'000'000; // bits of 260 us
    keyboard_.run_clock_to(clock_ / kClockHz * kCrystalHz + clock_ % kClockHz * kCrystalHz / kClockHz);
    if (keyboard_.waiting() && clock_ >= key_time_) {
      key_time_ = clock_ + kCharacterClocks;
      polled_ = true;
      serial_.receive(kKeyboardChannel, keyboard_.take());
    }
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"apricot"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kPaletteEnd - kPaletteStart> palette_{};
  std::vector<std::uint32_t> picture_;

  F1Keyboard keyboard_;
  devices::Z80Ctc timers_;
  devices::Z80Dart serial_;

  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  int side_ = 0;
  std::int64_t floppy_time_ = 0;

  std::array<std::uint8_t, kLineCount> lines_{};
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  std::int64_t acknowledge_until_ = 0;
  bool interrupt_end_ = false;
  std::uint8_t vector_ = 0xFF;  // from the interrupt acknowledge's first cycle
  bool vector_waits_ = false;   // for the second

  int line_ = 0;                // the one the display is on
  std::int64_t line_start_ = 0; // in dots
  bool short_picture_ = false;
  std::int64_t baud_pulses_ = 0;
  std::int64_t key_time_ = 0;
  std::uint8_t speaker_bit_ = 0;
  int sound_level_ = 0;
  int volume_ = 75;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain palette_domain_{"Palette", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I8086Unit<ApricotF1> unit_;
};

} // namespace

std::unique_ptr<emu::Core> make_f1(const emu::CoreCreateParams& params) { return std::make_unique<ApricotF1>(params); }

} // namespace vitrine::cores::apricot
