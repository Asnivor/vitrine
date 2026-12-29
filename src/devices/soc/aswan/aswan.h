// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) Sour
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/{WsMemoryManager,WsDmaController,WsTimer,WsSerial,WsControlManager}.cpp
// Derived from: ares @ 620acad1fa ares/ws/{cpu,memory}/* (the waits, and levels that keep asking)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// Bandai's chip in the WonderSwans, all of the console but its cartridge: a V30MZ, the picture, the sound, the memory,
// an EEPROM, timers, DMA, a serial port and the keys. See README.md.

#pragma once

#include "devices/cpu/v30mz/v30mz.h"
#include "devices/soc/aswan/aswan_eeprom.h"
#include "devices/soc/aswan/aswan_sound.h"
#include "devices/soc/aswan/aswan_video.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Board gives:
//   uint8_t aswan_read(uint32_t address, bool wide);        10000-FFFFF, with the bus eight or sixteen bits wide
//   void aswan_write(uint32_t address, uint8_t value);      10000-1FFFF
//   uint8_t aswan_in(unsigned port);                        ports C0-FF
//   void aswan_out(unsigned port, uint8_t value);
//   bool aswan_interrupt();                                 the cartridge's line
//   void aswan_clock();                                     a clock has passed
//   void aswan_sound(AswanSound::Level level);              every 128 of them
//   void aswan_polled();                                    the program has looked at the keys
template <class Board>
class Aswan {
public:
  static constexpr int kClockHz = 3'072'000;
  static constexpr std::size_t kRamSize = 0x10000;
  static constexpr std::size_t kSmallRam = 0x4000;
  static constexpr std::size_t kSmallEeprom = 128;
  static constexpr std::size_t kEeprom = 2048;
  using Cpu = V30mz<Aswan>;

  Aswan(Board& board, AswanKind kind)
      : board_(board), kind_(kind), cpu_(*this), video_(kind, ram_), sound_(kind, ram_) {
    cpu_.set_newer(later());
  }

  // The console's own program: 4K or 8K at the top of the memory, until it switches itself off. Without it the machine
  // starts at a cartridge's as that would leave it.
  void set_boot_rom(std::span<const std::uint8_t> rom) { boot_rom_.assign(rom.begin(), rom.end()); }
  void set_eeprom(std::span<std::uint8_t> data) { eeprom_.set_data(data); }

  // `wide` is what a cartridge's header says of its bus.
  void power_on(bool wide) {
    ram_.fill(0);
    cpu_.power_on();
    video_.power_on();
    sound_.power_on();
    eeprom_.power_on();
    dma_ = {};
    timers_ = {};
    serial_ = {};
    interrupts_ = enabled_ = vector_ = 0;
    clocks_ = 0;
    mode_ = 0;
    lanes_ = 0;
    test_ = 0;
    battery_ = 0;
    started_ = false;
    power_off_ = wants_off_ = false;
    selected_ = 0;
    last_keys_ = 0;
    new_key_ = false;
    volume_shown_ = 0;
    if (boot_rom_.empty()) {
      skip_boot(wide);
    }
  }

  // An instruction, or what the processor does instead. Returns whether an interrupt came before it.
  bool step() {
    if (power_off_) {
      v30mz_clock();
      return false;
    }
    const bool entered = cpu_.step();
    if (wants_off_ && cpu_.halted()) {
      power_off_ = true;
      video_.switch_off();
    }
    return entered;
  }

  // Twelve bits: the upper four round keys, the lower four (each up, right, down, left), nothing, Start, A, B.
  void set_keys(std::uint16_t keys) {
    keys_ = keys;
    const std::uint8_t now = pressed();
    new_key_ = new_key_ || (now & ~last_keys_) != 0;
    last_keys_ = now;
  }
  void press_volume() {
    constexpr int kPictures = 128;
    sound_.press_volume();
    volume_shown_ = kPictures;
  }
  void set_headphones(bool in) {
    headphones_ = in;
    sound_.set_headphones(in);
  }
  bool take_picture() {
    const bool shown = video_.take_shown();
    if (shown && volume_shown_ > 0) {
      --volume_shown_;
    }
    return shown;
  }

  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] const AswanVideo& video() const { return video_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::int64_t clocks() const { return clocks_; }
  [[nodiscard]] bool later() const { return kind_ != AswanKind::Aswan; }
  // The console's own program is out of the way.
  [[nodiscard]] bool started() const { return started_; }
  // What the bus has where nothing answers.
  [[nodiscard]] std::uint8_t nothing() const { return later() ? 0x00 : 0x90; }

  // Without side effects, but for a cartridge's own.
  [[nodiscard]] std::uint8_t look(std::uint32_t address) { return v30mz_read(address & 0xFFFFF); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("aswan", 1, [&] {
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      sound_.sync_state(archive);
      eeprom_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("clocks", clocks_);
      archive.sync("dma_source", dma_.source);
      archive.sync("dma_target", dma_.target);
      archive.sync("dma_length", dma_.length);
      archive.sync("dma_control", dma_.control);
      archive.sync("sound_source", dma_.sound_source);
      archive.sync("sound_length", dma_.sound_length);
      archive.sync("sound_source_again", dma_.sound_source_again);
      archive.sync("sound_length_again", dma_.sound_length_again);
      archive.sync("sound_control", dma_.sound_control);
      archive.sync("sound_timer", dma_.sound_timer);
      archive.sync("timer_control", timers_.control);
      archive.sync_array("timer_reload", std::span(timers_.reload));
      archive.sync_array("timer_count", std::span(timers_.count));
      archive.sync("serial_control", serial_.control);
      archive.sync("serial_sending", serial_.sending);
      archive.sync("serial_done", serial_.done);
      archive.sync("interrupts", interrupts_);
      archive.sync("enabled", enabled_);
      archive.sync("vector", vector_);
      archive.sync("mode", mode_);
      archive.sync("lanes", lanes_);
      archive.sync("test", test_);
      archive.sync("battery", battery_);
      archive.sync("started", started_);
      archive.sync("wants_off", wants_off_);
      archive.sync("power_off", power_off_);
      archive.sync("selected", selected_);
      archive.sync("keys", keys_);
      archive.sync("last_keys", last_keys_);
      archive.sync("new_key", new_key_);
      archive.sync("volume_shown", volume_shown_);
    });
  }

  // ---- the processor's side ----
  void v30mz_clock() {
    ++clocks_;
    switch (video_.clock()) {
    case AswanVideo::Event::Blank:
      count(0, kLineTimer);
      break;
    case AswanVideo::Event::Line:
      begin_line();
      break;
    case AswanVideo::Event::None:
      break;
    }
    constexpr int kSoundDma = 116;
    const bool dma = sound_.phase() == kSoundDma;
    if (sound_.clock()) {
      board_.aswan_sound(sound_.level());
    }
    board_.aswan_clock();
    if (dma) {
      run_sound_dma();
    }
  }
  [[nodiscard]] std::uint8_t v30mz_read(std::uint32_t address) {
    if (address < kRamSize) {
      return address < kSmallRam || colour() ? ram_[address] : 0x90;
    }
    if (!started_ && address >= 0x100000 - boot_rom_.size()) {
      return boot_rom_[address - (0x100000 - boot_rom_.size())];
    }
    return board_.aswan_read(address, wide());
  }
  void v30mz_write(std::uint32_t address, std::uint8_t value) {
    if (address < kRamSize) {
      if (address < kSmallRam || colour()) {
        ram_[address] = value;
      }
    } else if (address < 2 * kRamSize) {
      board_.aswan_write(address, value);
    }
  }
  [[nodiscard]] int v30mz_waits(std::uint32_t address) const {
    constexpr std::uint8_t kSlowRom = 0x08, kSlowRam = 0x02;
    bool slow = false;
    if (address >= 2 * kRamSize) {
      slow = (lanes_ & kSlowRom) != 0;
    } else if (address >= kRamSize) {
      slow = !later() || (mode_ & kSlowRam) != 0;
    }
    return slow ? 2 : 1;
  }
  [[nodiscard]] bool v30mz_wide(std::uint32_t address) const {
    return address < kRamSize || (address >= 2 * kRamSize && wide());
  }
  [[nodiscard]] int v30mz_port_waits(std::uint16_t port) const {
    constexpr std::uint8_t kSlowPorts = 0x08;
    return port >= kCartridgePorts && port < 0x100 && (!later() || (mode_ & kSlowPorts) != 0) ? 2 : 1;
  }
  [[nodiscard]] bool v30mz_port_wide(std::uint16_t port) const { return port < kCartridgePorts; }
  [[nodiscard]] bool v30mz_interrupt() { return active() != 0; }
  [[nodiscard]] std::uint8_t v30mz_vector() {
    std::uint8_t vector = vector_;
    for (int line = 7; line >= 0; --line) {
      if ((active() >> line & 1) != 0) {
        vector = static_cast<std::uint8_t>(vector + line);
        break;
      }
    }
    return vector;
  }

  std::uint8_t v30mz_in(std::uint16_t port, bool word) { return there(port) ? in(port & 0xFFU, word) : nothing(); }
  void v30mz_out(std::uint16_t port, std::uint8_t value, bool word) {
    if (there(port)) {
      out(port & 0xFFU, value, word);
    }
  }

private:
  static constexpr unsigned kCartridgePorts = 0xC0;

  enum Interrupt : std::uint8_t {
    kSent = 0x01,
    kKey = 0x02,
    kCartridge = 0x04,
    kReceived = 0x08,
    kMarkedLine = 0x10,
    kPictureTimer = 0x20,
    kPicture = 0x40,
    kLineTimer = 0x80
  };

  struct Dma {
    std::uint32_t source = 0;
    std::uint16_t target = 0;
    std::uint16_t length = 0;
    std::uint8_t control = 0;
    std::uint32_t sound_source = 0;
    std::uint32_t sound_length = 0;
    std::uint32_t sound_source_again = 0;
    std::uint32_t sound_length_again = 0;
    std::uint8_t sound_control = 0;
    std::uint8_t sound_timer = 0;
  };
  struct Timers { // of lines, and of pictures
    std::uint8_t control = 0;
    std::array<std::uint16_t, 2> reload{};
    std::array<std::uint16_t, 2> count{};
  };
  struct Serial {
    std::uint8_t control = 0;
    bool sending = false;
    std::int64_t done = 0;
  };

  [[nodiscard]] bool colour() const { return (mode_ & 0x80) != 0; }
  [[nodiscard]] bool wide() const { return (lanes_ & 0x04) != 0; }
  // Which of the 64K ports there are; the processor's upper half of the address is only partly looked at.
  [[nodiscard]] static bool there(unsigned port) {
    return (port & 0x100) == 0 && (port < 0x100 || (port & 0xFF) < 0xB8);
  }

  void skip_boot(bool wide) {
    video_.skip_boot();
    sound_.skip_boot();
    eeprom_.skip_boot();
    started_ = true;
    lanes_ = wide ? 0x04 : 0;
    cpu_.segments[Cpu::kDs] = 0xFE00;
    if (later()) {
      constexpr std::size_t kColours = 0xFE00;
      std::fill(ram_.begin() + kColours, ram_.end(), std::uint8_t{0xFF});
      mode_ = 0x0A; // the cartridge's RAM and ports take two clocks
      cpu_.regs = {0xFF87, 4, 0x0001, 0x0043, 0x2000, 0, 0x0435, 0x040B};
      cpu_.set_flags(static_cast<std::uint16_t>(cpu_.flags() | x86::kSign | x86::kParity));
    } else {
      cpu_.regs = {0xFF85, 4, 0x0005, 0x0040, 0x2000, 0, 0x023D, 0x040D};
      cpu_.set_flags(static_cast<std::uint16_t>(cpu_.flags() | x86::kSign));
    }
  }

  // ---- interrupts ----
  void ask(Interrupt which) { interrupts_ = static_cast<std::uint8_t>(interrupts_ | (which & enabled_)); }
  // Those of the serial port and of a cartridge ask for as long as they have reason to.
  std::uint8_t active() {
    if ((enabled_ & kSent) != 0 && ready_to_send()) {
      ask(kSent);
    }
    if ((enabled_ & kCartridge) != 0 && board_.aswan_interrupt()) {
      ask(kCartridge);
    }
    return interrupts_;
  }
  void begin_line() {
    const int line = video_.line();
    if (line == AswanVideo::kHeight) {
      count(1, kPictureTimer);
      if (new_key_) {
        new_key_ = false;
        ask(kKey);
      }
      ask(kPicture);
    }
    if (video_.at_marked_line()) {
      ask(kMarkedLine);
    }
  }
  void count(std::size_t timer, Interrupt which) {
    std::uint16_t& left = timers_.count[timer];
    const unsigned control = timers_.control >> (timer * 2) & 3U;
    if (left == 1) {
      ask(which);
    }
    if ((control & 1) != 0 && left != 0 && --left == 0 && (control & 2) != 0) {
      left = timers_.reload[timer];
    }
  }

  // ---- the serial port, with nothing at its other end ----
  bool ready_to_send() {
    if (serial_.sending && clocks_ > serial_.done) {
      serial_.sending = false;
    }
    return (serial_.control & 0x80) != 0 && !serial_.sending;
  }

  // ---- keys ----
  [[nodiscard]] std::uint8_t pressed() const {
    unsigned lines = 0;
    for (unsigned group = 0; group < 3; ++group) {
      if ((selected_ >> (4 + group) & 1) != 0) {
        lines |= keys_ >> (group * 4) & 15U;
      }
    }
    return static_cast<std::uint8_t>(lines);
  }

  // ---- DMA ----
  // The processor stands still for it: five clocks, and two for each word.
  void run_dma() {
    constexpr int kBefore = 5;
    const auto possible = [this] { return v30mz_waits(dma_.source) == 1 && v30mz_wide(dma_.source); };
    if (dma_.length == 0 || !possible()) {
      return;
    }
    wait(kBefore);
    const std::uint32_t step = (dma_.control & 0x40) != 0 ? 0xFFFFE : 2;
    while (dma_.length != 0 && possible()) {
      wait(1);
      const std::uint8_t low = v30mz_read(dma_.source);
      const std::uint8_t high = v30mz_read(dma_.source | 1);
      wait(1);
      v30mz_write(dma_.target, low);
      v30mz_write(dma_.target | 1U, high);
      dma_.source = (dma_.source + step) & 0xFFFFF;
      dma_.target = static_cast<std::uint16_t>(dma_.target + step);
      dma_.length = static_cast<std::uint16_t>(dma_.length - 2);
    }
  }
  void run_sound_dma() {
    constexpr std::uint8_t kHold = 0x04, kAgain = 0x08, kVoice = 0x10, kDown = 0x40, kOn = 0x80;
    constexpr int kBefore = 5;
    if ((dma_.sound_control & kOn) == 0) {
      return;
    }
    if (dma_.sound_timer != 0) {
      --dma_.sound_timer;
      return;
    }
    dma_.sound_timer = sound_every();
    wait(kBefore + v30mz_waits(dma_.sound_source));
    std::uint8_t sample = 0;
    if ((dma_.sound_control & kHold) == 0) {
      sample = v30mz_read(dma_.sound_source);
      dma_.sound_source = (dma_.sound_source + ((dma_.sound_control & kDown) != 0 ? 0xFFFFF : 1)) & 0xFFFFF;
      dma_.sound_length = (dma_.sound_length - 1) & 0xFFFFF;
      if (dma_.sound_length == 0) {
        if ((dma_.sound_control & kAgain) != 0) {
          dma_.sound_source = dma_.sound_source_again;
          dma_.sound_length = dma_.sound_length_again;
        } else {
          dma_.sound_control &= static_cast<std::uint8_t>(~kOn);
        }
      }
    }
    wait(1);
    sound_.take_sample(sample, (dma_.sound_control & kVoice) != 0);
  }
  [[nodiscard]] std::uint8_t sound_every() const {
    constexpr std::array<std::uint8_t, 4> kEvery = {5, 3, 1, 0};
    return kEvery[dma_.sound_control & 3];
  }
  void wait(int clocks) {
    for (; clocks > 0; --clocks) {
      v30mz_clock();
    }
  }

  // A byte of a register that has two or three.
  template <class T>
  static std::uint8_t part(T value, unsigned index) {
    return static_cast<std::uint8_t>(value >> (index * 8) & 0xFF);
  }
  template <class T>
  static void put_part(T& to, unsigned index, std::uint32_t value) {
    const std::uint32_t mask = 0xFFU << (index * 8);
    to = static_cast<T>((to & ~mask) | value << (index * 8));
  }
  [[nodiscard]] std::uint8_t dma_in(unsigned port) const {
    if (port < 0x44) {
      return part(dma_.source, port & 3);
    }
    if (port < 0x48) {
      return part(port < 0x46 ? dma_.target : dma_.length, port & 1);
    }
    if (port >= 0x4A && port < 0x4E) {
      return part(dma_.sound_source, port - 0x4A);
    }
    if (port >= 0x4E && port < 0x52) {
      return part(dma_.sound_length, port - 0x4E);
    }
    return port == 0x48 ? dma_.control : port == 0x52 ? dma_.sound_control : std::uint8_t{0};
  }
  void dma_out(unsigned port, std::uint8_t value) {
    const auto even = [&](unsigned index) { return index == 0 ? value & 0xFEU : value; };
    const auto twenty = [&](unsigned index) { return index == 2 ? value & 0x0FU : value; };
    if (port < 0x43) {
      put_part(dma_.source, port & 3, (port & 3) == 0 ? even(0) : twenty(port & 3));
    } else if (port >= 0x44 && port < 0x46) {
      put_part(dma_.target, port & 1, even(port & 1));
    } else if (port >= 0x46 && port < 0x48) {
      put_part(dma_.length, port & 1, even(port & 1));
    } else if (port == 0x48) {
      dma_.control = value & 0x40;
      if ((value & 0x80) != 0) {
        run_dma();
      }
    } else if (port >= 0x4A && port < 0x4D) {
      put_part(dma_.sound_source, port - 0x4A, twenty(port - 0x4A));
      put_part(dma_.sound_source_again, port - 0x4A, twenty(port - 0x4A));
    } else if (port >= 0x4E && port < 0x51) {
      put_part(dma_.sound_length, port - 0x4E, twenty(port - 0x4E));
      put_part(dma_.sound_length_again, port - 0x4E, twenty(port - 0x4E));
    } else if (port == 0x52) {
      dma_.sound_control = static_cast<std::uint8_t>(value & (dma_.sound_length == 0 ? 0x5F : 0xDF));
    }
  }

  // ---- ports ----
  [[nodiscard]] bool small_eeprom() const { return !colour(); }
  std::uint8_t in(unsigned port, bool word) {
    if (port >= kCartridgePorts) {
      return board_.aswan_in(port);
    }
    if (port < 0x40) {
      return port == 0x1A ? panel_status() : video_.read(port, colour());
    }
    if (port >= 0x80 && port < 0xA0) {
      return sound_.read(port);
    }
    if (port >= 0xBA) {
      return later() || word || (port & 1) == 0 ? eeprom_.read(port - 0xBA, clocks_, small_eeprom()) : nothing();
    }
    if (port >= 0xA4 && port < 0xAC) {
      const std::size_t timer = port >> 1 & 1;
      return part(port < 0xA8 ? timers_.reload[timer] : timers_.count[timer], port & 1);
    }
    if (later()) {
      if (port < 0x54) {
        return colour() ? dma_in(port) : std::uint8_t{0};
      }
      if (port == 0x60) {
        return mode_;
      }
      if (port == 0x62) {
        return static_cast<std::uint8_t>((wants_off_ ? 0x01 : 0) | (kind_ == AswanKind::Sphinx2 ? 0x80 : 0));
      }
      if (port == 0x6A || port == 0x6B) {
        return sound_.read(port);
      }
      if (port >= 0x70 && port < 0x78 && kind_ == AswanKind::Sphinx2) {
        return video_.read(port, colour());
      }
    }
    switch (port) {
    case 0xA0: // the last bit: the chip has found itself in order
      return static_cast<std::uint8_t>((started_ ? 0x01 : 0) | (later() ? 0x02 : 0) | lanes_ | 0x80);
    case 0xA2:
      return timers_.control;
    case 0xA3:
      return test_;
    case 0xB0:
      return v30mz_vector();
    case 0xB1:
      return 0;
    case 0xB2:
      return enabled_;
    case 0xB3:
      return static_cast<std::uint8_t>(serial_.control | (ready_to_send() ? 0x04 : 0));
    case 0xB4:
      return active();
    case 0xB5:
      board_.aswan_polled();
      return static_cast<std::uint8_t>(selected_ | pressed());
    case 0xB6:
      return 0;
    case 0xB7:
      return battery_;
    default:
      return nothing();
    }
  }
  void out(unsigned port, std::uint8_t value, bool word) {
    if (port >= kCartridgePorts) {
      board_.aswan_out(port, value);
    } else if (port < 0x40) {
      if (port == 0x1A) {
        video_.sleep((value & 1) != 0);
      } else {
        video_.write(port, value);
      }
    } else if (port >= 0x80 && port < 0xA0) {
      sound_.write(port, value);
    } else if (port >= 0xBA) {
      if (later() || word || (port & 1) == 0) {
        eeprom_.write(port - 0xBA, value, clocks_, small_eeprom());
      }
    } else if (port >= 0xA4 && port < 0xA8) {
      const std::size_t timer = port >> 1 & 1;
      put_part(timers_.reload[timer], port & 1, value);
      timers_.count[timer] = timers_.reload[timer];
    } else if (port < 0x80) {
      if (later()) {
        out_later(port, value);
      }
    } else {
      out_system(port, value, word);
    }
  }
  // What the first console doesn't have.
  void out_later(unsigned port, std::uint8_t value) {
    if (port < 0x54) {
      if (colour()) {
        dma_out(port, value);
      }
    } else if (port == 0x60) {
      mode_ = value & 0xEF;
      video_.set_mode(mode_);
    } else if (port == 0x62) {
      wants_off_ = (value & 1) != 0;
    } else if (port >= 0x64 && port < 0x6C) {
      sound_.write(port, value);
    } else if (port >= 0x70 && port < 0x78 && kind_ == AswanKind::Sphinx2 && !started_) {
      video_.write(port, value);
    }
  }
  void out_system(unsigned port, std::uint8_t value, bool word) {
    switch (port) {
    case 0xA0:
      started_ = started_ || (value & 1) != 0;
      lanes_ = value & 0x0C;
      break;
    case 0xA2:
      timers_.control = value & 0x0F;
      break;
    case 0xA3:
      if (!word) {
        test_ = value & 0x0F;
      }
      break;
    case 0xB0:
      vector_ = value & 0xF8;
      break;
    case 0xB1: {
      constexpr int kSlowByte = 3200, kQuickByte = 800; // at 9600 and 38,400 baud
      serial_.sending = true;
      serial_.done = clocks_ + ((serial_.control & 0x40) != 0 ? kQuickByte : kSlowByte);
      break;
    }
    case 0xB2:
      enabled_ = value;
      break;
    case 0xB3:
      serial_.control = value & 0xC0;
      break;
    case 0xB5:
      selected_ = value & 0x70;
      break;
    case 0xB6:
      interrupts_ &= static_cast<std::uint8_t>(~value);
      break;
    case 0xB7:
      battery_ = value & 0x10;
      break;
    default:
      break;
    }
  }
  // The segments for the sound, which are there for a while after its button.
  [[nodiscard]] std::uint8_t panel_status() const {
    constexpr std::array<std::uint8_t, 3> kFirst = {0, 2, 3};
    constexpr std::array<std::uint8_t, 4> kLater = {0, 2, 1, 3};
    const unsigned step = sound_.volume_step();
    const unsigned level = later() ? kLater[step] : kFirst[step];
    const unsigned shown = volume_shown_ == 0 ? 0U : headphones_ ? 0x02U : 0x10U;
    return static_cast<std::uint8_t>((video_.asleep() ? 1U : 0U) | shown | level << 2);
  }

  Board& board_;
  AswanKind kind_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> boot_rom_;
  Cpu cpu_;
  AswanVideo video_;
  AswanSound sound_;
  AswanEeprom eeprom_{true};
  Dma dma_;
  Timers timers_;
  Serial serial_;
  std::uint8_t interrupts_ = 0;
  std::uint8_t enabled_ = 0;
  std::uint8_t vector_ = 0;
  std::int64_t clocks_ = 0;
  std::uint8_t mode_ = 0;  // port 60
  std::uint8_t lanes_ = 0; // port A0: how wide the cartridge's bus is, and whether its ROM is slow
  std::uint8_t test_ = 0;
  std::uint8_t battery_ = 0;
  bool started_ = false; // the console's own program is out of the way
  bool wants_off_ = false;
  bool power_off_ = false;
  std::uint8_t selected_ = 0;
  std::uint16_t keys_ = 0;
  std::uint8_t last_keys_ = 0;
  bool new_key_ = false;
  bool headphones_ = true;
  int volume_shown_ = 0;
};

} // namespace vitrine::devices
