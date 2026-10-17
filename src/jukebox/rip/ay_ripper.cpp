// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/rip/ay_ripper.h"

#include "cores/aymusic/aymusic.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::jukebox {

namespace {

// The bits of each AY register that do anything: what is compared.
constexpr std::array<std::uint8_t, 14> kRegisterMask = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F,
                                                        0x3F, 0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F};

std::vector<std::uint16_t> common_prefix(const std::vector<std::uint16_t>& a, const std::vector<std::uint16_t>& b) {
  std::size_t n = 0;
  while (n < a.size() && n < b.size() && a[n] == b[n]) {
    ++n;
  }
  return {a.begin(), a.begin() + static_cast<std::ptrdiff_t>(n)};
}

// The routine that plays: the one the handler calls on the way to the writes, or the handler itself.
std::uint16_t play_of(const std::vector<std::uint16_t>& path) { return path.size() > 1 ? path[1] : path.front(); }

constexpr std::uint16_t kInitAddress = 0x0100;  // the AY set-up the .ay starts with: free in an .ay

} // namespace

AyRipper::AyRipper(host::Session& session) : session_(session) {
  auto* hooks = session.core().service<emu::ExecHooks>();
  auto* domains = session.core().service<emu::MemoryDomains>();
  bus_ = domains != nullptr ? domains->find("System Bus") : nullptr;
  // "RAM - BANK n", some with a note after it ("RAM - BANK 5 (Screen)")
  for (int b = 0; b < 8 && domains != nullptr; ++b) {
    const auto name = "RAM - BANK " + std::to_string(b);
    for (auto* d : domains->domains()) {
      if (d->name() == name || d->name().starts_with(name + " (")) {
        bank_domains_[static_cast<std::size_t>(b)] = d;
      }
    }
  }
  if (std::any_of(bank_domains_.begin(), bank_domains_.end(), [](auto* d) { return d == nullptr || d->size() < 0x4000; })) {
    bank_domains_ = {};  // a 48K: what the bus shows is all there is
  }
  if (hooks == nullptr || bus_ == nullptr ||
      !hooks->set_step_hook([this](const emu::ExecHooks::Step& s) { step(s.pc, s.sp, s.interrupt); }) ||
      !hooks->set_port_write_hook([this](std::uint64_t port, std::uint8_t v) { port_write(port, v); })) {
    throw std::runtime_error("this machine can't be watched for its music");
  }
  snapshot();
}

AyRipper::~AyRipper() {
  if (auto* hooks = session_.core().service<emu::ExecHooks>()) {
    hooks->set_step_hook({});
    hooks->set_port_write_hook({});
  }
}

void AyRipper::snapshot() {
  previous_memory_.resize(0xC000);
  for (std::size_t i = 0; i < previous_memory_.size(); ++i) {
    previous_memory_[i] = bus_->peek(0x4000 + i);
  }
  if (bank_domains_[0] != nullptr) {
    previous_banks_.resize(8 * 0x4000);
    for (std::size_t b = 0; b < 8; ++b) {
      for (std::size_t i = 0; i < 0x4000; ++i) {
        previous_banks_[b * 0x4000 + i] = bank_domains_[b]->peek(i);
      }
    }
  }
}

// Follows calls and interrupts as a shadow stack of routine entries: a CALL or RST that pushed its
// return address enters a routine, an interrupt enters its handler, and a routine is left once the
// stack pointer rises above where it was on entry (RET, or anything that unwinds past it).
void AyRipper::step(std::uint64_t pc64, std::uint64_t sp64, bool interrupt) {
  const auto pc = static_cast<std::uint16_t>(pc64);
  const auto sp = static_cast<std::uint16_t>(sp64);
  while (!stack_.empty() && sp > stack_.back().sp) {
    stack_.pop_back();
  }
  if (interrupt) {
    ++counts_.interrupts;
    stack_.push_back({pc, sp, true});
    frame_irq_sp_ = static_cast<std::uint16_t>(sp + 2);
  } else if (prev_was_call_ && sp == static_cast<std::uint16_t>(prev_sp_ - 2)) {
    stack_.push_back({pc, sp, false});
  }
  if (stack_.size() > 256) {
    stack_.erase(stack_.begin(), stack_.begin() + 128);  // lost track (a stack switch): keep going
  }
  // a routine the handler calls that runs code in the ROM
  if (pc < 0x4000 && stack_.size() >= 2) {
    for (std::size_t i = stack_.size() - 1; i-- > 0;) {
      if (stack_[i].interrupt) {
        frame_rom_ = true;
        break;
      }
    }
  }
  const auto op = static_cast<std::uint8_t>(bus_->peek(pc));
  prev_was_call_ = op == 0xCD || (op & 0xC7) == 0xC4 || (op & 0xC7) == 0xC7;
  prev_pc_ = pc;
  prev_sp_ = sp;
}

std::optional<std::vector<std::uint16_t>> AyRipper::interrupt_path() const {
  for (std::size_t i = stack_.size(); i-- > 0;) {
    if (stack_[i].interrupt) {
      std::vector<std::uint16_t> path;
      for (std::size_t j = i; j < stack_.size(); ++j) {
        path.push_back(stack_[j].entry);
      }
      return path;
    }
  }
  return std::nullopt;
}

void AyRipper::port_write(std::uint64_t port64, std::uint8_t value) {
  const auto port = static_cast<std::uint16_t>(port64);
  if ((port & 0xC002) == 0xC000) {  // &FFFD: select
    selected_ = value & 0x0F;
  } else if ((port & 0xC002) == 0x8000) {  // &BFFD: write
    registers_[static_cast<std::size_t>(selected_)] = value;
    if (const auto path = interrupt_path()) {
      frame_path_ = frame_wrote_ ? common_prefix(frame_path_, *path) : *path;
      frame_wrote_ = true;
      frame_banks_ = static_cast<std::uint8_t>(frame_banks_ | (1 << (last_7ffd_ & 7)));
      ++counts_.interrupt_writes;
    } else {
      ++counts_.other_writes;
    }
  } else if ((port & 0x8002) == 0) {  // &7FFD: the 128's paging
    last_7ffd_ = value;
  }
}

void AyRipper::frame_done() {
  std::array<std::uint8_t, 14> regs{};
  std::copy_n(registers_.begin(), 14, regs.begin());

  const bool following = !current_path_.empty();
  const bool other_tune = following && frame_wrote_ && !frame_path_.empty() && play_of(frame_path_) != play_of(current_path_);
  if (following && (other_tune || (!frame_wrote_ && ++quiet_frames_ > 50))) {
    current_path_.clear();  // the tune has stopped, or another player took over
  }
  if (!current_path_.empty() && frame_wrote_) {
    quiet_frames_ = 0;
    ++current_frames_;
    current_path_ = common_prefix(current_path_, frame_path_);
    if (current_path_.empty()) {
      current_path_ = frame_path_;  // keep at least the handler
    }
    current_banks_ |= frame_banks_;
    current_rom_ |= frame_rom_;
  }
  if (current_path_.empty() && frame_wrote_ && !frame_path_.empty()) {
    // a tune starts: the memory as this frame began holds the player before its first call
    current_path_ = frame_path_;
    current_start_ = session_.core().counters().frame - 1;
    current_frames_ = 1;
    quiet_frames_ = 0;
    current_stack_ = frame_irq_sp_;
    start_memory_ = previous_memory_;
    start_banks_ = previous_banks_;
    start_registers_ = previous_registers_;
    current_log_.clear();
    current_banks_ = frame_banks_;
    current_rom_ = frame_rom_;
    current_taken_ = false;
  }
  if (!current_path_.empty()) {
    if (current_log_.size() < log_frames) {
      current_log_.push_back(regs);
    }
    if (!current_taken_ && current_frames_ >= settle_frames) {
      RippedTune t;
      t.first_frame = current_start_;
      t.path = current_path_;
      t.play = play_of(current_path_);
      t.stack = current_stack_;
      t.memory = start_memory_;
      t.start_registers = start_registers_;
      // On a 128K, the bank the music played from goes at &C000, as it was when the tune began. Music
      // spread over more than one bank can't be an .ay.
      if (!start_banks_.empty()) {
        int count = 0;
        for (int b = 0; b < 8; ++b) {
          if ((current_banks_ >> b) & 1) {
            ++count;
            t.bank = b;
          }
        }
        t.pages_memory = count > 1;
        if (t.bank >= 0) {
          std::copy_n(start_banks_.begin() + t.bank * 0x4000, 0x4000, t.memory.begin() + 0x8000);
        }
      }
      t.calls_rom = current_rom_;
      // the same player and memory found again (a tune restarting): not a new tune
      const bool known = std::any_of(tunes_.begin(), tunes_.end(), [&](const RippedTune& o) {
        return o.play == t.play && o.memory == t.memory;
      });
      if (!known) {
        tunes_.push_back(std::move(t));
      }
      current_taken_ = true;
    }
    if (current_taken_ && !tunes_.empty() && tunes_.back().first_frame == current_start_) {
      tunes_.back().registers = current_log_;
      tunes_.back().path = current_path_;
      tunes_.back().play = play_of(current_path_);
      int count = 0;
      for (int b = 0; b < 8; ++b) {
        count += (current_banks_ >> b) & 1;
      }
      tunes_.back().pages_memory = tunes_.back().pages_memory || count > 1;
    }
  }

  snapshot();
  previous_registers_ = registers_;
  frame_path_.clear();
  frame_wrote_ = frame_rom_ = false;
  frame_banks_ = 0;
}

cores::ay::Song to_song(const RippedTune& tune, std::string name) {
  if (tune.pages_memory) {
    throw std::runtime_error("the tune's player pages 128K memory: an .ay file can't hold it");
  }
  cores::ay::Song s;
  s.name = std::move(name);
  s.length_frames = 0;
  s.fade_frames = 0;
  s.hi_reg = 0x5C;  // IY = &5C3A, as BASIC leaves it, for players that expect it
  s.lo_reg = 0x3A;
  s.stack = tune.stack;
  s.init = kInitAddress;
  s.interrupt = tune.play;
  // INIT puts the AY's registers as they were when the tune began, for players that only write
  // what changes: LD BC,&FFFD : LD A,r : OUT (C),A : LD B,&BF : LD A,v : OUT (C),A ... RET
  std::vector<std::uint8_t> init;
  for (int r = 0; r < 14; ++r) {
    const auto v = tune.start_registers[static_cast<std::size_t>(r)];
    const std::vector<std::uint8_t> set = {0x01, 0xFD, 0xFF, 0x3E, static_cast<std::uint8_t>(r), 0xED, 0x79,
                                           0x06, 0xBF, 0x3E, v, 0xED, 0x79};
    init.insert(init.end(), set.begin(), set.end());
  }
  init.push_back(0xC9);
  s.blocks.push_back({kInitAddress, std::move(init)});
  // The memory as blocks, leaving out long runs of zeros (the player's memory starts zeroed).
  const auto& m = tune.memory;
  std::size_t i = 0;
  while (i < m.size()) {
    while (i < m.size() && m[i] == 0) {
      ++i;
    }
    if (i >= m.size()) {
      break;
    }
    std::size_t end = i, zeros = 0;
    while (end < m.size() && zeros < 64) {
      zeros = m[end] == 0 ? zeros + 1 : 0;
      ++end;
    }
    end -= zeros;
    s.blocks.push_back({static_cast<std::uint16_t>(0x4000 + i), {m.begin() + static_cast<std::ptrdiff_t>(i),
                                                                 m.begin() + static_cast<std::ptrdiff_t>(end)}});
    i = end;
  }
  return s;
}

cores::ay::File to_file(const std::vector<RippedTune>& tunes, const std::string& game, const std::string& author) {
  cores::ay::File f;
  f.author = author;
  f.misc = game + " (ripped by Vitrine)";
  for (std::size_t i = 0; i < tunes.size(); ++i) {
    f.songs.push_back(to_song(tunes[i], game + (tunes.size() > 1 ? " " + std::to_string(i + 1) : "")));
  }
  return f;
}

void verify(RippedTune& tune) {
  if (tune.pages_memory || tune.registers.empty()) {
    return;
  }
  const auto& factory = cores::aymusic_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("system", std::string("Spectrum"));
  double best = -1;
  std::uint16_t best_play = tune.play;
  // The routine the handler calls first, then deeper ones, the handler itself last: on a tie the
  // one nearest the handler wins, as a deeper one may leave out per-frame work the check is too
  // short to show.
  std::vector<std::uint16_t> candidates(tune.path.begin() + (tune.path.size() > 1 ? 1 : 0), tune.path.end());
  if (tune.path.size() > 1) {
    candidates.push_back(tune.path.front());
  }
  for (const auto play : candidates) {
    RippedTune t = tune;
    t.play = play;
    cores::ay::File f;
    f.songs.push_back(to_song(t, "check"));
    const auto bytes = cores::ay::write(f);
    if (!bytes) {
      continue;
    }
    host::Session s(factory, sync, emu::SettingsValues(factory.settings_schema()));
    s.insert_media(0, *bytes, "check.ay");
    auto* ay = s.core().service<emu::MemoryDomains>()->find("AY registers");
    const auto idle = s.make_input();
    s.run_frame(idle);  // the stub's frame: INIT, then HALT until the first interrupt
    std::size_t same = 0;
    for (const auto& want : tune.registers) {
      s.run_frame(idle);
      bool equal = true;
      for (std::size_t r = 0; r < 14 && equal; ++r) {
        equal = (ay->peek(r) & kRegisterMask[r]) == (want[r] & kRegisterMask[r]);
      }
      same += equal ? 1 : 0;
    }
    const double match = static_cast<double>(same) / static_cast<double>(tune.registers.size());
    if (match > best) {
      best = match;
      best_play = play;
    }
  }
  tune.play = best_play;
  tune.match = std::max(best, 0.0);
  tune.verified = true;
}

} // namespace vitrine::jukebox
