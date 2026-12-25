// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/io/ins8250/ins8250.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Heath's H19 video terminal, sold by Zenith as the Z-19, and the same board inside the H88, H89 and Z-89: a Z80
// at 2.048 MHz with its own program, 2K of display memory, a 6845, an INS8250 to the computer and a keyboard encoder.
// It shows 24 lines of 80 characters, and a 25th that a program can turn on.
//
// It is run in clocks of its crystal, which are the display's dots. The characters on the serial line pass whole.
class H19Terminal {
public:
  static constexpr int kClockHz = 12'288'000;
  static constexpr int kCpuClocks = 6;                // of a Z80 T-state
  static constexpr int kFrameClocks60 = 97 * 8 * 264; // as its program sets the 6845
  static constexpr int kFrameClocks50 = 97 * 8 * 317;
  static constexpr std::size_t kProgramSize = 4096;
  static constexpr std::size_t kFontSize = 2048;
  static constexpr std::size_t kKeyRomSize = 2048;
  static constexpr int kColumns = 80;
  static constexpr int kWidth = kColumns * 8;
  static constexpr int kHeight = 25 * 10;

  // Where each key is in the keyboard ROM: what the MM5740 encoder makes of its place in the matrix. The ROM turns it
  // into the character. The keys not here have their own wires (Lines).
  enum Key : std::uint8_t {
    kKeySlash = 0x00,
    kKeyG = 0x01,
    kKeyEquals = 0x02,
    kKeyPad1 = 0x04,
    kKey1 = 0x05,
    kKeyGray = 0x06,
    kKeyEnter = 0x08,
    kKeyE = 0x09,
    kKeyF1 = 0x0A,
    kKeyDelete = 0x0C,
    kKey9 = 0x0D,
    kKeyM = 0x0E,
    kKeyJ = 0x11,
    kKeyBackSpace = 0x12,
    kKeyPad3 = 0x14,
    kKey3 = 0x15,
    kKeyZ = 0x16,
    kKeySemicolon = 0x18,
    kKeyT = 0x19,
    kKeyF3 = 0x1A,
    kKeyPad4 = 0x1C,
    kKeyStop = 0x1E,
    kKeyH = 0x21,
    kKeyAccent = 0x22,
    kKeyPad2 = 0x24,
    kKey2 = 0x25,
    kKeyR = 0x29,
    kKeyF2 = 0x2A,
    kKeyEscape = 0x2D,
    kKeyComma = 0x2E,
    kKeyK = 0x31,
    kKey4 = 0x35,
    kKeyX = 0x36,
    kKeyQuote = 0x38,
    kKeyY = 0x39,
    kKeyF4 = 0x3A,
    kKeyPad5 = 0x3C,
    kKeySpace = 0x3E,
    kKeyL = 0x41,
    kKeyPad7 = 0x42,
    kKeyP = 0x44,
    kKey5 = 0x45,
    kKeyC = 0x46,
    kKeyBrace = 0x48,
    kKeyU = 0x49,
    kKeyF5 = 0x4A,
    kKeyPad6 = 0x4C,
    kKeyA = 0x4E,
    kKeyPad0 = 0x50,
    kKeyQ = 0x51,
    kKeyPad9 = 0x52,
    kKeyBackslash = 0x54,
    kKey7 = 0x55,
    kKeyB = 0x56,
    kKeyO = 0x59,
    kKeyBlue = 0x5A,
    kKey0 = 0x5C,
    kKeyD = 0x5E,
    kKeyScroll = 0x61,
    kKeyPad8 = 0x62,
    kKeyBracket = 0x64,
    kKey6 = 0x65,
    kKeyV = 0x66,
    kKeyReturn = 0x68,
    kKeyI = 0x69,
    kKeyErase = 0x6A,
    kKeyS = 0x6E,
    kKeyPadStop = 0x70,
    kKeyW = 0x71,
    kKeyLineFeed = 0x74,
    kKey8 = 0x75,
    kKeyN = 0x76,
    kKeyTab = 0x79,
    kKeyRed = 0x7A,
    kKeyMinus = 0x7C,
    kKeyF = 0x7E
  };
  // The keys the program reads for itself, true while down (or latched down).
  struct Lines {
    bool shift = false;
    bool control = false;
    bool caps_lock = false;
    bool break_key = false;
    bool off_line = false;
    bool repeat = false;
  };
  // The computer's side of the handshake.
  struct ModemLines {
    bool clear_to_send = true;
    bool data_set_ready = true;
    bool carrier_detect = true;
  };

  H19Terminal() : link_{this}, cpu_(link_), listener_{this}, crtc_(Crtc::Type::Type2, listener_) { power_on(); }
  H19Terminal(const H19Terminal&) = delete;
  H19Terminal& operator=(const H19Terminal&) = delete;

  void set_roms(std::span<const std::uint8_t> program, std::span<const std::uint8_t> font,
                std::span<const std::uint8_t> keys);
  // The two switch blocks inside, S401 and S402, which it reads as it starts.
  void set_switches(std::uint8_t s401, std::uint8_t s402) {
    s401_ = s401;
    s402_ = s402;
  }

  void power_on();
  void reset();

  // Runs to a time in clocks since the start.
  void run_to(std::int64_t clock);

  // ---- the keyboard ----
  void set_lines(const Lines& lines) { lines_ = lines; }
  // A key goes down; REPEAT sends it again and again until it is released.
  void press(Key key);
  void release() { key_down_ = false; }

  // ---- the serial line ----
  bool take_sent(std::uint8_t& value) { return uart_.take_sent(value); }
  void receive(std::uint8_t value);
  void set_modem_lines(const ModemLines& lines);
  [[nodiscard]] bool request_to_send() const { return uart_.request_to_send(); }
  [[nodiscard]] bool data_terminal_ready() const { return uart_.data_terminal_ready(); }
  // BREAK is down, and the line with it.
  [[nodiscard]] bool sending_break() const { return uart_.sending_break(); }

  // ---- the picture and the sound ----
  // The last whole picture: kWidth by kHeight, a byte for each dot that is lit.
  [[nodiscard]] std::span<const std::uint8_t> picture() const { return shown_; }
  // The key click and the bell: a tone of 1 kHz.
  [[nodiscard]] bool speaker() const { return clock_ < tone_end_ && ((clock_ / kToneHalf) & 1) != 0; }
  // The display's memory, for tests and tools.
  [[nodiscard]] std::span<std::uint8_t> memory() { return display_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCharacterClocks = 8;
  static constexpr int kUartClocks = 4;
  static constexpr int kToneHalf = kCpuClocks * 1024;

  struct Link {
    H19Terminal* terminal_;
    std::uint8_t FetchMemory(std::uint16_t address) { return terminal_->read_memory(address); }
    std::uint8_t ReadMemory(std::uint16_t address) { return terminal_->read_memory(address); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) { terminal_->write_memory(address, value); }
    std::uint8_t ReadHardware(std::uint16_t port) { return terminal_->read_port(static_cast<std::uint8_t>(port)); }
    void WriteHardware(std::uint16_t port, std::uint8_t value) {
      terminal_->write_port(static_cast<std::uint8_t>(port), value);
    }
    std::uint8_t FetchDB() { return 0xFF; }
    void OnExecFetch(std::uint16_t) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };
  struct Listener {
    H19Terminal* terminal_;
    void crtc_hsync_on() { terminal_->end_line(); }
    void crtc_hsync_off() {}
    void crtc_vsync_on() { terminal_->end_picture(); }
    void crtc_vsync_off() { terminal_->cpu_.SetNonMaskableInterrupt(false); }
    void crtc_hsync_final_character() {}
    int crtc_split_address(int, int) { return -1; }
    [[nodiscard]] bool crtc_has_split() const { return false; }
  };
  using Crtc = Crtc6845<Listener>;

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const;
  void write_memory(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port);
  void write_port(std::uint8_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t key_flags() const;

  void run_uart();
  void schedule_uart();
  void update_interrupt() { cpu_.FlagI = key_waiting_ || lines_.break_key || uart_.interrupt(); }
  void send_key();
  void draw_character();
  void end_line();
  void end_picture();

  std::vector<std::uint8_t> program_ = std::vector<std::uint8_t>(kProgramSize, 0xFF);
  std::vector<std::uint8_t> font_ = std::vector<std::uint8_t>(kFontSize, 0);
  std::vector<std::uint8_t> key_rom_ = std::vector<std::uint8_t>(kKeyRomSize, 0);
  std::array<std::uint8_t, 256> scratch_{};
  std::array<std::uint8_t, 2048> display_{};

  Link link_;
  Z80<Link> cpu_;
  Listener listener_;
  Crtc crtc_;
  Ins8250 uart_{Ins8250::Model::k8250};

  std::uint8_t s401_ = 0;
  std::uint8_t s402_ = 0;
  Lines lines_;
  std::uint8_t key_ = 0; // the last one down
  bool key_down_ = false;
  std::uint8_t key_code_ = 0;
  bool key_waiting_ = false;
  std::int64_t next_repeat_ = 0;
  bool picture_interrupt_ = false;
  std::int64_t tone_end_ = 0;

  std::int64_t clock_ = 0;
  std::int64_t next_character_ = 0;
  std::int64_t uart_clock_ = 0; // in its own clocks
  std::int64_t next_uart_ = 0;  // when it next has something to do

  int line_ = 0; // of the picture being drawn
  int column_ = 0;
  std::vector<std::uint8_t> drawn_ = std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth) * kHeight, 0);
  std::vector<std::uint8_t> shown_ = drawn_;
};

} // namespace vitrine::devices
