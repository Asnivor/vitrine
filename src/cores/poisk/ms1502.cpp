// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sergey Svishchev
// Derived from: MAME @ db241df3f0
//               src/mame/pc/mc1502.cpp and src/devices/bus/isa/mc1502_fdc.cpp and cga.cpp (the memory, the ports,
//   the keyboard's interrupt, the disk card)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Elektronika MS 1502 (1989): the PCjr's idea in Soviet chips. Its ports:
//
//   20  8259          60  8255: the printer, the loudspeaker, the tape
//   28  8251          68  8255: the keyboard's lines, the printer's answers
//   40  8253          3D0 a CGA with 32 KB, whose dots are 16 MHz
//   100-10F, or 48-4F for the ROMs from 5.3 on: the disk card, a WD1793 and three registers

#include "cores/ibmpc/cga.h"
#include "cores/ibmpc/time.h"
#include "cores/poisk/machines.h"
#include "cores/poisk/soviet_pc.h"
#include "cores/shared/parallel_printer.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/ppi8255/ppi8255.h"

namespace vitrine::cores::poisk {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 5'333'333; // 16 MHz / 3
constexpr int kDotsPerClock = 3;
// The text screen's, as the ROM sets the 6845: 113 characters of 8 dots, 278 lines.
constexpr int kFrameClocks = 113 * 8 * 278 / kDotsPerClock;

constexpr std::uint32_t kVideoStart = 0xB8000;
constexpr std::uint32_t kVideoBytes = 0x8000;
constexpr std::uint32_t kBasicStart = 0xE8000;
constexpr std::size_t kBasicBytes = 0x8000;
constexpr std::uint32_t kRomStart = 0xFC000;
constexpr std::size_t kRomBytes = 0x4000;
constexpr std::size_t kFontBytes = 0x2000;

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  const std::string version = params.sync_settings.get_string("rom_ms1502");
  const std::string id = "poisk.ms1502-" + version;
  if (version != "5.33") {
    return load_firmware(params, id, kRomBytes);
  }
  std::vector<std::uint8_t> rom = load_firmware(params, id + "-low", kRomBytes / 2);
  const std::vector<std::uint8_t> high = load_firmware(params, id + "-high", kRomBytes / 2);
  rom.insert(rom.end(), high.begin(), high.end());
  return rom;
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  constexpr std::size_t kKilobyte = 1024;
  return (params.sync_settings.get_string("ram_ms1502") == "96" ? 96 : 608) * kKilobyte;
}

class Ms1502 final : public SovietPc<Ms1502> {
public:
  static constexpr std::array<int, 2> kFloppyWaitPorts{0x108, 0x4E};

  explicit Ms1502(const CoreCreateParams& params)
      : SovietPc({"Elektronika MS 1502 Controller", kClockHz, kFrameClocks, ms1502_keys(), ram_bytes(params),
                  params.sync_settings.get_string("drives") == "360"}),
        rom_(load_rom(params)),
        display_(ibmpc::Cga::Output::kRgb, load_firmware(params, "poisk.ms1502-characters", kFontBytes), kBoard) {
    if (params.sync_settings.get_bool("basic_cartridge")) {
      basic_ = load_firmware(params, "poisk.ms1502-basic", kBasicBytes);
    }
    display_.set_no_snow();
    video_domain_.rebind(display_.memory());
    rom_domain_.rebind(rom_);
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer<Printer>(printer_);
    put_settings(params.settings);
    power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
    return SovietPc::run_frame(input, flags);
  }

  [[nodiscard]] VideoView video() const override { return display_.video(); }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("ms1502", 1, [&] {
      archive.sync("board_lines", board_lines_);
      archive.sync("key_lines", key_lines_);
      archive.sync("key_pulses", key_pulses_);
      archive.sync("key_time", key_time_);
      archive.sync("disk_register", disk_register_);
      archive.sync("motor_until", motor_until_);
      archive.sync("serial_clocks", serial_clocks_);
      printer_.sync_state(archive);
      serial_.sync_state(archive);
      board_.sync_state(archive);
      keys_.sync_state(archive);
      display_.sync_state(archive);
    });
  }

  // ---- memory ----
  std::uint8_t read_byte(std::uint32_t address) {
    if (address >= kVideoStart && address < kVideoStart + kVideoBytes) {
      return display_.read_memory(address - kVideoStart, display_time(unit_.now()));
    }
    return peek(address);
  }
  void write_byte(std::uint32_t address, std::uint8_t value) {
    if (address >= kVideoStart && address < kVideoStart + kVideoBytes) {
      display_.write_memory(address - kVideoStart, value, display_time(unit_.now()));
    } else {
      poke(address, value);
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address - kRomStart];
    }
    if (address >= kVideoStart && address < kVideoStart + kVideoBytes) {
      return display_.peek_memory(address - kVideoStart);
    }
    if (address >= kBasicStart && address - kBasicStart < basic_.size()) {
      return basic_[address - kBasicStart];
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kVideoStart && address < kVideoStart + kVideoBytes) {
      display_.memory()[address - kVideoStart] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] int read_port(int port) {
    if (port >= 0x3D0 && port <= 0x3DF) {
      return display_.read_port(port & 15);
    }
    if ((port & ~3) == 0x10C || (port & ~3) == 0x48) {
      return read_floppy(port);
    }
    switch (port) {
    case 0x20:
    case 0x21:
      return interrupts_.read(port & 1);
    case 0x28:
      return serial_.read_data();
    case 0x29:
      return serial_.status();
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      return timers_.read(port & 3);
    case 0x60:
    case 0x61:
    case 0x62:
    case 0x63:
      return board_.read(port & 3);
    case 0x68:
    case 0x69:
    case 0x6A:
    case 0x6B:
      return keys_.read(port & 3);
    case 0x4C:
    case 0x100:
      start_motors();
      return 0;
    case 0x4D:
    case 0x10A:
      return clock_ < motor_until_ ? 1 : 0;
    case 0x4E:
    case 0x108:
      return floppy_.data_request() ? 1 : 0;
    default:
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    if (port >= 0x3D0 && port <= 0x3DF) {
      display_.write_port(port & 15, value);
      return;
    }
    if ((port & ~3) == 0x10C || (port & ~3) == 0x48) {
      write_floppy(port, value);
      return;
    }
    switch (port) {
    case 0x20:
    case 0x21:
      interrupts_.write(port & 1, value);
      break;
    case 0x28:
      serial_.write_data(value);
      break;
    case 0x29:
      serial_.write_control(value);
      break;
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      timers_.write(port & 3, value);
      note_outputs(clock_);
      break;
    case 0x60:
    case 0x61:
    case 0x62:
    case 0x63:
      board_.write(port & 3, value);
      break;
    case 0x68:
    case 0x69:
    case 0x6A:
    case 0x6B:
      keys_.write(port & 3, value);
      break;
    case 0x4C:
    case 0x100:
      write_disk_register(value);
      break;
    default:
      break;
    }
  }

  void timer_edge(int channel, bool high) {
    constexpr int kClockLine = 0;
    if (channel == 0) {
      interrupts_.set_request(kClockLine, high);
    } else if (channel == 1) {
      if (!high) {
        serial_.run_to(++serial_clocks_);
      }
    } else {
      tape_.output(high);
    }
  }

  void run_video() { display_.run_to(display_time(clock_)); }

  void run_board() {
    constexpr int kSerialLine = 7;
    constexpr std::int64_t kKeyClocks = kClockHz / 50;
    interrupts_.set_request(kSerialLine, serial_.receive_ready() || serial_.transmit_ready());
    while (clock_ >= key_time_) {
      key_time_ += kKeyClocks;
      pulse_keyboard();
    }
    if (motor_until_ != 0 && clock_ >= motor_until_) {
      motor_until_ = 0;
      set_motors(false, false);
    }
  }

private:
  // Its picture tube has more lines than a PC's, so the first one shown comes later.
  static constexpr ibmpc::Cga::Variant kBoard{.memory_bytes = kVideoBytes, .font = 0, .first_line = 28, .sync_dots = 8};
  static constexpr int kKeyLines = 12;

  // The printer, the loudspeaker and the tape.
  struct Board {
    Ms1502& machine;
    void ppi_port_a_output(int value) { machine.printer_.data(static_cast<std::uint8_t>(value)); }
    [[nodiscard]] int ppi_port_a_input() const { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() const { return 0xFF; }
    void ppi_port_b_output(int value) { machine.write_board_lines(static_cast<std::uint8_t>(value)); }
    [[nodiscard]] int ppi_port_c_pins() const { return machine.tape_and_timer(); }
    void ppi_port_c_output(int, bool, bool) {} // the printer's direction, and which characters: the ROM has one set
  };
  struct Keys {
    Ms1502& machine;
    void ppi_port_a_output(int) {}
    [[nodiscard]] int ppi_port_a_input() const { return ~machine.keys_down(machine.key_lines_) & 0xFF; }
    [[nodiscard]] int ppi_port_b_input() const { return 0xFF; }
    void ppi_port_b_output(int value) {
      const int low = ~value & 0xFF;
      machine.key_lines_ = static_cast<std::uint16_t>((machine.key_lines_ & 0x700) | low | (low & 1) << 11);
    }
    // The printer: ready, and with paper.
    [[nodiscard]] int ppi_port_c_pins() const { return 0x50; }
    void ppi_port_c_output(int latch, bool, bool) {
      machine.key_lines_ = static_cast<std::uint16_t>((machine.key_lines_ & 0x8FF) | (~latch & 7) << 8);
    }
  };

  [[nodiscard]] static std::int64_t display_time(std::int64_t clock) {
    return clock * kDotsPerClock * ibmpc::kDotTicks;
  }

  void power_on() override {
    clear_memory();
    std::ranges::fill(display_.memory(), std::uint8_t{0});
    reset_line();
  }
  void reset_line() override {
    board_lines_ = 0;
    key_lines_ = 0;
    key_pulses_ = 0;
    motor_until_ = 0;
    board_.reset();
    keys_.reset();
    serial_.reset();
    display_.reset();
    reset_common();
    interrupts_.set_request(kKeyboardLine, true);
    write_disk_register(0);
  }

  // ---- the keyboard ----
  static constexpr int kKeyboardLine = 1;

  [[nodiscard]] int keys_down(int lines) {
    polled_ = true;
    std::uint32_t down = 0;
    for (int line = 0; line < kKeyLines; ++line) {
      if ((lines >> line & 1) != 0) {
        down |= keyboard_.line(static_cast<std::size_t>(line));
      }
    }
    return static_cast<int>(down);
  }

  // Its interrupt line is high until a key is down, then changes every 20 ms until they are all up, and ends high once
  // more: from that the ROM knows that a key was let go.
  void pulse_keyboard() {
    bool any = false;
    for (int line = 0; line < kKeyLines; ++line) {
      any = any || keyboard_.line(static_cast<std::size_t>(line)) != 0;
    }
    if (any && key_pulses_ < 2) {
      key_pulses_ += 2;
    }
    if (key_pulses_ != 0) {
      interrupts_.set_request(kKeyboardLine, (key_pulses_ & 1) != 0);
      --key_pulses_;
    }
  }

  // ---- the first 8255 ----
  void write_board_lines(std::uint8_t value) {
    board_lines_ = value;
    timers_.gate(2, (value & 0x01) != 0);
    set_speaker((value & 0x02) != 0);
    printer_.strobe((value & 0x04) != 0);
    note_outputs(clock_);
  }
  [[nodiscard]] int tape_and_timer() {
    const bool timer = timer_output(2);
    const bool looped = (board_lines_ & 0x80) != 0 && timer; // what is written is heard on the way in
    const bool sounding = (board_lines_ & 0x02) != 0 && timer;
    return 0x8F | (tape_.ear() || looped ? 0x40 : 0) | (timer ? 0x20 : 0) | (sounding ? 0x10 : 0);
  }

  // ---- the disk card ----
  void write_disk_register(std::uint8_t value) {
    disk_register_ = value;
    if ((value & 0x01) == 0) {
      floppy_.reset();
    }
    floppy_.set_system((value & 0x10) != 0 ? 1 : 0, value >> 1 & 1, true);
    if (motor_until_ != 0) {
      set_motors((value & 0x04) != 0, (value & 0x08) != 0);
    }
  }
  void start_motors() {
    constexpr std::int64_t kMotorSeconds = 3;
    motor_until_ = clock_ + kMotorSeconds * kClockHz;
    set_motors((disk_register_ & 0x04) != 0, (disk_register_ & 0x08) != 0);
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> basic_;
  ibmpc::Cga display_;
  devices::I8251 serial_;
  ParallelPrinter printer_;
  std::uint8_t board_lines_ = 0;
  std::uint16_t key_lines_ = 0; // those that are pulled low
  int key_pulses_ = 0;
  std::int64_t key_time_ = 0;
  std::uint8_t disk_register_ = 0;
  std::int64_t motor_until_ = 0; // 0: they are off
  std::int64_t serial_clocks_ = 0;
  Board board_listener_{*this};
  Keys key_listener_{*this};
  devices::Ppi8255<Board> board_{board_listener_};
  devices::Ppi8255<Keys> keys_{key_listener_};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

} // namespace

std::unique_ptr<Core> make_ms1502(const CoreCreateParams& params) { return std::make_unique<Ms1502>(params); }

} // namespace vitrine::cores::poisk
