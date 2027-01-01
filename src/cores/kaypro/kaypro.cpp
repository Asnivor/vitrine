// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/kaypro/kaypro.cpp, kaypro_m.cpp, kaypro_v.cpp (BSD-3-Clause, copyright-holders Robbbert)

// The Kaypro: Non-Linear Systems' portable CP/M computers. A Z80 with 64K, an 80-column screen of 9 inches and two disk
// drives, or one and a hard disk, in a metal case. docs/kaypro.md has the details.
//
// Below &4000 there is either RAM, or the ROM and the screen's memory. The CPU moves each byte of a disk itself,
// waiting for it with HALT: while it is halted, the disk controller's requests are NMIs. The keyboard is a computer of
// its own on a serial line.

#include "cores/kaypro/kaypro.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/floppy_board.h"
#include "cores/kaypro/keyboard.h"
#include "cores/kaypro/models.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/rtc/mm58167/mm58167.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/hard_disk/wd1002/wd1002.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// A picture's shape and speed. A line lasts `line_cycles` / `line_parts` of the CPU's cycles.
struct Raster {
  std::int64_t cpu_hz;
  std::int64_t line_cycles;
  std::int64_t line_parts;
  int lines; // of a frame, the blank ones too
  int width; // the picture
  int height;
  int border_x;
  int border_y;
};
// 896 dots at 13.9776 MHz, 60 frames a second.
constexpr Raster kEarlyRaster{2'500'000, 6250, 39, 260, 560, 240, 16, 8};
// 107 characters of 8 dots at 18 MHz, 49.4 frames a second, as every ROM and program sets the controller up.
constexpr Raster kLateRaster{4'000'000, 1712, 9, 426, 640, 400, 16, 12};

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRomSize = 0x3000;
constexpr std::size_t kVideoSize = 0x1000;
constexpr std::size_t kFontSize = 0x1000;
constexpr std::uint16_t kBankEnd = 0x4000; // the ROM and the screen are below it
constexpr int kColumns = 80;

// The baud rate generator's sixteen rates, in tenths.
constexpr std::array<int, 16> kBaudRates = {500,    750,    1100,   1345,   1500,   3000,   6000,   12'000,
                                            18'000, 20'000, 24'000, 36'000, 48'000, 72'000, 96'000, 192'000};
constexpr int kKeyboardRate = 3000; // on the later boards, where it is wired in
constexpr int kClocksPerBit = 16;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "kaypro2",
               {{"kaypro2", "Kaypro II"},
                {"kaypro4", "Kaypro 4"},
                {"kaypro10", "Kaypro 10 (hard disk)"},
                {"kaypro2x", "Kaypro 2X"}});
    s.add_bool("printer", "Printer", "A printer on the parallel port. What it prints is kept in a file.", true);
    s.add_string("clock_start", "Clock start",
                 "The date and time the Kaypro 2X's clock starts at, as YYYY-MM-DD HH:MM:SS. It counts emulated time "
                 "from there, never the computer's, so a run repeats.",
                 "1985-01-01 00:00:00");
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("phosphor", "Screen", "The colour of the screen's phosphor.", "Green",
               {{"Green", "Green"}, {"White", "White"}, {"Amber", "Amber"}});
    s.add_int("keyboard_volume", "Keyboard sound", "The volume of the keyboard's click and bell.", 50, 0, 100);
    return s;
  }();
  return schema;
}

constexpr std::uint32_t kGreen = 0x40FF60;
constexpr std::uint32_t kWhite = 0xE8F0FF;
constexpr std::uint32_t kAmber = 0xFFB000;
constexpr std::uint32_t kOpaque = 0xFF000000;

std::uint32_t shade(std::uint32_t colour, int percent) {
  std::uint32_t out = kOpaque;
  for (int shift = 0; shift < 24; shift += 8) {
    const auto part = (colour >> shift) & 0xFF;
    out |= (part * static_cast<std::uint32_t>(percent) / 100) << shift;
  }
  return out;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The Kaypro needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

class Kaypro final : public cpm::CpmMachine<Kaypro>, private kaypro::SerialKeyboard::Listener {
  using Base = cpm::CpmMachine<Kaypro>;

public:
  explicit Kaypro(const CoreCreateParams& params) : Kaypro(params, find(params)) {}

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    // the picture fills a 4:3 screen of 640 by 480
    const int shown_width = view_width_ * 640 / raster_.width;
    const int shown_height = view_height_ * 480 / raster_.height;
    return VideoView{pixels_.data(), view_width_, view_height_, view_width_, shown_width, shown_height};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(raster_.cpu_hz * raster_.line_parts),
                    static_cast<std::uint64_t>(raster_.line_cycles * raster_.lines)};
  }
  void put_settings(const SettingsValues& settings) override {
    const auto& phosphor = settings.get_string("phosphor");
    const auto colour = phosphor == "White" ? kWhite : phosphor == "Amber" ? kAmber : kGreen;
    ink_ = {kOpaque, shade(colour, 100), shade(colour, 50)};
    speaker_.set_volume(static_cast<int>(settings.get_int("keyboard_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("kaypro", 2, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("next_line_at", next_line_at_);
        ar.sync("line_fraction", line_fraction_);
        ar.sync("line", line_);
        ar.sync("flash", flash_);
        ar.sync("system_port", system_port_);
        ar.sync("printer_data", printer_data_);
        ar.sync("last_fetch", last_fetch_);
        ar.sync("serial_time", serial_time_);
        for (auto& channel : serial_) {
          ar.sync("rate", channel.rate);
          ar.sync("phase", channel.phase);
        }
        ar.sync("clock_address", clock_address_);
        ar.sync("clock_time", clock_time_);
        ar.sync("crtc_index", crtc_index_);
        ar.sync_array("crtc", std::span(crtc_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("video", std::span(video_));
      });
      keyboard_.sync_state(ar);
      speaker_.sync_state(ar);
      for (auto* sio : {&sio_, &second_sio_}) {
        sio->sync_state(ar);
      }
      for (auto* pio : {&system_pio_, &general_pio_}) {
        pio->sync_state(ar);
      }
      clock_.sync_state(ar);
      floppy_.sync_state(ar);
      sync_disks(ar);
      ar.section("hard_disk", 1, [&] {
        hard_disks_.sync_state(ar, "Hard disk");
        for (auto& entry : hard_disks_.entries()) {
          entry.value->sync_writes(ar);
        }
        if (ar.is_reading()) {
          controller_.reattach(hard_disk());
        }
        controller_.sync_state(ar);
      });
      if (ar.section_version() >= 2) {
        serial_file_.sync_state(ar);
      } else {
        serial_file_.rewind();
      }
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto value = read(address);
    if (value == 0x4D && last_fetch_ == 0xED) { // RETI, which the Z80's chips watch for
      return_from_interrupt();
    }
    last_fetch_ = value;
    return value;
  }
  std::uint8_t read(std::uint16_t address) {
    if (address < kBankEnd && (system_port_ & kRomIn) != 0) {
      return address < kRomSize ? rom_[address] : video_[address - kRomSize];
    }
    return ram_[address];
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kBankEnd && (system_port_ & kRomIn) != 0) {
      if (address >= kRomSize) {
        video_[address - kRomSize] = value;
      }
      return;
    }
    ram_[address] = value;
  }
  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    next_sync_ = time;
    return model_.early ? read_early_port(port & 0xFF, time) : read_late_port(port & 0xFF, time);
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    next_sync_ = time;
    if (model_.early) {
      write_early_port(port & 0xFF, value, time);
    } else {
      write_late_port(port & 0xFF, value, time);
    }
  }
  std::uint8_t acknowledge() {
    std::uint8_t vector = 0xFF;
    in_priority([&](auto& chip) {
      if (chip.interrupt_request()) {
        vector = chip.acknowledge();
        return true;
      }
      return !chip.ieo(true);
    });
    next_sync_ = now();
    return vector;
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address < kBankEnd && (system_port_ & kRomIn) != 0) {
      return address < kRomSize ? rom_[address] : video_[address - kRomSize];
    }
    return ram_[address];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  void catch_up_disks() {
    floppy_.catch_up(now());
    if (model_.hard_disk) {
      controller_.run_to(microseconds(now()));
    }
  }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    while (time >= next_line_at_) {
      line_ = line_ + 1 == raster_.lines ? 0 : line_ + 1;
      start_line();
      line_fraction_ += raster_.line_cycles;
      next_line_at_ += line_fraction_ / raster_.line_parts;
      line_fraction_ %= raster_.line_parts;
    }
    keyboard_.run_to(time);
    run_serial(time);
    if (model_.clock) {
      run_clock(time);
    }
    bool waiting = false;
    bool request = false;
    if (cpu_.halted) {
      floppy_.catch_up(time);
      request = floppy_.drq() || floppy_.intrq();
      waiting = !request && floppy_.busy();
    }
    cpu_.SetNonMaskableInterrupt(request);
    cpu_.FlagI = interrupt_line();
    next_sync_ = waiting ? time + kHaltCycles : std::max(time + 1, next_line_at_);
  }

private:
  static constexpr std::uint8_t kRomIn = 0x80; // of the system port, on every board
  static constexpr std::int64_t kBitsPerByte = 10; // with a start and a stop bit
  static constexpr std::int64_t kHaltCycles = 4; // of the NOPs that a halted CPU runs

  // The SIOs' four channels and their clocks.
  struct SerialClock {
    std::int32_t rate = kKeyboardRate; // in tenths of a baud
    std::int64_t phase = 0;
  };

  [[nodiscard]] static const kaypro::Model& find(const CoreCreateParams& params) {
    return kaypro::find_model(params.sync_settings.get_string("model"));
  }

  Kaypro(const CoreCreateParams& params, const kaypro::Model& model)
      // Tandon's TM-100 and its like: 40 tracks
      : Base(std::string(model.name) + " Controller",
             static_cast<double>(model.early ? kEarlyRaster.cpu_hz : kLateRaster.cpu_hz),
             {40, model.sides, 300, 400, 6, 15}),
        model_(model), raster_(model.early ? kEarlyRaster : kLateRaster), floppy_(drives_, raster_.cpu_hz),
        keyboard_(required_rom(params, "kaypro.keyboard", kaypro::SerialKeyboard::kRomSize), raster_.cpu_hz, *this) {
    load_roms(params);
    view_width_ = raster_.width + 2 * raster_.border_x;
    view_height_ = raster_.height + 2 * raster_.border_y;
    pixels_.assign(static_cast<std::size_t>(view_width_) * static_cast<std::size_t>(view_height_), kOpaque);

    for (std::size_t row = 0; row < kaypro::kRows; ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const char* name = kaypro::kMatrix[row][bit];
        key_index_[row][bit] = name != nullptr ? static_cast<int>(controller_def_.add_button(name, "Keyboard")) : -1;
      }
    }
    for (std::size_t i = 0; i < kaypro::kModifiers.size(); ++i) {
      modifier_index_[i] = controller_def_.add_button(kaypro::kModifiers[i], "Keyboard");
    }
    add_power_buttons();
    add_floppy_slots(model_.drives, {"imd", "td0", "dsk", "cpm", "img", "hfe", "scp", "mfi", "com"});
    if (model_.hard_disk) {
      media_slots_[0].label = "Disk drive"; // CP/M calls it C: the hard disk is A and B
      media_slots_.push_back({"hard_disk", "Hard disk", {"hdd", "chd", "img"}});
    }
    add_serial_slot();
    has_printer_ = params.sync_settings.get_bool("printer");

    wire_chips();
    if (!clock_.start(params.sync_settings.get_string("clock_start"))) {
      throw std::runtime_error("The clock's start isn't a date and time (YYYY-MM-DD HH:MM:SS)");
    }
    put_settings(params.settings);
    line_ = raster_.height; // a frame ends as the picture does
    power_on();
  }

  void load_roms(const CoreCreateParams& params) {
    const std::string id = model_.rom;
    const std::size_t size = id == "kaypro.rom149c" ? 0x800 : 0x1000;
    rom_.fill(0xFF);
    std::ranges::copy(required_rom(params, id, size), rom_.begin());
    if (model_.early) {
      std::ranges::copy(required_rom(params, "kaypro.font", 0x800), font_.begin());
    } else {
      std::ranges::copy(required_rom(params, "kaypro.font84", 0x1000), font_.begin());
    }
  }

  void wire_chips() {
    sio_.set_transmit_listener(&Kaypro::serial_sent, this);
    sio_.set_receive_fifo(true);
    second_sio_.set_receive_fifo(true);
    second_sio_.set_transmit_listener(&Kaypro::printer_sent, this);
    if (model_.early) {
      system_pio_.in_pa = [this] {
        return static_cast<std::uint8_t>(has_printer_ ? 0x88 : 0x80); // bit 3: the printer is ready; 7 is pulled up
      };
      system_pio_.out_pa = [this](std::uint8_t value) { write_early_system_port(value); };
      general_pio_.out_pa = [this](std::uint8_t value) { printer_data_ = value; };
    } else {
      system_pio_.in_pa = [this] { return static_cast<std::uint8_t>(clock_.interrupt() ? 0xFF : 0xBF); };
      system_pio_.out_pa = [this](std::uint8_t value) { clock_address_ = value & 0x1F; };
    }
  }

  // ---- the daisy chain ----
  // Calls use(chip) from the first in line until it returns true.
  template <class Use>
  void in_priority(Use use) {
    if (model_.early) {
      (void)(use(sio_) || use(system_pio_) || use(general_pio_));
    } else if (model_.clock) {
      (void)(use(system_pio_) || use(sio_) || use(second_sio_));
    } else {
      (void)(use(sio_) || use(second_sio_));
    }
  }
  [[nodiscard]] bool interrupt_line() {
    bool line = false;
    in_priority([&](auto& chip) {
      line = chip.interrupt_request();
      return line || !chip.ieo(true);
    });
    return line;
  }
  void return_from_interrupt() {
    in_priority([](auto& chip) {
      if (chip.ieo(true)) {
        return false;
      }
      chip.reti();
      return true;
    });
    next_sync_ = now();
  }

  // ---- the ports of 1982 ----
  std::uint8_t read_early_port(int port, std::int64_t time) {
    switch (port >> 2) {
    case 0x04 >> 2: return read_serial(sio_, port & 1, (port & 2) != 0);
    case 0x08 >> 2: return general_pio_.read_alt(port & 3);
    case 0x10 >> 2: return floppy_.read(port & 3, time);
    case 0x1C >> 2: return system_pio_.read_alt(port & 3);
    default: return 0xFF;
    }
  }
  void write_early_port(int port, std::uint8_t value, std::int64_t time) {
    switch (port >> 2) {
    case 0x00 >> 2: set_rate(0, value); break;
    case 0x04 >> 2: write_serial(sio_, port & 1, (port & 2) != 0, value); break;
    case 0x08 >> 2: general_pio_.write_alt(port & 3, value); break;
    case 0x0C >> 2: set_rate(1, value); break;
    case 0x10 >> 2: floppy_.write(port & 3, value, time); break;
    case 0x1C >> 2: system_pio_.write_alt(port & 3, value); break;
    default: break;
    }
  }
  // Bit 0 drive A, 1 drive B, 2 side 1 (nothing on single-sided drives), 4 the printer's strobe, 5 single density,
  // 6 motors off, 7 the ROM and the screen in.
  void write_early_system_port(std::uint8_t value) {
    const auto time = now();
    const int drive = (value & 0x01) != 0 ? 0 : (value & 0x02) != 0 ? 1 : -1;
    const int side = model_.sides == 2 && (value & 0x04) != 0 ? 1 : 0;
    set_drives(drive, side, (value & 0x20) == 0, (value & 0x40) == 0, time);
    strobe_printer((system_port_ & 0x10) != 0 && (value & 0x10) == 0);
    system_port_ = value;
  }

  // ---- the ports of 1983 and 1984 ----
  std::uint8_t read_late_port(int port, std::int64_t time) {
    if (port >= 0x80 && port < 0x88 && model_.hard_disk) {
      if (hard_disk() != nullptr) {
        return controller_.read(port & 7, microseconds(time));
      }
      return port == 0x87 ? 0x7F : 0xFF; // no drive: an error, rather than a wait without end
    }
    switch (port >> 2) {
    case 0x04 >> 2: return read_serial(sio_, port & 1, (port & 2) != 0);
    case 0x0C >> 2:
      return read_serial(second_sio_, port & 1, (port & 2) != 0);
    case 0x10 >> 2: return floppy_.read(port & 3, time);
    case 0x14 >> 2: return static_cast<std::uint8_t>((system_port_ & 0xBF) | (has_printer_ ? 0 : 0x40)); // bit 6: BUSY
    case 0x1C >> 2:
      switch (port & 3) {
      case 0: return 0x80; // the controller is always ready for the next address
      case 1: return read_crtc();
      case 3: return video_[video_address()];
      default: return 0xFF;
      }
    case 0x20 >> 2: return model_.clock ? system_pio_.read(port & 3) : 0xFF;
    case 0x24 >> 2: return model_.clock ? clock_.read(clock_address_) : 0xFF;
    default: return port == 0x87 ? 0x7F : 0xFF;
    }
  }
  void write_late_port(int port, std::uint8_t value, std::int64_t time) {
    if (port >= 0x80 && port < 0x88 && model_.hard_disk) {
      controller_.write(port & 7, value, microseconds(time));
      return;
    }
    switch (port >> 2) {
    case 0x00 >> 2: set_rate(0, value); break;
    case 0x04 >> 2: write_serial(sio_, port & 1, (port & 2) != 0, value); break;
    case 0x08 >> 2: set_rate(2, value); break;
    case 0x0C >> 2:
      write_serial(second_sio_, port & 1, (port & 2) != 0, value);
      break;
    case 0x10 >> 2: floppy_.write(port & 3, value, time); break;
    case 0x14 >> 2: write_late_system_port(value, time); break;
    case 0x18 >> 2: printer_data_ = value; break;
    case 0x1C >> 2:
      if ((port & 3) == 0) {
        crtc_index_ = value & 0x1F;
      } else if ((port & 3) == 1) {
        crtc_[crtc_index_] = value;
      } else if ((port & 3) == 3) {
        video_[video_address()] = value;
      }
      break;
    case 0x20 >> 2:
      if (model_.clock) {
        system_pio_.write(port & 3, value);
      }
      break;
    case 0x24 >> 2:
      if (model_.clock) {
        clock_.write(clock_address_, value);
      }
      break;
    default: break;
    }
  }
  // Bits 0 and 1 drives A and B (low), 2 side 0, 3 the printer's strobe, 4 motors on, 5 single density, 6 a second
  // character set that no Kaypro has, 7 the ROM and the screen in.
  void write_late_system_port(std::uint8_t value, std::int64_t time) {
    const int drive = (value & 0x01) == 0 ? 0 : (value & 0x02) == 0 && model_.drives == 2 ? 1 : -1;
    set_drives(drive, (value & 0x04) == 0 ? 1 : 0, (value & 0x20) == 0, (value & 0x10) != 0, time);
    strobe_printer((system_port_ & 0x08) != 0 && (value & 0x08) == 0);
    system_port_ = value;
  }

  void set_drives(int drive, int side, bool double_density, bool motors, std::int64_t time) {
    floppy_.select(drive, side, double_density, time);
    for (int d = 0; d < model_.drives; ++d) {
      floppy_.set_motor(d, motors, time);
    }
  }
  void strobe_printer(bool strobe) {
    if (strobe && has_printer_) {
      print(printer_data_);
    }
  }

  // ---- the serial channels ----
  std::uint8_t read_serial(devices::Z80Dart& sio, int channel, bool control) {
    if (&sio == &sio_ && channel == 1) {
      polled_ = true; // the keyboard's
    }
    return sio.read(channel, control);
  }
  static void write_serial(devices::Z80Dart& sio, int channel, bool control, std::uint8_t value) {
    sio.write(channel, control, value);
  }
  void set_rate(std::size_t channel, std::uint8_t value) { serial_[channel].rate = kBaudRates[value & 15]; }
  void run_serial(std::int64_t time) {
    receive_serial(time);
    const auto elapsed = time - serial_time_;
    serial_time_ = time;
    const auto second = raster_.cpu_hz * 10; // the rates are in tenths
    for (std::size_t i = 0; i < serial_.size(); ++i) {
      auto& sio = i < 2 ? sio_ : second_sio_;
      const int channel = static_cast<int>(i & 1);
      auto& clock = serial_[i];
      if (!sio.tx_busy(channel)) {
        clock.phase = 0;
        continue;
      }
      clock.phase += elapsed * clock.rate * kClocksPerBit;
      while (clock.phase >= second) {
        clock.phase -= second;
        sio.clock(channel);
      }
    }
  }
  // What the computer on the serial port sends. It is on the port that CP/M calls TTY: the only one of the boards of
  // 1982, and the printer's on the later ones, whose ROM reads 0Ch.
  void receive_serial(std::int64_t time) {
    auto& sio = model_.early ? sio_ : second_sio_;
    const auto rate = std::max<std::int64_t>(serial_[model_.early ? 0 : 2].rate, 1);
    const auto byte_time = raster_.cpu_hz * 10 * kBitsPerByte / rate; // the rates are in tenths
    if (const auto byte =
            serial_file_.next(time, byte_time, raster_.cpu_hz, sio.receiver_on(0), sio.receiver_empty(0))) {
      sio.receive(0, *byte);
    }
  }
  void serial_plugged() override {
    const bool connected = serial_file_.connected();
    sio_.set_cts(0, model_.early && connected);
    sio_.set_dcd(0, model_.early && connected);
    second_sio_.set_cts(0, has_printer_ || (!model_.early && connected));
    second_sio_.set_dcd(0, has_printer_ || (!model_.early && connected));
  }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    auto& machine = *static_cast<Kaypro*>(context);
    if (channel == 1) {
      machine.keyboard_.receive(character);
    } else if (machine.model_.early) {
      machine.serial_file_.heard(character);
    }
  }
  static void printer_sent(void* context, int channel, std::uint8_t character) {
    auto& machine = *static_cast<Kaypro*>(context);
    if (channel == 0 && machine.has_printer_) {
      machine.print(character);
    }
    if (channel == 0 && !machine.model_.early) {
      machine.serial_file_.heard(character);
    }
  }
  void keyboard_sent(std::uint8_t character) override { sio_.receive(1, character); }
  void keyboard_speaker(bool level, std::int64_t time) override {
    const auto at = std::clamp<std::int64_t>(time - frame_base_, 0, audio_time());
    speaker_.set_level(synth_, static_cast<std::uint32_t>(at), level);
  }

  // ---- the clock ----
  [[nodiscard]] std::int64_t microseconds(std::int64_t time) const { return time * 1'000'000 / raster_.cpu_hz; }
  void run_clock(std::int64_t time) {
    const auto elapsed = microseconds(time) - clock_time_;
    clock_time_ += elapsed;
    clock_.advance(elapsed);
  }

  // ---- the CRT controller, an SY6545 ----
  // The CPU reaches the screen's memory through it: registers 18 and 19 are the address.
  [[nodiscard]] std::size_t video_address() const {
    return (static_cast<std::size_t>(crtc_[18]) << 8 | crtc_[19]) & (kVideoSize - 1);
  }
  [[nodiscard]] std::uint8_t read_crtc() const {
    return crtc_index_ >= 14 && crtc_index_ <= 17 ? crtc_[crtc_index_] : std::uint8_t{0}; // the cursor and light pen
  }

  // ---- the picture ----
  void start_line() {
    if (line_ < raster_.height) {
      auto* out = pixels_.data() + static_cast<std::ptrdiff_t>(line_ + raster_.border_y) * view_width_ +
                  raster_.border_x;
      if (model_.early) {
        draw_early_line(out);
      } else {
        draw_late_line(out);
      }
    } else if (line_ == raster_.height) {
      ++flash_;
      frame_done_ = true;
    }
  }

  // 80 characters of 7 dots by 10 lines, each row in 128 bytes. Bit 7 makes a character flash. The five middle dots
  // come from the ROM, whose bits are the wrong way round and whose first half is blank.
  void draw_early_line(std::uint32_t* out) const {
    constexpr int kLines = 10;
    constexpr int kGlyphLines = 8;
    const int glyph_line = line_ % kLines;
    const auto* row = video_.data() + static_cast<std::ptrdiff_t>(line_ / kLines) * 128;
    const bool flash = (flash_ & 0x08) != 0;
    for (int column = 0; column < kColumns; ++column) {
      const auto character = row[column];
      const bool hidden = (character & 0x80) != 0 && !flash;
      std::uint8_t dots = 0;
      if (glyph_line < kGlyphLines && !hidden) {
        const std::size_t glyph = static_cast<std::size_t>(character | 0x80) * 8;
        dots = static_cast<std::uint8_t>(~font_[glyph + static_cast<std::size_t>(glyph_line)] & 0x1F);
      }
      for (int mask = 0x20; mask != 0; mask >>= 1) {
        *out++ = ink_[(dots & mask) != 0 ? 1 : 0];
      }
      *out++ = ink_[0];
    }
  }

  // Characters of 8 dots by 16 lines. The second half of the memory has their attributes, each one place further on
  // than its character: bit 0 reversed, 1 dim, 2 flashing, 3 underlined.
  void draw_late_line(std::uint32_t* out) const {
    const int row_lines = (crtc_[9] & 0x1F) + 1;
    const int row = line_ / row_lines;
    const int glyph_line = line_ % row_lines;
    const int shown = row < (crtc_[6] & 0x7F) ? std::min<int>(crtc_[1], kColumns) : 0;
    const int first = ((crtc_[12] << 8 | crtc_[13]) & 0x3FFF) + row * crtc_[1];
    const int cursor = cursor_shows(glyph_line) ? (crtc_[14] << 8 | crtc_[15]) & 0x3FFF : -1;
    for (int column = 0; column < shown; ++column) {
      const auto place = static_cast<std::size_t>(first + column) & 0x7FF;
      const auto attribute = video_[(place + 1) | 0x800];
      auto front = ink_[(attribute & 0x02) != 0 ? 2 : 1];
      auto back = ink_[0];
      if ((attribute & 0x01) != 0) {
        std::swap(front, back);
      }
      if ((attribute & 0x04) != 0 && (flash_ & 0x08) != 0) {
        front = back;
      }
      std::uint8_t dots = 0xFF;
      if ((attribute & 0x08) == 0 || glyph_line != 15) {
        const std::size_t glyph = static_cast<std::size_t>(video_[place]) * 16;
        dots = font_[glyph + static_cast<std::size_t>(glyph_line & 15)];
        if (first + column == cursor) {
          dots = static_cast<std::uint8_t>(~dots);
        }
      }
      for (int mask = 0x80; mask != 0; mask >>= 1) {
        *out++ = (dots & mask) != 0 ? front : back;
      }
    }
    std::fill_n(out, (kColumns - shown) * 8, ink_[0]);
  }
  [[nodiscard]] bool cursor_shows(int glyph_line) const {
    if (glyph_line < (crtc_[10] & 0x1F) || glyph_line > (crtc_[11] & 0x1F)) {
      return false;
    }
    switch (crtc_[10] >> 5 & 3) {
    case 0: return true;
    case 1: return false;
    case 2: return (flash_ & 0x08) != 0;
    default: return (flash_ & 0x10) != 0;
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    video_.fill(0x20);
    crtc_.fill(0);
    keyboard_.reset();
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    for (auto* sio : {&sio_, &second_sio_}) {
      sio->reset();
      for (int channel = 0; channel < 2; ++channel) {
        sio->set_cts(channel, false); // no cable
        sio->set_dcd(channel, false);
      }
    }
    serial_file_.rewind();
    serial_plugged();
    system_pio_.reset();
    general_pio_.reset();
    system_pio_.strobe_a(false);
    controller_.reset();
    floppy_.reset(now());
    system_port_ = kRomIn;
    if (model_.early) {
      write_early_system_port(kRomIn);
    } else {
      write_late_system_port(kRomIn, now());
    }
    next_sync_ = now();
  }

  void read_controls(const InputFrame& input) override {
    std::array<std::uint8_t, kaypro::kRows> matrix{};
    for (std::size_t row = 0; row < matrix.size(); ++row) {
      std::uint8_t bits = 0xFF;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int index = key_index_[row][bit];
        if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
          bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
        }
      }
      matrix[row] = bits;
    }
    std::uint8_t modifiers = 0xFF;
    for (std::size_t i = 0; i < modifier_index_.size(); ++i) {
      if (input.pressed(modifier_index_[i])) {
        modifiers = static_cast<std::uint8_t>(modifiers & ~(1u << i));
      }
    }
    keyboard_.set_keys(matrix, modifiers);
  }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "kaypro", model_.sides == 2 ? "kaypro-4" : "kaypro-2");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "kaypro", "img cpm");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }

  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"System port", system_port_, 8});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_);
    rom_domain_.rebind(rom_);
    font_domain_.rebind(font_);
    out.insert(out.end(), {&ram_domain_, &video_domain_, &rom_domain_, &font_domain_});
  }

  // ---- MediaBay: the hard disk after the floppies ----
  [[nodiscard]] bool hard_disk_slot(std::size_t slot) const { return model_.hard_disk && slot == 1; }
  [[nodiscard]] devices::DiskImage* hard_disk() const {
    const auto* entry = hard_disks_.current_entry();
    return entry != nullptr ? entry->value.get() : nullptr;
  }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (!hard_disk_slot(slot)) {
      return Base::add(slot, std::move(image), std::move(name));
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    // A new image is all zeroes. A new drive had been formatted, which fills it with E5h, and only so is CP/M's
    // directory empty.
    if (std::ranges::all_of(image, [](std::uint8_t value) { return value == 0; })) {
      std::ranges::fill(image, std::uint8_t{0xE5});
    }
    const auto index = hard_disks_.add(std::move(name), hash, devices::DiskImage::open(std::move(image)));
    if (!hard_disks_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (!hard_disk_slot(slot)) {
      Base::select(slot, index);
      return;
    }
    catch_up_disks();
    hard_disks_.set_current(index);
    controller_.attach(hard_disk());
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (!hard_disk_slot(slot)) {
      Base::remove(slot, index);
      return;
    }
    if (hard_disks_.current() == index) {
      select(slot, std::nullopt);
    }
    hard_disks_.remove(index);
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return hard_disk_slot(slot) ? hard_disks_.names() : Base::queue(slot);
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return hard_disk_slot(slot) ? hard_disks_.current() : Base::current(slot);
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (!hard_disk_slot(slot)) {
      return Base::written(slot, index);
    }
    if (index >= hard_disks_.size() || !hard_disks_.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    const auto& entry = hard_disks_.entries()[index];
    const bool compressed = entry.name.ends_with(".chd") || entry.name.ends_with(".CHD");
    return Written{entry.value->contents(), "img", compressed,
                   compressed ? "saved as a plain image: a CHD can't be written" : ""};
  }
  [[nodiscard]] bool light_on() const override { return Base::light_on() || (model_.hard_disk && controller_.busy()); }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return kaypro::keyboard_rows(model_.blue_pad);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"kaypro"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return keyboard_.caps_lock_lit() ? std::vector<std::string>{"Key Caps Lock"} : std::vector<std::string>{};
  }

  const kaypro::Model& model_;
  const Raster& raster_;
  cpm::FloppyBoard floppy_;
  kaypro::SerialKeyboard keyboard_;
  devices::OneBitBeeper speaker_{"keyboard"};
  devices::Z80Dart sio_;        // channel A the serial port, B the keyboard
  devices::Z80Dart second_sio_; // the later boards': the serial printer and the modem
  devices::Z80Pio system_pio_;  // the early boards' system port, the 2X's way to its clock
  devices::Z80Pio general_pio_; // the early boards' printer data
  devices::Mm58167 clock_;
  devices::Wd1002 controller_{0};
  emu::MediaQueue<std::shared_ptr<devices::DiskImage>> hard_disks_;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kVideoSize> video_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kFontSize> font_{};

  std::uint8_t system_port_ = kRomIn;
  std::uint8_t printer_data_ = 0;
  std::uint8_t last_fetch_ = 0;
  std::array<SerialClock, 4> serial_{};
  std::int64_t serial_time_ = 0;
  std::uint8_t clock_address_ = 0;
  std::int64_t clock_time_ = 0; // microseconds
  std::uint8_t crtc_index_ = 0;
  std::array<std::uint8_t, 32> crtc_{};

  std::int64_t next_line_at_ = 0;
  std::int64_t line_fraction_ = 0;
  int line_ = 0;
  std::uint32_t flash_ = 0; // frames

  std::array<std::array<int, 8>, kaypro::kRows> key_index_{};
  std::array<std::size_t, kaypro::kModifiers.size()> modifier_index_{};

  int view_width_ = 0;
  int view_height_ = 0;
  std::vector<std::uint32_t> pixels_;
  std::array<std::uint32_t, 3> ink_{};

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain font_domain_{"Character ROM", {}, false};
};

class KayproFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto preset = [](const char* id, const char* name, const char* description) {
      return MachinePreset{id, name, description, {{"model", SettingValue(std::string(id))}}};
    };
    std::vector<MachinePreset> presets;
    presets.push_back(preset("kaypro2", "Kaypro II", "The first Kaypro (1982): 2.5 MHz and two single-sided drives."));
    presets.push_back(preset("kaypro4", "Kaypro 4", "The Kaypro II with double-sided drives (1983)."));
    presets.push_back(preset("kaypro10", "Kaypro 10", "A 10 MB hard disk and a disk drive (1983), at 4 MHz."));
    presets.push_back(
        preset("kaypro2x", "Kaypro 2X", "The 4 MHz board of 1984 with a clock, and two double-sided drives."));
    return presets;
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"kaypro",
                                "Kaypro",
                                "Kaypro",
                                "Kaypro",
                                "Vitrine contributors",
                                "The Kaypro II, 4, 10 and 2X: portable CP/M computers in a metal case, with an "
                                "80-column screen and two disk drives, or one and a hard disk.",
                                "Kaypro",
                                1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"kaypro2", "Zilog Z80, 2.5 MHz", "80 columns by 24 (discrete logic)", "The keyboard's bell", "64K",
         "Two 5.25-inch disk drives, single-sided (WD1793)"},
        {"kaypro4", "Zilog Z80, 2.5 MHz", "80 columns by 24 (discrete logic)", "The keyboard's bell", "64K",
         "Two 5.25-inch disk drives (WD1793)"},
        {"kaypro10", "Zilog Z80A, 4 MHz", "Synertek SY6545, 80 columns by 25", "The keyboard's bell", "64K",
         "10 MB hard disk (WD1002), 5.25-inch disk drive (WD1793)"},
        {"kaypro2x", "Zilog Z80A, 4 MHz", "Synertek SY6545, 80 columns by 25", "The keyboard's bell", "64K",
         "Two 5.25-inch disk drives (WD1793)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"kaypro.rom149c",
         "Kaypro II ROM (81-149C)",
         true,
         {{"027fee2f5f17ba71a4738f00188e132e326536ff", 2048, "81-149c.u47", S::Ideal}}},
        {"kaypro.font",
         "Kaypro II and 4 character ROM (81-146)",
         true,
         {{"5cb880083b94bd8220aac1f87d537db7cfeb9013", 2048, "81-146.u43", S::Ideal}}},
        {"kaypro.keyboard",
         "Kaypro keyboard ROM (8049)",
         true,
         {{"aa7cd3f476466203294675d56098dff45952b9b0", 2048, "m5l8049.bin", S::Ideal}}},
        {"kaypro.rom232",
         "Kaypro 4 ROM (81-232)",
         false,
         {{"cd9f45cc3546bcaad7254b92c5d501c40e2ef0b2", 4096, "81-232.u47", S::Ideal}}},
        {"kaypro.font84",
         "Kaypro 10 and 2X character ROM (81-235)",
         false,
         {{"8a597000cce1a7e184abfb7bebcb564c6bf24fb7", 4096, "81-235.u9", S::Ideal}}},
        {"kaypro.rom188",
         "Kaypro 10 ROM 1.9 (81-188)",
         false,
         {{"47004f8c6e17407e4f8d613c9520f9316716d9e2", 4096, "81-188.u42", S::Ideal}}},
        {"kaypro.rom292a",
         "Kaypro 2X ROM (81-292A)",
         false,
         {{"82711289d19e9b165e35324da010466d225e503a", 4096, "81-292a.u34", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Kaypro>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{
        {"Key Esc", "Escape"},
        {"Key Tab", "Tab"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Caps Lock", "CapsLock"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Backspace", "Backspace"},
        {"Key Del", "Delete"},
        {"Key Line Feed", "PageDown"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Grave", "`"},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key Backslash", "\\"},
        {"Key Semicolon", ";"},
        {"Key Apostrophe", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Pad Minus", "Keypad -"},
        {"Key Pad Comma", "Keypad +"},
        {"Key Pad Period", "Keypad ."},
        {"Key Pad Enter", "Keypad Enter"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
      bindings[std::string("Key Pad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
    }
    return bindings;
  }
};

} // namespace

const CoreFactory& kaypro_factory() {
  static const KayproFactory factory;
  return factory;
}

} // namespace vitrine::cores
