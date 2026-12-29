// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: breakintoprogram/cerberus @ fe34f7587e43e49838b209596e61c9dc61e3ba0f cat/cat.ino, cat/hardware.h,
//   cat/fileio.h and cat/config.h (MIT, Copyright (c) 2023 Dean Belfield; CAT by Bernardo Kastrup)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors; written again
//   in C++ as resumable steps, with the Arduino's tone() and the SD card's files as devices of their own.

// CAT, the CERBERUS's I/O controller, written again from breakintoprogram's cat.ino, hardware.h, fileio.h and
// config.h. See docs/cerberus.md.

#include "cores/cerberus/cat.h"

#include "cores/cerberus/board.h"
#include "devices/storage/sd_card/fat_volume.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cerberus {
namespace {

using devices::FatFile;
using devices::FatResult;
using devices::FatTime;
using devices::FatVolume;

// A fixed date for files CAT makes: the machine has no clock and states must replay.
constexpr FatTime kNow{0x5C21, 0};

// The ATmega runs at 16 MHz and the pixel clock at 25.175 MHz: 640 to 1007.
constexpr std::uint64_t kAvrClockShare = 640, kPixelClockShare = 1007;
constexpr std::uint32_t kMsToPclk = 25'175; // pixel clocks in a millisecond
constexpr std::uint8_t kF12 = 1;
constexpr std::uint8_t kEscape = 27;
constexpr std::uint8_t kEnter = 13;
constexpr std::uint8_t kBackspace = 127;
constexpr std::uint8_t kLeftArrow = 8;
constexpr std::uint8_t kUpArrow = 11;
constexpr std::uint8_t kDownArrow = 10;
constexpr unsigned kClick = 750; // Hz, for 5 ms
constexpr std::uint8_t kRowEdit = 29; // one-based, as cprintChar takes it
constexpr std::uint8_t kRowStatus = 27;
constexpr std::uint8_t kRowDirBottom = 29;
constexpr std::uint16_t kRow29Col2 = 0xF800 + (kRowDirBottom - 1) * 40 + 1;
constexpr int kWhichMode = 0;  // config_eeprom_address_mode
constexpr int kWhichSpeed = 1; // config_eeprom_address_fast
constexpr std::uint8_t kStatusLast = 0xFF;

// The texts the BIOS prints, in the order of Cat::Text, which index is private to the class.
constexpr const char* kAllTexts[] = {
    "      CERBERUS 2100: ",                 // kTxtBanner2100
    "      CERBERUS 2080: ",                 // kTxtBanner2080
    " Z80, ",                                // kTxtModeZ80
    "6502, ",                                // kTxtMode6502
    "8 MHz",                                 // kTxtSpeed8
    "4 MHz",                                 // kTxtSpeed4
    "     ",                                 // kTxtSpaces5
    "Here we go! Hang on...",                // kTxtBoot
    "Alright, done!",                        // kTxtReady
    "Darn, unrecognized command",            // kTxtUnknownCommand
    "Oops, file doesn't seem to exist",      // kTxtNoFile
    "Oops, couldn't open the file",          // kTxtCannotOpen
    "Oops, missing an operand!!",            // kTxtMissingOperand
    "Press a key to scroll, ESC to stop",    // kTxtScrollPrompt
    "The file already exists!",              // kTxtFileExists
    "Oops, invalid address range!",          // kTxtAddressError
    "Feel the power of Dutch design!!",      // kTxtPower
    "Commands:",                             // kTxtCommands
    "help / ?: Shows this help screen",      // kTxtHelp1
    "F12 key: Quits CPU program",            // kTxtHelp2
    "chardefs.bin",                          // kTxtChardefs
    "cerbicon.img",                          // kTxtBannerCerberus
    "icon2080.img",                          // kTxtBannerIcon2080
    "basicz80.bin",                          // kTxtBasicZ80
    "basic65.bin",                           // kTxtBasic65
    "help.txt",                              // kTxtHelpFile
    "capitan.fnt",                           // kTxtCapitan
};
static_assert(std::size(kAllTexts) == 27);

std::string lowered(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// strtol(s, NULL, 16), as the BIOS's fromHex() uses it for its 16-bit numbers.
unsigned from_hex(std::string_view text) {
  std::size_t at = 0;
  while (at < text.size() && (text[at] == ' ' || text[at] == '\t')) {
    ++at;
  }
  const std::size_t digits = text.find_first_not_of("0123456789abcdefABCDEF", at);
  unsigned value = 0;
  for (; at < text.size() && (digits == std::string_view::npos || at < digits); ++at) {
    const char c = text[at];
    const unsigned digit = c >= '0' && c <= '9' ? static_cast<unsigned>(c - '0')
                           : c >= 'a' && c <= 'f' ? static_cast<unsigned>(c - 'a' + 10)
                                                  : static_cast<unsigned>(c - 'A' + 10);
    value = value * 16 + digit;
  }
  return value;
}

std::uint16_t translate_video(unsigned virtual_address) {
  // addressTranslate() of hardware.h: an oddity of testmem, which writes its picture to these addresses.
  const int address = static_cast<int>(virtual_address & 0xFFFF);
  const int rows = (address - static_cast<int>(Cat::kVideoMemory)) / 38;
  return static_cast<std::uint16_t>(address + 43 + 2 * (rows - 1));
}

} // namespace
} // namespace vitrine::cerberus

namespace vitrine::cerberus {

// ---- the buzzer --------------------------------------------------------------------------------

void Buzzer::tone(unsigned frequency, unsigned long duration_ms) {
  if (frequency == 0) {
    return;
  }
  // The prescalers of Timer2, in the order Arduino's Tone.cpp tries them.
  static constexpr std::array<unsigned, 7> kPrescalers{1, 8, 32, 64, 128, 256, 1024};
  unsigned prescaler = kPrescalers.back();
  unsigned ocr = 0;
  for (const unsigned candidate : kPrescalers) {
    ocr = kCpuClock / frequency / 2 / candidate - 1;
    prescaler = candidate;
    if (ocr <= 255) {
      break;
    }
  }
  ocr = std::min(ocr, 255u);
  half_ = static_cast<std::uint64_t>(ocr + 1) * prescaler * kPixelClockShare;
  countdown_ = half_;
  ending_ = false;
  if (duration_ms == 0) {
    toggles_ = -1; // until another tone
  } else {
    toggles_ = static_cast<std::int64_t>(2 * static_cast<std::uint64_t>(frequency) * duration_ms / 1000);
  }
}

bool Buzzer::tick() {
  if (toggles_ == 0 && !ending_) {
    return false;
  }
  if (countdown_ > kAvrClockShare) {
    countdown_ -= kAvrClockShare;
    return false;
  }
  countdown_ = countdown_ + half_ - kAvrClockShare;
  if (ending_) {
    ending_ = false;
    if (!level_) {
      return false;
    }
    level_ = false;
    return true;
  }
  level_ = !level_;
  if (toggles_ > 0) {
    --toggles_;
    if (toggles_ == 0) {
      ending_ = true; // the next compare match takes the line low (the ISR's else)
    }
  }
  return true;
}

void Buzzer::sync_state(emu::StateArchive& archive) {
  archive.section("Buzzer", 1, [&] {
    archive.sync("half", half_);
    archive.sync("countdown", countdown_);
    archive.sync("toggles", toggles_);
    archive.sync("level", level_);
    archive.sync("ending", ending_);
  });
}

// ---- CAT's start and state ----------------------------------------------------------------------

Cat::Cat(Cerberus& machine, Model model) : machine_(machine), model_(model) {}

Cat::~Cat() = default;

void Cat::power_on() {
  eeprom_ = {0xFF, 0xFF}; // a fresh ATmega's EEPROM: readSetting() puts the defaults in
  reset_line();
}

// The AVR's reset: its RAM and pins go back to their start, the EEPROM and the machine's memory stay.
void Cat::reset_line() {
  const auto read_setting = [this](int which, std::uint8_t low, std::uint8_t high, std::uint8_t fallback) {
    std::uint8_t value = eeprom_[static_cast<std::size_t>(which)];
    if (value < low || value > high) {
      value = fallback;
      eeprom_[static_cast<std::size_t>(which)] = value;
    }
    return value;
  };
  // config_default_mode and config_default_fast: the merged CAT has Z80 and 8 MHz. The 2080's own earlier BIOS
  // (docs/cerberus.md) comes up on the 6502 at 4 MHz with an empty EEPROM, and does so here too.
  const bool older = model_ == Model::k2080;
  z80_ = read_setting(kWhichMode, 0, 1, older ? 0 : 1) != 0;
  fast_ = read_setting(kWhichSpeed, 0, 1, older ? 0 : 1) != 0;
  edit_line_.fill(0);
  previous_line_.fill(0);
  pos_ = 1;
  cpu_running_ = false;
  ready_ = false;
  timer_attached_ = false;
  timer_countdown_ = 0;
  interrupt_flag_ = false;
  key_head_ = 0;
  key_tail_ = 0;
  dir_index_ = 0;
  wait_ = 0;
  text_length_ = 0;
  forget_card();
  machine_.cpu_stop_both();
  start_boot();
}

void Cat::set_card(devices::DiskImage* card) {
  if (card != card_) {
    card_ = card;
    forget_card();
  }
}

void Cat::forget_card() {
  volume_.reset();
  file_.reset();
  file_path_.clear();
}

void Cat::sync_state(emu::StateArchive& archive) {
  archive.section("CAT", 1, [&] {
    archive.sync_array("edit_line", std::span(edit_line_));
    archive.sync_array("previous_line", std::span(previous_line_));
    archive.sync("pos", pos_);
    archive.sync("z80", z80_);
    archive.sync("fast", fast_);
    archive.sync_array("eeprom", std::span(eeprom_));
    archive.sync("cpu_running", cpu_running_);
    archive.sync("ready", ready_);
    archive.sync("timer_attached", timer_attached_);
    archive.sync("timer_countdown", timer_countdown_);
    archive.sync("interrupt_flag", interrupt_flag_);
    archive.sync_array("op_kind", std::span(op_kind_));
    archive.sync_array("op_a", std::span(op_a_));
    archive.sync_array("op_b", std::span(op_b_));
    archive.sync_array("op_c", std::span(op_c_));
    archive.sync_array("op_d", std::span(op_d_));
    archive.sync("step_count", step_count_);
    archive.sync("step_index", step_index_);
    archive.sync("wait", wait_);
    archive.sync("progress", progress_);
    archive.sync("progress2", progress2_);
    archive.sync("phase", phase_);
    archive.sync("peek_value", peek_value_);
    archive.sync("param", param_);
    archive.sync("param2", param2_);
    archive.sync("cursor_y", cursor_y_);
    archive.sync("last_status", last_status_);
    archive.sync("retval", retval_);
    archive.sync("flag", flag_);
    archive.sync("string_length", string_length_);
    archive.sync_array("text", std::span(text_));
    archive.sync("text_length", text_length_);
    archive.sync_array("keys", std::span(keys_));
    archive.sync("key_head", key_head_);
    archive.sync("key_tail", key_tail_);
    archive.sync("dir_index", dir_index_);
  });
  if (archive.is_reading()) {
    forget_card();
  }
}

void Cat::key(std::uint8_t ascii) {
  const std::uint8_t next = static_cast<std::uint8_t>((key_head_ + 1) % kKeyQueue);
  if (next != key_tail_) {
    keys_[key_head_] = ascii;
    key_head_ = next;
  }
}

// ---- the clock -----------------------------------------------------------------------------------

void Cat::tick() {
  if (timer_attached_) {
    if (timer_countdown_ > 0) {
      --timer_countdown_;
    }
    if (timer_countdown_ == 0) {
      cpu_interrupt();
      timer_countdown_ = kTimerPeriodPclk;
    }
  }
  if (wait_ > 0) {
    --wait_;
    return;
  }
  // Steps that cost no memory access run through at once, up to a few; one that reads or writes an address
  // charges its time and leaves.
  for (int budget = 0; budget < 16; ++budget) {
    if (step_index_ < step_count_) {
      step();
      if (wait_ > 0) {
        return;
      }
      continue;
    }
    loop_pass();
    return;
  }
}

void Cat::cpu_interrupt() {
  if (cpu_running_) {
    machine_.nmi_pulse();
  }
  interrupt_flag_ = true;
}

void Cat::charge(std::uint32_t pclk) {
  wait_ += pclk;
}

std::uint8_t Cat::peek(std::uint16_t address) {
  const std::uint8_t value = machine_.ram()[address];
  charge(kAccessPclk);
  return value;
}

void Cat::poke(std::uint16_t address, std::uint8_t value) {
  machine_.ram()[address] = value;
  charge(kAccessPclk + machine_.contention(address));
}

// ---- the screen ------------------------------------------------------------------------------------

void Cat::cprint_char(std::uint8_t x, std::uint8_t y, std::uint8_t token) {
  const auto address = static_cast<std::uint16_t>(kVideoMemory + (y - 1) * kColumns + (x - 1));
  poke(address, token);
}

void Cat::tone(unsigned frequency, std::uint32_t ms) { machine_.buzzer().tone(frequency, ms); }

void Cat::store_previous_line() { previous_line_ = edit_line_; }

void Cat::clear_edit_line() {
  edit_line_[0] = '>';
  edit_line_[1] = 0;
  for (std::size_t i = 2; i < edit_line_.size(); ++i) {
    edit_line_[i] = ' ';
  }
  pos_ = 1;
}

std::string_view Cat::edit_name() const {
  const auto* begin = edit_line_.data();
  const std::size_t length = strnlen(begin, edit_line_.size());
  return {begin, length};
}

std::string_view Cat::text_of(Text text) { return kAllTexts[static_cast<std::size_t>(text)]; }

std::string Cat::hex_string(unsigned value) const {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  do {
    out.insert(out.begin(), kDigits[value & 0xF]);
    value >>= 4;
  } while (value != 0);
  return out;
}

std::string Cat::dec_string(unsigned long value) const { return std::to_string(value); }

std::string_view Cat::status_text(std::uint8_t status) const {
  switch (status) {
  case kStatusBoot:
    return text_of(kTxtBoot);
  case kStatusReady:
    return text_of(kTxtReady);
  case kStatusUnknownCommand:
    return text_of(kTxtUnknownCommand);
  case kStatusNoFile:
    return text_of(kTxtNoFile);
  case kStatusCannotOpen:
    return text_of(kTxtCannotOpen);
  case kStatusMissingOperand:
    return text_of(kTxtMissingOperand);
  case kStatusScrollPrompt:
    return text_of(kTxtScrollPrompt);
  case kStatusFileExists:
    return text_of(kTxtFileExists);
  case kStatusAddressError:
    return text_of(kTxtAddressError);
  case kStatusPower:
    return text_of(kTxtPower);
  default:
    return {};
  }
}

bool Cat::status_beeps(std::uint8_t status) {
  return status == kStatusUnknownCommand || status == kStatusNoFile || status == kStatusCannotOpen ||
         status == kStatusMissingOperand;
}

// A status prints nothing centred, and the mode and speed line instead, when its text is empty: STATUS_DEFAULT
// (0), STATUS_EOF (11) and anything else the switch does not know.
bool status_is_bar(std::uint8_t status) {
  return status == Cat::kStatusDefault || status == Cat::kStatusEof || status > Cat::kStatusPower;
}

} // namespace vitrine::cerberus

namespace vitrine::cerberus {

// ---- the script ------------------------------------------------------------------------------------

void Cat::reset_script() {
  step_count_ = 0;
  step_index_ = 0;
  text_length_ = 0;
  progress_ = 0;
  progress2_ = 0;
  phase_ = 0;
  param_ = 0;
  param2_ = 0;
}

void Cat::emit(Op op, std::uint8_t a, std::uint16_t b, std::uint16_t c, std::uint16_t d) {
  if (step_count_ >= kMaxSteps) {
    return;
  }
  const auto at = static_cast<std::size_t>(step_count_);
  op_kind_[at] = static_cast<std::uint8_t>(op);
  op_a_[at] = a;
  op_b_[at] = b;
  op_c_[at] = c;
  op_d_[at] = d;
  ++step_count_;
}

void Cat::emit_poke(std::uint16_t address, std::uint8_t value) { emit(Op::kPoke, value, address); }

void Cat::emit_fill(std::uint16_t address, std::uint8_t value, std::uint16_t count) {
  emit(Op::kFill, value, address, count);
}

void Cat::emit_const(Text text, std::uint8_t x, std::uint8_t y) {
  emit(Op::kPrintConst, static_cast<std::uint8_t>(text), x, y);
}

void Cat::emit_status(std::uint8_t status) { emit(Op::kStatus, status); }

void Cat::emit_delay(std::uint32_t ms) { emit(Op::kDelay, 0, 0, static_cast<std::uint16_t>(ms)); }

void Cat::emit_edit() { emit(Op::kEdit, 0); }

void Cat::emit_clear_main() { emit(Op::kClearMain, 2, 25); }

void Cat::emit_clear_all() { emit_fill(kVideoMemory, 32, 1200); }

void Cat::emit_frames() { emit(Op::kFrames); }

void Cat::emit_tone(unsigned frequency, std::uint32_t ms) {
  emit(Op::kTone, 0, static_cast<std::uint16_t>(frequency), static_cast<std::uint16_t>(ms));
}

void Cat::emit_load(Text name, std::uint16_t address) {
  emit(Op::kLoad, static_cast<std::uint8_t>(name), address);
}

std::uint16_t Cat::append_text(std::string_view text) {
  const auto offset = text_length_;
  for (const char c : text) {
    if (text_length_ >= kTextBytes) {
      break;
    }
    text_[text_length_++] = c;
  }
  return offset;
}

std::uint16_t Cat::append_print_text(std::uint8_t x, std::uint8_t y, std::string_view text) {
  const std::uint16_t offset = append_text(text);
  const std::uint16_t length = static_cast<std::uint16_t>(text_length_ - offset);
  emit(Op::kPrintBuf, x, offset, length, y);
  return offset;
}

// runCode() of hardware.h: the mailbox cleared, the vectors that make the selected CPU start at 0205, then the
// CPU let go after 50 ms of reset.
void Cat::emit_run_code(bool z80) {
  emit_poke(kOutboxFlag, 0x00);
  emit_poke(kOutboxData, 0x00);
  emit_poke(kInboxFlag, 0x00);
  if (z80) {
    emit_poke(0x0066, 0xED);
    emit_poke(0x0067, 0x45);
    emit_poke(0x0000, 0xC3);
    emit_poke(0x0001, static_cast<std::uint8_t>(kCodeStart & 0xFF));
    emit_poke(0x0002, static_cast<std::uint8_t>(kCodeStart >> 8));
  } else {
    emit_poke(0xFFFA, 0xB0);
    emit_poke(0xFFFB, 0xFC);
    if (model_ == Model::k2080) {
      // The 2080's earlier BIOS: the NMI routine counts its 50 Hz ticks in the zero page.
      emit_poke(0xFCB0, 0xE6);
      emit_poke(0xFCB1, 0xFF);
      emit_poke(0xFCB2, 0x40);
    } else {
      emit_poke(0xFCB0, 0x40); // RTI
    }
    emit_poke(0xFFFC, static_cast<std::uint8_t>(kCodeStart & 0xFF));
    emit_poke(0xFFFD, static_cast<std::uint8_t>(kCodeStart >> 8));
  }
  emit(Op::kRunCpu);
}

// setup() of cat.ino.
void Cat::start_boot() {
  ready_ = false;
  reset_script();
  emit(Op::kResetCpus); // resetCPU(): both CPUs, 200 ms
  emit(Op::kInitEdit);  // clearEditLine(); storePreviousLine()
  emit(Op::kNoCardLoop);
  emit(Op::kLoad, static_cast<std::uint8_t>(kTxtChardefs), kCharacterMemory);
  emit(Op::kBeepUnlessReady);
  emit_clear_all();
  emit_frames();
  emit(Op::kPrintFile, static_cast<std::uint8_t>(kTxtBannerCerberus), 2, 2);
  emit_status(kStatusBoot);
  // playJingle(): a rest, then six notes each 150 ms after the last, then a second's wait.
  emit_delay(350);
  static constexpr std::array<unsigned, 6> kNotes{261, 277, 261, 349, 261, 349};
  static constexpr std::array<unsigned, 6> kLengths{50, 50, 50, 500, 50, 900};
  for (std::size_t i = 0; i < kNotes.size(); ++i) {
    emit_delay(150);
    emit_tone(kNotes[i], kLengths[i]);
  }
  emit_delay(1000);
  emit_status(kStatusDefault);
  emit_edit();
  emit(Op::kBootDone);
}

// The main loop of cat.ino, one pass with nothing pending.
void Cat::loop_pass() {
  if (key_head_ != key_tail_) {
    const std::uint8_t ascii = keys_[key_tail_];
    key_tail_ = static_cast<std::uint8_t>((key_tail_ + 1) % kKeyQueue);
    tone(kClick, 5);
    reset_script();
    if (!cpu_running_) {
      emit_status(kStatusDefault); // readKey() updates the status line while no CPU runs
    }
    if (cpu_running_) {
      if (ascii == kF12) {
        // stopCode(): the CPU stopped, the character definitions and the screen put back.
        emit(Op::kStopCpu);
        emit(Op::kLoad, static_cast<std::uint8_t>(kTxtChardefs), kCharacterMemory);
        emit_clear_all();
        emit_frames();
        emit(Op::kPrintFile, static_cast<std::uint8_t>(kTxtBannerCerberus), 2, 2);
        emit_status(kStatusDefault);
        emit(Op::kEdit, 1); // clearEditLine() at the end of stopCode()
      } else {
        // The key goes to the CPU's mailbox; the CPU is paused for those accesses.
        emit(Op::kPauseCpu);
        emit(Op::kPeek, 0, kOutboxFlag);
        emit_poke(kOutboxData, ascii);
        emit_poke(kOutboxFlag, 0x01);
        emit(Op::kResumeCpu);
      }
    } else {
      switch (ascii) {
      case kEnter: {
        const char* begin = edit_line_.data() + 1;
        const std::size_t length = strnlen(begin, edit_line_.size() - 1);
        build_command(std::string_view(begin, length));
        break;
      }
      case kUpArrow:
        pos_ = 0;
        edit_line_ = previous_line_;
        emit_edit();
        break;
      case kDownArrow:
        emit(Op::kEdit, 1); // clearEditLine() writes the cleared line and prints it
        break;
      case kBackspace:
      case kLeftArrow:
        edit_line_[pos_] = 32;
        if (pos_ > 1) {
          --pos_;
        }
        edit_line_[pos_] = 0;
        emit_edit();
        break;
      default:
        edit_line_[pos_] = static_cast<char>(ascii);
        if (pos_ < 37) {
          ++pos_;
        }
        edit_line_[pos_] = 0;
        emit_edit();
        break;
      }
    }
    wait_ = 0;
    return;
  }
  if (interrupt_flag_) {
    interrupt_flag_ = false;
    if (cpu_running_) {
      reset_script();
      emit(Op::kMailbox);
      wait_ = 0;
    }
  }
  // xbusHandler(): the expansion bus, which no card is using here.
  wait_ = kLoopPclk;
}

// ---- the commands of the prompt --------------------------------------------------------------------

void Cat::build_command(std::string_view line) {
  std::array<std::string_view, 8> tokens{};
  int count = 0;
  std::size_t at = 0;
  while (at < line.size() && count < static_cast<int>(tokens.size())) {
    while (at < line.size() && line[at] == ' ') {
      ++at;
    }
    if (at >= line.size()) {
      break;
    }
    const std::size_t end = std::min(line.find(' ', at), line.size());
    tokens[static_cast<std::size_t>(count++)] = line.substr(at, end - at);
    at = end;
  }
  const auto param = [&](int index) -> std::string_view {
    return index < count ? tokens[static_cast<std::size_t>(index)] : std::string_view{};
  };
  if (count == 0) {
    emit(Op::kEpilogue);
    return;
  }
  const std::string command = lowered(tokens[0]);
  if (command.starts_with("0x")) {
    // 0xADDR BYTE ...: poke bytes, the '#xxxx' form checking the running checksum.
    const std::string response = command.substr(2);
    unsigned address = from_hex(response);
    std::uint8_t check_a = 1;
    std::uint8_t check_b = 0;
    for (int i = 1; i < count; ++i) {
      const std::string_view token = tokens[static_cast<std::size_t>(i)];
      if (token.empty() || token[0] != '#') {
        const auto data = static_cast<std::uint8_t>(from_hex(token));
        emit(Op::kWriteCheck, data, static_cast<std::uint16_t>(address));
        check_a = static_cast<std::uint8_t>(check_a + data);
        check_b = static_cast<std::uint8_t>(check_b + check_a);
        ++address;
      } else {
        const std::string_view number = token.substr(1);
        address = from_hex(number);
        if ((address & 0xFFFF) != ((static_cast<unsigned>(check_a) << 8) | check_b)) {
          append_print_text(28, 26, number);
          emit_tone(50, 50);
        }
      }
    }
    emit_status(kStatusReady);
    append_print_text(28, kRowStatus, response);
  } else if (command == "cls") {
    emit_clear_main();
    emit_status(kStatusReady);
  } else if (command == "6502") {
    emit(Op::kSetMode, 0);
    emit_status(kStatusReady);
  } else if (command == "z80") {
    emit(Op::kSetMode, 1);
    emit_status(kStatusReady);
  } else if (command == "reset") {
    emit(Op::kSoftReset);
    return; // reset() jumps to setup(): no epilogue
  } else if (command == "fast") {
    emit(Op::kSetFast, 1);
    emit_status(kStatusReady);
  } else if (command == "slow") {
    emit(Op::kSetFast, 0);
    emit_status(kStatusReady);
  } else if (command == "run") {
    store_previous_line();
    emit_clear_all();
    emit_run_code(z80_);
  } else if (command == "testmem") {
    emit_clear_main();
    emit(Op::kTestMem);
    emit_status(kStatusReady);
  } else if (command == "list") {
    const unsigned address = param(1).empty() ? 0 : from_hex(param(1));
    emit_clear_main();
    emit(Op::kList, 0, static_cast<std::uint16_t>(address));
    emit_status(kStatusReady);
  } else if (command == "move") {
    if (param(1).empty()) {
      emit_status(kStatusMissingOperand);
    } else if (param(2).empty()) {
      emit_status(kStatusMissingOperand);
    } else if (param(3).empty()) {
      emit_status(kStatusMissingOperand);
    } else {
      const auto start = static_cast<std::uint16_t>(from_hex(param(1)));
      const auto finish = static_cast<std::uint16_t>(from_hex(param(2)));
      const auto destination = static_cast<std::uint16_t>(from_hex(param(3)));
      if (finish < start) {
        emit_status(kStatusAddressError);
      } else if (destination >= start && destination <= finish) {
        emit_status(kStatusAddressError);
      } else {
        emit(Op::kSetParams, 0, destination);
        emit(Op::kMove, 0, start, finish);
        emit_status(kStatusReady);
      }
    }
  } else if (command == "basic6502" || command == "basicz80") {
    const bool z80 = command == "basicz80";
    emit(Op::kSetMode, z80 ? 1 : 0);
    emit_clear_all();
    if (z80) {
      emit_load(kTxtBasicZ80, kCodeStart);
    } else {
      emit_load(kTxtBasic65, kCodeStart);
    }
    emit_status(kStatusLast);
    emit_run_code(z80); // the mode changes only when the script reaches kSetMode
  } else if (command == "dir") {
    emit_clear_main();
    build_dir();
    emit_status(kStatusReady);
  } else if (command == "del") {
    const std::string_view name = param(1);
    emit(Op::kSetParams, 0, append_text(name), static_cast<std::uint16_t>(name.size()));
    emit(Op::kDel, 1);
    emit_status(kStatusLast);
  } else if (command == "load") {
    const std::string_view name = param(1);
    const auto address = param(2).empty() ? kCodeStart : static_cast<std::uint16_t>(from_hex(param(2)));
    if (name.empty()) {
      last_status_ = kStatusMissingOperand;
      emit_status(kStatusLast);
    } else {
      emit(Op::kLoad, kStatusLast, address, append_text(name), static_cast<std::uint16_t>(name.size()));
      emit_status(kStatusLast);
    }
  } else if (command == "save") {
    if (param(1).empty() || param(2).empty()) {
      emit_status(kStatusMissingOperand);
    } else {
      const auto start = static_cast<std::uint16_t>(from_hex(param(1)));
      const auto finish = static_cast<std::uint16_t>(from_hex(param(2)));
      const std::string_view name = param(3);
      emit(Op::kSetParams, 0, append_text(name), static_cast<std::uint16_t>(name.size()));
      emit(Op::kSave, 1, start, finish);
      emit_status(kStatusLast);
    }
  } else if (command == "help" || command == "?") {
    emit_clear_main();
    emit_const(kTxtCommands, 3, 2);
    emit(Op::kPrintFile, static_cast<std::uint8_t>(kTxtHelpFile), 3, 4);
    emit(Op::kPrintNext, static_cast<std::uint8_t>(kTxtHelp1));
    emit(Op::kPrintNext, static_cast<std::uint8_t>(kTxtHelp2));
  } else {
    emit_status(kStatusUnknownCommand);
  }
  emit(Op::kEpilogue);
}

// The directory: a page of 23 entries, then "Press a key to scroll" at the bottom of the screen.
void Cat::build_dir() {
  std::uint16_t entries = 0;
  if (open_volume()) {
    if (const auto listing = volume_->list("")) {
      for (const FatFile& entry : *listing) {
        if (text_length_ + entry.name.size() + 16 > kTextBytes || entries >= 600) {
          break;
        }
        append_text(entry.name);
        append_text(std::string_view("\0", 1));
        append_text(dec_string(entry.size));
        append_text(std::string_view("\0", 1));
        ++entries;
      }
    }
  }
  const auto page = [&](int first) { emit(Op::kDirPage, 0, static_cast<std::uint16_t>(first)); };
  page(0);
  for (int first = 23; first < entries; first += 23) {
    emit_status(kStatusScrollPrompt);
    emit_fill(kRow29Col2, 32, 38);
    emit(Op::kWaitKey);
    emit_clear_main();
    page(first);
  }
}

} // namespace vitrine::cerberus

namespace vitrine::cerberus {

// ---- one step of the script ------------------------------------------------------------------------

void Cat::next_step() {
  // param_ and param2_ are not cleared: kSetParams () hands its two values on to the step that follows.
  ++step_index_;
  progress_ = 0;
  progress2_ = 0;
  phase_ = 0;
  peek_value_ = 0;
  string_length_ = 0;
}

void Cat::step() {
  switch (current_op()) {
  case Op::kPoke: poke(op_b(), op_a()); next_step(); break;
  case Op::kPeek: peek_value_ = peek(op_b()); next_step(); break;
  case Op::kWriteCheck: step_write_check(); break;
  case Op::kFill: step_fill(); break;
  case Op::kClearMain: step_clear_main(); break;
  case Op::kFrames: step_frames(); break;
  case Op::kEdit:
  case Op::kEpilogue:
  case Op::kInitEdit: step_epilogue(); break;
  case Op::kPrintConst: step_print_const(); break;
  case Op::kPrintNext: step_print_next(); break;
  case Op::kPrintBuf: step_print_buf(); break;
  case Op::kPrintFile: step_print_file(); break;
  case Op::kDelay: step_delay(); break;
  case Op::kTone: tone(op_b(), op_c()); next_step(); break;
  case Op::kStatus: step_status(); break;
  case Op::kLoad: step_load(); break;
  case Op::kSave: step_save(); break;
  case Op::kDel: step_del(); break;
  case Op::kTestMem: step_test_mem(); break;
  case Op::kList: step_list(); break;
  case Op::kMove: step_move(); break;
  case Op::kSetParams: param_ = op_b(); param2_ = op_c(); next_step(); break;
  case Op::kDirPage: step_dir_page(); break;
  case Op::kWaitKey: step_wait_key(); break;
  case Op::kSetMode: z80_ = op_a() != 0; eeprom_[0] = op_a(); next_step(); break;
  case Op::kSetFast: fast_ = op_a() != 0; eeprom_[1] = op_a(); next_step(); break;
  case Op::kRunCpu: step_run_cpu(); break;
  case Op::kStopCpu: step_stop_cpu(); break;
  case Op::kMailbox: step_mailbox(); break;
  case Op::kPauseCpu: machine_.cpu_hold(); cpu_running_ = false; next_step(); break;
  case Op::kResumeCpu: machine_.cpu_go(); cpu_running_ = true; next_step(); break;
  case Op::kResetCpus: step_reset_cpus(); break;
  case Op::kNoCardLoop: step_no_card(); break;
  case Op::kBeepUnlessReady:
    if (last_status_ != kStatusReady) {
      tone(50, 150);
    }
    next_step();
    break;
  case Op::kSoftReset:
    machine_.cpu_stop_both();
    cpu_running_ = false;
    timer_attached_ = false;
    interrupt_flag_ = false;
    key_head_ = 0;
    key_tail_ = 0;
    start_boot();
    return; // the script is a new one
  case Op::kBootDone: ready_ = true; next_step(); break;
  }
}

void Cat::step_write_check() {
  if (phase_ == 0) {
    peek_value_ = peek(op_b());
    if (peek_value_ != op_a()) {
      phase_ = 1;
    } else {
      next_step();
    }
    return;
  }
  poke(op_b(), op_a());
  phase_ = 0;
}

void Cat::step_fill() {
  if (progress_ >= op_c()) {
    next_step();
    return;
  }
  poke(static_cast<std::uint16_t>(op_b() + progress_), op_a());
  ++progress_;
  if (progress_ >= op_c()) {
    next_step();
  }
}

void Cat::step_clear_main() {
  // cls(): rows op_a() to op_b(), columns 2 to 39.
  if (phase_ == 0) {
    param_ = op_a();
    param2_ = 0;
    phase_ = 1;
    return;
  }
  if (param_ > op_b()) {
    next_step();
    return;
  }
  cprint_char(static_cast<std::uint8_t>(2 + param2_), static_cast<std::uint8_t>(param_), 32);
  ++param2_;
  if (param2_ == 38) {
    param2_ = 0;
    ++param_;
  }
}

void Cat::step_frames() {
  // cprintFrames(): the wire frame of the BIOS screen.
  if (progress_ >= 174) {
    next_step();
    return;
  }
  if (progress_ < 114) {
    const std::uint8_t x = static_cast<std::uint8_t>(2 + progress_ / 3);
    switch (progress_ % 3) {
    case 0: cprint_char(x, 1, 3); break;
    case 1: cprint_char(x, 30, 131); break;
    default: cprint_char(x, 26, 3); break;
    }
  } else {
    const std::uint16_t t = static_cast<std::uint16_t>(progress_ - 114);
    const std::uint8_t y = static_cast<std::uint8_t>(1 + t / 2);
    if ((t & 1) == 0) {
      cprint_char(1, y, 133);
    } else {
      cprint_char(40, y, 5);
    }
  }
  ++progress_;
}

void Cat::step_epilogue() {
  const Op op = current_op();
  if (phase_ == 0) {
    if (op == Op::kEpilogue && cpu_running_) {
      next_step();
      return;
    }
    if (op == Op::kEpilogue) {
      store_previous_line();
      clear_edit_line();
    } else if (op == Op::kInitEdit) {
      clear_edit_line();
      store_previous_line();
    } else if (op_a() == 1) {
      clear_edit_line();
    }
    phase_ = 1;
    progress_ = 0;
    return;
  }
  if (progress_ >= kEditLength) {
    next_step();
    return;
  }
  cprint_char(static_cast<std::uint8_t>(progress_ + 2), kRowEdit,
              static_cast<std::uint8_t>(edit_line_[progress_]));
  ++progress_;
}

void Cat::step_print_const() {
  const std::string_view text = text_of(static_cast<Text>(op_a()));
  if (progress_ >= text.size()) {
    next_step();
    return;
  }
  const std::uint16_t x = static_cast<std::uint16_t>(op_b() + progress_);
  if (x > 1 && x < 40) {
    cprint_char(static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(op_c()),
                static_cast<std::uint8_t>(text[progress_]));
  }
  ++progress_;
}

void Cat::step_print_next() {
  const std::string_view text = text_of(static_cast<Text>(op_a()));
  if (progress_ >= text.size()) {
    ++cursor_y_;
    next_step();
    return;
  }
  const std::uint16_t x = static_cast<std::uint16_t>(3 + progress_);
  if (x > 1 && x < 40) {
    cprint_char(static_cast<std::uint8_t>(x), cursor_y_, static_cast<std::uint8_t>(text[progress_]));
  }
  ++progress_;
}

void Cat::step_print_buf() {
  if (progress_ >= op_c()) {
    next_step();
    return;
  }
  const std::uint16_t x = static_cast<std::uint16_t>(op_a() + progress_);
  if (x > 1 && x < 40) {
    cprint_char(static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(op_d()),
                static_cast<std::uint8_t>(text_[op_b() + progress_]));
  }
  ++progress_;
}

void Cat::step_print_file() {
  if (phase_ == 0) {
    const auto exists = [this](const std::string& n) {
      static_cast<void>(open_volume());
      return volume_ && volume_->find(n).has_value();
    };
    std::string name(text_of(static_cast<Text>(op_a())));
    if (static_cast<Text>(op_a()) == kTxtBannerCerberus) {
      // The merged CAT asks for icon2080.img, whose lines end in 0x0A; the maker's 2100 card has cerbicon.img, a
      // plain grid of 38 columns. Either is taken, the board's own name first.
      const std::string cerberus(text_of(kTxtBannerCerberus));
      const std::string icon(text_of(kTxtBannerIcon2080));
      const std::array<const std::string*, 2> order =
          model_ == Model::k2100 ? std::array{&cerberus, &icon} : std::array{&icon, &cerberus};
      name.clear();
      for (const std::string* candidate : order) {
        if (exists(*candidate)) {
          name = *candidate;
          break;
        }
      }
    } else if (!exists(name)) {
      name.clear();
    }
    if (name.empty()) {
      cursor_y_ = static_cast<std::uint8_t>(op_c());
      next_step();
      return;
    }
    file_path_ = name;
    file_.reset();
    // A file with a 0x0A in it is lines of tokens, as cprintFileToScreen() reads them; one without is a grid of
    // 38 columns (cerbicon.img: 38 x 23).
    bool lines = false;
    const std::uint32_t size = file_size();
    for (std::uint32_t at = 0; at < size && !lines; ++at) {
      lines = read_file_byte(at) == 0x0A;
    }
    param_ = op_b();
    param2_ = op_c();
    progress_ = 0;
    phase_ = lines ? 1 : 2;
    return;
  }
  if (progress_ >= file_size()) {
    if (phase_ == 2) {
      cursor_y_ = static_cast<std::uint8_t>(op_c()); // cprintFileToScreen() would return the last row
    } else {
      cursor_y_ = static_cast<std::uint8_t>(param2_);
    }
    next_step();
    return;
  }
  const std::uint8_t byte = read_file_byte(progress_);
  if (phase_ == 2) {
    constexpr int kGridColumns = 38;
    const auto index = static_cast<int>(progress_);
    ++progress_;
    cprint_char(static_cast<std::uint8_t>(op_b() + index % kGridColumns),
                static_cast<std::uint8_t>(op_c() + index / kGridColumns), byte);
    return;
  }
  ++progress_;
  if (byte == 0x0A) {
    param_ = op_b();
    ++param2_;
    return;
  }
  cprint_char(static_cast<std::uint8_t>(param_ & 0xFF), static_cast<std::uint8_t>(param2_), byte);
  ++param_;
}

void Cat::step_delay() {
  if (phase_ == 0) {
    wait_ = static_cast<std::uint64_t>(op_c()) * kMsToPclk;
    phase_ = 1;
    return;
  }
  next_step();
}

void Cat::step_status() {
  const std::uint8_t requested = op_a();
  const std::uint8_t status = requested == kStatusLast ? last_status_ : requested;
  if (status_is_bar(status)) {
    // The mode and speed line, in four prints that overlap at one column: 21 characters of the board's name from
    // column 2, the mode from 23, the speed from 29, and five spaces from 34.
    if (progress_ >= 37) {
      next_step();
      return;
    }
    const std::string_view banner = text_of(model_ == Model::k2100 ? kTxtBanner2100 : kTxtBanner2080);
    const std::string_view mode = text_of(z80_ ? kTxtModeZ80 : kTxtMode6502);
    const std::string_view speed = text_of(fast_ ? kTxtSpeed8 : kTxtSpeed4);
    const std::size_t i = progress_;
    std::uint16_t x = 0;
    char c = ' ';
    if (i < banner.size()) {
      x = static_cast<std::uint16_t>(2 + i);
      c = banner[i];
    } else if (i < banner.size() + mode.size()) {
      x = static_cast<std::uint16_t>(23 + (i - banner.size()));
      c = mode[i - banner.size()];
    } else if (i < banner.size() + mode.size() + speed.size()) {
      x = static_cast<std::uint16_t>(29 + (i - banner.size() - mode.size()));
      c = speed[i - banner.size() - mode.size()];
    } else {
      x = static_cast<std::uint16_t>(34 + (i - banner.size() - mode.size() - speed.size()));
    }
    cprint_char(static_cast<std::uint8_t>(x), kRowStatus, static_cast<std::uint8_t>(c));
    ++progress_;
    return;
  }
  const std::string_view text = status_text(status);
  if (progress_ < 38) {
    cprint_char(static_cast<std::uint8_t>(2 + progress_), kRowStatus, 32);
    ++progress_;
    return;
  }
  const std::size_t i = progress_ - 38;
  if (i < text.size()) {
    const std::uint16_t x = static_cast<std::uint16_t>(2 + (38 - text.size()) / 2 + i);
    if (x > 1 && x < 40) {
      cprint_char(static_cast<std::uint8_t>(x), kRowStatus, static_cast<std::uint8_t>(text[i]));
    }
    ++progress_;
    return;
  }
  if (progress_ == 38 + text.size()) {
    if (status_beeps(status)) {
      status_beep();
    }
    ++progress_;
    return;
  }
  next_step();
}

void Cat::step_load() {
  if (phase_ == 0) {
    std::string name;
    const std::uint8_t source = op_a();
    if (source == 0) {
      name = std::string(edit_name());
    } else if (source == kStatusLast) {
      name.assign(text_.data() + op_c(), op_d());
    } else {
      name = std::string(text_of(static_cast<Text>(source)));
    }
    if (name.empty()) {
      last_status_ = kStatusMissingOperand;
      next_step();
      return;
    }
    devices::FatFile found;
    if (!find_file(name, found)) {
      last_status_ = kStatusNoFile;
      next_step();
      return;
    }
    last_status_ = kStatusReady;
    file_path_ = name;
    file_ = std::make_unique<FatFile>(std::move(found));
    progress_ = 0;
    phase_ = 1;
    return;
  }
  if (progress_ >= file_size()) {
    next_step();
    return;
  }
  const auto address = static_cast<std::uint16_t>(op_b() + progress_);
  if (progress_ > 0 && address == 0) {
    next_step(); // the firmware stops when the address wraps round to the start of memory
    return;
  }
  const std::uint8_t byte = read_file_byte(progress_);
  ++progress_;
  poke(address, byte);
  if (address == 0xFFFF) {
    next_step();
  }
}

void Cat::step_save() {
  if (phase_ == 0) {
    const std::uint16_t start = op_b();
    const std::uint16_t end = op_c();
    std::string name;
    if (op_a() == 0) {
      name = std::string(edit_name());
    } else {
      name.assign(text_.data() + param_, param2_);
    }
    if (end < start) {
      last_status_ = kStatusAddressError;
      next_step();
      return;
    }
    if (name.empty()) {
      last_status_ = kStatusMissingOperand;
      next_step();
      return;
    }
    static_cast<void>(open_volume());
    if (!volume_ || !volume_->good()) {
      last_status_ = kStatusCannotOpen;
      next_step();
      return;
    }
    if (volume_->find(name).has_value()) {
      last_status_ = kStatusFileExists;
      next_step();
      return;
    }
    devices::FatFile made;
    if (volume_->create(name, kNow, made) != FatResult::kDone) {
      last_status_ = kStatusCannotOpen;
      next_step();
      return;
    }
    last_status_ = kStatusReady;
    file_path_ = name;
    file_ = std::make_unique<FatFile>(std::move(made));
    progress_ = 0;
    progress2_ = static_cast<std::uint32_t>(end - start) + 1;
    phase_ = 1;
    return;
  }
  if (progress_ >= progress2_) {
    next_step();
    return;
  }
  const auto address = static_cast<std::uint16_t>(op_b() + progress_);
  const std::uint8_t byte = peek(address);
  write_file_byte(progress_, byte);
  ++progress_;
  if (progress_ >= progress2_) {
    next_step();
  }
}

void Cat::step_del() {
  std::string name;
  if (op_a() == 0) {
    name = std::string(edit_name());
  } else {
    name.assign(text_.data() + param_, param2_);
  }
  if (name.empty()) {
    last_status_ = kStatusNoFile;
  } else {
    devices::FatFile found;
    if (!find_file(name, found)) {
      last_status_ = kStatusNoFile;
    } else {
      last_status_ = volume_->remove(name) == FatResult::kDone ? kStatusReady : kStatusNoFile;
    }
  }
  next_step();
}

void Cat::step_test_mem() {
  // testMemory(): low memory, high memory, then the odd translated video addresses.
  if (progress_ >= 874) {
    next_step();
    return;
  }
  const auto x = static_cast<std::uint16_t>(progress_);
  switch (phase_) {
  case 0: poke(x, static_cast<std::uint8_t>(progress_ & 0xFF)); phase_ = 1; break;
  case 1: peek_value_ = peek(x); phase_ = 2; break;
  case 2: poke(static_cast<std::uint16_t>(0x8000 + x), peek_value_); phase_ = 3; break;
  case 3: peek_value_ = peek(static_cast<std::uint16_t>(0x8000 + x)); phase_ = 4; break;
  case 4:
    poke(translate_video(static_cast<std::uint16_t>(kVideoMemory + x)), peek_value_);
    phase_ = 5;
    break;
  default:
    peek_value_ = peek(translate_video(static_cast<std::uint16_t>(kVideoMemory + x)));
    phase_ = 0;
    ++progress_;
    break;
  }
}

void Cat::step_list() {
  if (phase_ == 0) {
    // Start of a row: "0x" at column 3, then the row's address at column 5.
    param_ = op_b();
    param2_ = 0;
    progress_ = 0;
    progress2_ = 0;
    phase_ = 1;
    return;
  }
  if (param2_ >= 23) {
    next_step();
    return;
  }
  const auto y = static_cast<std::uint8_t>(2 + param2_);
  switch (phase_) {
  case 1:
    if (progress_ < 2) {
      cprint_char(static_cast<std::uint8_t>(3 + progress_), y, static_cast<std::uint8_t>(progress_ == 0 ? '0' : 'x'));
      ++progress_;
    } else {
      progress_ = 0;
      phase_ = 2;
    }
    return;
  case 2: {
    const std::string digits = hex_string(param_);
    if (progress_ < digits.size()) {
      cprint_char(static_cast<std::uint8_t>(5 + progress_), y, static_cast<std::uint8_t>(digits[progress_]));
      ++progress_;
    } else {
      progress_ = 0;
      progress2_ = 0;
      phase_ = 3;
    }
    return;
  }
  case 3: {
    peek_value_ = peek(param_);
    ++param_;
    progress_ = 0;
    phase_ = 4;
    return;
  }
  default: {
    const std::string digits = hex_string(peek_value_);
    const auto x = static_cast<std::uint8_t>(12 + progress2_ * 3 + progress_);
    if (x > 1 && x < 40) {
      cprint_char(x, y, static_cast<std::uint8_t>(digits[progress_]));
    }
    ++progress_;
    if (progress_ >= digits.size()) {
      progress_ = 0;
      ++progress2_;
      if (progress2_ >= 8) {
        progress2_ = 0;
        ++param2_;
        phase_ = 1;
      } else {
        phase_ = 3;
      }
    }
    return;
  }
  }
}

void Cat::step_move() {
  if (phase_ == 0) {
    progress2_ = static_cast<std::uint32_t>(op_c() - op_b()) + 1;
    phase_ = 1;
    return;
  }
  if (progress_ >= progress2_) {
    next_step();
    return;
  }
  if (phase_ == 1) {
    peek_value_ = peek(static_cast<std::uint16_t>(op_b() + progress_));
    phase_ = 2;
    return;
  }
  poke(static_cast<std::uint16_t>(param_ + progress_), peek_value_);
  ++progress_;
  phase_ = 1;
  if (progress_ >= progress2_) {
    next_step();
  }
}

void Cat::step_dir_page() {
  if (phase_ == 0) {
    // Find the first entry of the page in the text buffer: two strings for each entry before it.
    std::uint16_t at = 0;
    for (int skip = 0; skip < 2 * static_cast<int>(op_b()); ++skip) {
      while (at < text_length_ && text_[at] != '\0') {
        ++at;
      }
      if (at < text_length_) {
        ++at;
      }
    }
    param_ = at;
    param2_ = 0;
    phase_ = 1;
    return;
  }
  if (param_ >= text_length_ || param2_ >= 23) {
    next_step();
    return;
  }
  const auto y = static_cast<std::uint8_t>(2 + param2_);
  if (phase_ == 1) {
    progress2_ = param_;
    progress_ = 0;
    phase_ = 2;
  }
  if (phase_ == 2) {
    const auto* begin = text_.data() + progress2_;
    const std::size_t length = strnlen(begin, static_cast<std::size_t>(text_length_ - progress2_));
    while (progress_ < length) {
      const std::uint16_t x = static_cast<std::uint16_t>(3 + progress_);
      const std::size_t i = progress_;
      ++progress_;
      if (x < 40) {
        cprint_char(static_cast<std::uint8_t>(x), y, static_cast<std::uint8_t>(begin[i]));
        return;
      }
    }
    param_ = static_cast<std::uint16_t>(progress2_ + length + 1);
    progress_ = 0;
    phase_ = 3;
  }
  if (phase_ == 3) {
    const auto* begin = text_.data() + (param_ < text_length_ ? param_ : text_length_);
    const std::size_t length =
        param_ < text_length_ ? strnlen(begin, static_cast<std::size_t>(text_length_ - param_)) : 0;
    while (progress_ < length) {
      const std::uint16_t x = static_cast<std::uint16_t>(20 + progress_);
      const std::size_t i = progress_;
      ++progress_;
      if (x < 40) {
        cprint_char(static_cast<std::uint8_t>(x), y, static_cast<std::uint8_t>(begin[i]));
        return;
      }
    }
    param_ = static_cast<std::uint16_t>(param_ + length + 1);
    ++param2_;
    phase_ = 1;
  }
}

void Cat::step_wait_key() {
  if (key_head_ == key_tail_) {
    wait_ = kLoopPclk;
    return;
  }
  const std::uint8_t ascii = keys_[key_tail_];
  key_tail_ = static_cast<std::uint8_t>((key_tail_ + 1) % kKeyQueue);
  tone(kClick, 5);
  if (ascii == kEscape) {
    // To the status that ends the directory listing and the epilogue after it.
    step_index_ = step_count_ - 2;
    progress_ = 0;
    progress2_ = 0;
    phase_ = 0;
    param_ = 0;
    param2_ = 0;
    return;
  }
  next_step();
}

void Cat::step_run_cpu() {
  if (phase_ == 0) {
    machine_.cpu_arm_run();
    wait_ = 50 * kMsToPclk;
    phase_ = 1;
    return;
  }
  machine_.cpu_start();
  cpu_running_ = true;
  timer_attached_ = true;
  timer_countdown_ = kTimerPeriodPclk;
  next_step();
}

void Cat::step_stop_cpu() {
  if (phase_ == 0) {
    cpu_running_ = false;
    timer_attached_ = false;
    machine_.cpu_stop();
    wait_ = 50 * kMsToPclk;
    phase_ = 1;
    return;
  }
  next_step();
}

void Cat::step_reset_cpus() {
  if (phase_ == 0) {
    machine_.cpu_stop_both();
    wait_ = 200 * kMsToPclk;
    phase_ = 1;
    return;
  }
  next_step();
}

void Cat::step_no_card() {
  // SD.begin() failed: beep every 500 ms. A card that arrives later is taken, as a reset would have taken it.
  if (machine_.card_image() != nullptr) {
    next_step();
    return;
  }
  if (phase_ == 0) {
    tone(50, 150);
    wait_ = 500 * kMsToPclk;
    phase_ = 1;
    return;
  }
  phase_ = 0;
}

} // namespace vitrine::cerberus

namespace vitrine::cerberus {

// ---- messageHandler(): the CPU's requests through the inbox ------------------------------------------

void Cat::step_mailbox() {
  switch (phase_) {
  case 0:
    machine_.cpu_hold();
    cpu_running_ = false;
    phase_ = 1;
    return;
  case 1:
    flag_ = peek(kInboxFlag);
    if (!(flag_ > 0 && flag_ < 0x80)) {
      phase_ = 91; // nothing to do: the CPU just goes on, and the flag is left as it was
      return;
    }
    phase_ = 2;
    return;
  case 2:
    param_ = peek(kInboxData);
    phase_ = 3;
    return;
  case 3:
    param_ = static_cast<std::uint16_t>(param_ | peek(static_cast<std::uint16_t>(kInboxData + 1)) << 8);
    retval_ = 0;
    last_status_ = kStatusReady;
    switch (flag_) {
    case 0x01: phase_ = 10; break;  // blocking sound
    case 0x02: phase_ = 20; break;  // load
    case 0x03: phase_ = 30; break;  // save
    case 0x04: phase_ = 40; break;  // delete
    case 0x05: phase_ = 50; break;  // directory open
    case 0x06: phase_ = 55; break;  // directory next entry
    case 0x7E: phase_ = 10; break;  // sound that does not wait
    case 0x7F: phase_ = 95; break;  // reset
    default: phase_ = 90; break;    // an unknown request: the answer is 0, as the switch leaves retVal
    }
    return;
  // 0x01 and 0x7E: cmdSound(address, blocking)
  case 10:
    param2_ = peek(param_);
    phase_ = 11;
    return;
  case 11:
    param2_ = static_cast<std::uint16_t>(param2_ | peek(static_cast<std::uint16_t>(param_ + 1)) << 8);
    phase_ = 12;
    return;
  case 12:
    progress2_ = peek(static_cast<std::uint16_t>(param_ + 2));
    phase_ = 13;
    return;
  case 13: {
    progress2_ |= static_cast<std::uint32_t>(peek(static_cast<std::uint16_t>(param_ + 3))) << 8;
    const auto duration = static_cast<std::uint32_t>(progress2_ * 50);
    tone(param2_, duration);
    wait_ = flag_ == 0x01 ? static_cast<std::uint64_t>(duration) * kMsToPclk : 0;
    phase_ = 14;
    return;
  }
  case 14:
    retval_ = 0;
    phase_ = 90;
    return;
  // 0x02: cmdLoad
  case 20:
    param2_ = peek(param_);
    phase_ = 21;
    return;
  case 21:
    param2_ = static_cast<std::uint16_t>(param2_ | peek(static_cast<std::uint16_t>(param_ + 1)) << 8);
    phase_ = 22;
    return;
  case 22:
    progress2_ = peek(static_cast<std::uint16_t>(param_ + 2));
    phase_ = 23;
    return;
  case 23:
    progress2_ |= static_cast<std::uint32_t>(peek(static_cast<std::uint16_t>(param_ + 3))) << 8;
    progress_ = 0;
    phase_ = 24;
    return;
  case 24: {
    // peekString(address + 4, editLine, 38)
    const std::uint8_t c = peek(static_cast<std::uint16_t>(param_ + 4 + progress_));
    edit_line_[progress_] = static_cast<char>(c);
    if (c == 0 || progress_ == kEditLength - 1) {
      phase_ = 25;
    } else {
      ++progress_;
    }
    return;
  }
  case 25: {
    const std::string name(edit_name());
    if (name.empty()) {
      last_status_ = kStatusMissingOperand;
      progress2_ = 0;
      phase_ = 27;
      return;
    }
    devices::FatFile found;
    if (!find_file(name, found)) {
      last_status_ = kStatusNoFile;
      progress2_ = 0;
      phase_ = 27;
      return;
    }
    last_status_ = kStatusReady;
    file_path_ = name;
    file_ = std::make_unique<FatFile>(std::move(found));
    progress_ = 0;
    phase_ = 26;
    return;
  }
  case 26: {
    if (progress_ >= file_size()) {
      progress2_ = progress_;
      phase_ = 27;
      return;
    }
    const auto address = static_cast<std::uint16_t>(param2_ + progress_);
    if (progress_ > 0 && address == 0) {
      progress2_ = progress_;
      phase_ = 27;
      return;
    }
    const std::uint8_t byte = read_file_byte(progress_);
    ++progress_;
    poke(address, byte);
    if (address == 0xFFFF) {
      progress2_ = progress_;
      phase_ = 27;
    }
    return;
  }
  // The 2100's CAT puts how many bytes it read into the request's length word at address + 2; the 6502 BASIC
  // computes the end of its program from it (the merged cat.ino in the reference tree leaves it; one-headed-dog has
  // the write-back). Two more accesses.
  case 27:
    poke(static_cast<std::uint16_t>(param_ + 2), static_cast<std::uint8_t>(progress2_ & 0xFF));
    phase_ = 28;
    return;
  case 28:
    poke(static_cast<std::uint16_t>(param_ + 3), static_cast<std::uint8_t>((progress2_ >> 8) & 0xFF));
    phase_ = 80;
    return;
  // 0x03: cmdSave
  case 30:
    param2_ = peek(param_);
    phase_ = 31;
    return;
  case 31:
    param2_ = static_cast<std::uint16_t>(param2_ | peek(static_cast<std::uint16_t>(param_ + 1)) << 8);
    phase_ = 32;
    return;
  case 32:
    progress2_ = peek(static_cast<std::uint16_t>(param_ + 2));
    phase_ = 33;
    return;
  case 33:
    progress2_ |= static_cast<std::uint32_t>(peek(static_cast<std::uint16_t>(param_ + 3))) << 8;
    progress_ = 0;
    phase_ = 34;
    return;
  case 34: {
    const std::uint8_t c = peek(static_cast<std::uint16_t>(param_ + 4 + progress_));
    edit_line_[progress_] = static_cast<char>(c);
    if (c == 0 || progress_ == kEditLength - 1) {
      phase_ = 35;
    } else {
      ++progress_;
    }
    return;
  }
  case 35: {
    // startAddr + length - 1 in unsigned int: sixteen bits on the ATmega
    const auto start = static_cast<std::uint16_t>(param2_);
    const auto end = static_cast<std::uint16_t>(start + static_cast<std::uint16_t>(progress2_) - 1);
    const std::string name(edit_name());
    if (end < start) {
      last_status_ = kStatusAddressError;
      phase_ = 80;
      return;
    }
    if (name.empty()) {
      last_status_ = kStatusMissingOperand;
      phase_ = 80;
      return;
    }
    static_cast<void>(open_volume());
    if (!volume_ || !volume_->good()) {
      last_status_ = kStatusCannotOpen;
      phase_ = 80;
      return;
    }
    if (volume_->find(name).has_value()) {
      last_status_ = kStatusFileExists;
      phase_ = 80;
      return;
    }
    devices::FatFile made;
    if (volume_->create(name, kNow, made) != FatResult::kDone) {
      last_status_ = kStatusCannotOpen;
      phase_ = 80;
      return;
    }
    last_status_ = kStatusReady;
    file_path_ = name;
    file_ = std::make_unique<FatFile>(std::move(made));
    progress_ = 0;
    progress2_ = static_cast<std::uint32_t>(end - start) + 1;
    phase_ = 36;
    return;
  }
  case 36: {
    if (progress_ >= progress2_) {
      phase_ = 80;
      return;
    }
    const std::uint8_t byte = peek(static_cast<std::uint16_t>(param2_ + progress_));
    write_file_byte(progress_, byte);
    ++progress_;
    if (progress_ >= progress2_) {
      phase_ = 80;
    }
    return;
  }
  // 0x04: cmdDelFile
  case 40:
    progress_ = 0;
    phase_ = 41;
    return;
  case 41: {
    const std::uint8_t c = peek(static_cast<std::uint16_t>(param_ + progress_));
    edit_line_[progress_] = static_cast<char>(c);
    if (c == 0 || progress_ == kEditLength - 1) {
      phase_ = 42;
    } else {
      ++progress_;
    }
    return;
  }
  case 42: {
    const std::string name(edit_name());
    last_status_ = kStatusNoFile;
    if (!name.empty()) {
      devices::FatFile found;
      if (find_file(name, found)) {
        last_status_ = volume_->remove(name) == FatResult::kDone ? kStatusReady : kStatusNoFile;
      }
    }
    phase_ = 80;
    return;
  }
  // 0x05: cmdCatOpen
  case 50:
    dir_index_ = 0;
    last_status_ = kStatusReady;
    retval_ = 0;
    phase_ = 90;
    return;
  // 0x06: cmdCatEntry
  case 55: {
    text_length_ = 0;
    std::optional<FatFile> entry;
    if (open_volume()) {
      if (const auto listing = volume_->list("")) {
        if (dir_index_ < listing->size()) {
          entry = (*listing)[dir_index_];
          ++dir_index_;
        }
      }
    }
    if (!entry) {
      last_status_ = kStatusEof;
      phase_ = 80;
      return;
    }
    progress2_ = entry->size;
    const std::uint16_t offset = append_text(entry->name);
    string_length_ = static_cast<std::uint8_t>(text_length_ - offset);
    progress_ = 0;
    phase_ = 56;
    return;
  }
  case 56:
    poke(static_cast<std::uint16_t>(param_ + progress_),
         static_cast<std::uint8_t>((progress2_ >> (8 * progress_)) & 0xFF));
    ++progress_;
    if (progress_ == 4) {
      progress_ = 0;
      phase_ = 57;
    }
    return;
  case 57:
    if (progress_ < string_length_) {
      poke(static_cast<std::uint16_t>(param_ + 4 + progress_), static_cast<std::uint8_t>(text_[progress_]));
      ++progress_;
    } else {
      poke(static_cast<std::uint16_t>(param_ + 4 + progress_), 0);
      last_status_ = kStatusReady;
      phase_ = 80;
    }
    return;
  // The end of a file command: the status the CPU gets is 0 or the code with 0x80 set.
  case 80:
    retval_ = last_status_ == kStatusReady ? 0 : static_cast<std::uint8_t>(last_status_ + 0x80);
    phase_ = 90;
    return;
  case 90:
    poke(kInboxFlag, retval_);
    phase_ = 91;
    return;
  case 91:
    machine_.cpu_go();
    cpu_running_ = true;
    next_step();
    return;
  case 95:
    // cerberus.reset(): CAT starts again; the two CPUs and the memory are left as they are.
    machine_.cpu_stop_both();
    cpu_running_ = false;
    timer_attached_ = false;
    interrupt_flag_ = false;
    key_head_ = 0;
    key_tail_ = 0;
    start_boot();
    return;
  default:
    phase_ = 90;
    return;
  }
}

// ---- the card ------------------------------------------------------------------------------------------

bool Cat::open_volume() {
  if (card_ == nullptr) {
    volume_.reset();
    return false;
  }
  if (!volume_) {
    volume_ = std::make_unique<FatVolume>(*card_);
  }
  return volume_->good();
}

bool Cat::find_file(const std::string& name, devices::FatFile& file) {
  if (!open_volume()) {
    return false;
  }
  const auto found = volume_->find(name);
  if (!found || found->folder()) {
    return false;
  }
  file = *found;
  return true;
}

bool Cat::ensure_file() {
  if (file_) {
    return true;
  }
  if (file_path_.empty()) {
    return false;
  }
  devices::FatFile found;
  if (!find_file(file_path_, found)) {
    return false;
  }
  file_ = std::make_unique<FatFile>(std::move(found));
  return true;
}

std::uint8_t Cat::read_file_byte(std::uint32_t offset) {
  std::uint8_t byte = 0;
  if (ensure_file()) {
    std::span<std::uint8_t> one(&byte, 1);
    volume_->read(*file_, offset, one);
  }
  return byte;
}

std::uint32_t Cat::file_size() {
  return ensure_file() ? file_->size : 0;
}

void Cat::write_file_byte(std::uint32_t offset, std::uint8_t value) {
  if (!ensure_file()) {
    return;
  }
  const std::span<const std::uint8_t> one(&value, 1);
  volume_->write(*file_, offset, one, kNow);
}

} // namespace vitrine::cerberus
