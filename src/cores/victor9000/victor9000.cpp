// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME src/mame/act/victor9k.cpp (the memory and the wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Victor 9000 of 1982, sold in Europe as the Sirius 1: Chuck Peddle's 8088 machine, which runs MS-DOS and CP/M-86
// and isn't an IBM PC in anything else. It has no ports: every chip is in the memory.
//
//   00000  RAM, 128K to 896K        E8000  HD46505S (a 6845)
//   E0000  8259: interrupts         E8020  6522: IEEE-488 or printer
//   E0020  8253: timers             E8040  6522: keyboard, brightness
//   E0040  uPD7201: serial ports    E8060  MC6852: the codec's bits
//   F0000  the display's cells      E8080  6522: the user port, the codec's clock
//   FE000  ROM                      E80A0  the three 6522s of the disk controller
//
// The page from EF000 is an expansion card's, a hard disk's controller first of all: both ROMs write there to see
// whether there is one, so the chips below must not answer in it.
//
// See docs/victor9000.md.

#include "cores/victor9000/victor9000.h"

#include "cores/shared/cell_video.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/victor9000/drive_slot.h"
#include "cores/victor9000/floppy.h"
#include "cores/victor9000/keyboard.h"
#include "cores/victor9000/via_rest.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/mc6852/mc6852.h"
#include "devices/io/via6522/via6522.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/hc55516/hc55516.h"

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

constexpr int kClockHz = 5'000'000;
constexpr int kClocksPerMicrosecond = 5;
// A field of the display as the ROM sets it: 214 and a half lines of 93 cells of ten dots, at 15 MHz.
constexpr int kFrameClocks = 66'495;
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomBytes = 0x2000;
constexpr std::uint32_t kChipsStart = 0xE0000;
constexpr std::uint32_t kChipsEnd = 0xEF000;
constexpr std::uint32_t kCellsStart = 0xF0000;
constexpr std::uint32_t kRomStart = 0xF8000;

struct RomVersion {
  const char* id;
  const char* label;
  std::array<const char*, 2> firmware;
  std::array<const char*, 2> sha1;
};
constexpr std::array<RomVersion, 2> kVersions = {{
    {"universal",
     "Universal (F3F7)",
     {"victor9000.universal.fe", "victor9000.universal.ff"},
     {"8784e9aa7eb9439f81e18b8e223c94714e033911", "eccf428f62ef94ab85f4a43ba59ae6a066244a66"}},
    {"old",
     "The first",
     {"victor9000.old.fe", "victor9000.old.ff"},
     {"b22f7e5d66404185395d8effbf57efded0079a92", "3ee8e0c15186bbd5768b550ecc1fa3b6b1dbb928"}},
}};

struct OtherFirmware {
  const char* id;
  const char* description;
  const char* sha1;
  std::size_t bytes;
};
constexpr OtherFirmware kSpeedProgram = {"victor9000.motor", "Victor 9000: the disk motors' 8048 (36080)",
                                         "b3a11bb65105db66ae1985b6f482aab6ea1da38b", 0x400};
constexpr OtherFirmware kCodeTable = {"victor9000.gcr", "Victor 9000: the disk controller's GCR table (100836-001)",
                                      "6eeff3d2063ae2d97452101aa61e27ef83a467e5", 0x800};
constexpr OtherFirmware kKeyboardProgram = {"victor9000.keyboard", "Victor 9000: the keyboard's 8021 (20-8021-139)",
                                            "61d92ba90f98f8978bbd9303c1ac3134cde8cdcb", 0x400};

std::vector<std::uint8_t> load_firmware(const CoreCreateParams& params, const char* id, std::size_t bytes) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != bytes) {
    throw std::runtime_error(std::string("The Victor 9000 needs its firmware (") + id + "): see the firmware manager.");
  }
  return *std::move(data);
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  const std::string wanted = params.sync_settings.get_string("rom");
  const auto found = std::ranges::find_if(kVersions, [&](const RomVersion& version) { return wanted == version.id; });
  const RomVersion& version = found != kVersions.end() ? *found : kVersions.front();
  std::vector<std::uint8_t> rom;
  for (const char* id : version.firmware) {
    const auto half = load_firmware(params, id, kRomBytes / 2);
    rom.insert(rom.end(), half.begin(), half.end());
  }
  return rom;
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  const std::string kilobytes = params.sync_settings.get_string("memory");
  for (const std::size_t size : {std::size_t{128}, std::size_t{256}, std::size_t{512}, std::size_t{640}}) {
    if (kilobytes == std::to_string(size)) {
      return size * kKilobyte;
    }
  }
  return 896 * kKilobyte;
}

// The amplifier's filters after the codec: two of the second order at about 3.4 kHz, here four of the first in a row.
class SoundFilter {
public:
  void reset() { stages_ = {}; }
  // Every eight microseconds.
  int run(int input) {
    constexpr int kFraction = 256;
    constexpr int kRate = 21'250; // of 65536: 7.8 kHz each
    int value = input * kFraction;
    for (std::int32_t& stage : stages_) {
      stage += static_cast<std::int32_t>(static_cast<std::int64_t>(value - stage) * kRate / 65'536);
      value = stage;
    }
    return value / kFraction;
  }
  void sync_state(StateArchive& archive) { archive.sync_array("filter", std::span(stages_)); }

private:
  std::array<std::int32_t, 4> stages_{};
};

class Victor9000 final : public MachineBase,
                         private OnScreenKeyboard,
                         private Printer,
                         private DriveActivity,
                         private DriveLight {
public:
  explicit Victor9000(const CoreCreateParams& params)
      : MachineBase("Victor 9000 Controller", kClockHz, kFrameClocks), ram_(ram_bytes(params)), rom_(load_rom(params)),
        speed_program_(load_firmware(params, kSpeedProgram.id, kSpeedProgram.bytes)),
        code_table_(load_firmware(params, kCodeTable.id, kCodeTable.bytes)),
        keyboard_program_(load_firmware(params, kKeyboardProgram.id, kKeyboardProgram.bytes)),
        video_(CellVideo::Wiring::kVictor, ram_), keyboard_(controller_, keyboard_program_),
        floppy_(speed_program_, code_table_),
        slots_{victor9000::DriveSlot("drive_a", "Drive A", floppy_.drives()[0], kClockHz),
               victor9000::DriveSlot("drive_b", "Drive B", floppy_.drives()[1], kClockHz)},
        unit_(*this) {
    add_power_buttons();
    for (victor9000::DriveSlot& slot : slots_) {
      media_.attach(slot);
    }
    parallel_.set_shift_register(true); // the codec's volume
    panel_.set_shift_register(true);    // the keyboard's bits
    panel_.set_external_shift_clock(true);

    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_.cells());
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(*this);
    offer<DriveLight>(*this);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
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
    constexpr int kVirtualWidth = 800;
    constexpr int kVirtualHeight = 600;
    return {video_.picture().data(), CellVideo::kWidth, CellVideo::kHeight, CellVideo::kWidth,
            kVirtualWidth,           kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    const std::string monitor = settings.get_string("monitor");
    if (monitor == "amber") {
      phosphor_ = {255, 184, 64};
    } else if (monitor == "white") {
      phosphor_ = {255, 255, 255};
    } else {
      phosphor_ = {86, 255, 118};
    }
    light_screen();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("victor9000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("microseconds", microseconds_);
      archive.sync("timer_clocks", timer_clocks_);
      archive.sync("codec_clock", codec_clock_);
      archive.sync("codec_bit", codec_bit_);
      archive.sync("loudness", loudness_);
      archive.sync("sound_level", sound_level_);
      archive.sync("strobe", strobe_);
      archive.sync("acknowledge_left", acknowledge_left_);
      archive.sync("light", light_);
      filter_.sync_state(archive);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      interrupts_.sync_state(archive);
      timers_.sync_state(archive);
      serial_.sync_state(archive);
      parallel_.sync_state(archive);
      panel_.sync_state(archive);
      user_.sync_state(archive);
      parallel_rest_.sync_state(archive);
      panel_rest_.sync_state(archive);
      user_rest_.sync_state(archive);
      synchronous_.sync_state(archive);
      codec_.sync_state(archive);
      for (victor9000::DriveSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      floppy_.sync_state(archive);
      unit_.sync_state(archive);
      if (archive.is_reading()) {
        light_screen();
      }
    });
  }

  // ---- the 8088's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool) {
    if (address < kChipsStart || address >= kChipsEnd) {
      return peek(address);
    }
    run_to(unit_.now());
    set_pins(); // a 6522 lets go of its pins at the end of each cycle
    const std::uint8_t value = read_chip(address);
    update_lines();
    unit_.settle();
    return value;
  }
  void write_memory(std::uint32_t address, std::uint16_t value, bool) {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (address < kChipsStart || address >= kChipsEnd) {
      poke(address, byte);
      return;
    }
    run_to(unit_.now());
    write_chip(address, byte);
    update_lines();
    unit_.settle();
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address % kRomBytes];
    }
    return address >= kCellsStart ? video_.cells()[address % kCellBytes] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kCellsStart && address < kRomStart) {
      video_.cells()[address % kCellBytes] = value;
    }
  }
  [[nodiscard]] static int memory_wait(std::uint32_t) { return 0; }
  [[nodiscard]] static int io_wait(std::uint16_t) { return 0; }
  [[nodiscard]] static std::uint16_t read_io(std::uint16_t, bool) { return 0xFF; }
  static void write_io(std::uint16_t, std::uint16_t, bool) {}
  std::uint8_t acknowledge_interrupt() {
    const std::uint8_t vector = interrupts_.inta();
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    if (now <= clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now);
    run_timers(now);
    for (victor9000::DriveSlot& slot : slots_) {
      slot.run_to(now);
    }
    while ((microseconds_ + 1) * kClocksPerMicrosecond <= now) {
      ++microseconds_;
      tick();
    }
    update_lines();
  }

  // Every microsecond while a disk turns, as its bytes are on the processor's TEST pin. Otherwise only interrupts wait
  // for this, as the processor's accesses to the chips bring them up to date themselves.
  [[nodiscard]] std::int64_t next_event() const {
    constexpr int kQuietMicroseconds = 4;
    return (microseconds_ + (floppy_.turning() ? 1 : kQuietMicroseconds)) * kClocksPerMicrosecond;
  }

private:
  using Via = devices::Via6522;

  static constexpr std::size_t kCellBytes = CellVideo::kCells * 2;

  // A port's outputs, with the lines that are inputs pulled up.
  [[nodiscard]] static int outputs(const Via::Port& port) { return (port.or_ | ~port.ddr) & 0xFF; }
  [[nodiscard]] static std::uint8_t pins(const Via::Port& port, int inputs) {
    return static_cast<std::uint8_t>((port.or_ & port.ddr) | (inputs & ~port.ddr));
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    video_.power_on();
    reset_line();
  }

  void reset_line() override {
    keyboard_.reset();
    interrupts_.reset();
    timers_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timers_.gate(channel, true);
    }
    serial_.reset();
    for (int channel = 0; channel < 2; ++channel) {
      serial_.set_dcd(channel, false);
      serial_.set_cts(channel, false);
    }
    parallel_.reset();
    panel_.reset();
    user_.reset();
    parallel_rest_.wake();
    panel_rest_.wake();
    user_rest_.wake();
    synchronous_.reset();
    codec_.reset();
    filter_.reset();
    loudness_ = 0;
    acknowledge_left_ = 0;
    strobe_ = true;
    floppy_.reset();
    light_ = kFullLight;
    light_screen();
    update_lines();
    unit_.reset();
  }

  // ---- the chips ----
  [[nodiscard]] std::uint8_t read_chip(std::uint32_t address) {
    constexpr int kShiftRegister = 10;
    const int reg = static_cast<int>(address & 15);
    const int select = static_cast<int>(address >> 5 & 7);
    if ((address & 0x8000) == 0) {
      switch (select) {
      case 0: return static_cast<std::uint8_t>(interrupts_.read(reg & 1));
      case 1: return timers_.read(reg & 3);
      case 2: return serial_.read(reg & 1, (reg & 2) != 0);
      default: return 0xFF;
      }
    }
    switch (select) {
    case 0: return (reg & 1) != 0 ? video_.read_data() : std::uint8_t{0xFF};
    case 1:
      parallel_rest_.wake();
      return parallel_.read(reg);
    case 2:
      polled_ = polled_ || reg == kShiftRegister;
      panel_rest_.wake();
      return panel_.read(reg);
    case 3: return synchronous_.read((reg & 1) != 0);
    case 4:
      user_rest_.wake();
      return user_.read(reg);
    default: return floppy_.read(select - 5, reg);
    }
  }

  void write_chip(std::uint32_t address, std::uint8_t value) {
    const int reg = static_cast<int>(address & 15);
    const int select = static_cast<int>(address >> 5 & 7);
    if ((address & 0x8000) == 0) {
      switch (select) {
      case 0: interrupts_.write(reg & 1, value); break;
      case 1: timers_.write(reg & 3, value); break;
      case 2: serial_.write(reg & 1, (reg & 2) != 0, value); break;
      default: break;
      }
      return;
    }
    switch (select) {
    case 0:
      if ((reg & 1) != 0) {
        video_.write_data(value);
      } else {
        video_.write_index(value);
      }
      break;
    case 1:
      parallel_rest_.wake();
      parallel_.write(reg, value);
      print();
      break;
    case 2:
      panel_rest_.wake();
      panel_.write(reg, value);
      if (const int light = outputs(panel_.b) >> 2; light != light_) {
        light_ = light;
        light_screen();
      }
      break;
    case 3: synchronous_.write((reg & 1) != 0, value); break;
    case 4:
      user_rest_.wake();
      user_.write(reg, value);
      break;
    default: floppy_.write(select - 5, reg, value); break;
    }
  }

  void update_lines() {
    interrupts_.set_request(0, floppy_.sync_pin());
    interrupts_.set_request(1, serial_.interrupt_request());
    interrupts_.set_request(2, timers_.output(2));
    interrupts_.set_request(3, synchronous_.interrupt() || parallel_.irq() || user_.irq() || floppy_.interrupt());
    interrupts_.set_request(6, panel_.irq());
    interrupts_.set_request(7, video_.vertical_sync());
    unit_.cpu().set_intr(interrupts_.interrupt());
    unit_.cpu().set_busy(!floppy_.byte_ready());
  }

  // ---- clocks ----
  void run_timers(std::int64_t now) {
    const std::int64_t before = timer_clocks_;
    timer_clocks_ = now / 4; // 1.25 MHz
    const auto fast = static_cast<int>(timer_clocks_ - before);
    if (fast == 0) {
      return;
    }
    for (int channel = 0; channel < 2; ++channel) {
      for (int pulses = timers_.clock(channel, fast); pulses > 0; --pulses) {
        serial_.clock(channel);
      }
    }
    if (const auto slow = static_cast<int>(timer_clocks_ / 10 - before / 10); slow > 0) {
      static_cast<void>(timers_.clock(2, slow));
    }
  }

  // A microsecond: a cycle of every 6522.
  void tick() {
    constexpr int kAcknowledgeLine = 0x02;
    const bool heard = panel_.irq();
    const bool answers = (outputs(panel_.b) & kAcknowledgeLine) != 0;
    keyboard_.set_acknowledge(heard ? answers : keyboard_.ready_line());
    keyboard_.tick();
    floppy_.tick();
    if (acknowledge_left_ > 0) {
      --acknowledge_left_;
    }

    parallel_rest_.start(parallel_, acknowledge_left_ > 0 ? 1 : 0);
    panel_rest_.start(panel_, (keyboard_.ready_line() ? 1 : 0) | (keyboard_.data_line() ? 2 : 0));
    user_rest_.start(user_, 0);
    if (!parallel_rest_.resting() || !panel_rest_.resting() || !user_rest_.resting()) {
      set_pins();
      parallel_rest_.finish(parallel_);
      panel_rest_.finish(panel_);
      user_rest_.finish(user_);
    }
    run_sound();
  }

  void set_pins() {
    // A printer that is ready, on the socket that is also the IEEE-488 bus.
    constexpr int kBusy = 0x20;
    constexpr int kAcknowledge = 0x40;
    constexpr int kSelected = 0x80;
    const int printer = 0xFF & ~kBusy & (acknowledge_left_ > 0 ? ~kAcknowledge : 0xFF);
    parallel_.a.p = pins(parallel_.a, 0xFF);
    parallel_.b.p = pins(parallel_.b, printer);
    parallel_.a.c1 = (parallel_.b.p & kAcknowledge) != 0 ? 1 : 0;
    if (!second_line_out(parallel_.pcr())) {
      parallel_.a.c2 = (parallel_.b.p & kSelected) != 0 ? 1 : 0;
    }

    constexpr int kKeyboardData = 0x40;
    constexpr int kVertical = 0x80;
    const int panel = 0xFF & (keyboard_.data_line() ? 0xFF : ~kKeyboardData) &
                      (video_.vertical_sync() ? 0xFF : ~kVertical);
    panel_.a.p = pins(panel_.a, panel);
    panel_.b.p = pins(panel_.b, 0xFF);
    panel_.b.c1 = keyboard_.ready_line() ? 1 : 0;
    if (!second_line_out(panel_.pcr() >> 4)) {
      panel_.b.c2 = keyboard_.data_line() ? 1 : 0;
    }

    user_.a.p = pins(user_.a, 0xFF);
    user_.b.p = pins(user_.b, 0xFF);
  }
  [[nodiscard]] static bool second_line_out(int control) { return (control & 8) != 0; }

  void print() {
    constexpr int kAcknowledgeMicroseconds = 10;
    const bool strobe = (outputs(parallel_.b) & 1) != 0;
    if (strobe_ && !strobe) {
      printed_.push_back(static_cast<std::uint8_t>(outputs(parallel_.a)));
      acknowledge_left_ = kAcknowledgeMicroseconds;
    }
    strobe_ = strobe;
  }

  // The codec's clock is the third 6522's timer. Its volume is how much of the time the first one's shift register
  // drives a line high.
  void run_sound() {
    constexpr int kLoudnessTime = 256; // microseconds
    constexpr int kFullLoudness = 65'536;
    loudness_ += ((parallel_.b.c2 != 0 ? kFullLoudness : 0) - loudness_) / kLoudnessTime;

    const bool clock = !user_.pb7();
    if (clock != codec_clock_) {
      codec_clock_ = clock;
      if (!clock) {
        codec_bit_ = synchronous_.clock_transmitter();
      }
      codec_.set_clock(clock, codec_bit_);
    }
    constexpr int kFilterMicroseconds = 8;
    if (microseconds_ % kFilterMicroseconds != 0) {
      return;
    }
    constexpr int kGain = 24;
    const int loud = codec_.sample() * kGain * (loudness_ / 256) / 256;
    const int level = filter_.run(loud) * volume_ / 100;
    if (level != sound_level_) {
      const std::int64_t behind = clock_ - microseconds_ * kClocksPerMicrosecond;
      const std::int64_t time = std::clamp<std::int64_t>(frame_cycle_ - behind, 0, frame_cycles_ - 1);
      synth_.add_delta(static_cast<std::uint32_t>(time), level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  // The keys for brightness and contrast work through six lines and a handful of resistors: the first three set how
  // bright everything is, the others how far a dim cell is below a bright one.
  void light_screen() {
    const auto bit = [&](int number) { return light_ >> number & 1; };
    const int current = 7 + 39 * bit(0) + 82 * bit(1) + 160 * bit(2); // microamperes, of 288
    const int bright = 500 + 500 * current / 288;
    const int weight = 1613 * bit(3) + 3012 * bit(4) + 6173 * bit(5);
    const int dim = bright * (600 + 400 * weight / 10'798) / 1000;
    const auto colour = [&](int level) {
      std::uint32_t value = 0xFF;
      for (const int part : phosphor_) {
        value = value << 8 | static_cast<std::uint32_t>(part * level / 1000);
      }
      return value;
    };
    video_.set_colours(colour(dim), colour(bright));
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"victor9000"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }
  [[nodiscard]] std::vector<Drive> drives() const override {
    constexpr int kStepMilliseconds = 6;
    std::vector<Drive> list;
    for (const victor9000::FloppyBoard::Drive& drive : floppy_.drives()) {
      list.push_back({"5.25inch", drive.motor, drive.disk != nullptr, drive.steps, kStepMilliseconds});
    }
    return list;
  }
  [[nodiscard]] bool light_on() const override { return floppy_.light(0) || floppy_.light(1); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  static constexpr int kFullLight = 63;

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> speed_program_;
  std::vector<std::uint8_t> code_table_;
  std::vector<std::uint8_t> keyboard_program_;

  CellVideo video_;
  victor9000::Keyboard keyboard_;
  devices::I8259 interrupts_;
  devices::I8253 timers_;
  devices::Z80Dart serial_; // the uPD7201 has its registers
  Via parallel_;
  Via panel_;
  Via user_;
  victor9000::ViaRest parallel_rest_;
  victor9000::ViaRest panel_rest_;
  victor9000::ViaRest user_rest_;
  devices::Mc6852 synchronous_;
  devices::Hc55516 codec_;
  SoundFilter filter_;

  victor9000::FloppyBoard floppy_;
  SlotBay media_;
  std::array<victor9000::DriveSlot, 2> slots_;

  std::int64_t microseconds_ = 0;
  std::int64_t timer_clocks_ = 0;
  bool codec_clock_ = false;
  bool codec_bit_ = true;
  std::int32_t loudness_ = 0;
  int sound_level_ = 0;
  int volume_ = 100;

  bool strobe_ = true;
  int acknowledge_left_ = 0;
  std::vector<std::uint8_t> printed_;

  int light_ = kFullLight;
  std::array<int, 3> phosphor_{86, 255, 118};

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I8086Unit<Victor9000, false> unit_;
};

class Victor9000Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "victor9000",
        "",
        "Victor 9000 (Sirius 1)",
        "Victor 9000",
        "Curt Coder, Vitrine contributors",
        "Chuck Peddle's business computer, which Europe bought as the Sirius 1 before IBM's PC arrived: an 8088 under "
        "MS-DOS or CP/M-86, 800 by 400 dots, a voice, and disks of 1.2 MB that turn at nine speeds.",
        "Victor",
        1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"victor9000", "Intel 8088, 5 MHz", "HD46505S, 800x400 in one colour", "HC-55516 codec",
         "128K to 896K, 4K video", "5.25\" floppy disk (GCR, variable speed)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Victor 9000, in Europe the Sirius 1.", "victor9000",
                      {{"victor9000", "Victor 9000 (Sirius 1)"}});
      std::vector<SettingOption> versions;
      for (const RomVersion& version : kVersions) {
        versions.push_back({version.id, version.label});
      }
      schema.add_enum("rom", "ROM", "The version of the ROMs.", kVersions.front().id, std::move(versions));
      schema.add_enum("memory", "RAM", "128K is on the main board; the rest is on expansion cards.", "256",
                      {{"128", "128K"}, {"256", "256K"}, {"512", "512K"}, {"640", "640K"}, {"896", "896K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The loudspeaker, on top of the machine's own volume keys.", 75, 0, 100);
      schema.add_enum("monitor", "Monitor", "The colour of its phosphor.", "green",
                      {{"green", "Green"}, {"amber", "Amber"}, {"white", "White"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& version : kVersions) {
        for (std::size_t half = 0; half < version.firmware.size(); ++half) {
          const std::string description =
              std::string("Victor 9000: ROM ") + version.label + (half == 0 ? ", at FE000" : ", at FF000");
          list.push_back({version.firmware[half],
                          description,
                          &version == &kVersions.front(),
                          {{version.sha1[half], kRomBytes / 2, description}}});
        }
      }
      for (const OtherFirmware* other : {&kSpeedProgram, &kCodeTable, &kKeyboardProgram}) {
        list.push_back({other->id, other->description, true, {{other->sha1, other->bytes, other->description}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return victor9000::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Victor9000>(params);
  }
};

} // namespace

const emu::CoreFactory& victor9000_factory() {
  static const Victor9000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
