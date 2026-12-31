// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace vitrine::devices {
class DiskImage;
class FatVolume;
struct FatFile;
} // namespace vitrine::devices

namespace vitrine::cerberus {

class Cerberus;

// The buzzer on CAT's SOUND pin, driven by Arduino's tone() on Timer2 of the 16 MHz ATmega328P: one square wave
// whose half period is a whole number of timer ticks, the prescaler being the first of 1, 8, 32, 64, 128, 256 and
// 1024 that fits the compare register, and as many toggles as tone(frequency, duration) asks for.
class Buzzer {
public:
  static constexpr int kCpuClock = 16'000'000;
  static constexpr int kGraphicsPerCpuCycle = 640; // 1/640 pixel clocks is one CPU cycle: 16 MHz against 25.175 MHz

  // frequency 0 is silence; duration 0 plays until another tone.
  void tone(unsigned frequency, unsigned long duration_ms);
  // One pixel clock; true when the pin's level changed.
  bool tick() { return sounding() && beat(); }
  [[nodiscard]] bool level() const { return level_; }
  [[nodiscard]] bool sounding() const { return toggles_ != 0 || ending_; }
  void sync_state(emu::StateArchive& archive);

private:
  bool beat();

  std::uint64_t half_ = 0;      // in 640ths of a pixel clock
  std::uint64_t countdown_ = 0; // the same
  std::int64_t toggles_ = 0;    // -1: without end
  bool level_ = false;
  bool ending_ = false; // the next compare match takes the line low and stops
};

// CAT: the ATmega328P that is the CERBERUS's BIOS, written again from breakintoprogram's cat.ino and its headers
// (MIT). It scans the PS/2 keyboard, owns the screen of the BIOS, the SD card and the 50 Hz timer, and talks to the
// running processor through the mailbox at 0200-0204. Every memory access it makes costs time (one access is
// kAccessPclk pixel clocks, an estimate of the bit-banged shift register) and the work of a command is a script of
// small operations carried out one access at a time, so that nothing blocks run_frame and a savestate may be
// taken in the middle of a load.
class Cat {
public:
  enum class Model : std::uint8_t { k2100, k2080 };

  // The mailbox (config.h) and the screen.
  static constexpr std::uint16_t kOutboxFlag = 0x0200; // CAT -> CPU: 1 when a key waits
  static constexpr std::uint16_t kOutboxData = 0x0201;
  static constexpr std::uint16_t kInboxFlag = 0x0202; // CPU -> CAT: the command; CAT answers 0 or the status | 0x80
  static constexpr std::uint16_t kInboxData = 0x0203; // word: where the command's bytes are
  static constexpr std::uint16_t kCodeStart = 0x0205;
  static constexpr std::uint16_t kCharacterMemory = 0xF000;
  static constexpr std::uint16_t kVideoMemory = 0xF800;
  static constexpr int kColumns = 40;
  static constexpr int kRows = 30;
  static constexpr int kEditRow = 28; // zero-based: the edit line is row 29

  // The status codes of cat.ino.
  enum Status : std::uint8_t {
    kStatusDefault = 0,
    kStatusBoot = 1,
    kStatusReady = 2,
    kStatusUnknownCommand = 3,
    kStatusNoFile = 4,
    kStatusCannotOpen = 5,
    kStatusMissingOperand = 6,
    kStatusScrollPrompt = 7,
    kStatusFileExists = 8,
    kStatusAddressError = 9,
    kStatusPower = 10,
    kStatusEof = 11,
  };

  // The Timer1 period of runCode(): 20000 microseconds.
  static constexpr std::uint32_t kTimerPeriodPclk = 20 * 25'175;
  // One memory access of CAT: the 24 bits of the shift register and the strobes, bit-banged by the firmware.
  // An estimate (docs/cerberus.md); the PLD files only say what form the accesses take.
  static constexpr std::uint32_t kAccessPclk = 160 * 25'175 / 1000; // 160 us
  static constexpr std::uint32_t kLoopPclk = 100; // between passes of the main loop when it has nothing to do

  Cat(Cerberus& machine, Model model);
  ~Cat();
  Cat(const Cat&) = delete;
  Cat& operator=(const Cat&) = delete;

  void power_on();
  void reset_line();
  void sync_state(emu::StateArchive& archive);

  // One pixel clock of the machine.
  void tick() {
    if (timer_attached_) {
      count_timer();
    }
    if (wait_ > 0) {
      --wait_;
    } else {
      work();
    }
  }
  // The pixel clocks in which it only waits, and the passing of so many.
  [[nodiscard]] int quiet() const {
    const auto wait = static_cast<std::int64_t>(wait_);
    return static_cast<int>(std::min<std::int64_t>(
        {wait, timer_attached_ ? static_cast<std::int64_t>(timer_countdown_) - 1 : wait, std::int64_t{1} << 30}));
  }
  void pass(int clocks) {
    wait_ -= static_cast<decltype(wait_)>(clocks);
    if (timer_attached_) {
      timer_countdown_ -= static_cast<decltype(timer_countdown_)>(clocks);
    }
  }
  // A key from the PS/2 keyboard, as the PS2Keyboard library gives it.
  void key(std::uint8_t ascii);
  // The card that is in the socket now; a different one leaves nothing read from the old.
  void set_card(devices::DiskImage* card);
  // The machine's state was loaded: forget what was read from the card.
  void forget_card();
  [[nodiscard]] devices::DiskImage* card() const { return card_; }

  [[nodiscard]] bool z80() const { return z80_; }
  [[nodiscard]] bool fast() const { return fast_; }
  [[nodiscard]] bool cpu_running() const { return cpu_running_; }
  // No job in progress or waiting: the main loop is at its prompt (or the CPU is running its program).
  [[nodiscard]] bool at_rest() const { return step_index_ >= step_count_ && ready_; }

private:
  void count_timer();
  void work();

  enum class Op : std::uint8_t {
    kPoke,       // a: value, b: address
    kPeek,       // b: address (the value is read and kept in peek_value_)
    kWriteCheck, // a: value, b: address: peek until it reads that value, poking it after each miss
    kFill,       // a: value, b: address, c: count
    kClearMain,  // the BIOS's cls(): rows 2..25, columns 2..39
    kFrames,     // cprintFrames()
    kEdit,       // cprintEditLine()
    kEpilogue,   // storePreviousLine(), and if no CPU runs: clearEditLine()
    kInitEdit,   // clearEditLine(); storePreviousLine()
    kPrintConst, // a: text, b: x, c: y (cprintString, clipped)
    kPrintNext,  // a: text, at column 3 of cursor_y_, then cursor_y_++
    kPrintBuf,   // a: x, b: offset in the text buffer, c: length, d: y
    kPrintFile,  // a: file, b: x, c: y (cprintFileToScreen; sets cursor_y_)
    kDelay,      // c: milliseconds
    kTone,       // b: frequency, c: milliseconds
    kStatus,     // a: status, or 0xFF for last_status_
    kLoad,       // a: name (0: edit line, 1..: a text, 0xFF: the text buffer), b: address, c/d: offset/length
    kSave,       // b: first address, c: last address; a 0: name from the edit line, 1: from the text buffer
    kDel,        // a 0: name from the edit line, 1: from the text buffer at param_/param2_
    kTestMem,
    kList,        // b: first address
    kMove,        // b: first, c: last; param_: destination
    kSetParams,   // b: param_, c: param2_
    kDirPage,     // a: first directory entry of the page
    kWaitKey,     // the directory's "Press a key to scroll, ESC to stop"
    kSetMode,     // a: 0 6502, 1 Z80
    kSetFast,     // a: 0 4 MHz, 1 8 MHz
    kRunCpu,      // runCode()'s reset of the selected CPU and the 50 ms that follow
    kStopCpu,     // stopCode()'s halt of the CPU and its 50 ms
    kMailbox,     // messageHandler()
    kPauseCpu,    // CPUGO low
    kResumeCpu,   // CPUGO high
    kResetCpus,   // resetCPU() at start-up and reset command: 200 ms
    kNoCardLoop,  // SD.begin() failed: beep and wait for a card
    kBeepUnlessReady, // the beep of setup() when chardefs.bin was not loaded
    kSoftReset,       // the reset command: CAT starts again with the memory left as it is
    kBootDone,
  };

  // Texts that CAT prints; kPrintConst and kLoad name them by number.
  enum Text : std::uint8_t {
    kTxtBanner2100, kTxtBanner2080, kTxtModeZ80, kTxtMode6502, kTxtSpeed8, kTxtSpeed4, kTxtSpaces5,
    kTxtBoot, kTxtReady, kTxtUnknownCommand, kTxtNoFile, kTxtCannotOpen, kTxtMissingOperand, kTxtScrollPrompt,
    kTxtFileExists, kTxtAddressError, kTxtPower, kTxtCommands, kTxtHelp1, kTxtHelp2,
    kTxtChardefs, kTxtBannerCerberus, kTxtBannerIcon2080, kTxtBasicZ80, kTxtBasic65, kTxtHelpFile, kTxtCapitan,
    kTxtCount,
  };

  static constexpr int kMaxSteps = 96;
  static constexpr int kTextBytes = 4096;
  static constexpr int kEditLength = 38;
  static constexpr int kKeyQueue = 16;

  // ---- the script ----
  void reset_script();
  void emit(Op op, std::uint8_t a = 0, std::uint16_t b = 0, std::uint16_t c = 0, std::uint16_t d = 0);
  [[nodiscard]] Op current_op() const { return static_cast<Op>(op_kind_[step_index_]); }
  [[nodiscard]] std::uint8_t op_a() const { return op_a_[step_index_]; }
  [[nodiscard]] std::uint16_t op_b() const { return op_b_[step_index_]; }
  [[nodiscard]] std::uint16_t op_c() const { return op_c_[step_index_]; }
  [[nodiscard]] std::uint16_t op_d() const { return op_d_[step_index_]; }
  void emit_poke(std::uint16_t address, std::uint8_t value);
  void emit_fill(std::uint16_t address, std::uint8_t value, std::uint16_t count);
  void emit_const(Text text, std::uint8_t x, std::uint8_t y);
  void emit_status(std::uint8_t status);
  void emit_delay(std::uint32_t ms);
  void emit_edit();
  void emit_clear_main();
  void emit_clear_all();
  void emit_frames();
  void emit_tone(unsigned frequency, std::uint32_t ms);
  void emit_run_code(bool z80);
  void emit_load(Text name, std::uint16_t address);
  std::uint16_t append_text(std::string_view text);

  // ---- the jobs ----
  void start_boot();
  void build_command(std::string_view command_line);
  void start_mailbox();
  void loop_pass();

  // One atomic action of the current step; charges time for an access.
  void step();
  void step_poke();
  void step_fill();
  void step_clear_main();
  void step_frames();
  void step_edit();
  void step_epilogue();
  void step_print_const();
  void step_print_next();
  void step_print_buf();
  void step_print_file();
  void step_delay();
  void step_status();
  void step_load();
  void step_save();
  void step_test_mem();
  void step_list();
  void step_move();
  void step_dir_page();
  void step_wait_key();
  void step_run_cpu();
  void step_stop_cpu();
  void step_mailbox();
  void step_del();
  void step_write_check();
  void step_reset_cpus();
  void step_soft_reset();
  void step_no_card();
  void next_step();
  void charge(std::uint32_t pclk);

  // ---- CAT's own work ----
  void cpu_interrupt();
  [[nodiscard]] std::uint8_t peek(std::uint16_t address); // charges an access
  void poke(std::uint16_t address, std::uint8_t value);
  void cprint_char(std::uint8_t x, std::uint8_t y, std::uint8_t token);
  void status_beep() { tone(50, 150); }
  void tone(unsigned frequency, std::uint32_t ms);
  void store_previous_line();
  void clear_edit_line();
  [[nodiscard]] std::string_view edit_name() const;
  [[nodiscard]] static std::string_view text_of(Text text);
  [[nodiscard]] std::string hex_string(unsigned value) const;
  [[nodiscard]] std::string dec_string(unsigned long value) const;
  [[nodiscard]] std::string_view status_text(std::uint8_t status) const;
  [[nodiscard]] static bool status_beeps(std::uint8_t status);

  // ---- the card ----
  [[nodiscard]] bool open_volume();
  [[nodiscard]] bool find_file(const std::string& name, devices::FatFile& file);
  [[nodiscard]] bool ensure_file();
  [[nodiscard]] std::uint8_t read_file_byte(std::uint32_t offset);
  [[nodiscard]] std::uint32_t file_size();
  void write_file_byte(std::uint32_t offset, std::uint8_t value);
  void build_dir();
  std::uint16_t append_print_text(std::uint8_t x, std::uint8_t y, std::string_view text);

  // ---- the script ---------------------------------------
  Cerberus& machine_;
  Model model_;
  std::array<std::uint8_t, kMaxSteps> op_kind_{}; // an Op
  std::array<std::uint8_t, kMaxSteps> op_a_{};
  std::array<std::uint16_t, kMaxSteps> op_b_{};
  std::array<std::uint16_t, kMaxSteps> op_c_{};
  std::array<std::uint16_t, kMaxSteps> op_d_{};
  int step_count_ = 0;
  int step_index_ = 0;
  std::uint64_t wait_ = 0; // pixel clocks until the next step

  // ---- progress of the current step ----------------------
  std::uint32_t progress_ = 0;
  std::uint32_t progress2_ = 0;
  std::uint8_t phase_ = 0;
  std::uint8_t peek_value_ = 0;
  std::uint16_t param_ = 0;
  std::uint16_t param2_ = 0;
  std::uint8_t cursor_y_ = 0;
  std::uint8_t last_status_ = 0;
  std::uint8_t retval_ = 0;
  std::uint8_t flag_ = 0;
  std::uint8_t string_length_ = 0;

  // ---- CAT's state ---------------------------------------
  std::array<char, kEditLength> edit_line_{};
  std::array<char, kEditLength> previous_line_{};
  std::uint8_t pos_ = 1;
  bool z80_ = true;
  bool fast_ = true;
  std::array<std::uint8_t, 2> eeprom_{0xFF, 0xFF};
  bool cpu_running_ = false; // the firmware's cpuRunning
  bool ready_ = false;       // the start-up screen is up
  bool timer_attached_ = false;
  std::uint32_t timer_countdown_ = 0;
  bool interrupt_flag_ = false;

  // Script text: names for the directory listing and answers of the 0x command.
  std::array<char, kTextBytes> text_{};
  std::uint16_t text_length_ = 0;

  // The keyboard, as CAT has read it from the PS/2 library.
  std::array<std::uint8_t, kKeyQueue> keys_{};
  std::uint8_t key_head_ = 0;
  std::uint8_t key_tail_ = 0;

  // The directory: how many entries have been given to the CPU by command 6.
  std::uint16_t dir_index_ = 0;

  // The card, as it stands (not part of the state: the media queue's).
  devices::DiskImage* card_ = nullptr;
  std::unique_ptr<devices::FatVolume> volume_;
  std::unique_ptr<devices::FatFile> file_;
  std::string file_path_;
};

} // namespace vitrine::cerberus
