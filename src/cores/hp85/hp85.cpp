// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/mame/hp/hp80.cpp (the memory map, the interrupt priorities and vectors, the keyboard's
// matrix and codes, the timers with their test mode, and the CRT controller's registers and memory)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as a machine of Vitrine's.

// Hewlett-Packard's HP-85 (1980), the first of the Series 80: HP's own Capricorn processor at 613 kHz, a BASIC of 32K
// in ROM, 16K of RAM, a 5-inch tube of 32 by 16 characters or 256 by 192 dots, a drive for DC100 tape cartridges, a
// thermal printer and a drawer for six more ROMs, all in one case.
//
//   0000-5FFF  the system ROM
//   6000-7FFF  the ROM that RSELEC names: 0 is the system's fourth part, another number a ROM in the drawer
//   8000-BFFF  RAM
//   C000-FEFF  16K more with the 82903A memory module
//   FF00       GINTEN: any write lets interrupts through; FF01 GINTDS stops them
//   FF02       KEYSTS  read: bit 0 key interrupts on, bit 1 a key is down, bit 3 Shift, bit 7 interrupts let through
//                      write: bit 0 key interrupts on, bit 1 off, bit 5 the speaker's level, bit 6 the 1.2 kHz tone
//   FF03       KEYCOD  read: the key's code; write 1: the code is taken, the next key may come
//   FF04/FF05  CRTSAD, CRTBAD: where in its memory the picture starts, and where the next byte goes (two bytes each)
//   FF06       CRTSTS  read: bit 0 the byte asked for is there, bit 1 the picture is being drawn, bit 7 busy
//              CRTCTL  write: bit 0 read a byte, bit 1 wipe the picture out, bit 2 power the tube down, bit 7 graphics
//   FF07       CRTDAT  a byte of the picture's memory, at CRTBAD
//   FF08/FF09  the tape unit (devices::Hp1ma6)
//   FF0A       CLKSTS: the four timers' interrupts and commands; FF0B CLKDAT: a timer's four bytes of BCD
//   FF0C-FF0F  the printer (printer.h)
//   FF18       RSELEC: the ROM at 6000
//   FF40       INTRSC: the I/O modules' interrupts
//
// The picture's memory is the CRT controller's own (1MA5), 16K nibbles that the processor reaches a byte at a time
// through CRTBAD and CRTDAT, and only while the picture isn't being drawn: a byte asked for in the middle of the
// picture is moved when the frame's last line is done. Addresses count nibbles. The text is the first 4K nibbles, 64
// lines of 32 characters of which sixteen show from CRTSAD on; the graphics are the rest.
//
// See docs/hp85.md.

#include "cores/hp85/hp85.h"

#include "cores/hp85/printer.h"
#include "cores/hp85/tape_slot.h"
#include "cores/shared/amigo_disk_slot.h"
#include "cores/shared/automatic_tape.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/capricorn_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/capricorn/capricorn.h"
#include "devices/io/hp82937/hp82937.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/drives/hp_amigo/amigo_drive.h"
#include "devices/storage/tape/hp1ma6/hp1ma6.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// The crystal is 9.808 MHz. The processor has a sixteenth of it; the picture's dots are half of it, 312 to a line
// and 256 lines to a frame, of which 192 show.
constexpr int kClockHz = 613'000;
constexpr int kFrameCycles = 312 * 256 / 8;
constexpr int kPictureCycles = 312 * 192 / 8;
constexpr int kTimerCycles = kClockHz / 1000;                // the timers count milliseconds
constexpr int kTimerBusyCycles = kClockHz * 128 / 1'000'000; // and can't be read for 128 microseconds as they do
constexpr int kVideoAccessCycles = 6;                        // 96 of the crystal's cycles to move a byte of the picture
constexpr int kToneHalfPeriod = 256;                         // the tone is the clock divided by 512

constexpr std::size_t kSystemSize = 0x6000;
constexpr std::size_t kBankSize = 0x2000;
constexpr std::size_t kRamSize = 0x8000; // with the module; 16K without
constexpr std::size_t kVideoSize = 0x2000;
constexpr std::size_t kCharactersSize = 0x400;
constexpr std::uint16_t kBanked = 0x6000;
constexpr std::uint16_t kRam = 0x8000;
constexpr std::uint16_t kRamEnd16 = 0xC000;
constexpr std::uint16_t kPorts = 0xFF00;
constexpr std::size_t kDrawerRoms = 6;
constexpr std::size_t kHpibRomSize = 0x800;
constexpr std::uint8_t kDiskUnitAddress = 0; // ":D700": select code 7, HP-IB address 0, drive 0

constexpr int kWidth = 256;
constexpr int kHeight = 192;
constexpr int kColumns = 32;
constexpr int kLines = 16;
constexpr int kCellHeight = 12;
constexpr unsigned kTextMask = 0x7FF;      // the text's bytes
constexpr unsigned kGraphicsMask = 0x1FFF; // the whole memory, for the dots
constexpr std::uint32_t kDark = 0xFF0A0C0Du;
constexpr std::uint32_t kLit = 0xFFE6F0F4u; // a white tube

// ---- the HP-86B ----
// Its crystal is 12.26 MHz, twenty times the processor's clock, and is the dot clock of the monitor: 784 dots to a
// line of which 640 show, 261 lines of which 240 do.
constexpr int kDotsACycle = 20;
constexpr int kLineDots86 = 784;
constexpr int kWidth86 = 640;
constexpr int kHeight86 = 240;
constexpr int kFrameCycles86 = kLineDots86 * 261 / kDotsACycle;
constexpr int kPictureCycles86 = kLineDots86 * kHeight86 / kDotsACycle;
constexpr int kVideoAccessCycles86 = 2;     // 24 of the crystal's cycles
constexpr std::size_t kRamSize85b = 0x10000; // the HP-85B: 32K as the HP-85 with its module, and 32K behind them
constexpr std::size_t kRamSize86 = 0x20000; // 128K, of which the processor sees 32K itself
constexpr std::size_t kVideoSize86 = 0x4000;
constexpr std::size_t kCharactersSize86 = 0x500; // ten rows for each of 128
constexpr int kColumns86 = 80;
constexpr int kCharacterRows86 = 10;
constexpr std::uint16_t kAlphaNormalEnd = 0x10E0; // where the text wraps: 54 lines
constexpr std::uint16_t kAlphaAllEnd = 0x3FC0;    // or 204, when the graphics' memory is text as well
constexpr std::uint16_t kGraphicsStart86 = 0x10E0;
constexpr std::uint32_t kLit86 = 0xFF30F060u; // the 82913A monitor's green
constexpr std::uint8_t kRomGraphics = 0x01;   // the ROMs that are built in beside ROM 0
constexpr std::uint8_t kRomMassStorage = 0xD0;
constexpr std::uint8_t kRomElectronicDisk = 0xD1;

// Of its CRTSTS (FFC2), which is read and written.
constexpr std::uint8_t kCrt86Busy = 0x01;
constexpr std::uint8_t kCrt86Blank = 0x06; // either bit darkens the picture
constexpr std::uint8_t kCrt86Lines24 = 0x08;
constexpr std::uint8_t kCrt86Blanking = 0x10;
constexpr std::uint8_t kCrt86Inverse = 0x20;
constexpr std::uint8_t kCrt86All = 0x40; // ALPHA ALL, GRAPH ALL
constexpr std::uint8_t kCrt86Graphics = 0x80;

// The extended memory controller's states: an address read from one of its registers arms it, and the burst after
// that goes through the pointer.
enum EmcState : std::uint8_t { kEmcIdle, kEmcArmed, kEmcThrough };

// The ports, by the low byte of their address.
enum PortAddress : std::uint8_t {
  kGinten = 0x00,
  kGintds = 0x01,
  kKeysts = 0x02,
  kKeycod = 0x03,
  kCrtsad = 0x04,
  kCrtbad = 0x05,
  kCrtsts = 0x06,
  kCrtdat = 0x07,
  kTapsts = 0x08,
  kTapdat = 0x09,
  kClksts = 0x0A,
  kClkdat = 0x0B,
  kPrtlen = 0x0C,
  kPrchar = 0x0D,
  kPrtsts = 0x0E,
  kPrtdat = 0x0F,
  kRselec = 0x18,
  kIntrsc = 0x40,
  kHpibStatus = 0x58, // the HP-IB interface at select code 7: its translator's two registers
  kHpibData = 0x59,
  // the HP-86B's own
  kCrt86First = 0xC0,
  kCrtsad86 = 0xC0,
  kCrtbad86 = 0xC1,
  kCrtsts86 = 0xC2,
  kCrtdat86 = 0xC3,
  kRulite = 0xC4,
  kEmcFirst = 0xC8, // PTR1, PTR1-, PTR1+, PTR1-+, and the same of PTR2
  kEmcLast = 0xCF,
};

// Of CRTSTS and CRTCTL.
constexpr std::uint8_t kCrtReady = 0x01;
constexpr std::uint8_t kCrtDisplay = 0x02;
constexpr std::uint8_t kCrtBusy = 0x80;
constexpr std::uint8_t kCrtReadRequest = 0x01;
constexpr std::uint8_t kCrtWipeOut = 0x02;
constexpr std::uint8_t kCrtPowerDown = 0x04;
constexpr std::uint8_t kCrtGraphics = 0x80;

// The interrupts, the most urgent first, and the addresses of their vectors.
enum InterruptLine : unsigned {
  kKeyInterrupt = 0,
  kTimer0Interrupt = 2,
  kModule0Interrupt = 6,
  kInterrupts = 10,
};
constexpr unsigned kTimers = 4;
constexpr unsigned kModules = 4;
constexpr std::array<std::uint8_t, kInterrupts + 1> kVectors{0x04, 0x12, 0x08, 0x0A, 0x0C, 0x0E,
                                                             0x10, 0x10, 0x10, 0x10, 0x00};

constexpr int kKeyRows = 10;
constexpr int kKeyColumns = 8;
constexpr std::uint8_t kNoCode = 0xFF;

// What the keyboard chip sends for each key, alone and with Shift. The index is the row times eight and the column.
constexpr std::array<std::array<std::uint8_t, 2>, kKeyRows * kKeyColumns> kKeyCodes{{
    {0xA2, 0xAC}, {0xA1, 0xA5}, {0x83, 0x87}, {0x82, 0x86}, {0x81, 0x85}, {0x80, 0x84}, {0x96, 0x60}, {0xFF, 0xFF},
    {0x38, 0x2A}, {0x37, 0x26}, {0x36, 0x5E}, {0x35, 0x25}, {0x34, 0x24}, {0x33, 0x23}, {0x32, 0x40}, {0x31, 0x21},
    {0x49, 0x69}, {0x55, 0x75}, {0x59, 0x79}, {0x54, 0x74}, {0x52, 0x72}, {0x45, 0x65}, {0x57, 0x77}, {0x51, 0x71},
    {0x4B, 0x6B}, {0x4A, 0x6A}, {0x48, 0x68}, {0x47, 0x67}, {0x46, 0x66}, {0x44, 0x64}, {0x53, 0x73}, {0x41, 0x61},
    {0x4D, 0x6D}, {0x4E, 0x6E}, {0x42, 0x62}, {0x56, 0x76}, {0x43, 0x63}, {0x58, 0x78}, {0x5A, 0x7A}, {0x20, 0x20},
    {0x2C, 0x3C}, {0x2E, 0x3E}, {0x2F, 0x3F}, {0x8E, 0x90}, {0x8D, 0x8D}, {0x2B, 0x7F}, {0x2D, 0x7D}, {0x2A, 0x7E},
    {0x4C, 0x6C}, {0x3B, 0x3A}, {0x27, 0x22}, {0x9A, 0x9A}, {0x94, 0x95}, {0xFF, 0xFF}, {0x2A, 0x7E}, {0x2F, 0x7B},
    {0x4F, 0x6F}, {0x50, 0x70}, {0x28, 0x5B}, {0x29, 0x5D}, {0x8F, 0xAD}, {0xA0, 0x92}, {0x29, 0x8C}, {0xFF, 0xFF},
    {0x39, 0x28}, {0x30, 0x29}, {0x2D, 0x5F}, {0x3D, 0x2B}, {0x5C, 0x7C}, {0x99, 0x9B}, {0x28, 0x8B}, {0x5E, 0xA6},
    {0x9C, 0x93}, {0x9D, 0x89}, {0xA3, 0xA3}, {0xA4, 0xA8}, {0x9F, 0x9E}, {0xAA, 0x88}, {0xA9, 0x91}, {0x8A, 0x8A},
}};

// ---- the keys, each on its row and column of the matrix ----

MatrixKey key(const char* control, const char* label, const char* shifted, int row, int column, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = shifted;
  made.line = row;
  made.bit = column;
  made.host = host;
  made.width = width;
  made.look = look;
  return made;
}
MatrixKey gap(float width) {
  MatrixKey made;
  made.width = width;
  return made;
}

// The typewriter keys on the left and the number pad on the right, whose digits, point and comma are wired to the
// same contacts as the typewriter's; above them the keys under the screen and the editing and tape keys.
std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kGrey = MatrixKey::kModifier;
  constexpr auto kPad = MatrixKey::kAccent;
  return {
      {{key("Key K1", "k1", "k5", 0, 5, "F1"), key("Key K2", "k2", "k6", 0, 4, "F2"),
        key("Key K3", "k3", "k7", 0, 3, "F3"), key("Key K4", "k4", "k8", 0, 2, "F4"),
        key("Key Key Label", "KEY LABEL", "", 0, 6, "F8", 1.5f, kGrey), gap(0.5f),
        key("Key Roll", "ROLL", "", 9, 4, "Page Down", 1.0f, kGrey),
        key("Key Left", "←", "GRAPH", 9, 0, "Left", 1.0f, kGrey),
        key("Key Right", "→", "COPY", 9, 1, "Right", 1.0f, kGrey), key("Key Up", "↑", "HOME", 0, 1, "Up", 1.0f, kGrey),
        key("Key Down", "↓", "AUTO", 0, 0, "Down", 1.0f, kGrey), gap(0.5f),
        key("Key Rpl", "RPL", "INS", 9, 2, "Insert", 1.0f, kGrey),
        key("Key Del Char", "-CHAR", "DEL", 9, 3, "Delete", 1.0f, kGrey),
        key("Key Del Line", "-LINE", "CLEAR", 7, 5, "End", 1.0f, kGrey), gap(0.5f),
        key("Key Load", "LOAD", "REW", 9, 5, "F9", 1.0f, kGrey),
        key("Key Store", "STORE", "TEST", 9, 6, "F10", 1.0f, kGrey),
        key("Key Paper Advance", "PAPER ADV", "", 9, 7, "Page Up", 1.5f, kGrey)},
       0.0f},
      {{key("Key 1", "1", "!", 1, 7, "1"), key("Key 2", "2", "@", 1, 6, "2"), key("Key 3", "3", "#", 1, 5, "3"),
        key("Key 4", "4", "$", 1, 4, "4"), key("Key 5", "5", "%", 1, 3, "5"), key("Key 6", "6", "^", 1, 2, "6"),
        key("Key 7", "7", "&", 1, 1, "7"), key("Key 8", "8", "*", 1, 0, "8"), key("Key 9", "9", "(", 8, 0, "9"),
        key("Key 0", "0", ")", 8, 1, "0"), key("Key -", "-", "_", 8, 2, "-"), key("Key =", "=", "+", 8, 3, "="),
        key("Key \\", "\\", "|", 8, 4, "\\"), key("Key Backspace", "BACK SPACE", "", 8, 5, "Backspace", 1.5f, kGrey),
        gap(0.5f), key("Keypad (", "(", "RESET", 8, 6, "`", 1.0f, kPad),
        key("Keypad )", ")", "INIT", 7, 6, "#", 1.0f, kPad),
        key("Keypad ^", "^", "RESLT", 8, 7, "Keypad Enter", 1.0f, kPad),
        key("Keypad /", "/", "", 6, 7, "Keypad /", 1.0f, kPad)},
       0.0f},
      {{key("Key Ctrl", "CTRL", "", -1, 0, "Left Ctrl", 1.5f, kGrey), key("Key Q", "Q", "", 2, 7, "Q"),
        key("Key W", "W", "", 2, 6, "W"), key("Key E", "E", "", 2, 5, "E"), key("Key R", "R", "", 2, 4, "R"),
        key("Key T", "T", "", 2, 3, "T"), key("Key Y", "Y", "", 2, 2, "Y"), key("Key U", "U", "", 2, 1, "U"),
        key("Key I", "I", "", 2, 0, "I"), key("Key O", "O", "", 7, 0, "O"), key("Key P", "P", "", 7, 1, "P"),
        key("Key (", "(", "[", 7, 2, "["), key("Key )", ")", "]", 7, 3, "]"), gap(1.5f),
        key("Key 7", "7", "", 1, 1, ""), key("Key 8", "8", "", 1, 0, ""), key("Key 9", "9", "", 8, 0, ""),
        key("Keypad *", "*", "", 5, 7, "Keypad *", 1.0f, kPad)},
       0.0f},
      {{key("Key Caps Lock", "CAPS LOCK", "", -1, 1, "Caps Lock", 1.75f, kGrey), key("Key A", "A", "", 3, 7, "A"),
        key("Key S", "S", "", 3, 6, "S"), key("Key D", "D", "", 3, 5, "D"), key("Key F", "F", "", 3, 4, "F"),
        key("Key G", "G", "", 3, 3, "G"), key("Key H", "H", "", 3, 2, "H"), key("Key J", "J", "", 3, 1, "J"),
        key("Key K", "K", "", 3, 0, "K"), key("Key L", "L", "", 6, 0, "L"), key("Key ;", ";", ":", 6, 1, ";"),
        key("Key '", "'", "\"", 6, 2, "'"), key("Key Enter", "END LINE", "", 6, 3, "Return", 1.75f, kGrey), gap(0.5f),
        key("Key 4", "4", "", 1, 4, ""), key("Key 5", "5", "", 1, 3, ""), key("Key 6", "6", "", 1, 2, ""),
        key("Keypad -", "-", "", 5, 6, "Keypad -", 1.0f, kPad)},
       0.0f},
      {{key("Key Shift", "SHIFT", "", -1, 2, "Left Shift, Right Shift", 2.25f, MatrixKey::kShift),
        key("Key Z", "Z", "", 4, 6, "Z"), key("Key X", "X", "", 4, 5, "X"), key("Key C", "C", "", 4, 4, "C"),
        key("Key V", "V", "", 4, 3, "V"), key("Key B", "B", "", 4, 2, "B"), key("Key N", "N", "", 4, 1, "N"),
        key("Key M", "M", "", 4, 0, "M"), key("Key ,", ",", "<", 5, 0, ","), key("Key .", ".", ">", 5, 1, "."),
        key("Key /", "/", "?", 5, 2, "/"), key("Key Shift", "SHIFT", "", -1, 2, "", 2.25f, MatrixKey::kShift),
        gap(0.5f), key("Key 1", "1", "", 1, 7, ""), key("Key 2", "2", "", 1, 6, ""), key("Key 3", "3", "", 1, 5, ""),
        key("Keypad +", "+", "", 5, 5, "Keypad +", 1.0f, kPad)},
       0.0f},
      {{key("Key Pause", "PAUSE", "STEP", 5, 3, "Pause", 1.5f, kGrey),
        key("Key Run", "RUN", "", 5, 4, "F11", 1.5f, kGrey), key("Key Space", "", "", 4, 7, "Space", 7.0f),
        key("Key Cont", "CONT", "SCRATCH", 7, 4, "F12", 1.5f, kGrey),
        key("Key List", "LIST", "P LST", 6, 4, "Home", 1.5f, kGrey), gap(1.5f), key("Key 0", "0", "", 8, 1, ""),
        key("Key ,", ",", "", 5, 0, ""), key("Key .", ".", "", 5, 1, "")},
       0.0f},
  };
}

// The HP-86B's keys: the same contacts and codes, other caps on some. Seven keys under the screen, and the cursor
// keys where the HP-85 has its tape keys.
std::vector<MatrixRow> keyboard_rows86() {
  constexpr auto kGrey = MatrixKey::kModifier;
  constexpr auto kPad = MatrixKey::kAccent;
  std::vector<MatrixRow> rows = keyboard_rows();
  rows[0] = {{key("Key K1", "k1", "k8", 0, 5, "F1"), key("Key K2", "k2", "k9", 0, 4, "F2"),
              key("Key K3", "k3", "k10", 0, 3, "F3"), key("Key K4", "k4", "k11", 0, 2, "F4"),
              key("Key K5", "k5", "k12", 0, 1, "F5"), key("Key K6", "k6", "k13", 0, 0, "F6"),
              key("Key K7", "k7", "k14", 9, 0, "F7"), key("Key Key Label", "KEY LABEL", "", 0, 6, "F8", 1.5f, kGrey),
              gap(0.5f), key("Key Roll", "ROLL", "", 9, 6, "Page Down", 1.0f, kGrey),
              key("Key Left", "←", "I/R", 9, 4, "Left", 1.0f, kGrey),
              key("Key Right", "→", "-CHAR", 9, 5, "Right", 1.0f, kGrey),
              key("Key Up", "↑", "HOME", 9, 2, "Up", 1.0f, kGrey),
              key("Key Down", "↓", "A/G", 9, 3, "Down", 1.0f, kGrey),
              key("Key Del Line", "-LINE", "CLEAR", 9, 1, "End", 1.0f, kGrey)},
             0.0f};
  // the number pad's * is on another contact, and E takes the place below it
  for (MatrixRow& row : rows) {
    for (MatrixKey& one : row.keys) {
      if (std::string_view(one.control) == "Keypad *") {
        one.line = 6;
        one.bit = 6;
      } else if (std::string_view(one.control) == "Key Cont") {
        one.shifted = "TR/NORM";
      }
    }
  }
  rows[5].keys.push_back(key("Keypad E", "E", "TEST", 7, 5, "Tab", 1.0f, kPad));
  return rows;
}

struct Roms {
  std::array<std::uint8_t, kSystemSize> system{};
  std::array<std::uint8_t, kBankSize> bank0{};
  std::array<std::uint8_t, kBankSize> graphics{}; // the HP-86B's three built-in ROMs
  std::array<std::uint8_t, kBankSize> mass_storage{};
  std::array<std::uint8_t, kBankSize> electronic_disk{};
  std::vector<std::uint8_t> characters;
  std::array<std::uint8_t, kCharactersSize> printer_characters{};
  std::array<std::uint8_t, kHpibRomSize> hpib{}; // the interface's 8049
};

// The HP-87XM is an HP-86B with its screen in the case: the same ROMs, memory and ports.
[[nodiscard]] bool is_87(const SettingsValues& sync) { return sync.get_string("model") == "hp87xm"; }
[[nodiscard]] bool is_86(const SettingsValues& sync) { return sync.get_string("model") == "hp86b" || is_87(sync); }
[[nodiscard]] bool is_85b(const SettingsValues& sync) { return sync.get_string("model") == "hp85b"; }
[[nodiscard]] const char* model_name(const SettingsValues& sync) {
  return is_87(sync) ? "HP-87XM" : is_86(sync) ? "HP-86B" : is_85b(sync) ? "HP-85B" : "HP-85";
}
[[nodiscard]] std::size_t ram_size(const SettingsValues& sync) {
  return is_86(sync) ? kRamSize86 : is_85b(sync) ? kRamSize85b : kRamSize;
}
// The HP-86B has the HP-IB interface built in; the HP-85 takes it as a module.
[[nodiscard]] bool has_hpib(const SettingsValues& sync) { return is_86(sync) || sync.get_string("hpib") == "82937"; }

Roms load_roms(const CoreCreateParams& params) {
  const bool hp86 = is_86(params.sync_settings);
  const bool hp85b = is_85b(params.sync_settings);
  const auto take = [&](const char* id, std::span<std::uint8_t> into) {
    const auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data || data->size() != into.size()) {
      throw std::runtime_error(std::string("The ") + model_name(params.sync_settings) + " needs its ROMs (" + id +
                               "): see the firmware manager.");
    }
    std::copy(data->begin(), data->end(), into.begin());
  };
  Roms roms;
  roms.characters.resize(hp86 ? kCharactersSize86 : kCharactersSize);
  const auto system = std::span(roms.system);
  if (hp85b) {
    take("hp85b.sys", system);
    take("hp85b.rom000", roms.bank0);
    take("hp85b.rom320", roms.mass_storage);
    take("hp85b.rom321", roms.electronic_disk);
  } else {
    take(hp86 ? "hp86b.sys1" : "hp85.sys1", system.subspan(0x0000, kBankSize));
    take(hp86 ? "hp86b.sys2" : "hp85.sys2", system.subspan(0x2000, kBankSize));
    take(hp86 ? "hp86b.sys3" : "hp85.sys3", system.subspan(0x4000, kBankSize));
    take(hp86 ? "hp86b.rom000" : "hp85.rom000", roms.bank0);
  }
  take(hp86 ? "hp86b.chargen" : "hp85.chargen", roms.characters);
  if (hp86) {
    take("hp86b.rom001", roms.graphics);
    take("hp86b.rom320", roms.mass_storage);
    take("hp86b.rom321", roms.electronic_disk);
  } else {
    take("hp85.printer_chargen", roms.printer_characters);
  }
  if (has_hpib(params.sync_settings)) {
    take("hp85.hpib", roms.hpib);
  }
  return roms;
}

// A ROM for the drawer says which it is in its first byte, and the same inverted in its second.
void check_drawer_rom(std::span<const std::uint8_t> image, const std::string& name) {
  if (image.size() != kBankSize || image[0] == 0 || image[1] != static_cast<std::uint8_t>(~image[0])) {
    throw std::runtime_error(name + " is not a Series 80 ROM for the drawer (8K, with its number in the first byte)");
  }
}

MediaSlot disk_slot(const std::string& number) {
  return {"disk" + number, "Disk drive " + number, AmigoDiskSlot::floppy_extensions()};
}

class Hp85 final : public MachineBase, private OnScreenKeyboard, private DriveLight {
  using Cpu = devices::Capricorn<Hp85>;
  friend Cpu;

public:
  explicit Hp85(const CoreCreateParams& params)
      : MachineBase(model_name(params.sync_settings), kClockHz,
                    is_86(params.sync_settings) ? kFrameCycles86 : kFrameCycles),
        is86_(is_86(params.sync_settings)), has_emc_(is86_ || is_85b(params.sync_settings)),
        has_hpib_(has_hpib(params.sync_settings)),
        ram_end_(has_emc_ || params.sync_settings.get_string("memory") == "32" ? kPorts : kRamEnd16),
        roms_(load_roms(params)), ram_(ram_size(params.sync_settings), 0), video_(is86_ ? kVideoSize86 : kVideoSize, 0),
        cpu_(*this), keyboard_(controller_, is86_ ? keyboard_rows86() : keyboard_rows()), tape_(kClockHz),
        tape_slot_(tape_), disk_unit_(kDiskUnitAddress), hpib_(roms_.hpib, disk_unit_, kClockHz),
        disk_slot1_(disk_unit_, 0, disk_slot("1")), disk_slot2_(disk_unit_, 1, disk_slot("2")),
        printer_(roms_.printer_characters, kClockHz),
        framebuffer_(static_cast<std::size_t>(is86_ ? kWidth86 * kHeight86 : kWidth * kHeight), kDark),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        screen_text_(*this), shift_key_(keyboard_.key_index("Key Shift")), ctrl_key_(keyboard_.key_index("Key Ctrl")),
        caps_key_(keyboard_.key_index("Key Caps Lock")) {
    add_power_buttons();
    number_roms();
    if (!is86_) {
      bay_.attach(tape_slot_);
    }
    for (std::size_t place = 0; place < kDrawerRoms; ++place) {
      const std::string number = std::to_string(place + 1);
      drawer_slots_.push_back(std::make_unique<ImageSlot>(
          MediaSlot{"rom" + number, "ROM drawer " + number, {"bin", "rom"}}, check_drawer_rom,
          [this, place](std::span<const std::uint8_t> image, const std::string&, bool restored) {
            fit_rom(place, image, restored);
          }));
      bay_.attach(*drawer_slots_.back());
    }

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(screen_text_);
    add_domain(system_domain_);
    if (has_hpib_) {
      bay_.attach(disk_slot1_);
      bay_.attach(disk_slot2_);
      add_domain(hpib_log_);
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    if (!is86_ || has_hpib_) {
      offer<DriveLight>(*this);
    }
    if (!is86_) {
      offer<TapeDeckStatus>(deck_);
      offer<emu::Printer>(printer_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    printer_.begin_frame();
    render_ = flags.render_video;
    in_blanking_ = false;
    if (is86_) {
      crt_status_ &= static_cast<std::uint8_t>(~kCrt86Blanking);
    } else {
      crt_status_ |= kCrtDisplay;
    }
    scan_keys();
    while (frame_cycle_ < frame_cycles_) {
      const int cycles = reset_held_ || halted_ ? 2 : cpu_.step();
      advance_clock(cycles);
      run_parts(cycles);
    }
    tape_slot_.note_changes();
    disk_light_ = disk_unit_.transfers() != disk_transfers_;
    disk_transfers_ = disk_unit_.transfers();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    if (is86_) {
      return {framebuffer_.data(), kWidth86, kHeight86, kWidth86, 640, 480, 1};
    }
    return {framebuffer_.data(), kWidth, kHeight, kWidth, 512, 384, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    speaker_.set_volume(volume);
    tone_.set_volume(volume);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("hp85", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      cpu_.sync_state(archive);
      tape_slot_.sync_state(archive);
      if (has_hpib_) {
        disk_slot1_.sync_state(archive);
        disk_slot2_.sync_state(archive);
        disk_unit_.sync_state(archive);
        hpib_.sync_state(archive);
        archive.sync("halted", halted_);
      }
      tape_.sync_state(archive);
      for (auto& slot : drawer_slots_) {
        slot->sync_state(archive);
      }
      printer_.sync_state(archive);
      speaker_.sync_state(archive);
      tone_.sync_state(archive);
      archive.sync("rom_selected", rom_selected_);
      archive.sync("interrupts_on", interrupts_on_);
      archive.sync("requested", requested_);
      archive.sync("enabled", enabled_);
      archive.sync("acknowledged", acknowledged_);
      archive.sync("top_pending", top_pending_);
      archive.sync("top_acknowledged", top_acknowledged_);
      archive.sync_array("keys_down", std::span(keys_down_));
      archive.sync("key_code", key_code_);
      archive.sync("key_wanted", key_wanted_);
      archive.sync("any_key", any_key_);
      archive.sync("letters_flipped", letters_flipped_);
      archive.sync("caps_lock", caps_lock_);
      archive.sync("caps_held", caps_held_);
      for (Timer& timer : timers_) {
        archive.sync_array("timer_count", std::span(timer.count));
        archive.sync_array("timer_limit", std::span(timer.limit));
        archive.sync("timer_running", timer.running);
        archive.sync("timer_clear", timer.clear);
        archive.sync("timer_test_digit", timer.test_digit);
      }
      archive.sync("timer_selected", timer_selected_);
      archive.sync("timer_due", timer_due_);
      archive.sync("timer_busy", timer_busy_);
      archive.sync("crt_start", crt_start_);
      archive.sync("crt_address", crt_address_);
      archive.sync("crt_status", crt_status_);
      archive.sync("crt_control", crt_control_);
      archive.sync("crt_read", crt_read_);
      archive.sync("crt_write", crt_write_);
      archive.sync("crt_pending", crt_pending_);
      archive.sync("crt_due", crt_due_);
      archive.sync("tone_on", tone_on_);
      archive.sync("tone_due", tone_due_);
      if (has_emc_) {
        archive.sync_array("emc_pointers", std::span(emc_pointers_));
        archive.sync("emc_span", emc_span_);
        archive.sync("emc_multibyte", emc_multibyte_);
        archive.sync("emc_mode", emc_mode_);
        archive.sync("emc_state", emc_state_);
        archive.sync("address_read", address_read_);
        archive.sync("crt_read_request", crt_read_request_);
        archive.sync("run_light", run_light_);
      }
    });
  }

private:
  struct Timer {
    std::array<std::uint8_t, 4> count{}; // eight digits of BCD, the low pair first: milliseconds
    std::array<std::uint8_t, 4> limit{};
    bool running = false;
    bool clear = false;          // at the next millisecond
    std::uint8_t test_digit = 0; // 0: counting; 1-9: the test mode, at this digit
  };

  // The sixteen lines that show, as characters: for tests and scripts.
  class ScreenText final : public MemoryDomain {
  public:
    explicit ScreenText(const Hp85& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "Screen text"; }
    [[nodiscard]] std::uint64_t size() const override { return machine_.screen_characters(); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.screen_character(static_cast<unsigned>(address % size()));
    }
    void poke(std::uint64_t /*address*/, std::uint8_t /*value*/) override {}

  private:
    const Hp85& machine_;
  };

  // The last bytes on the HP-IB cable, for looking at what a ROM says to the disk unit: two bytes of how many
  // there were, then each as two bytes (the byte, then 1 a command, 2 a message's end, 4 sent by the unit).
  class HpibLog final : public MemoryDomain {
  public:
    explicit HpibLog(const devices::AmigoDrive& unit) : unit_(unit) {}
    [[nodiscard]] std::string_view name() const override { return "HP-IB log"; }
    [[nodiscard]] std::uint64_t size() const override { return 4 + 2 * devices::AmigoDrive::kLogSize; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      if (address < 4) {
        return static_cast<std::uint8_t>(unit_.logged() >> (8 * address));
      }
      const std::uint64_t entry = (address - 4) / 2 % devices::AmigoDrive::kLogSize;
      const std::uint16_t word = unit_.log()[entry];
      return static_cast<std::uint8_t>((address & 1) != 0 ? word >> 8 : word);
    }
    void poke(std::uint64_t /*address*/, std::uint8_t /*value*/) override {}

  private:
    const devices::AmigoDrive& unit_;
  };

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(video_.begin(), video_.end(), std::uint8_t{0});
    emc_pointers_.fill(0);
    std::fill(framebuffer_.begin(), framebuffer_.end(), kDark);
    reset_line();
  }
  // The machine has no reset button (RESET is a key that the ROM answers): this is the power-on reset alone.
  void reset_line() override {
    rom_selected_ = 0xFF;
    interrupts_on_ = false;
    requested_ = 0;
    enabled_ = 0;
    acknowledged_ = 0;
    top_pending_ = kInterrupts;
    top_acknowledged_ = kInterrupts;
    keys_down_.fill(0);
    key_code_ = kNoCode;
    key_wanted_ = true;
    any_key_ = false;
    letters_flipped_ = false;
    timers_ = {};
    timer_selected_ = 0;
    timer_due_ = 0;
    timer_busy_ = 0;
    crt_start_ = 0;
    crt_address_ = 0;
    crt_status_ = 0x7C;
    crt_control_ = kCrtPowerDown | kCrtWipeOut;
    if (is86_) {
      crt_status_ = kCrt86Blank;
    }
    crt_read_request_ = false;
    emc_state_ = kEmcIdle;
    address_read_ = false;
    run_light_ = true;
    crt_read_ = 0;
    crt_write_ = 0;
    crt_pending_ = false;
    crt_due_ = 0;
    tone_on_ = false;
    tone_due_ = 0;
    tape_.reset();
    disk_unit_.reset();
    hpib_.reset();
    halted_ = false;
    printer_.reset();
    cpu_.reset();
    update_irl();
  }

  // ---- the ROM drawer ----
  void fit_rom(std::size_t place, std::span<const std::uint8_t> image, bool restored) {
    drawer_ids_[place] = 0;
    if (!image.empty()) {
      std::copy(image.begin(), image.end(), drawer_[place].begin());
      drawer_ids_[place] = image[0];
    }
    number_roms();
    if (!restored) { // the ROM looks for its ROMs when it starts: a drawer is filled with the power off
      power_on();
    }
  }
  // Which ROM answers to each number: the drawer's, and over them the ones that are built in.
  void number_roms() {
    banks_.fill(nullptr);
    for (std::size_t index = 0; index < kDrawerRoms; ++index) {
      if (drawer_ids_[index] != 0) {
        banks_[drawer_ids_[index]] = drawer_[index].data();
      }
    }
    banks_[0] = roms_.bank0.data();
    if (is86_) {
      banks_[kRomGraphics] = roms_.graphics.data();
    }
    if (has_emc_) {
      banks_[kRomMassStorage] = roms_.mass_storage.data();
      banks_[kRomElectronicDisk] = roms_.electronic_disk.data();
    }
  }

  // ---- interrupts: one at a time, the most urgent first, and none while a more urgent one is being served ----
  static unsigned first_of(std::uint16_t lines) {
    unsigned index = 0;
    while (index < kInterrupts && (lines >> index & 1) == 0) {
      ++index;
    }
    return index;
  }
  void update_irl() { cpu_.set_irl(interrupts_on_ && top_pending_ < top_acknowledged_); }
  void update_interrupts() {
    top_pending_ = first_of(static_cast<std::uint16_t>(enabled_ & requested_));
    top_acknowledged_ = first_of(acknowledged_);
    update_irl();
  }
  void request(unsigned interrupt, bool on) {
    requested_ = static_cast<std::uint16_t>(on ? requested_ | 1u << interrupt : requested_ & ~(1u << interrupt));
    update_interrupts();
  }
  void enable(unsigned interrupt, bool on) {
    enabled_ = static_cast<std::uint16_t>(on ? enabled_ | 1u << interrupt : enabled_ & ~(1u << interrupt));
    update_interrupts();
  }
  // Its routine is done: less urgent ones may come again.
  void release(unsigned interrupt) {
    if ((acknowledged_ >> interrupt & 1) != 0) {
      acknowledged_ = static_cast<std::uint16_t>(acknowledged_ & ~(1u << interrupt));
      update_interrupts();
    }
  }
  [[nodiscard]] std::uint8_t interrupt_vector() {
    acknowledged_ = static_cast<std::uint16_t>(acknowledged_ | 1u << top_pending_);
    top_acknowledged_ = top_pending_;
    update_irl();
    return kVectors[top_pending_];
  }

  // ---- the keys ----
  // The chip scans the matrix; a key newly down gives its code and an interrupt, and no other until the ROM has taken
  // it. Letters are capitals unless Shift, CAPS LOCK or the ROM's FLIP say otherwise; CTRL takes the code's top bits.
  void scan_keys() {
    const bool caps = keyboard_.pressed(caps_key_);
    if (caps && !caps_held_) {
      caps_lock_ = !caps_lock_;
    }
    caps_held_ = caps;
    std::array<std::uint8_t, kKeyRows> now{};
    bool any = false;
    int found = -1;
    for (int row = 0; row < kKeyRows; ++row) {
      now[static_cast<std::size_t>(row)] = static_cast<std::uint8_t>(keyboard_.line(static_cast<std::size_t>(row)));
      any = any || now[static_cast<std::size_t>(row)] != 0;
      const unsigned fresh = now[static_cast<std::size_t>(row)] & ~keys_down_[static_cast<std::size_t>(row)];
      for (int column = kKeyColumns - 1; column >= 0 && found < 0; --column) {
        if ((fresh >> column & 1) != 0) {
          found = row * kKeyColumns + column;
        }
      }
    }
    if (key_wanted_ && found >= 0) {
      const auto& codes = kKeyCodes[static_cast<std::size_t>(found)];
      const bool letter = codes[0] >= 'A' && codes[0] <= 'Z';
      bool shift = keyboard_.pressed(shift_key_);
      if (letter) {
        shift = shift != caps_lock_;
        shift = shift != letters_flipped_;
      }
      std::uint8_t code = codes[shift ? 1 : 0];
      const std::uint8_t plain = letter ? codes[0] : code;
      if (keyboard_.pressed(ctrl_key_) && (plain & 0xE0) == 0x40) {
        code &= 0x1F;
      }
      key_code_ = code;
      key_wanted_ = false;
      request(kKeyInterrupt, true);
    }
    any_key_ = any;
    keys_down_ = now;
  }

  [[nodiscard]] std::uint8_t read_key_status() {
    polled_ = true;
    return static_cast<std::uint8_t>(((enabled_ >> kKeyInterrupt & 1) != 0 ? 0x01 : 0) | (any_key_ ? 0x02 : 0) |
                                     (keyboard_.pressed(shift_key_) ? 0x08 : 0) | (interrupts_on_ ? 0x80 : 0));
  }
  void write_key_status(std::uint8_t value) {
    if ((value & 0x01) != 0) {
      enable(kKeyInterrupt, true);
    } else if ((value & 0x02) != 0) {
      enable(kKeyInterrupt, false);
    }
    speaker_.set_level(synth_, sound_time(), (value & 0x20) != 0);
    const bool tone = (value & 0x40) != 0;
    if (tone && !tone_on_) {
      tone_due_ = kToneHalfPeriod;
    } else if (!tone) {
      tone_.set_level(synth_, sound_time(), false);
    }
    tone_on_ = tone;
    if ((value & 0x80) != 0) {
      letters_flipped_ = !letters_flipped_;
    }
  }

  // ---- the timers ----
  void write_timer_status(std::uint8_t value) {
    if (value == 0x0C) {
      // An undocumented mode that the service ROM's test J uses, to see every digit count without waiting 27 hours:
      // the count starts at the limit and goes down a digit at a time, the lowest first.
      Timer& timer = timers_[timer_selected_];
      timer.test_digit = 1;
      timer.count = timer.limit;
      return;
    }
    timer_selected_ = static_cast<std::uint8_t>(value >> 6);
    Timer& timer = timers_[timer_selected_];
    const unsigned interrupt = kTimer0Interrupt + timer_selected_;
    if ((value & 0x01) != 0) {
      enable(interrupt, false);
    } else if ((value & 0x02) != 0) {
      enable(interrupt, true);
    }
    if ((value & 0x04) != 0) {
      timer.running = false;
    } else if ((value & 0x08) != 0) {
      timer.running = true;
    }
    if ((value & 0x10) != 0 || ((value & 0x08) != 0 && timer.test_digit != 0)) {
      timer.clear = true;
      timer.test_digit = 0;
    }
    if ((value & 0x20) != 0) { // the interrupt is answered
      request(interrupt, false);
      release(interrupt);
    }
  }
  [[nodiscard]] std::uint8_t read_timer_status() const {
    std::uint8_t value = timer_busy_ > 0 ? 0x00 : 0x80; // bit 7: the count may be read
    for (unsigned index = 0; index < kTimers; ++index) {
      if ((enabled_ >> (kTimer0Interrupt + index) & 1) != 0) {
        value |= static_cast<std::uint8_t>(1u << index);
      }
    }
    return value;
  }
  // The digit of the test mode that is one lower, and whether it went from 0 to 9.
  static bool count_digit_down(Timer& timer) {
    std::uint8_t& pair = timer.count[static_cast<std::size_t>(timer.test_digit - 1) / 2];
    if ((timer.test_digit & 1) != 0) {
      if ((pair & 0x0F) != 0) {
        --pair;
        return false;
      }
      pair = static_cast<std::uint8_t>((pair & 0xF0) | 0x09);
      return true;
    }
    if ((pair & 0xF0) != 0) {
      pair = static_cast<std::uint8_t>(pair - 0x10);
      return false;
    }
    pair = 0x99;
    return true;
  }
  void millisecond() {
    for (unsigned index = 0; index < kTimers; ++index) {
      Timer& timer = timers_[index];
      if (timer.clear) {
        timer.clear = false;
        timer.count.fill(0);
      } else if (!timer.running) {
        continue;
      } else if (timer.test_digit != 0) {
        while (timer.test_digit < 9 && count_digit_down(timer)) {
          if (++timer.test_digit == 9) {
            request(kTimer0Interrupt + index, true);
          }
        }
      } else {
        for (std::uint8_t& pair : timer.count) { // one more, in BCD
          pair = static_cast<std::uint8_t>(pair + 1);
          if ((pair & 0x0F) > 9) {
            pair = static_cast<std::uint8_t>(pair + 6);
          }
          if (pair < 0xA0) {
            break;
          }
          pair = static_cast<std::uint8_t>(pair + 0x60);
        }
        if (timer.count == timer.limit) {
          timer.count.fill(0);
          request(kTimer0Interrupt + index, true);
        }
      }
    }
    timer_busy_ = kTimerBusyCycles;
  }

  // ---- the picture ----
  // A byte of the picture's memory at an address in nibbles: an odd address takes half of each of two bytes.
  [[nodiscard]] std::uint8_t video_byte(std::uint16_t address, unsigned mask) const {
    const unsigned at = (address / 2u) & mask;
    if ((address & 1) == 0) {
      return video_[at];
    }
    return static_cast<std::uint8_t>((video_[at] & 0x0F) << 4 | video_[(at + 1) & mask] >> 4);
  }
  void set_video_byte(std::uint16_t address, unsigned mask, std::uint8_t value) {
    const unsigned at = (address / 2u) & mask;
    if ((address & 1) == 0) {
      video_[at] = value;
      return;
    }
    video_[at] = static_cast<std::uint8_t>((video_[at] & 0xF0) | value >> 4);
    const unsigned next = (at + 1) & mask;
    video_[next] = static_cast<std::uint8_t>((video_[next] & 0x0F) | value << 4);
  }
  [[nodiscard]] unsigned video_mask() const { return (crt_control_ & kCrtGraphics) != 0 ? kGraphicsMask : kTextMask; }
  [[nodiscard]] bool picture_off() const { return (crt_control_ & (kCrtWipeOut | kCrtPowerDown)) != 0; }

  // The processor asks for a byte, or gives one: it is moved once the picture leaves the memory alone.
  void start_video_access() {
    crt_status_ = static_cast<std::uint8_t>((crt_status_ & ~kCrtReady) | kCrtBusy);
    const int wait = picture_off() || in_blanking_ ? 0 : std::max(0, kPictureCycles - frame_cycle_);
    crt_due_ = clock_ + wait + kVideoAccessCycles;
    crt_pending_ = true;
  }
  void finish_video_access() {
    crt_pending_ = false;
    if ((crt_control_ & kCrtReadRequest) != 0) {
      crt_read_ = video_byte(crt_address_, video_mask());
      crt_control_ &= static_cast<std::uint8_t>(~kCrtReadRequest);
      crt_status_ |= kCrtReady;
    } else {
      set_video_byte(crt_address_, video_mask(), crt_write_);
    }
    crt_address_ = static_cast<std::uint16_t>(crt_address_ + 2);
    crt_status_ &= static_cast<std::uint8_t>(~kCrtBusy);
  }

  [[nodiscard]] std::uint8_t read_crt(std::uint8_t port) const {
    switch (port) {
    case kCrtsts:
      return crt_status_;
    case kCrtdat:
      return crt_read_;
    default:
      return 0xFF; // the two addresses can't be read
    }
  }
  void write_crt(std::uint8_t port, std::uint8_t value) {
    const std::uint8_t which = cpu_.flatten_burst(); // the addresses come as two bytes at one place
    switch (port) {
    case kCrtsad:
    case kCrtbad: {
      std::uint16_t& address = port == kCrtsad ? crt_start_ : crt_address_;
      if (which == 0) {
        address = static_cast<std::uint16_t>((address & 0xFF00) | value);
      } else if (which == 1) {
        address = static_cast<std::uint16_t>((address & 0x00FF) | value << 8);
      }
      break;
    }
    case kCrtsts: // CRTCTL when written
      crt_control_ = value;
      if ((value & kCrtReadRequest) != 0) {
        start_video_access();
      }
      break;
    default:
      crt_write_ = value;
      start_video_access();
      break;
    }
  }

  void draw() {
    if (picture_off()) {
      std::fill(framebuffer_.begin(), framebuffer_.end(), kDark);
      return;
    }
    std::uint16_t address = crt_start_;
    if ((crt_control_ & kCrtGraphics) != 0) {
      std::uint32_t* out = framebuffer_.data();
      for (int byte = 0; byte < kWidth * kHeight / 8; ++byte) {
        const std::uint8_t dots = video_byte(address, kGraphicsMask);
        address = static_cast<std::uint16_t>(address + 2);
        for (int dot = 0; dot < 8; ++dot) {
          *out++ = (dots & (0x80 >> dot)) != 0 ? kLit : kDark;
        }
      }
      return;
    }
    for (int line = 0; line < kLines; ++line) {
      for (int column = 0; column < kColumns; ++column) {
        const std::uint8_t character = video_byte(address, kTextMask);
        address = static_cast<std::uint16_t>(address + 2);
        for (int row = 0; row < kCellHeight; ++row) {
          std::uint8_t dots = 0;
          if (row < 8) {
            dots = roms_.characters[static_cast<std::size_t>(character & 0x7F) * 8 + static_cast<std::size_t>(row)];
          } else if ((character & 0x80) != 0 && (row == 9 || row == 10)) {
            dots = 0xFE; // bit 7 underlines: the cursor is this
          }
          std::uint32_t* out = &framebuffer_[static_cast<std::size_t>(line * kCellHeight + row) * kWidth +
                                             static_cast<std::size_t>(column) * 8];
          for (int dot = 0; dot < 8; ++dot) {
            out[dot] = (dots & (0x80 >> dot)) != 0 ? kLit : kDark;
          }
        }
      }
    }
  }

  // ---- the HP-86B's picture: 16K bytes of the CRT chip's own, reached as the HP-85's but a byte an address ----
  [[nodiscard]] std::uint16_t video_limit86() const {
    if ((crt_status_ & kCrt86Graphics) != 0) {
      return static_cast<std::uint16_t>(kVideoSize86);
    }
    return (crt_status_ & kCrt86All) != 0 ? kAlphaAllEnd : kAlphaNormalEnd;
  }
  // A byte is moved at once while the picture is dark or the beam is flying back, else at the end of the line.
  void start_video_access86(bool read) {
    crt_status_ |= kCrt86Busy;
    crt_read_request_ = read;
    int wait = 0;
    if ((crt_status_ & kCrt86Blank) == 0 && !in_blanking_) {
      const int dot = frame_cycle_ * kDotsACycle % kLineDots86;
      if (dot >= 0 && dot < kWidth86) {
        wait = (kWidth86 - dot + kDotsACycle - 1) / kDotsACycle;
      }
    }
    crt_due_ = clock_ + wait + kVideoAccessCycles86;
    crt_pending_ = true;
  }
  void finish_video_access86() {
    crt_pending_ = false;
    const std::size_t at = crt_address_ % kVideoSize86;
    if (crt_read_request_) {
      crt_read_request_ = false;
      crt_read_ = video_[at];
    } else {
      video_[at] = crt_read_;
    }
    crt_status_ &= static_cast<std::uint8_t>(~kCrt86Busy);
    crt_address_ = static_cast<std::uint16_t>(crt_address_ + 1);
    if (crt_address_ >= video_limit86()) {
      crt_address_ = 0;
    }
  }
  void draw86() {
    if ((crt_status_ & kCrt86Blank) != 0) {
      std::fill(framebuffer_.begin(), framebuffer_.end(), kDark);
      return;
    }
    const bool inverse = (crt_status_ & kCrt86Inverse) != 0;
    const std::uint32_t paper = inverse ? kLit86 : kDark;
    const std::uint32_t ink = inverse ? kDark : kLit86;
    const std::uint16_t limit = video_limit86();
    if ((crt_status_ & kCrt86Graphics) != 0) {
      // 400 dots across in the middle, or 544 with GRAPH ALL
      const int across = (crt_status_ & kCrt86All) != 0 ? 544 : 400;
      const int left = (kWidth86 - across) / 2;
      std::fill(framebuffer_.begin(), framebuffer_.end(), paper);
      std::size_t at = kGraphicsStart86;
      for (int y = 0; y < kHeight86; ++y) {
        std::uint32_t* out = &framebuffer_[static_cast<std::size_t>(y) * kWidth86 + static_cast<std::size_t>(left)];
        for (int x = 0; x < across; x += 8) {
          const std::uint8_t dots = video_[at];
          at = at + 1 >= limit ? 0 : at + 1;
          for (int dot = 0; dot < 8; ++dot) {
            out[x + dot] = (dots & (0x80 >> dot)) != 0 ? ink : paper;
          }
        }
      }
      return;
    }
    // 16 lines of 15 rows, or 24 of 10; bit 7 of a character inverts it
    const int lines = (crt_status_ & kCrt86Lines24) != 0 ? 24 : 16;
    const int line_rows = kHeight86 / lines;
    std::size_t at = crt_start_ % kVideoSize86;
    for (int line = 0; line < lines; ++line) {
      for (int column = 0; column < kColumns86; ++column) {
        const std::uint8_t character = video_[at];
        at = at + 1 >= limit ? 0 : at + 1;
        for (int row = 0; row < line_rows; ++row) {
          std::uint8_t dots = 0;
          if (row < kCharacterRows86) {
            dots = roms_.characters[static_cast<std::size_t>(character & 0x7F) * kCharacterRows86 +
                                    static_cast<std::size_t>(row)];
          }
          if ((character & 0x80) != 0) {
            dots = static_cast<std::uint8_t>(~dots);
          }
          std::uint32_t* out = &framebuffer_[static_cast<std::size_t>(line * line_rows + row) * kWidth86 +
                                             static_cast<std::size_t>(column) * 8];
          for (int dot = 0; dot < 8; ++dot) {
            out[dot] = (dots & (0x80 >> dot)) != 0 ? ink : paper;
          }
        }
      }
    }
  }

  // What the picture shows as characters, for the "Screen text" domain.
  [[nodiscard]] std::uint64_t screen_characters() const {
    return is86_ ? static_cast<std::uint64_t>(kColumns86) * 24 : static_cast<std::uint64_t>(kColumns) * kLines;
  }
  [[nodiscard]] std::uint8_t screen_character(unsigned index) const {
    if (!is86_) {
      return video_byte(static_cast<std::uint16_t>(crt_start_ + 2 * index), kTextMask);
    }
    const unsigned limit = (crt_status_ & kCrt86All) != 0 ? kAlphaAllEnd : kAlphaNormalEnd;
    return video_[(crt_start_ % limit + index) % limit];
  }

  // ---- the HP-86B's extended memory controller ----
  // Two pointers of 24 bits into the 128K (which starts at 8000, as the processor's own view of it does). A pointer is
  // read and written as three bytes at its register. To reach memory through it, a program names the register as
  // the address of an address ("LDBI R20,=PTR1"): the controller answers that read with its own address and takes the
  // burst that follows itself, counting the pointer up. The "-" registers count down first, by as many bytes as the
  // instruction moves; the ones without "+" put the pointer back afterwards.
  [[nodiscard]] std::uint32_t& emc_pointer() { return emc_pointers_[(emc_mode_ & 0x04) != 0 ? 1 : 0]; }
  void emc_step_back() { emc_pointer() -= emc_multibyte_ ? emc_span_ : 1u; }
  [[nodiscard]] std::uint8_t* emc_byte() {
    const std::uint32_t pointer = emc_pointer();
    return pointer >= kRam && pointer - kRam < ram_.size() ? &ram_[pointer - kRam] : nullptr;
  }
  [[nodiscard]] std::uint8_t read_emc(std::uint8_t mode) {
    const std::uint8_t which = cpu_.flatten_burst();
    if (emc_state_ == kEmcThrough) {
      const std::uint8_t* byte = emc_byte();
      ++emc_pointer();
      return byte != nullptr ? *byte : std::uint8_t{0xFF};
    }
    emc_mode_ = mode;
    if (address_read_) {
      if (which == 0) {
        return kEmcFirst; // the low byte of the address the burst is then made at
      }
      if (which == 1) {
        emc_state_ = kEmcArmed;
        if ((emc_mode_ & 0x01) != 0) {
          emc_step_back();
        }
      }
      return 0xFF;
    }
    return which < 3 ? static_cast<std::uint8_t>(emc_pointer() >> (8 * which)) : std::uint8_t{0xFF};
  }
  void write_emc(std::uint8_t mode, std::uint8_t value) {
    const std::uint8_t which = cpu_.flatten_burst();
    if (emc_state_ == kEmcThrough) {
      if (std::uint8_t* byte = emc_byte()) {
        *byte = value;
      }
      ++emc_pointer();
      return;
    }
    emc_mode_ = mode;
    if (which < 3) {
      const std::uint32_t mask = 0xFFu << (8 * which);
      emc_pointer() = (emc_pointer() & ~mask) | static_cast<std::uint32_t>(value) << (8 * which);
    }
  }

  [[nodiscard]] std::uint8_t read_port86(std::uint8_t port) {
    if (port >= kEmcFirst && port <= kEmcLast) {
      return read_emc(static_cast<std::uint8_t>(port & 7));
    }
    switch (port) {
    case kCrtsts86:
      return crt_status_;
    case kCrtdat86:
      return crt_read_;
    default:
      return 0xFF;
    }
  }
  void write_port86(std::uint8_t port, std::uint8_t value) {
    if (port >= kEmcFirst && port <= kEmcLast) {
      write_emc(static_cast<std::uint8_t>(port & 7), value);
      return;
    }
    switch (port) {
    case kCrtsad86:
    case kCrtbad86: {
      const std::uint8_t which = cpu_.flatten_burst();
      std::uint16_t& address = port == kCrtsad86 ? crt_start_ : crt_address_;
      if (which == 0) {
        address = static_cast<std::uint16_t>((address & 0xFF00) | value);
      } else if (which == 1) {
        address = static_cast<std::uint16_t>(((address & 0x00FF) | value << 8) & (kVideoSize86 - 1));
      }
      break;
    }
    case kCrtsts86: // bits 0 and 4 are the chip's own; writing bit 0 asks for a byte
      crt_status_ = static_cast<std::uint8_t>((crt_status_ & 0x11) | (value & ~0x11));
      if ((value & kCrt86Busy) != 0) {
        start_video_access86(true);
      }
      break;
    case kCrtdat86:
      crt_read_ = value;
      start_video_access86(false);
      break;
    case kRulite:
      run_light_ = (value & 0x01) == 0;
      break;
    default:
      break;
    }
  }

  // ---- the HP-IB interface: its interrupt, and the halt that makes the processor wait for its 8049 ----
  void follow_module() {
    const bool asks = hpib_.service();
    if (asks != ((requested_ >> kModule0Interrupt & 1) != 0)) {
      request(kModule0Interrupt, asks);
    }
    halted_ = hpib_.halt();
  }

  // ---- what runs beside the processor ----
  void run_parts(int cycles) {
    timer_busy_ = std::max(0, timer_busy_ - cycles);
    timer_due_ += cycles;
    while (timer_due_ >= kTimerCycles) {
      timer_due_ -= kTimerCycles;
      millisecond();
    }
    if (!in_blanking_ && frame_cycle_ >= (is86_ ? kPictureCycles86 : kPictureCycles)) {
      in_blanking_ = true;
      if (is86_) {
        crt_status_ |= kCrt86Blanking;
      } else {
        crt_status_ &= static_cast<std::uint8_t>(~kCrtDisplay);
      }
      if (render_ && is86_) {
        draw86();
      } else if (render_) {
        draw();
      }
    }
    if (crt_pending_ && clock_ >= crt_due_) {
      if (is86_) {
        finish_video_access86();
      } else {
        finish_video_access();
      }
    }
    tape_.advance(cycles);
    if (has_hpib_) {
      hpib_.run(cycles);
      follow_module();
    }
    printer_.advance(cycles);
    if (tone_on_) {
      tone_due_ -= cycles;
      while (tone_due_ <= 0) {
        tone_due_ += kToneHalfPeriod;
        tone_.set_level(synth_, sound_time(), !tone_.level());
      }
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kBanked) {
      return roms_.system[address];
    }
    if (address < kRam) {
      const std::uint8_t* rom = banks_[rom_selected_];
      return rom != nullptr ? rom[address - kBanked] : std::uint8_t{0xFF};
    }
    return address < ram_end_ ? ram_[address - kRam] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRam && address < ram_end_) {
      ram_[address - kRam] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (is86_ && port >= kCrt86First) {
      return read_port86(port);
    }
    if (has_emc_ && port >= kEmcFirst && port <= kEmcLast) {
      return read_emc(static_cast<std::uint8_t>(port & 7));
    }
    if (is86_ && port >= kCrtsad && port <= kPrtdat && port != kClksts && port != kClkdat) {
      return 0xFF; // the HP-85's screen, tape and printer aren't there (the timers between them are)
    }
    switch (port) {
    case kKeysts:
      return read_key_status();
    case kKeycod:
      polled_ = true;
      return key_code_;
    case kCrtsad:
    case kCrtbad:
    case kCrtsts:
    case kCrtdat:
      return read_crt(port);
    case kTapsts:
    case kTapdat:
      return tape_.read(static_cast<unsigned>(port - kTapsts));
    case kClksts:
      return read_timer_status();
    case kClkdat: { // the count of the timer last named, four bytes at one place
      const std::uint8_t which = cpu_.flatten_burst();
      return which < 4 ? timers_[timer_selected_].count[which] : std::uint8_t{0};
    }
    case kPrchar:
      return printer_.read_character();
    case kPrtsts:
      return printer_.read_status();
    case kIntrsc: // which module asked: its address, and its request is answered
      if (has_hpib_ && top_acknowledged_ == kModule0Interrupt) {
        hpib_.clear_service();
        follow_module();
        return kHpibStatus;
      }
      return 0xFF;
    case kHpibStatus:
    case kHpibData: {
      if (!has_hpib_) {
        return 0xFF;
      }
      const std::uint8_t value = hpib_.read(port & 1u);
      follow_module();
      return value;
    }
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    if (is86_ && port >= kCrt86First) {
      write_port86(port, value);
      return;
    }
    if (has_emc_ && port >= kEmcFirst && port <= kEmcLast) {
      write_emc(static_cast<std::uint8_t>(port & 7), value);
      return;
    }
    if (is86_ && port >= kCrtsad && port <= kPrtdat && port != kClksts && port != kClkdat) {
      return;
    }
    switch (port) {
    case kGinten:
      interrupts_on_ = true;
      update_irl();
      break;
    case kGintds:
      interrupts_on_ = false;
      update_irl();
      break;
    case kKeysts:
      write_key_status(value);
      break;
    case kKeycod:
      if (value == 1) { // the key's code is taken
        request(kKeyInterrupt, false);
        key_wanted_ = true;
        release(kKeyInterrupt);
      }
      break;
    case kCrtsad:
    case kCrtbad:
    case kCrtsts:
    case kCrtdat:
      write_crt(port, value);
      break;
    case kTapsts:
    case kTapdat:
      tape_.write(static_cast<unsigned>(port - kTapsts), value);
      break;
    case kClksts:
      write_timer_status(value);
      break;
    case kClkdat: {
      const std::uint8_t which = cpu_.flatten_burst();
      if (which < 4) {
        timers_[timer_selected_].limit[which] = value;
      }
      break;
    }
    case kPrtlen:
      printer_.write_length(value);
      break;
    case kPrchar:
      printer_.write_character(value);
      break;
    case kPrtsts: // PRTCTL when written
      printer_.write_control(value);
      break;
    case kPrtdat:
      (void)cpu_.flatten_burst(); // a line is one burst
      printer_.write_data(value);
      break;
    case kRselec:
      rom_selected_ = value;
      break;
    case kHpibStatus:
    case kHpibData:
      if (has_hpib_) {
        hpib_.write(port & 1u, value);
        follow_module();
      }
      break;
    case kIntrsc: // the modules' interrupts are done with
      if (has_hpib_) {
        hpib_.interrupts_enabled();
      }
      for (unsigned index = 0; index < kModules; ++index) {
        enabled_ = static_cast<std::uint16_t>(enabled_ | 1u << (kModule0Interrupt + index));
        acknowledged_ = static_cast<std::uint16_t>(acknowledged_ & ~(1u << (kModule0Interrupt + index)));
      }
      update_interrupts();
      break;
    default:
      break;
    }
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (address >= kPorts) {
      return read_port(static_cast<std::uint8_t>(address));
    }
    if (address >= kRam) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kPorts) {
      debug_.port_write(address, value);
      write_port(static_cast<std::uint8_t>(address), value);
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address, bool interrupt) { debug_.instruction_start(address, interrupt); }
  // The memory controller follows the processor: DRP says how many bytes a multi-byte instruction moves, and the
  // opcode's lowest bit whether this one is such.
  void opcode_fetched(std::uint8_t opcode) {
    if (!has_emc_) {
      return;
    }
    if ((opcode & 0xC0) == 0x40) {
      emc_span_ = static_cast<std::uint8_t>((opcode & 0x20) != 0 ? 8 - (opcode & 7) : 2 - (opcode & 1));
    }
    emc_multibyte_ = (opcode & 0x01) != 0;
  }
  void burst_start(bool address_read) {
    if (!has_emc_) {
      return;
    }
    address_read_ = address_read;
    if (emc_state_ == kEmcArmed) {
      emc_state_ = kEmcThrough;
    } else if (emc_state_ == kEmcThrough) {
      if ((emc_mode_ & 0x02) == 0) { // not a "+" register: the pointer goes back to where it was
        emc_step_back();
      }
      emc_state_ = kEmcIdle;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"hp85"}; }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return tape_.moving() || disk_light_; }
  [[nodiscard]] std::string light_label() const override { return is86_ || disk_light_ ? "Disk" : "Tape"; }

  const bool is86_;    // the HP-86B and HP-87XM: their picture, and no tape or printer
  const bool has_emc_; // the extended memory controller: those two, and the HP-85B
  const bool has_hpib_;
  const std::uint16_t ram_end_;
  Roms roms_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> video_;
  std::array<std::array<std::uint8_t, kBankSize>, kDrawerRoms> drawer_{};
  std::array<std::uint8_t, kDrawerRoms> drawer_ids_{}; // each ROM's number; 0: the place is empty
  std::array<const std::uint8_t*, 256> banks_{};       // the ROM of each number
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  devices::Hp1ma6 tape_;
  AutomaticTape deck_{0, [this] {
                        constexpr double kUnitsASecond = 10.0 * devices::HtiTape::kInch; // as it reads and writes
                        const bool in = tape_slot_.loaded();
                        return AutomaticTape::Now{in, in && tape_.moving(), in && tape_.writing(),
                                                  in ? static_cast<double>(tape_.position()) / kUnitsASecond : 0.0,
                                                  in ? static_cast<double>(devices::HtiTape::kLength) / kUnitsASecond
                                                     : 0.0};
                      }};
  hp85::TapeSlot tape_slot_;
  devices::AmigoDrive disk_unit_;
  devices::Hp82937 hpib_;
  AmigoDiskSlot disk_slot1_;
  AmigoDiskSlot disk_slot2_;
  std::vector<std::unique_ptr<ImageSlot>> drawer_slots_;
  SlotBay bay_;
  hp85::Printer printer_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tone_{"tone"};
  std::vector<std::uint32_t> framebuffer_;
  CapricornDebug<Cpu> debug_;
  BusDomain bus_;
  ScreenText screen_text_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain video_domain_{"Video RAM", std::span(video_)};
  ByteSpanDomain system_domain_{"System ROM", std::span(roms_.system), false};
  HpibLog hpib_log_{disk_unit_};
  const std::size_t shift_key_;
  const std::size_t ctrl_key_;
  const std::size_t caps_key_;

  std::uint8_t rom_selected_ = 0xFF;
  bool interrupts_on_ = false;
  std::uint16_t requested_ = 0; // a bit for each interrupt asked for
  std::uint16_t enabled_ = 0;
  std::uint16_t acknowledged_ = 0; // those whose routines are running
  std::uint32_t top_pending_ = kInterrupts;
  std::uint32_t top_acknowledged_ = kInterrupts;
  std::array<std::uint8_t, kKeyRows> keys_down_{}; // at the last scan
  std::uint8_t key_code_ = kNoCode;
  bool key_wanted_ = true; // the last code was taken
  bool any_key_ = false;
  bool letters_flipped_ = false; // the ROM's FLIP: small letters without Shift
  bool caps_lock_ = false;
  bool caps_held_ = false;
  std::array<Timer, kTimers> timers_{};
  std::uint8_t timer_selected_ = 0;
  std::int32_t timer_due_ = 0;    // cycles since the last millisecond
  std::int32_t timer_busy_ = 0;   // cycles until the timers may be read
  std::uint16_t crt_start_ = 0;   // CRTSAD
  std::uint16_t crt_address_ = 0; // CRTBAD
  std::uint8_t crt_status_ = 0x7C;
  std::uint8_t crt_control_ = kCrtPowerDown | kCrtWipeOut;
  std::uint8_t crt_read_ = 0;
  std::uint8_t crt_write_ = 0;
  bool crt_pending_ = false; // a byte waits to be moved
  std::int64_t crt_due_ = 0;
  bool tone_on_ = false;
  std::int32_t tone_due_ = 0;
  // the HP-86B's
  std::array<std::uint32_t, 2> emc_pointers_{}; // PTR1 and PTR2
  std::uint8_t emc_span_ = 1;                   // bytes that a multi-byte instruction on the present DRP moves
  bool emc_multibyte_ = false;                  // the last opcode was one
  std::uint8_t emc_mode_ = 0;                   // which of the eight registers was last named
  EmcState emc_state_ = kEmcIdle;
  bool address_read_ = false;     // the burst in hand fetches an address
  bool crt_read_request_ = false; // the byte that waits is to be read
  bool run_light_ = true;
  bool halted_ = false;     // the HP-IB interface holds the processor
  bool disk_light_ = false; // a sector moved in the last frame
  std::uint64_t disk_transfers_ = 0;
  bool in_blanking_ = false; // within the frame; a state is always taken between frames
  bool render_ = true;
};

class Hp85Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"hp85",
                                "",
                                "HP Series 80",
                                "HP Series 80",
                                "Vitrine contributors",
                                "Hewlett-Packard's desk-top computers for the laboratory, with HP's own processor and "
                                "BASIC: the HP-85 with its screen, tape drive and printer in one case, and the larger "
                                "HP-86 and HP-87 with their 80-column screens.",
                                "Hewlett-Packard",
                                1980};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"hp85", "HP Capricorn (1MB1), 613 kHz", "HP 1MA5: 32 by 16 characters, 256 by 192 dots, a 5-inch tube",
         "beeper", "16K, 32K with the 82903A module",
         "DC100 tape cartridge, six ROMs in the drawer, thermal printer; disks with the 82937A module"},
        {"hp85b", "HP Capricorn (1MB1), 613 kHz", "HP 1MA5: 32 by 16 characters, 256 by 192 dots, a 5-inch tube",
         "beeper", "64K: 32K of it through the extended memory controller",
         "DC100 tape cartridge, an electronic disk in memory, six ROMs in the drawer, thermal printer; disks with the "
         "82937A module"},
        {"hp87xm", "HP Capricorn (1MB1), 613 kHz",
         "80 by 16 or 24 characters, 400 or 544 by 240 dots, on a wide tube in its case", "beeper",
         "128K through the extended memory controller",
         "two 270K disk drives on the HP-IB (82901), six ROMs in the drawer, an electronic disk in memory"},
        {"hp86b", "HP Capricorn (1MB1), 613 kHz",
         "80 by 16 or 24 characters, 400 or 544 by 240 dots, on the 82913A monitor", "beeper",
         "128K through the extended memory controller",
         "two 270K disk drives on the HP-IB (82901), six ROMs in the drawer, an electronic disk in memory"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "hp85",
                      {{"hp85", "HP-85A"}, {"hp86b", "HP-86B"}, {"hp85b", "HP-85B"}, {"hp87xm", "HP-87XM"}});
      schema
          .add_enum("hpib", "HP-IB interface",
                    "The 82937A module with an 82901 disk unit of two drives; the HP-85A needs the Mass Storage ROM "
                    "in its drawer as well.",
                    "none", {{"none", "Not fitted"}, {"82937", "82937A and two disk drives"}})
          .for_models({"hp85", "hp85b"});
      schema
          .add_enum("memory", "Memory", "The 82903A module adds 16K.", "16",
                    {{"16", "16K"}, {"32", "32K (82903A module)"}})
          .for_models({"hp85"});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The beeper.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"hp85.sys1", "System ROM 1", true, {{"7836195389de2ac0eab7199835f5dc8f7dc41729", 0x2000, "HP-85A 0000"}}},
        {"hp85.sys2", "System ROM 2", true, {{"3cf1d08749103ee245d572550ba1b053ffc7ef57", 0x2000, "HP-85A 2000"}}},
        {"hp85.sys3", "System ROM 3", true, {{"4c5ce5afd28f6d776f16cabbbbcc09769ff306b7", 0x2000, "HP-85A 4000"}}},
        {"hp85.rom000", "System ROM 0", true, {{"2374618d25d1a000ddb534ae4f55ebd98ce0fff3", 0x2000, "HP-85A ROM 0"}}},
        {"hp85.chargen", "Characters", true, {{"32634fc73c1544aeeefda62ebb10349c5b40729f", 0x400, "HP-85 characters"}}},
        {"hp85.printer_chargen",
         "Printer's characters",
         true,
         {{"fbf6bdd5d96df6aa5963f8cdfdeb180402b1cc85", 0x400, "HP-85 printer's characters"}}},
        {"hp85.hpib",
         "HP-IB interface's 8049 (82937A, HP-86B, HP-87XM)",
         false,
         {{"44dfc8c3f431cd37a270b094f1db751214009214", 0x800, "1820-2437"}}},
        {"hp85b.sys",
         "System ROMs (HP-85B)",
         false,
         {{"211403ddc0749d5f527483d867dd3151f0ff64f7", 0x6000, "HP-85B 0000 to 5FFF"}}},
        {"hp85b.rom000",
         "System ROM 0 (HP-85B)",
         false,
         {{"12ff0f7b5c29e24387ccd65ebcc4d22ef69a5b9e", 0x2000, "HP-85B ROM 0"}}},
        {"hp85b.rom320",
         "Mass storage ROM (HP-85B)",
         false,
         {{"5df1c8db98a8dcfab7dbe25b598f6f6ae0b4e01e", 0x2000, "HP-85B ROM 320"}}},
        {"hp85b.rom321",
         "Electronic disk ROM (HP-85B)",
         false,
         {{"06aadb93846c08534aecdfc6889d896ad445ff56", 0x2000, "HP-85B ROM 321"}}},
        {"hp86b.sys1",
         "System ROM 1 (HP-86B, HP-87XM)",
         false,
         {{"cc420742a5f03c466484a5063e0abcbc084bf298", 0x2000, "HP-86B 0000"}}},
        {"hp86b.sys2",
         "System ROM 2 (HP-86B, HP-87XM)",
         false,
         {{"760bef9c482f562677f80b18d6163a19ee7aea1c", 0x2000, "HP-86B 2000"}}},
        {"hp86b.sys3",
         "System ROM 3 (HP-86B, HP-87XM)",
         false,
         {{"209c91b9b972ab514c600752e2e4af68f984612e", 0x2000, "HP-86B 4000"}}},
        {"hp86b.rom000",
         "System ROM 0 (HP-86B, HP-87XM)",
         false,
         {{"2b291607de101c7206bfae9520a18f1009929e9b", 0x2000, "HP-86B ROM 0"}}},
        {"hp86b.rom001",
         "Graphics ROM (HP-86B, HP-87XM)",
         false,
         {{"e0fe840f9740bdb455fe1872869671f8712b7cff", 0x2000, "HP-86B ROM 1"}}},
        {"hp86b.rom320",
         "Mass storage ROM (HP-86B, HP-87XM)",
         false,
         {{"e37ac61364830cfa214e6d1b9942cc1cde6ad01f", 0x2000, "HP-86B ROM 320"}}},
        {"hp86b.rom321",
         "Electronic disk ROM (HP-86B, HP-87XM)",
         false,
         {{"67711de228cc48a78d04b13f0a1c91dc26f7e87c", 0x2000, "HP-86B ROM 321"}}},
        {"hp86b.chargen",
         "Characters (HP-86B, HP-87XM)",
         false,
         {{"6b2ecef96906ead99cd688e54c507611747c8687", 0x500, "HP-86B characters"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(keyboard_rows());
    bindings.merge(MatrixKeyboard::bindings(keyboard_rows86()));
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Hp85>(params); }
};

} // namespace

const emu::CoreFactory& hp85_factory() {
  static const Hp85Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
