// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/p2000c/terminal.h"

#include "cores/p2000c/keyboard.h"
#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace vitrine::cores::p2000c {
namespace {

constexpr int kCyclesPerCharacter = 2;
constexpr int kTimerSlice = 8;       // cycles between looks at the timers and the serial chip
constexpr int kBaudClockCycles = 10; // 614.4 kHz, which a flip-flop halves after the timer; here it is halved before it

// From the synchronisation pulses to the first character and line of 80 columns by 24 rows, as the ROM sets the 6845:
// the picture keeps its place on the tube, and the graphics, which are narrower and lower, stand in the middle.
constexpr int kLeftCharacters = 17;
constexpr int kTopLines = 23;

constexpr int kKeyLine = 9; // of each row of characters: the underline's, too
constexpr int kScannedKeys = 150;

constexpr std::uint16_t kRamStart = 0x8000;
constexpr std::uint16_t kCharacters = 0xB800;
constexpr std::uint16_t kAttributes = 0xF800;
constexpr std::size_t kPicture = kCharacters - kRamStart; // in the RAM
constexpr std::size_t kPictureAttributes = kAttributes - kRamStart;
constexpr std::size_t kGraphicsMemory = 0xC000 - kRamStart;
constexpr int kPictureMask = 0x7FF;

// the attributes: the first and the third are on when the bit is off
constexpr int kNotUnderlined = 0x01;
constexpr int kBlinking = 0x02;
constexpr int kNotInverse = 0x04;
constexpr int kPlainAttribute = 0x0D;

constexpr std::array<std::uint32_t, 4> kLevelPercent = {35, 55, 80, 100};

} // namespace

std::uint8_t Terminal::Link::FetchMemory(std::uint16_t address) {
  const auto opcode = t->read(address);
  if (t->reti_.fetched(opcode)) {
    t->timers_.reti();
  }
  return opcode;
}

Terminal::Terminal(emu::ControllerDefinition& controller, std::vector<std::uint8_t> rom, std::vector<std::uint8_t> font)
    : rom_(std::move(rom)), font_(std::move(font)), keyboard_(controller, keyboard_rows()), cpu_(Link{this}),
      crtc_(Crtc::Type::Type0, *this) {
  timers_.set_zero_count_listener(&Terminal::timer_ended, this);
  timers_.set_trigger_clock(kBaudTimer, kBaudClockCycles, 0);
  set_phosphor("Green");
}

void Terminal::set_phosphor(std::string_view name) {
  screen_.set_phosphor(name);
  const auto bright = screen_.ink(cpm::MonoScreen::kBright);
  for (std::size_t level = 0; level < inks_.size(); ++level) {
    inks_[level] = bright & 0xFF000000;
    for (int shift = 0; shift < 24; shift += 8) {
      inks_[level] |= ((bright >> shift & 0xFF) * kLevelPercent[level] / 100) << shift;
    }
  }
}

void Terminal::power_on() {
  for (std::size_t i = 0; i < ram_.size(); ++i) {
    ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
  }
  crtc_.hard_reset();
  reset();
}

void Terminal::reset() {
  cpu_.Reset();
  crtc_.reset();
  timers_.reset();
  serial_.reset();
  output_ = 0;
  attribute_ = kPlainAttribute;
}

void Terminal::run_to(std::int64_t time) {
  while (time_ < time) {
    if (time_ % kTimerSlice == 0) {
      run_timers();
    }
    if (time_ % kCyclesPerCharacter == 0) {
      next_character();
    }
    cpu_.ExecuteOne();
    ++time_;
  }
}

// ---- the bus ----
std::uint8_t Terminal::read(std::uint16_t address) {
  if (address < kRamStart) {
    return address < kRomSize ? rom_[address] : 0xFF;
  }
  const std::size_t place = address - kRamStart;
  if (address >= kAttributes) {
    attribute_ = ram_[place];
  } else if (address >= kCharacters && address < 0xC000 &&
             (output_ & (kWriteAttributes | kKeepAttribute)) == kWriteAttributes) {
    attribute_ = ram_[place - kPicture + kPictureAttributes];
  }
  return ram_[place];
}
void Terminal::write(std::uint16_t address, std::uint8_t value) {
  if (address < kRamStart) {
    return;
  }
  const std::size_t place = address - kRamStart;
  ram_[place] = value;
  if (address >= kCharacters && address < 0xC000 && (output_ & kWriteAttributes) != 0) {
    ram_[place - kPicture + kPictureAttributes] = attribute_;
  }
}

std::uint8_t Terminal::in(std::uint16_t port) {
  switch (port >> 6 & 3) {
  case 0:
    timers_.run_to(time_);
    return timers_.read(port & 3, time_);
  case 1:
    if ((port & 1) != 0) {
      return serial_.status();
    } else {
      const auto character = serial_.read_data();
      timers_.set_trigger(kReceiveTimer, serial_.receive_ready(), time_);
      return character;
    }
  case 2:
    return (port & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : 0xFF;
  default:
    return crtc_.vsync() ? 0xFF : 0xDF;
  }
}
void Terminal::out(std::uint16_t port, std::uint8_t value) {
  switch (port >> 6 & 3) {
  case 0:
    timers_.run_to(time_);
    timers_.write(port & 3, value, time_);
    break;
  case 1:
    if ((port & 1) != 0) {
      serial_.write_control(value);
    } else {
      serial_.write_data(value);
    }
    run_timers();
    break;
  case 2:
    if ((port & 1) != 0) {
      crtc_.write_data(value);
    } else {
      crtc_.write_index(value);
    }
    break;
  default:
    output_ = value;
    break;
  }
  cpu_.FlagI = timers_.interrupt_request();
}

// ---- the serial line and the timers ----
void Terminal::timer_ended(void* context, int channel, std::int64_t /*cycle*/) {
  if (channel == kBaudTimer) {
    ++static_cast<Terminal*>(context)->serial_clock_;
  }
}
void Terminal::run_timers() {
  timers_.run_to(time_);
  if (clear_to_send_ || !serial_.transmit_empty()) {
    serial_.run_to(serial_clock_);
  }
  timers_.set_trigger(kSendTimer, clear_to_send_ && serial_.transmit_ready(), time_);
  timers_.set_trigger(kReceiveTimer, serial_.receive_ready(), time_);
  cpu_.FlagI = timers_.interrupt_request();
}
void Terminal::receive(std::uint8_t character) {
  serial_.receive(character);
  run_timers();
}

// ---- the picture ----
void Terminal::next_character() {
  crtc_.clock();
  ++characters_;
  if (crtc_.hsync() != hsync_) {
    hsync_ = crtc_.hsync();
    if (hsync_) {
      characters_ = 0;
      ++lines_;
    }
  }
  if (crtc_.vsync() != vsync_) {
    vsync_ = crtc_.vsync();
    if (vsync_) {
      lines_ = 0;
      graphics_at_ = 0;
      key_count_ = 0;
      picture_ended_ = true;
      if ((output_ & kPictureInterrupt) != 0) {
        timers_.pulse_trigger(kKeyTimer, time_);
        cpu_.FlagI = timers_.interrupt_request();
      }
    }
  }
  const bool shown = crtc_.disptmg();
  const bool underline = shown && crtc_.ra() == kKeyLine;
  if (underline && (crtc_.vma() & 7) == 0) {
    scan_keys();
  }
  if (const bool level = underline && (output_ & kSpeaker) != 0;
      characters_ == kLeftCharacters && level != speaker_level_) {
    speaker_level_ = level;
    if (speaker_ != nullptr) {
      speaker_(speaker_context_, time_, level);
    }
  }
  const int x = characters_ - kLeftCharacters;
  const int y = lines_ - kTopLines;
  if (x >= 0 && x < kColumns && y >= 0 && y < kHeight) {
    draw_character(x, y);
  } else if (shown) {
    ++graphics_at_;
  }
}

// The keyboard has no lines to the processor. Two counters go through its places as the tenth line of each row of
// characters is drawn, one place for eight characters, and a key that is down strobes the 6845's light pen: the program
// works the key out from the address that this leaves.
void Terminal::scan_keys() {
  const int count = key_count_++;
  if (count >= kScannedKeys) {
    return;
  }
  constexpr int kEmptyLine = 10; // of the second counter's: it has no keys, and those after it are one lower
  int line = count / kKeyColumns;
  const int column = (count + 2) % kKeyColumns;
  if (line == kEmptyLine) {
    return;
  }
  line -= line > kEmptyLine ? 1 : 0;
  if ((keyboard_.line(static_cast<std::size_t>(line)) >> column & 1) != 0) {
    crtc_.light_pen_strobe();
    timers_.pulse_trigger(kKeyTimer, time_);
    cpu_.FlagI = timers_.interrupt_request();
  }
}

void Terminal::draw_character(int x, int y) {
  std::uint32_t* out = screen_.line(y) + static_cast<std::ptrdiff_t>(x) * 8;
  if (!crtc_.disptmg()) {
    std::fill_n(out, 8, screen_.ink(cpm::MonoScreen::kDark));
    return;
  }
  const auto place = static_cast<std::size_t>(crtc_.vma() & kPictureMask);
  const int raster = crtc_.ra();
  const bool graphics = (output_ & kGraphics) != 0;
  const int attribute = graphics ? kPlainAttribute : ram_[kPictureAttributes + place];
  int dots =
      font_[static_cast<std::size_t>(ram_[kPicture + place]) << 4 | static_cast<std::size_t>(raster & 15)] ^ 0xFF;
  if ((attribute & kNotUnderlined) == 0 && raster == kKeyLine) {
    dots = 0xFF;
  }
  if ((attribute & kBlinking) != 0 && (output_ & kBlink) != 0) {
    dots = 0;
  }
  dots ^= (attribute & kNotInverse) == 0 ? 0xFF : 0;
  dots ^= crtc_.cudisp() ? 0xFF : 0;
  const auto level = static_cast<std::size_t>((attribute >> 2 & 2) | (attribute >> 4 & 1));

  const int drawing = graphics ? ram_[kGraphicsMemory + static_cast<std::size_t>(graphics_at_++ & 0x3FFF)] : 0;
  for (int dot = 0; dot < 8; ++dot) {
    const bool text = (dots >> dot & 1) != 0;
    int brightness = 0; // of the graphics: 0 is dark, and 3 the brightest
    if ((output_ & kShadedGraphics) != 0) {
      const int pair = drawing << (dot / 2);
      brightness = (pair >> 6 & 2) | (pair >> 3 & 1);
    } else {
      brightness = (drawing << dot & 0x80) != 0 ? 2 : 0;
    }
    if (text) { // a letter over a drawing is dark
      *out++ = brightness != 0 ? screen_.ink(cpm::MonoScreen::kDark) : inks_[level];
    } else {
      *out++ = brightness != 0 ? inks_[static_cast<std::size_t>(brightness)] : screen_.ink(cpm::MonoScreen::kDark);
    }
  }
}

void Terminal::list_domains(std::vector<emu::MemoryDomain*>& out) {
  out.insert(out.end(), {&ram_domain_, &rom_domain_, &font_domain_});
}

void Terminal::sync_state(emu::StateArchive& archive) {
  archive.section("terminal", 1, [&] {
    cpu_.sync_state(archive);
    crtc_.sync_state(archive);
    timers_.sync_state(archive);
    serial_.sync_state(archive);
    archive.sync("reti_watch", reti_.last());
    archive.sync("time", time_);
    archive.sync("serial_clock", serial_clock_);
    archive.sync("interrupt_vector", interrupt_vector_);
    archive.sync("output", output_);
    archive.sync("attribute", attribute_);
    archive.sync("clear_to_send", clear_to_send_);
    archive.sync("hsync", hsync_);
    archive.sync("vsync", vsync_);
    archive.sync("characters", characters_);
    archive.sync("lines", lines_);
    archive.sync("graphics_at", graphics_at_);
    archive.sync("key_count", key_count_);
    archive.sync("speaker_level", speaker_level_);
    archive.sync("picture_ended", picture_ended_);
    archive.sync_array("ram", std::span(ram_));
  });
}

} // namespace vitrine::cores::p2000c
