// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/cpm/daisy_chain.h"
#include "cores/cpm/mono_screen.h"
#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::p2000c {

// The P2000C's second board: a terminal with a Z80 of its own, the picture and the keyboard. The main board talks to it
// over a serial line at 19200 baud, as to any terminal.
//
// Its time is counted in the cycles of its processor.
class Terminal {
public:
  static constexpr std::int64_t kHertz = 3'072'000;
  static constexpr int kColumns = 80;
  static constexpr int kWidth = kColumns * 8;
  static constexpr int kHeight = 24 * 12;
  static constexpr std::size_t kRomSize = 0x2000;
  static constexpr std::size_t kFontSize = 0x1000;

  // The speaker's level, as it changes.
  using SpeakerFn = void (*)(void* context, std::int64_t time, bool level);

  Terminal(emu::ControllerDefinition& controller, std::vector<std::uint8_t> rom, std::vector<std::uint8_t> font);

  void set_speaker(SpeakerFn function, void* context) {
    speaker_ = function;
    speaker_context_ = context;
  }
  void set_phosphor(std::string_view name);

  void power_on();
  void reset();
  void sample(const emu::InputFrame& input) { keyboard_.sample(input); }
  void run_to(std::int64_t time);

  // ---- the serial line ----
  void receive(std::uint8_t character);
  // The character that has just gone out, or -1.
  int take_sent() { return serial_.take_sent(); }
  void set_clear_to_send(bool on) { clear_to_send_ = on; }
  [[nodiscard]] bool request_to_send() const { return (serial_.command() & devices::I8251::kRequestToSend) != 0; }

  // Whether the picture has come to its end since the last call.
  bool take_picture_end() { return std::exchange(picture_ended_, false); }
  // Whether the program would take a key now: they come by an interrupt.
  [[nodiscard]] bool listens() const { return timers_.running(kKeyTimer); }

  [[nodiscard]] emu::VideoView view() const { return screen_.view(); }
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keyboard_.layout(); }
  void list_domains(std::vector<emu::MemoryDomain*>& out);
  [[nodiscard]] std::uint16_t program_counter() const { return cpu_.reg16(Cpu::PCl, Cpu::PCh); }

  void sync_state(emu::StateArchive& archive);

  // ---- what the 6845 tells (devices/video/crtc6845/crtc6845.h) ----
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*raster*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

private:
  struct Link {
    Terminal* t;
    std::uint8_t FetchMemory(std::uint16_t address);
    std::uint8_t ReadMemory(std::uint16_t address) { return t->read(address); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) { t->write(address, value); }
    std::uint8_t ReadHardware(std::uint16_t port) { return t->in(port); }
    void WriteHardware(std::uint16_t port, std::uint8_t value) { t->out(port, value); }
    std::uint8_t FetchDB() { return t->interrupt_vector_; }
    void OnExecFetch(std::uint16_t /*address*/) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() { t->interrupt_vector_ = t->timers_.acknowledge(); }
  };
  using Cpu = devices::Z80<Link>;
  using Crtc = devices::Crtc6845<Terminal>;

  // the timers' channels
  static constexpr int kBaudTimer = 0;
  static constexpr int kSendTimer = 1;
  static constexpr int kReceiveTimer = 2;
  static constexpr int kKeyTimer = 3;

  // the output port's bits
  static constexpr std::uint8_t kGraphics = 0x01;
  static constexpr std::uint8_t kShadedGraphics = 0x02; // of half as many dots
  static constexpr std::uint8_t kSpeaker = 0x04;
  static constexpr std::uint8_t kWriteAttributes = 0x08; // with each character
  static constexpr std::uint8_t kKeepAttribute = 0x10;   // as it was last read, and don't take that of a character read
  static constexpr std::uint8_t kPictureInterrupt = 0x20;
  static constexpr std::uint8_t kBlink = 0x80;

  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t in(std::uint16_t port);
  void out(std::uint16_t port, std::uint8_t value);

  static void timer_ended(void* context, int channel, std::int64_t cycle);
  void run_timers();
  void next_character();
  void scan_keys();
  void draw_character(int x, int y);

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::array<std::uint8_t, 0x8000> ram_{}; // the upper half of the processor's memory
  MatrixKeyboard keyboard_;
  Cpu cpu_;
  Crtc crtc_;
  devices::Z80Ctc timers_;
  devices::I8251 serial_;
  cpm::RetiWatch reti_;
  cpm::MonoScreen screen_{kWidth, kHeight, 16, 10};
  std::array<std::uint32_t, 4> inks_{};

  std::int64_t time_ = 0;
  std::int64_t serial_clock_ = 0;
  std::uint8_t interrupt_vector_ = 0xFF;
  std::uint8_t output_ = 0;
  std::uint8_t attribute_ = 0; // held for the characters that are written
  bool clear_to_send_ = false;
  bool hsync_ = false;
  bool vsync_ = false;
  int characters_ = 0; // since the horizontal synchronisation began
  int lines_ = 0;      // since the vertical one did
  int graphics_at_ = 0;
  int key_count_ = 0;
  bool speaker_level_ = false;
  bool picture_ended_ = false;

  SpeakerFn speaker_ = nullptr;
  void* speaker_context_ = nullptr;

  emu::ByteSpanDomain ram_domain_{"Terminal RAM", ram_};
  emu::ByteSpanDomain rom_domain_{"Terminal ROM", rom_, false};
  emu::ByteSpanDomain font_domain_{"Character ROM", font_, false};
};

} // namespace vitrine::cores::p2000c
