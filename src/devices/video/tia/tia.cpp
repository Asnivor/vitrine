// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/tia/{TIA,DelayQueue,AnalogReadout,LatchedInput}.{cxx,hxx}
// Modifications: Copyright (C) 2026 Vitrine contributors: see tia.h.

#include "devices/video/tia/tia.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {
namespace {

// What a write goes to.
enum Register : std::uint8_t {
  kVSYNC = 0x00,
  kVBLANK = 0x01,
  kWSYNC = 0x02,
  kRSYNC = 0x03,
  kNUSIZ0 = 0x04,
  kNUSIZ1 = 0x05,
  kCOLUP0 = 0x06,
  kCOLUP1 = 0x07,
  kCOLUPF = 0x08,
  kCOLUBK = 0x09,
  kCTRLPF = 0x0A,
  kREFP0 = 0x0B,
  kREFP1 = 0x0C,
  kPF0 = 0x0D,
  kPF1 = 0x0E,
  kPF2 = 0x0F,
  kRESP0 = 0x10,
  kRESP1 = 0x11,
  kRESM0 = 0x12,
  kRESM1 = 0x13,
  kRESBL = 0x14,
  kAUDC0 = 0x15,
  kAUDC1 = 0x16,
  kAUDF0 = 0x17,
  kAUDF1 = 0x18,
  kAUDV0 = 0x19,
  kAUDV1 = 0x1A,
  kGRP0 = 0x1B,
  kGRP1 = 0x1C,
  kENAM0 = 0x1D,
  kENAM1 = 0x1E,
  kENABL = 0x1F,
  kHMP0 = 0x20,
  kHMP1 = 0x21,
  kHMM0 = 0x22,
  kHMM1 = 0x23,
  kHMBL = 0x24,
  kVDELP0 = 0x25,
  kVDELP1 = 0x26,
  kVDELBL = 0x27,
  kRESMP0 = 0x28,
  kRESMP1 = 0x29,
  kHMOVE = 0x2A,
  kHMCLR = 0x2B,
  kCXCLR = 0x2C,
  // GRP0 and GRP1 also move the other player's pattern into its delayed one, and GRP1 the ball's
  kShuffleP0 = 0x40,
  kShuffleP1 = 0x41,
  kShuffleBall = 0x42,
};

// The clocks from the CPU's write to its effect, where that isn't at once.
constexpr int kDelayMove = 6;
constexpr int kDelayPlayfield = 2;
constexpr int kDelayMotion = 2;
constexpr int kDelayShape = 1;

constexpr int kBlankLonger = 8;

// Where RESxx puts a counter: past the start of the copy it is about to draw, and further in the blanking.
constexpr int kResetInBlank = 159;
constexpr int kResetLateInBlank = 158;
constexpr int kLateInBlank = 73;

// The voices' phases within the line.
constexpr int kPhase0First = 10;
constexpr int kPhase1First = 38;
constexpr int kPhase0Second = 82;
constexpr int kPhase1Second = 150;

// The objects, as bits of the set of those lit at a dot, and the pairs' bits in the order that the reads give them.
constexpr unsigned kP0 = 0x01;
constexpr unsigned kP1 = 0x02;
constexpr unsigned kM0 = 0x04;
constexpr unsigned kM1 = 0x08;
constexpr unsigned kBall = 0x10;
constexpr unsigned kField = 0x20;
constexpr std::array<unsigned, 16> kPairs = {
    kM0 | kP0,   kM0 | kP1,      // CXM0P: bit 6, bit 7
    kM1 | kP1,   kM1 | kP0,      // CXM1P
    kP0 | kBall, kP0 | kField,   // CXP0FB
    kP1 | kBall, kP1 | kField,   // CXP1FB
    kM0 | kBall, kM0 | kField,   // CXM0FB
    kM1 | kBall, kM1 | kField,   // CXM1FB
    0,           kBall | kField, // CXBLPF
    kM0 | kM1,   kP0 | kP1,      // CXPPMM
};
constexpr std::array<std::uint16_t, 64> make_collisions() {
  std::array<std::uint16_t, 64> table{};
  for (unsigned lit = 0; lit < table.size(); ++lit) {
    unsigned pairs = 0;
    for (std::size_t pair = 0; pair < kPairs.size(); ++pair) {
      if (kPairs[pair] != 0 && (lit & kPairs[pair]) == kPairs[pair]) {
        pairs |= 1u << pair;
      }
    }
    table[lit] = static_cast<std::uint16_t>(pairs);
  }
  return table;
}
constexpr auto kCollisions = make_collisions();

// A paddle input's capacitor fills through the paddle and 1.8K. With the paddle at its most it takes 379 lines to be
// read as high, and the time goes with the resistance. The level is counted so that `kFull` is read as high, and goes
// on to twice that.
constexpr std::int64_t kSeriesOhms = 1800;
constexpr std::int64_t kFull = std::int64_t{1} << 40;
constexpr std::int64_t kLongestClocks = 379 * Tia::kLineClocks;
constexpr std::int64_t kChargeOhms = kFull / kLongestClocks * (Tia::kPaddleOhms + kSeriesOhms);
// Through 1.8K to ground it is read as low after some 150 microseconds.
constexpr std::int64_t kDrain = kFull / 530;

std::int64_t charge_rate(const Tia::Pot& pot) {
  switch (pot.pull) {
  case Tia::Pot::Pull::Up:
    return kChargeOhms / (pot.ohms + kSeriesOhms);
  case Tia::Pot::Pull::Down:
    return -kDrain;
  default:
    return 0;
  }
}

} // namespace

void Tia::reset() {
  for (std::size_t i = 0; i < players_.size(); ++i) {
    players_[i].reset();
    missiles_[i].reset();
    voices_[i].reset();
  }
  ball_.reset();
  playfield_.reset();
  for (Charge& pot : pots_) {
    pot.level = 0;
  }
  line_.fill(0);
  dot_ = 0;
  shift_ = 0;
  sound_dot_ = 0;
  blank_ = true;
  longer_blank_ = false;
  moving_ = false;
  motion_clock_ = 0;
  vsync_ = false;
  vblank_ = false;
  dumped_ = false;
  latched_ = false;
  waiting_ = false;
  priority_ = Priority::Normal;
  score_ = false;
  player_colours_.fill(0);
  playfield_colour_ = 0;
  background_colour_ = 0;
  collisions_ = 0;
  trigger_latches_.fill(true);
  write_count_ = 0;
}

void Tia::set_revision(Revision revision) {
  revision_ = revision;
  const bool late_reset = revision == Revision::LightSixer;
  for (std::size_t i = 0; i < players_.size(); ++i) {
    players_[i].set_late_reset(late_reset);
    players_[i].set_inverted_phase(revision == Revision::KoolAidMan);
    players_[i].set_short_late_hmove(revision == Revision::FlashMenu);
    missiles_[i].set_late_reset(late_reset || revision == Revision::JuniorMissile);
    missiles_[i].set_inverted_phase(revision == Revision::CosmicArk);
  }
  ball_.set_late_reset(late_reset);
}

// ---- the line ----

bool Tia::tick() {
  tick_voices();
  charge_pots();
  if (write_count_ != 0) {
    run_queue();
  }
  if (moving_ && dot_ % 4 == 0) {
    move_objects();
  }
  if (dot_ == 0) {
    line_.fill(0);
  }
  if (blank_) {
    tick_blank();
  } else {
    tick_picture();
  }
  if (!vblank_) {
    const unsigned lit = (players_[0].on() ? kP0 : 0u) | (players_[1].on() ? kP1 : 0u) |
                         (missiles_[0].on() ? kM0 : 0u) | (missiles_[1].on() ? kM1 : 0u) | (ball_.on() ? kBall : 0u) |
                         (playfield_.on() ? kField : 0u);
    collisions_ = static_cast<std::uint16_t>(collisions_ | kCollisions[lit]);
  }
  ++dot_;
  if (dot_ < kLineClocks) {
    return false;
  }
  next_line();
  return true;
}

void Tia::move_objects() {
  const int clock = motion_clock_ > 15 ? 0 : motion_clock_;
  bool any = false;
  for (std::size_t i = 0; i < players_.size(); ++i) {
    missiles_[i].move_clock(clock, dot_, blank_);
    players_[i].move_clock(clock, dot_, blank_);
    any = any || missiles_[i].moving() || players_[i].moving();
  }
  ball_.move_clock(clock, dot_, blank_);
  moving_ = any || ball_.moving();
  ++motion_clock_;
}

void Tia::tick_blank() {
  for (std::size_t i = 0; i < players_.size(); ++i) {
    missiles_[i].tick_blanked();
    players_[i].tick_blanked();
  }
  ball_.tick_blanked();
  if (dot_ == 0) {
    longer_blank_ = false;
  } else if (dot_ == kBlankClocks - 1 + (longer_blank_ ? kBlankLonger : 0)) {
    blank_ = false;
  }
  if (longer_blank_ && dot_ - shift_ >= kBlankClocks) {
    playfield_.tick(dot_ - kBlankClocks - shift_);
  }
}

void Tia::tick_picture() {
  const int x = dot_ - kBlankClocks - shift_;
  playfield_.tick(x);
  for (std::size_t i = 0; i < players_.size(); ++i) {
    players_[i].tick();
    missiles_[i].tick(dot_, true);
    missiles_[i].follow(players_[i]);
  }
  ball_.tick(true);
  if (!vblank_ && x >= 0 && x < kDots) {
    line_[static_cast<std::size_t>(x)] = colour(x);
  }
}

std::uint8_t Tia::colour(int x) const {
  const bool first = players_[0].on() || missiles_[0].on();
  const bool second = players_[1].on() || missiles_[1].on();
  const bool field = playfield_.on();
  const int half = kDots / 2 - (revision_ == Revision::Matchie ? 1 : 0);
  const std::uint8_t field_colour = score_ ? player_colours_[x < half ? 0 : 1] : playfield_colour_;
  if (priority_ == Priority::Playfield) {
    if (field) {
      return field_colour;
    }
    if (ball_.on()) {
      return playfield_colour_;
    }
  }
  if (first) {
    return player_colours_[0];
  }
  if (priority_ == Priority::Score && field) {
    return field_colour;
  }
  if (second) {
    return player_colours_[1];
  }
  if (field) {
    return field_colour;
  }
  return ball_.on() ? playfield_colour_ : background_colour_;
}

void Tia::next_line() {
  dot_ = 0;
  shift_ = 0;
  blank_ = true;
  waiting_ = false;
  for (std::size_t i = 0; i < players_.size(); ++i) {
    missiles_[i].latch();
    players_[i].latch();
  }
  ball_.latch();
  playfield_.next_line();
}

// RSYNC ends the line three clocks on, whatever was left of it.
void Tia::resync() {
  constexpr int kNearEnd = kLineClocks - 3;
  const int x = std::max(dot_ - kBlankClocks, 0);
  std::fill(line_.begin() + std::min(x, kDots), line_.end(), std::uint8_t{0});
  shift_ = kNearEnd - dot_;
  dot_ = kNearEnd;
}

// ---- the voices and the inputs ----

void Tia::tick_voices() {
  ++sound_dot_;
  switch (sound_dot_) {
  case kPhase0First:
  case kPhase0Second:
    voices_[0].phase0();
    voices_[1].phase0();
    break;
  case kPhase1First:
  case kPhase1Second:
    voices_[0].phase1();
    voices_[1].phase1();
    break;
  case kLineClocks:
    sound_dot_ = 0;
    break;
  default:
    break;
  }
}

void Tia::charge_pots() {
  if (dumped_) {
    return;
  }
  for (Charge& pot : pots_) {
    pot.level = std::clamp(pot.level + pot.rate, std::int64_t{0}, 2 * kFull);
  }
}

void Tia::set_pot(std::size_t index, Pot pot) {
  Charge& charge = pots_[index];
  if (pot == charge.wired) {
    return;
  }
  charge.wired = pot;
  charge.rate = charge_rate(pot);
}

std::uint8_t Tia::peek(std::uint8_t address) const {
  const std::size_t reg = address & 0x0F;
  if (reg < 8) {
    return static_cast<std::uint8_t>(((collisions_ >> (2 * reg)) & 3) << 6);
  }
  if (reg < 8 + kPots) {
    return pots_[reg - 8].level >= kFull ? 0x80 : 0;
  }
  if (reg < 14) {
    const std::size_t index = reg - 12;
    return !triggers_[index] && (!latched_ || trigger_latches_[index]) ? 0x80 : 0;
  }
  return 0;
}

std::uint8_t Tia::read(std::uint8_t address) {
  const std::size_t reg = address & 0x0F;
  if (latched_ && (reg == 12 || reg == 13)) {
    trigger_latches_[reg - 12] = trigger_latches_[reg - 12] && !triggers_[reg - 12];
  }
  return peek(address);
}

// ---- the registers ----

int Tia::reset_count() const {
  if (!blank_) {
    return tia::kResetInFrame;
  }
  return dot_ >= kLateInBlank ? kResetLateInBlank : kResetInBlank;
}

void Tia::queue(std::uint8_t address, std::uint8_t value, int clocks) {
  // A second write to a register before the first has worked takes its place
  const auto end = writes_.begin() + write_count_;
  const auto same = std::remove_if(writes_.begin(), end, [address](const Write& w) { return w.address == address; });
  write_count_ = static_cast<std::uint8_t>(same - writes_.begin());
  if (write_count_ < kMostWrites) {
    writes_[write_count_++] = {address, value, static_cast<std::uint8_t>(clocks)};
  }
}

void Tia::run_queue() {
  std::size_t kept = 0;
  for (std::size_t i = 0; i < write_count_; ++i) {
    Write write = writes_[i];
    if (write.clocks == 0) {
      write_late(write.address, write.value);
    } else {
      --write.clocks;
      writes_[kept++] = write;
    }
  }
  write_count_ = static_cast<std::uint8_t>(kept);
}

void Tia::write(std::uint8_t address, std::uint8_t value) {
  const std::uint8_t reg = address & 0x3F;
  const auto colour_number = static_cast<std::uint8_t>(value & 0xFE);
  const int swap = revision_ == Revision::HeMan ? kDelayShape + 1 : kDelayShape;
  switch (reg) {
  case kVSYNC:
    vsync_ = (value & 0x02) != 0;
    break;
  case kVBLANK:
    latched_ = (value & 0x40) != 0;
    if (!latched_) {
      trigger_latches_.fill(true);
    }
    dumped_ = (value & 0x80) != 0;
    if (dumped_) {
      for (Charge& pot : pots_) {
        pot.level = 0;
      }
    }
    queue(reg, value, kDelayShape);
    break;
  case kWSYNC:
    waiting_ = dot_ != 0; // a write that ends with the line has nothing to wait for
    break;
  case kRSYNC:
    resync();
    break;
  case kNUSIZ0:
  case kNUSIZ1:
    missiles_[reg - kNUSIZ0].set_size(value);
    players_[reg - kNUSIZ0].set_size(value, blank_);
    break;
  case kCOLUP0:
  case kCOLUP1:
    player_colours_[reg - kCOLUP0] = colour_number;
    break;
  case kCOLUPF:
    if (revision_ == Revision::QuickStep) {
      queue(reg, colour_number, kDelayShape);
    } else {
      playfield_colour_ = colour_number;
    }
    break;
  case kCOLUBK:
    if (revision_ == Revision::Indy500) {
      queue(reg, colour_number, kDelayShape);
    } else {
      background_colour_ = colour_number;
    }
    break;
  case kCTRLPF:
    priority_ = (value & 0x04) != 0 ? Priority::Playfield : (value & 0x02) != 0 ? Priority::Score : Priority::Normal;
    score_ = (value & 0x06) == 0x02;
    playfield_.set_reflected((value & 0x01) != 0);
    ball_.set_size(value);
    break;
  case kPF0:
  case kPF1:
  case kPF2:
    queue(reg, value, revision_ == Revision::Pesco ? kDelayPlayfield + 1 : kDelayPlayfield);
    break;
  case kRESP0:
  case kRESP1:
    players_[reg - kRESP0].reset_position(reset_count(), just_moved());
    break;
  case kRESM0:
  case kRESM1:
    missiles_[reg - kRESM0].reset_position(reset_count(), blank_, just_moved());
    break;
  case kRESBL:
    ball_.reset_position(reset_count(), just_moved());
    break;
  case kAUDC0:
  case kAUDC1:
    voices_[reg - kAUDC0].set_control(value);
    break;
  case kAUDF0:
  case kAUDF1:
    voices_[reg - kAUDF0].set_divider(value);
    break;
  case kAUDV0:
  case kAUDV1:
    voices_[reg - kAUDV0].set_volume(value);
    break;
  case kGRP0:
    queue(reg, value, kDelayShape);
    queue(kShuffleP1, 0, swap);
    break;
  case kGRP1:
    queue(reg, value, kDelayShape);
    queue(kShuffleP0, 0, swap);
    queue(kShuffleBall, 0, kDelayShape);
    break;
  case kREFP0:
  case kREFP1:
  case kENAM0:
  case kENAM1:
  case kENABL:
    queue(reg, value, kDelayShape);
    break;
  case kHMP0:
  case kHMP1:
  case kHMM0:
  case kHMM1:
  case kHMBL:
  case kHMCLR:
    queue(reg, value, kDelayMotion);
    break;
  case kVDELP0:
  case kVDELP1:
    players_[reg - kVDELP0].set_delayed((value & 0x01) != 0);
    break;
  case kVDELBL:
    ball_.set_delayed((value & 0x01) != 0);
    break;
  case kRESMP0:
  case kRESMP1:
    missiles_[reg - kRESMP0].set_locked((value & 0x02) != 0);
    break;
  case kHMOVE:
    queue(reg, value, kDelayMove);
    break;
  case kCXCLR:
    collisions_ = 0;
    break;
  default:
    break;
  }
}

void Tia::write_late(std::uint8_t address, std::uint8_t value) {
  switch (address) {
  case kVBLANK:
    vblank_ = (value & 0x02) != 0;
    break;
  case kCOLUPF:
    playfield_colour_ = value;
    break;
  case kCOLUBK:
    background_colour_ = value;
    break;
  case kREFP0:
  case kREFP1:
    players_[address - kREFP0].set_reflected((value & 0x08) != 0);
    break;
  case kPF0:
  case kPF1:
  case kPF2:
    playfield_.set(address - kPF0, value);
    break;
  case kGRP0:
  case kGRP1:
    players_[address - kGRP0].set_graphics(value);
    break;
  case kENAM0:
  case kENAM1:
    missiles_[address - kENAM0].set_enabled((value & 0x02) != 0);
    break;
  case kENABL:
    ball_.set_enabled((value & 0x02) != 0);
    break;
  case kHMP0:
  case kHMP1:
    players_[address - kHMP0].set_motion(value);
    break;
  case kHMM0:
  case kHMM1:
    missiles_[address - kHMM0].set_motion(value);
    break;
  case kHMBL:
    ball_.set_motion(value);
    break;
  case kHMCLR:
    for (std::size_t i = 0; i < players_.size(); ++i) {
      players_[i].set_motion(0);
      missiles_[i].set_motion(0);
    }
    ball_.set_motion(0);
    break;
  case kHMOVE:
    motion_clock_ = 0;
    moving_ = true;
    longer_blank_ = true;
    for (std::size_t i = 0; i < players_.size(); ++i) {
      players_[i].start_moving();
      missiles_[i].start_moving();
    }
    ball_.start_moving();
    break;
  case kShuffleP0:
  case kShuffleP1:
    players_[address - kShuffleP0].shuffle();
    break;
  case kShuffleBall:
    ball_.shuffle();
    break;
  default:
    break;
  }
}

void Tia::sync_state(emu::StateArchive& archive) {
  archive.section("tia", 1, [&] {
    archive.sync("dot", dot_);
    archive.sync("shift", shift_);
    archive.sync("sound_dot", sound_dot_);
    archive.sync("blank", blank_);
    archive.sync("longer_blank", longer_blank_);
    archive.sync("moving", moving_);
    archive.sync("motion_clock", motion_clock_);
    archive.sync("vsync", vsync_);
    archive.sync("vblank", vblank_);
    archive.sync("dumped", dumped_);
    archive.sync("latched", latched_);
    archive.sync("waiting", waiting_);
    archive.sync("score", score_);
    auto priority = static_cast<std::uint8_t>(priority_);
    archive.sync("priority", priority);
    priority_ =
        priority <= static_cast<std::uint8_t>(Priority::Playfield) ? static_cast<Priority>(priority) : Priority::Normal;
    archive.sync_array("line", std::span(line_));
    archive.sync_array("player_colours", std::span(player_colours_));
    archive.sync("playfield_colour", playfield_colour_);
    archive.sync("background_colour", background_colour_);
    archive.sync("collisions", collisions_);
    for (std::size_t i = 0; i < triggers_.size(); ++i) {
      const std::string number = std::to_string(i);
      archive.sync("trigger" + number, triggers_[i]);
      archive.sync("trigger_latch" + number, trigger_latches_[i]);
      players_[i].sync_state(archive, "player" + number);
      missiles_[i].sync_state(archive, "missile" + number);
      voices_[i].sync_state(archive, "voice" + number);
    }
    ball_.sync_state(archive, "ball");
    playfield_.sync_state(archive);
    for (std::size_t i = 0; i < pots_.size(); ++i) {
      Charge& pot = pots_[i];
      const std::string number = std::to_string(i);
      auto pull = static_cast<std::uint8_t>(pot.wired.pull);
      archive.sync("pull" + number, pull);
      pot.wired.pull =
          pull <= static_cast<std::uint8_t>(Pot::Pull::Down) ? static_cast<Pot::Pull>(pull) : Pot::Pull::None;
      archive.sync("ohms" + number, pot.wired.ohms);
      pot.wired.ohms = std::max(pot.wired.ohms, 0);
      pot.rate = charge_rate(pot.wired);
      archive.sync("charge" + number, pot.level);
    }
    archive.sync("write_count", write_count_);
    write_count_ = std::min(write_count_, static_cast<std::uint8_t>(kMostWrites));
    for (std::size_t i = 0; i < writes_.size(); ++i) {
      // What has gone out of the queue is no part of the state
      Write& write = writes_[i];
      write = i < write_count_ ? write : Write{};
      const std::string number = std::to_string(i);
      archive.sync("write_address" + number, write.address);
      archive.sync("write_value" + number, write.value);
      archive.sync("write_clocks" + number, write.clocks);
    }
  });
  dot_ = std::clamp(dot_, 0, kLineClocks - 1);
  sound_dot_ = std::clamp(sound_dot_, 0, kLineClocks - 1);
}

} // namespace vitrine::devices
