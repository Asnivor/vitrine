// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/tia/{TIA,DelayQueue,AnalogReadout,LatchedInput}.{cxx,hxx}
// Modifications: Copyright (C) 2026 Vitrine contributors: a chip of one clock at a time that gives its lines to the
// machine; the paddles' charge counted in whole numbers; the television's side of it left to the machine.

#pragma once

#include "devices/video/tia/audio.h"
#include "devices/video/tia/sprites.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Atari's TIA, the television interface adaptor of the 2600: a line of picture with no memory behind it, two voices,
// and the paddles' and triggers' inputs. See README.md.
//
// The machine runs three clocks for each of the CPU's, before the CPU's access in it.
class Tia {
public:
  static constexpr int kLineClocks = 228;
  static constexpr int kBlankClocks = 68;
  static constexpr int kDots = tia::kLineDots;
  static constexpr std::size_t kPots = 4;

  // How the makes of the chip differ (Stella's findings).
  enum class Revision : std::uint8_t {
    Standard,
    LightSixer,    // RESxx just after HMOVE lands a dot further right
    JuniorMissile, // the same, for the missiles only
    KoolAidMan,    // motion clocks in the picture take one from the players
    CosmicArk,     // and from the missiles: no stars
    FlashMenu,     // a motion clock on the line's first dot is lost
    Pesco,         // the playfield's dots come a clock later
    QuickStep,     // the playfield's colour does
    Indy500,       // the background's colour does
    HeMan,         // the players' delayed patterns do
    Matchie,       // the score's second colour begins a dot early
  };

  // What is on a paddle input.
  struct Pot {
    enum class Pull : std::uint8_t { None, Up, Down };
    Pull pull = Pull::None;
    std::int32_t ohms = 0;
    bool operator==(const Pot&) const = default;
  };
  static constexpr std::int32_t kPaddleOhms = 1'000'000;

  void reset();
  void set_revision(Revision revision);

  // One dot's clock. True when it was the line's last: line() is then whole until the next tick.
  bool tick();

  [[nodiscard]] std::uint8_t read(std::uint8_t address);
  [[nodiscard]] std::uint8_t peek(std::uint8_t address) const;
  void write(std::uint8_t address, std::uint8_t value);

  // The line as colour numbers (even ones, 0 to FEh), black where blanked.
  [[nodiscard]] std::span<const std::uint8_t, tia::kLineDots> line() const { return line_; }
  [[nodiscard]] int dot() const { return dot_; }
  [[nodiscard]] bool vsync() const { return vsync_; }
  [[nodiscard]] bool vblank() const { return vblank_; }
  // WSYNC: the CPU waits for the line's end (RDY).
  [[nodiscard]] bool waiting() const { return waiting_; }
  // 0 to 32767.
  [[nodiscard]] int sound() const {
    return tia::kLevels[static_cast<std::size_t>(voices_[0].level() + voices_[1].level())];
  }

  void set_trigger(std::size_t index, bool pressed) { triggers_[index] = pressed; }
  void set_pot(std::size_t index, Pot pot);
  // Whether VBLANK holds the four paddle inputs low.
  [[nodiscard]] bool dumped() const { return dumped_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Write {
    std::uint8_t address = 0;
    std::uint8_t value = 0;
    std::uint8_t clocks = 0;
  };
  // An input's capacitor.
  struct Charge {
    Pot wired;
    std::int64_t level = 0;
    std::int64_t rate = 0; // by the resistance, for each clock
  };
  enum class Priority : std::uint8_t { Normal, Score, Playfield };

  void queue(std::uint8_t address, std::uint8_t value, int clocks);
  void run_queue();
  void write_late(std::uint8_t address, std::uint8_t value);
  void move_objects();
  void tick_blank();
  void tick_picture();
  void tick_voices();
  void charge_pots();
  void next_line();
  void resync();
  [[nodiscard]] std::uint8_t colour(int x) const;
  [[nodiscard]] int reset_count() const;
  [[nodiscard]] bool just_moved() const { return blank_ && moving_ && motion_clock_ == 0; }

  std::array<tia::Player, 2> players_;
  std::array<tia::Missile, 2> missiles_;
  tia::Ball ball_;
  tia::Playfield playfield_;
  std::array<tia::Voice, 2> voices_;
  std::array<Charge, kPots> pots_{};

  std::array<std::uint8_t, tia::kLineDots> line_{};
  int dot_ = 0;       // of the line's 228
  int shift_ = 0;     // how far RSYNC has put the line out
  int sound_dot_ = 0; // the voices' own count of the line, which RSYNC leaves alone
  bool blank_ = true;
  bool longer_blank_ = false; // HMOVE's eight dots more
  bool moving_ = false;
  std::uint8_t motion_clock_ = 0;
  bool vsync_ = false;
  bool vblank_ = false;
  bool dumped_ = false; // the paddle inputs are held low
  bool latched_ = false;
  bool waiting_ = false;

  Priority priority_ = Priority::Normal;
  bool score_ = false;
  std::array<std::uint8_t, 2> player_colours_{};
  std::uint8_t playfield_colour_ = 0;
  std::uint8_t background_colour_ = 0;

  std::uint16_t collisions_ = 0; // a bit for each of the 15 pairs
  std::array<bool, 2> triggers_{};
  std::array<bool, 2> trigger_latches_{true, true}; // not pressed since

  // The longest delay is six clocks, in which the CPU writes twice, and GRP1 makes three of one
  static constexpr std::size_t kMostWrites = 16;
  std::array<Write, kMostWrites> writes_{};
  std::uint8_t write_count_ = 0;

  Revision revision_ = Revision::Standard;
};

} // namespace vitrine::devices
