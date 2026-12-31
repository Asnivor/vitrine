// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/trs/tandy2k.cpp (the ports, the interrupt and DMA wiring, the keyboard's and the
//               clock's ports as programs see them)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Tandy 2000 of 1983: an MS-DOS computer that isn't a PC. An 80186 at 8 MHz, two 8259s behind its INT0 and INT1,
// an 8253, an 8251 and an 8255, a uPD765 whose bytes the 80186's own DMA moves, and a display of 80 columns by 25 rows
// of 16 lines with a graphics board of 640 by 400 in eight colours. Everything is at even ports:
//
//   000  enables                    040  8253                       100  CRT9007; the high byte: where the text is
//   002  which DMA line is whose    050  8255: printer, keyboard    180  the graphics board's colours
//   004  the floppy's TC            060  8259, 070 the second       1A0  its planes
//   010  8251                       080  the floppy's DMA byte      2FC  the clock and the mouse
//   030  uPD765
//
// The keyboard's own processor has never been read out: its keys arrive here as the codes it sent, which are the
// Tandy 1000's. See docs/tandy2000.md.

#include "cores/tandy2000/tandy2000.h"

#include "cores/ibmpc/keyboard_layouts.h"
#include "cores/shared/i80186_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/tandy2000/video.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"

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

constexpr int kClockHz = 8'000'000; // the 16 MHz crystal, halved in the 80186
constexpr int kSpeakerClocks = 8;   // of the processor, in one of the 8253's first counter: 1 MHz
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomBytes = 0x2000;
constexpr std::uint32_t kPlaneStart = 0xE0000;
constexpr std::uint32_t kShapesStart = 0xF8000;
constexpr std::uint32_t kRomStart = 0xFC000;
constexpr std::int64_t kMotorClocks =
    3 * std::int64_t{kClockHz}; // the drives turn for 3 s after the head was last loaded
constexpr const char* kEvenRom = "tandy2000.u48";
constexpr const char* kOddRom = "tandy2000.u47";

// The 8253's counters.
constexpr int kSpeakerTimer = 0;
constexpr int kBaudTimer = 1;
constexpr int kRefreshTimer = 2;

// Port 0, written.
constexpr int kKeyboardEnable = 0x01;
constexpr int kSpeakerGate = 0x04;
constexpr int kSpeakerData = 0x08;
constexpr int kClockGates = 0x10;
constexpr int kFloppyRun = 0x20; // low resets the uPD765
constexpr int kTimer0Input = 0x40;
constexpr int kTimer1Input = 0x80;

// What the 8255's port B reads, by port C's bits 1 and 2.
enum PortBSource { kPrinterLines = 0, kKeyboardByte = 1, kBoardRevision = 2 };

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const char* id) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != kRomBytes / 2) {
    throw std::runtime_error(std::string("The Tandy 2000 needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

// Two chips of 4K: U48 has the even bytes and U47 the odd ones.
std::vector<std::uint8_t> load_system_rom(const CoreCreateParams& params) {
  const auto even = load_rom(params, kEvenRom);
  const auto odd = load_rom(params, kOddRom);
  std::vector<std::uint8_t> rom(kRomBytes);
  for (std::size_t i = 0; i < even.size(); ++i) {
    rom[i * 2] = even[i];
    rom[i * 2 + 1] = odd[i];
  }
  return rom;
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  const std::string kilobytes = params.sync_settings.get_string("memory");
  for (std::size_t size = 128; size <= 896; size += 128) {
    if (kilobytes == std::to_string(size)) {
      return size * kKilobyte;
    }
  }
  return 256 * kKilobyte;
}

class Tandy2000 final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Tandy2000(const CoreCreateParams& params)
      : MachineBase("Tandy 2000 Controller", kClockHz, tandy2000::Video::kFrameClocks), ram_(ram_bytes(params)),
        rom_(load_system_rom(params)),
        drives_{PcDriveSlot({"drive_a", "Drive A", PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy525,
                            "5.25inch", kClockHz),
                PcDriveSlot({"drive_b", "Drive B", PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy525,
                            "5.25inch", kClockHz)},
        unit_(*this) {
    for (const ibmpc::Key& key : ibmpc::keyboard_keys(ibmpc::KeyboardKind::kTandy90).keys) {
      if (key.code > 0 && key.code < 0x80) {
        keys_.push_back(
            {controller_.add_button(ibmpc::key_control(key), "Keyboard"), static_cast<std::uint8_t>(key.code)});
      }
    }
    add_power_buttons();
    for (std::size_t i = 0; i < drives_.size(); ++i) {
      floppy_.drives[i] = &drives_[i].drive();
      reports_.attach(drives_[i]);
      media_.attach(drives_[i]);
    }
    floppy_.configure_timing(kClockHz);

    ram_domain_.rebind(ram_);
    planes_domain_.rebind(video_.planes());
    shapes_domain_.rebind(video_.shapes());
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(planes_domain_);
    add_domain(shapes_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    sample_keys(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 672;
    constexpr int kVirtualHeight = 504;
    return {video_.picture().data(),   video_.width(), tandy2000::Video::kViewHeight,
            tandy2000::Video::pitch(), kVirtualWidth,  kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("tandy2000", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("enables", enables_);
      archive.sync("dma_lines", dma_lines_);
      archive.sync("port_c", port_c_);
      archive.sync("printer_data", printer_data_);
      if (archive.section_version() >= 2) {
        printer_.sync_state(archive);
      }
      archive.sync("timer_clock", timer_clock_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("motor_until", motor_until_);
      archive.sync("baud_count", baud_count_);
      archive.sync("speaker_out", speaker_out_);
      archive.sync("speaker_level", speaker_level_);
      archive.section("keyboard", 1, [&] {
        archive.sync("byte", key_byte_);
        archive.sync("waiting", key_waiting_);
        archive.sync("next_time", key_time_);
        archive.sync("held_code", held_code_);
        archive.sync("held_frames", held_frames_);
        archive.sync_array("queue", std::span(key_queue_));
        archive.sync("queued", keys_queued_);
        archive.sync_array("down", std::span(key_down_));
      });
      archive.section("clock_mouse", 1, [&] {
        archive.sync_array("bytes", std::span(clock_bytes_));
        archive.sync("count", clock_count_);
        archive.sync("interrupt", clock_interrupt_);
        archive.sync("interrupt_time", clock_interrupt_time_);
      });
      video_.sync_state(archive);
      timers_.sync_state(archive);
      parallel_.sync_state(archive);
      serial_.sync_state(archive);
      archive.section("interrupts_0", 1, [&] { interrupts_[0].sync_state(archive); });
      archive.section("interrupts_1", 1, [&] { interrupts_[1].sync_state(archive); });
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      unit_.sync_state(archive);
      if (archive.is_reading()) {
        unit_.refresh_pages();
      }
    });
  }

  // ---- the 80186's board (see I80186Unit) ----
  devices::X86Page page(std::uint32_t address) {
    if (address < ram_.size()) {
      return {&ram_[address], &ram_[address], 0};
    }
    if (address >= kRomStart) {
      return {&rom_[(address - kRomStart) & (kRomBytes - 1)], nullptr, 0};
    }
    if (address >= kPlaneStart && address < kPlaneStart + tandy2000::Video::kPlaneBytes &&
        video_.cpu_plane() != tandy2000::Video::kNoPlane) {
      std::uint8_t* at = &video_.plane(video_.cpu_plane())[address - kPlaneStart];
      return {at, at, 0};
    }
    return {nullptr, nullptr, 0};
  }
  // The characters' shapes are a byte to a word, at the even addresses.
  std::uint8_t read_memory(std::uint32_t address) { return peek(address); }
  void write_memory(std::uint32_t address, std::uint8_t value) {
    if (is_shape(address)) {
      video_.shapes()[(address - kShapesStart) >> 1] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[(address - kRomStart) & (kRomBytes - 1)];
    }
    if (is_shape(address)) {
      return shapes_domain_.peek((address - kShapesStart) >> 1);
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
  }

  std::uint16_t read_io(std::uint16_t port, std::uint16_t mask) {
    const int low = (mask & 0x00FF) != 0 ? read_even(port) : 0xFF;
    const int high = (mask & 0xFF00) != 0 ? read_odd(port) : 0xFF;
    update_lines();
    return static_cast<std::uint16_t>(low | high << 8);
  }
  void write_io(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
    if ((mask & 0x00FF) != 0) {
      write_even(port, static_cast<std::uint8_t>(value));
    }
    if ((mask & 0xFF00) != 0) {
      write_odd(port, static_cast<std::uint8_t>(value >> 8));
    }
    update_lines();
  }

  // INT0 and INT1 each have an 8259 behind them, which answers the second of the acknowledge's two pulses.
  std::uint8_t cascade_vector(int pin) {
    devices::I8259& controller = interrupts_[static_cast<std::size_t>(pin & 1)];
    static_cast<void>(controller.inta());
    const std::uint8_t vector = controller.inta();
    // The line falls with the acknowledge, so another interrupt that waits makes a new edge.
    unit_.peripherals().set_interrupt_pin(static_cast<std::size_t>(pin & 1), false);
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    if (now < clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now, ram_);
    run_timers(now);
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
      drive.drive().motor_on = now < motor_until_;
    }
    if (now > floppy_time_) {
      floppy_.clock(static_cast<int>(now - floppy_time_));
      floppy_time_ = now;
    }
    run_keyboard(now);
    if (now >= clock_interrupt_time_) { // the next byte of an answer is there
      clock_interrupt_ = true;
      clock_interrupt_time_ = INT64_MAX;
    }
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 512; // 64 us: a byte of a disk takes 32
    std::int64_t next = std::min(clock_ + kSlice, video_.next_event());
    for (const PcDriveSlot& drive : drives_) {
      next = std::min(next, drive.next_event());
    }
    return next;
  }

  // ---- the 8255's pins (see Ppi8255) ----
  void ppi_port_a_output(int value) {
    // Port A is in mode 1, where writing a byte fills the output buffer and OBF (PC7) is the printer's data strobe.
    printer_data_ = static_cast<std::uint8_t>(value);
    printer_.data(printer_data_);
    printer_.strobe(true);
    printer_.strobe(false);
  }
  int ppi_port_a_input() { return 0xFF; }
  int ppi_port_b_input() {
    switch (port_c_ >> 1 & 3) {
    case kKeyboardByte:
      return key_byte_;
    case kBoardRevision:
      return 0x03;
    default:
      return 0x38; // no acknowledge and no fault (both active low), selected, with paper and not busy
    }
  }
  void ppi_port_c_output(int latch, bool, bool) { port_c_ = static_cast<std::uint8_t>(latch); }
  int ppi_port_c_pins() { return 0xC0; } // the output buffer is empty again and the acknowledge has gone

private:
  struct Key {
    std::size_t button;
    std::uint8_t code;
  };
  static constexpr std::size_t kQueueSize = 16;

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(video_.planes(), std::uint8_t{0});
    std::ranges::fill(video_.shapes(), std::uint8_t{0});
    reset_line();
  }
  void reset_line() override {
    enables_ = 0;
    dma_lines_ = 0;
    port_c_ = 0;
    printer_.begin_frame();
    key_waiting_ = false;
    keys_queued_ = 0;
    held_code_ = 0;
    clock_count_ = 0;
    clock_interrupt_ = false;
    clock_interrupt_time_ = INT64_MAX;
    key_down_.fill(0);
    video_.reset();
    timers_.reset();
    parallel_.reset();
    serial_.reset();
    interrupts_[0].reset();
    interrupts_[1].reset();
    floppy_.reset();
    unit_.reset();
    unit_.refresh_pages();
  }

  [[nodiscard]] static bool is_shape(std::uint32_t address) {
    return address >= kShapesStart && address < kRomStart && (address & 1) == 0;
  }

  // ---- ports ----
  [[nodiscard]] int read_even(int port) {
    if (port >= 0x100) {
      if (port < 0x180) {
        return video_.read((port - 0x100) >> 1);
      }
      if (port == 0x180) {
        return tandy2000::Video::board_status();
      }
      return port >= 0x2FC && port < 0x300 ? read_clock(port & 3) : 0xFF;
    }
    switch (port >> 4) {
    case 0x0:
      if ((port & 6) == 4) { // reading it is a terminal count as well
        floppy_.terminal_count();
        return 0;
      }
      return (port & 6) == 0 ? 0x80 : 0xFF; // the mains are there; nobody rings, and no carrier
    case 0x1:
      return (port & 2) != 0 ? serial_.status() : serial_.read_data();
    case 0x3:
      return (port & 2) != 0 ? floppy_.read_data() : floppy_.read_status();
    case 0x4:
      return timers_.read(port >> 1 & 3);
    case 0x5:
      if ((port >> 1 & 3) == 1) {
        return read_keyboard();
      }
      return parallel_.read(port >> 1 & 3);
    case 0x6:
      return interrupts_[0].read(port >> 1 & 1);
    case 0x7:
      return interrupts_[1].read(port >> 1 & 1);
    case 0x8:
    case 0x9:
      return floppy_.dma_read();
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] int read_odd(int port) {
    if (port >= 0x80 && port < 0xA0) {
      return floppy_.dma_read();
    }
    return port >= 0x2FC && port < 0x300 ? read_clock((port & 3) | 1) : 0xFF;
  }

  void write_even(int port, std::uint8_t value) {
    if (port >= 0x100) {
      if (port < 0x180) {
        video_.write((port - 0x100) >> 1, value);
      } else if (port < 0x1A0) {
        video_.write_palette(port >> 1, value);
      } else if (port == 0x1A0) {
        video_.write_plane_control(value);
        unit_.refresh_pages();
      } else if (port >= 0x2FC && port < 0x300) {
        write_clock(port & 3, value);
      }
      return;
    }
    switch (port >> 4) {
    case 0x0:
      if ((port & 6) == 0) {
        write_enables(value);
      } else if ((port & 6) == 2) {
        dma_lines_ = value;
      } else if ((port & 6) == 4) {
        floppy_.terminal_count();
      }
      break;
    case 0x1:
      if ((port & 2) != 0) {
        serial_.write_control(value);
      } else {
        serial_.write_data(value);
      }
      break;
    case 0x3:
      if ((port & 2) != 0) {
        floppy_.write_data(value);
        motor_until_ = clock_ + kMotorClocks;
      }
      break;
    case 0x4:
      timers_.write(port >> 1 & 3, value);
      break;
    case 0x5:
      parallel_.write(port >> 1 & 3, value);
      break;
    case 0x6:
      interrupts_[0].write(port >> 1 & 1, value);
      break;
    case 0x7:
      interrupts_[1].write(port >> 1 & 1, value);
      break;
    case 0x8:
    case 0x9:
      floppy_.dma_write(value);
      break;
    default:
      break;
    }
  }
  void write_odd(int port, std::uint8_t value) {
    if (port >= 0x100 && port < 0x180) {
      video_.write_address_control(value);
    } else if (port >= 0x80 && port < 0xA0) {
      floppy_.dma_write(value);
    } else if (port >= 0x2FC && port < 0x300) {
      write_clock((port & 3) | 1, value);
    }
  }

  void write_enables(std::uint8_t value) {
    const int changed = value ^ enables_;
    enables_ = value;
    timers_.gate(kSpeakerTimer, (value & kSpeakerGate) != 0);
    timers_.gate(kBaudTimer, (value & kClockGates) != 0);
    timers_.gate(kRefreshTimer, (value & kClockGates) != 0);
    if ((value & kFloppyRun) == 0) {
      floppy_.reset();
    }
    unit_.peripherals().set_timer_input(0, (value & kTimer0Input) != 0);
    unit_.peripherals().set_timer_input(1, (value & kTimer1Input) != 0);
    if ((changed & kSpeakerData) != 0) {
      set_speaker(0);
    }
  }

  void update_lines() {
    constexpr int kSerialInput = 2; // of the first 8259
    constexpr int kFloppyInput = 4;
    constexpr int kKeyboardInput = 0; // of the second
    constexpr int kVideoInput = 1;
    constexpr int kClockInput = 2;
    constexpr int kPrinterInput = 3;
    constexpr int kDmaErrorInput = 6;
    interrupts_[0].set_request(kSerialInput, serial_.receive_ready() || serial_.transmit_ready());
    interrupts_[0].set_request(kFloppyInput, floppy_.int_pending());
    interrupts_[1].set_request(kKeyboardInput, key_waiting_);
    interrupts_[1].set_request(kVideoInput, video_.interrupt());
    interrupts_[1].set_request(kClockInput, clock_interrupt_);
    interrupts_[1].set_request(kPrinterInput, (port_c_ & 0x08) != 0);

    // The low four bits of port 2 let a request through, and the high four say to which of the 80186's two channels.
    // More than two on one channel is an error, which interrupts. Only the floppy controller's line is wired here.
    int on_first = 0;
    int on_second = 0;
    for (int line = 0; line < 4; ++line) {
      if ((dma_lines_ >> line & 1) != 0) {
        ++((dma_lines_ >> (4 + line) & 1) != 0 ? on_second : on_first);
      }
    }
    interrupts_[1].set_request(kDmaErrorInput, on_first > 2 || on_second > 2);
    const bool request = (dma_lines_ & 0x01) != 0 && floppy_.data_request();
    const bool to_second = (dma_lines_ & 0x10) != 0;
    auto& chip = unit_.peripherals();
    chip.set_dma_request(0, request && !to_second);
    chip.set_dma_request(1, request && to_second);
    chip.set_interrupt_pin(0, interrupts_[0].interrupt());
    chip.set_interrupt_pin(1, interrupts_[1].interrupt());
  }

  // ---- the 8253: the loudspeaker's tone, and the serial port's clock ----
  void run_timers(std::int64_t now) {
    std::int64_t clocks = (now - timer_clock_) / kSpeakerClocks;
    while (clocks > 0) {
      const auto step =
          static_cast<int>(std::min<std::int64_t>(clocks, std::max(timers_.clocks_to_change(kSpeakerTimer), 1)));
      static_cast<void>(timers_.clock(kSpeakerTimer, step));
      baud_count_ += timers_.clock(kBaudTimer, step * 2);
      static_cast<void>(timers_.clock(kRefreshTimer, step * 2));
      timer_clock_ += std::int64_t{step} * kSpeakerClocks;
      clocks -= step;
      if (timers_.output(kSpeakerTimer) != speaker_out_) {
        speaker_out_ = !speaker_out_;
        set_speaker(now - timer_clock_);
      }
    }
    serial_.run_to(baud_count_);
    static_cast<void>(serial_.take_sent()); // nothing is on the line
  }
  // The loudspeaker is silent while the 8253's output and port 0's bit are both high.
  void set_speaker(std::int64_t behind) {
    constexpr int kLoudness = 60; // for each percent of the volume
    const bool sounding = !(speaker_out_ && (enables_ & kSpeakerData) != 0);
    const int level = sounding ? kLoudness * volume_ : 0;
    const std::int64_t time = std::clamp<std::int64_t>(std::int64_t{sound_time()} - behind, 0, frame_cycles_ - 1);
    synth_.add_delta(static_cast<std::uint32_t>(time), level - speaker_level_, level - speaker_level_);
    speaker_level_ = level;
  }

  // ---- the keyboard: a byte for each key that goes down or up, as the keyboard's processor sent them ----
  void sample_keys(const InputFrame& input) {
    constexpr int kRepeatDelay = 30; // frames, before a held key repeats
    constexpr int kRepeatEvery = 4;
    for (const Key& key : keys_) {
      const bool down = input.pressed(key.button);
      if (down == (key_down_[key.code] != 0)) {
        continue;
      }
      key_down_[key.code] = static_cast<std::uint8_t>(down ? 1 : 0);
      queue_key(static_cast<std::uint8_t>(down ? key.code : key.code | 0x80));
      if (down) {
        held_code_ = key.code;
        held_frames_ = 0;
      } else if (held_code_ == key.code) {
        held_code_ = 0;
      }
    }
    if (held_code_ != 0 && ++held_frames_ >= kRepeatDelay && (held_frames_ - kRepeatDelay) % kRepeatEvery == 0) {
      queue_key(held_code_);
    }
  }
  void queue_key(std::uint8_t code) {
    if (keys_queued_ < kQueueSize) {
      key_queue_[keys_queued_++] = code;
    }
  }
  void run_keyboard(std::int64_t now) {
    constexpr std::int64_t kByteClocks = kClockHz / 500; // 2 ms from one byte to the next
    if (key_waiting_ || keys_queued_ == 0 || (enables_ & kKeyboardEnable) == 0 || now < key_time_) {
      return;
    }
    key_byte_ = key_queue_[0];
    std::copy(key_queue_.begin() + 1, key_queue_.begin() + static_cast<std::ptrdiff_t>(keys_queued_),
              key_queue_.begin());
    --keys_queued_;
    key_waiting_ = true;
    key_time_ = now + kByteClocks;
  }
  // Port 52 while port C chooses the keyboard: the byte, and its interrupt is over.
  [[nodiscard]] int read_keyboard() {
    if ((port_c_ >> 1 & 3) != kKeyboardByte) {
      return parallel_.read(1);
    }
    polled_ = true;
    key_waiting_ = false;
    return key_byte_;
  }

  // ---- the clock and mouse board's 8042, as MS-DOS talks to it: it answers the time with zeros ----
  [[nodiscard]] int read_clock(int offset) {
    constexpr int kNoButtons = 0x70;
    if (offset == 0) {
      if (clock_count_ == 0) {
        return 0;
      }
      const int value = clock_bytes_[--clock_count_];
      clock_interrupt_ = false;
      // the next byte's interrupt, a millisecond on
      clock_interrupt_time_ = clock_count_ != 0 ? clock_ + kClockHz / 1000 : INT64_MAX;
      return value;
    }
    return offset == 2 ? kNoButtons | (clock_count_ != 0 ? 1 : 0) : 0;
  }
  void write_clock(int offset, std::uint8_t value) {
    constexpr std::uint8_t kReadTime = 0x02;
    constexpr std::uint32_t kMost = 8;
    clock_interrupt_time_ = INT64_MAX;
    switch (offset) {
    case 0:
      clock_interrupt_ = false;
      if (clock_count_ < kMost) {
        clock_bytes_[clock_count_++] = value;
      }
      break;
    case 2:
      if (clock_count_ < kMost) {
        clock_bytes_[clock_count_++] = value;
      }
      if (clock_bytes_[0] == kReadTime) {
        clock_bytes_ = {0, 0, 0, 0, 'R', 0, 0, 0}; // read from the end: R, then four bytes of the time
        clock_count_ = 5;                          // which are asked for, not announced
        return;
      }
      clock_count_ = 0;
      break;
    case 3:
      clock_interrupt_ = false;
      clock_count_ = 0;
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return ibmpc::keyboard_rows(ibmpc::KeyboardKind::kTandy90);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"tandy2000"}; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  tandy2000::Video video_;
  devices::I8253 timers_;
  devices::Ppi8255<Tandy2000> parallel_{*this};
  ParallelPrinter printer_;
  devices::I8251 serial_;
  std::array<devices::I8259, 2> interrupts_{devices::I8259{true}, devices::I8259{true}};
  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Upd765 floppy_;
  std::int64_t floppy_time_ = 0;
  std::int64_t motor_until_ = 0;

  std::uint8_t enables_ = 0;   // port 0
  std::uint8_t dma_lines_ = 0; // port 2
  std::uint8_t port_c_ = 0;
  std::uint8_t printer_data_ = 0;
  std::int64_t timer_clock_ = 0;
  std::int64_t baud_count_ = 0;
  bool speaker_out_ = false;
  int speaker_level_ = 0;
  int volume_ = 50;

  std::vector<Key> keys_;
  std::array<std::uint8_t, 0x80> key_down_{}; // by code
  std::array<std::uint8_t, kQueueSize> key_queue_{};
  std::uint32_t keys_queued_ = 0;
  std::uint8_t key_byte_ = 0;
  bool key_waiting_ = false; // the byte hasn't been read: the keyboard's interrupt
  std::int64_t key_time_ = 0;
  std::uint8_t held_code_ = 0;
  int held_frames_ = 0;

  std::array<std::uint8_t, 8> clock_bytes_{};
  std::uint32_t clock_count_ = 0;
  bool clock_interrupt_ = false;
  std::int64_t clock_interrupt_time_ = INT64_MAX; // when the next byte of an answer interrupts

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain planes_domain_{"Graphics RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain shapes_domain_{"Character RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I80186Unit<Tandy2000> unit_;
};

class Tandy2000Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Tandy ");
  }
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"tandy2000",
                                "",
                                "Tandy2000",
                                "Tandy 2000",
                                "Curt Coder, Vitrine contributors",
                                "Tandy's MS-DOS computer of 1983, faster than the PC and not compatible with it: an "
                                "80186, 720K disks and 640 by 400 dots in eight colours.",
                                "Tandy",
                                1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"tandy2000", "Intel 80186, 8 MHz", "SMC CRT9007, 80 by 25 characters; 640 by 400 in eight colours", "Speaker",
         "128K to 896K", "Two 5.25-inch disk drives of 720K (uPD765A)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine with two disk drives.", "tandy2000", {{"tandy2000", "2000"}});
      schema.add_enum("memory", "RAM", "The Tandy 2000 came with 128K; boards bring it up to 896K.", "256",
                      {{"128", "128K"},
                       {"256", "256K"},
                       {"384", "384K"},
                       {"512", "512K"},
                       {"640", "640K"},
                       {"768", "768K"},
                       {"896", "896K"}});
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The loudspeaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kEvenRom,
         "Tandy 2000 ROM, even bytes (U48)",
         true,
         {{"4b1f404a4337c67065dd272d62ff88dcdee5e34b", 4096, "484a00.u48", S::Ideal}}},
        {kOddRom,
         "Tandy 2000 ROM, odd bytes (U47)",
         true,
         {{"a775cbfa110b7a88f32834aaa2a9b868cbeed25b", 4096, "474600.u47", S::Ideal}}},
    };
    return kFirmware;
  }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (const ibmpc::Key& key : ibmpc::keyboard_keys(ibmpc::KeyboardKind::kTandy90).keys) {
      if (key.code > 0 && key.code < 0x80 && key.host[0] != '\0') {
        bindings[ibmpc::key_control(key)] = key.host;
      }
    }
    return bindings;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Tandy2000>(params);
  }
};

} // namespace

const emu::CoreFactory& tandy2000_factory() {
  static const Tandy2000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
