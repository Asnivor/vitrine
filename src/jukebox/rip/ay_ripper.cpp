// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/rip/ay_ripper.h"

#include "cores/jukebox/jukebox.h"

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

// The routine that plays: from the interrupt, the one the handler calls on the way to the writes (or
// the handler itself); from the main program, the routine nearest the writes.
std::uint16_t play_of(const std::vector<std::uint16_t>& path, bool main_loop) {
  if (main_loop) {
    return path.back();
  }
  return path.size() > 1 ? path[1] : path.front();
}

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
  if (beeper_capture_pending_ && !interrupt) {
    beeper_capture_pending_ = false;
    capture_cpu();
  }
  while (!stack_.empty() && sp > stack_.back().sp) {
    if (stack_.back().interrupt && beeper_following_) {
      if (auto* debug = session_.core().service<emu::Debuggable>()) {
        irq_total_ += debug->total_cycles() - irq_start_;
        ++irq_count_;
      }
    }
    stack_.pop_back();
  }
  if (interrupt) {
    ++counts_.interrupts;
    if (beeper_following_) {
      if (auto* debug = session_.core().service<emu::Debuggable>()) {
        irq_start_ = debug->total_cycles();
      }
    }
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
      frame_all_ram_ = frame_all_ram_ || (last_1ffd_ & 1) != 0;
      ++counts_.interrupt_writes;
    } else {
      ++counts_.other_writes;
      // the main program's writes: every routine on the stack, as far as it was followed
      if (!stack_.empty()) {
        std::vector<std::uint16_t> routines;
        for (const auto& f : stack_) {
          routines.push_back(f.entry);
        }
        frame_main_path_ = frame_main_wrote_ ? common_prefix(frame_main_path_, routines) : routines;
        frame_main_wrote_ = true;
        frame_main_sp_ = static_cast<std::uint16_t>(stack_.front().sp + 2);
        frame_banks_ = static_cast<std::uint8_t>(frame_banks_ | (1 << (last_7ffd_ & 7)));
        frame_all_ram_ = frame_all_ram_ || (last_1ffd_ & 1) != 0;
      }
    }
  } else if ((port & 0x0001) == 0) {  // the ULA's port: the speaker is bit 4
    if (((value ^ last_fe_) & 0x10) != 0) {
      ++frame_beeps_;
    }
    last_fe_ = value;
  }
  if ((port & 0x0001) == 0) {
    return;
  }
  if ((port & 0xF002) == 0x1000) {  // &1FFD: the +3's paging (before &7FFD: both have A15 low)
    last_1ffd_ = value;
  } else if ((port & 0x8002) == 0) {  // &7FFD: the 128's paging
    last_7ffd_ = value;
  }
}

// &4000-&FFFF as the frame now ending began, with `bank` (if any) at &C000.
static std::vector<std::uint8_t> memory_with_bank(const std::vector<std::uint8_t>& bus, const std::vector<std::uint8_t>& banks,
                                                  int bank) {
  auto m = bus;
  if (bank >= 0 && !banks.empty()) {
    std::copy_n(banks.begin() + bank * 0x4000, 0x4000, m.begin() + 0x8000);
  }
  return m;
}

// The whole machine at this instruction boundary: the start of a beeper tune.
void AyRipper::capture_cpu() {
  auto* debug = session_.core().service<emu::Debuggable>();
  if (debug == nullptr) {
    return;
  }
  CpuState cpu;
  for (const auto& r : debug->registers()) {
    const auto v = static_cast<std::uint16_t>(r.value);
    if (r.name == "AF") cpu.af = v;
    else if (r.name == "BC") cpu.bc = v;
    else if (r.name == "DE") cpu.de = v;
    else if (r.name == "HL") cpu.hl = v;
    else if (r.name == "Shadow AF") cpu.af_ = v;
    else if (r.name == "Shadow BC") cpu.bc_ = v;
    else if (r.name == "Shadow DE") cpu.de_ = v;
    else if (r.name == "Shadow HL") cpu.hl_ = v;
    else if (r.name == "IX") cpu.ix = v;
    else if (r.name == "IY") cpu.iy = v;
    else if (r.name == "SP") cpu.sp = v;
    else if (r.name == "PC") cpu.pc = v;
    else if (r.name == "I") cpu.i = static_cast<std::uint8_t>(v);
    else if (r.name == "IM") cpu.im = static_cast<std::uint8_t>(v);
    else if (r.name == "IFF1") cpu.iff1 = v != 0;
  }
  beeper_tune_ = RippedTune{};
  beeper_tune_.beeper = true;
  beeper_tune_.cpu = cpu;
  beeper_tune_.play = cpu.pc;
  beeper_tune_.path = {cpu.pc};
  beeper_tune_.stack = cpu.sp;
  beeper_tune_.first_frame = session_.core().counters().frame;
  beeper_tune_.memory.resize(0xC000);
  for (std::size_t i = 0; i < beeper_tune_.memory.size(); ++i) {
    beeper_tune_.memory[i] = bus_->peek(0x4000 + i);  // as the CPU sees it now: the paged bank at &C000
  }
  beeper_tune_.start_registers = registers_;
  beeper_tune_.calls_rom = cpu.pc < 0x4000;
  beeper_following_ = true;
  irq_total_ = irq_count_ = 0;
}

void AyRipper::frame_done() {
  // Beeper music: the speaker changing level many times a frame (a tone of 1 kHz is 40 a frame),
  // for a few frames running. The machine is taken at the next instruction boundary.
  const bool busy = frame_beeps_ >= 40;
  beeper_run_ = busy ? beeper_run_ + 1 : 0;
  if (busy || frame_wrote_ || frame_main_wrote_) {
    ++counts_.music_frames;
  }
  if (beeper_following_) {
    if (beeper_tune_.beeps.size() < log_frames) {
      beeper_tune_.beeps.push_back(static_cast<std::uint16_t>(std::min<std::uint32_t>(frame_beeps_, 0xFFFF)));
    }
    beeper_quiet_ = busy ? 0 : beeper_quiet_ + 1;
    const bool done = beeper_tune_.beeps.size() >= log_frames || beeper_quiet_ > 50;
    if (done) {
      std::size_t busy_frames = 0;
      for (const auto b : beeper_tune_.beeps) {
        busy_frames += b >= 40 ? 1 : 0;
      }
      const bool known = std::any_of(tunes_.begin(), tunes_.end(), [&](const RippedTune& o) {
        return o.beeper && o.cpu.pc == beeper_tune_.cpu.pc && o.memory == beeper_tune_.memory;
      });
      if (irq_count_ > 0) {
        beeper_tune_.interrupt_tstates = static_cast<std::uint32_t>(irq_total_ / irq_count_);
      }
      if (busy_frames >= settle_frames && !known) {
        tunes_.push_back(beeper_tune_);
      }
      beeper_following_ = false;
      beeper_quiet_ = 0;
      beeper_cooldown_ = 50;  // the same tune going on is not a new one: wait for a second of quiet
    }
  } else if (beeper_cooldown_ > 0) {
    beeper_cooldown_ = busy ? 50 : beeper_cooldown_ - 1;
  } else if (beeper_run_ >= 3 && !beeper_capture_pending_) {
    beeper_capture_pending_ = true;
  }
  frame_beeps_ = 0;

  std::array<std::uint8_t, 14> regs{};
  std::copy_n(registers_.begin(), 14, regs.begin());

  // Music from the main program, when the interrupt plays none: followed the same way.
  bool frame_main = false;
  if (!frame_wrote_ && frame_main_wrote_ && !frame_main_path_.empty()) {
    frame_path_ = frame_main_path_;
    frame_wrote_ = true;
    frame_main = true;
    frame_irq_sp_ = frame_main_sp_;
  }
  const bool following = !current_path_.empty();
  const bool other_tune = following && frame_wrote_ && !frame_path_.empty() &&
                          (frame_main != current_main_ || play_of(frame_path_, frame_main) != play_of(current_path_, current_main_));
  if (following && (other_tune || (!frame_wrote_ && ++quiet_frames_ > 50))) {
    current_path_.clear();  // the tune has stopped, or another player took over
  }
  if (!current_path_.empty() && frame_wrote_) {
    quiet_frames_ = 0;
    ++current_frames_;
    const auto common = common_prefix(current_path_, frame_path_);
    if (!common.empty()) {
      current_path_ = common;  // (an empty one keeps the last: at least the handler)
    }
    current_banks_ |= frame_banks_;
    current_rom_ |= frame_rom_;
    current_all_ram_ = current_all_ram_ || frame_all_ram_;
  }
  if (current_path_.empty() && frame_wrote_ && !frame_path_.empty()) {
    // a tune starts: the memory as this frame began holds the player before its first call
    current_path_ = frame_path_;
    current_main_ = frame_main;
    current_start_ = session_.core().counters().frame - 1;
    current_frames_ = 1;
    quiet_frames_ = 0;
    current_stack_ = frame_irq_sp_;
    start_memory_ = previous_memory_;
    start_banks_ = previous_banks_;
    start_registers_ = previous_registers_;
    current_log_.clear();
    current_banks_ = frame_banks_;
    current_all_ram_ = frame_all_ram_;
    current_rom_ = frame_rom_;
    current_taken_ = false;
    audible_taken_ = false;
  }
  // the first frame the tune is heard: a volume up on a channel
  if (!current_path_.empty() && !audible_taken_ && ((regs[8] | regs[9] | regs[10]) & 0x1F) != 0) {
    int bank = -1;
    for (int b = 0; b < 8; ++b) {
      if (((current_banks_ | frame_banks_) >> b) & 1) {
        bank = b;
      }
    }
    audible_memory_ = memory_with_bank(previous_memory_, previous_banks_, bank);
    audible_registers_ = previous_registers_;
    audible_offset_ = current_log_.size();  // the index this frame's registers get, just below
    audible_taken_ = true;
  }
  if (!current_path_.empty()) {
    if (current_log_.size() < log_frames) {
      current_log_.push_back(regs);
    }
    if (!current_taken_ && current_frames_ >= settle_frames) {
      RippedTune t;
      t.first_frame = current_start_;
      t.path = current_path_;
      t.main_loop = current_main_;
      t.play = play_of(current_path_, current_main_);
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
      t.all_ram = current_all_ram_;
      if (audible_taken_) {
        t.audible_memory = audible_memory_;
        t.audible_registers = audible_registers_;
        t.audible_offset = audible_offset_;
      }
      // The same player again, on the same bank: the tune going on after a pause, or restarting: not a
      // new tune (the first start is kept). A game's other tunes come from other players or INITs.
      const bool known = std::any_of(tunes_.begin(), tunes_.end(), [&](const RippedTune& o) {
        return o.play == t.play && o.bank == t.bank && o.main_loop == t.main_loop;
      });
      if (!known) {
        tunes_.push_back(std::move(t));
      }
      current_taken_ = true;
    }
    if (current_taken_ && !tunes_.empty() && tunes_.back().first_frame == current_start_) {
      tunes_.back().registers = current_log_;
      tunes_.back().path = current_path_;
      tunes_.back().play = play_of(current_path_, current_main_);
      int count = 0;
      for (int b = 0; b < 8; ++b) {
        count += (current_banks_ >> b) & 1;
      }
      tunes_.back().pages_memory = tunes_.back().pages_memory || count > 1;
      if (audible_taken_ && tunes_.back().audible_memory.empty()) {
        tunes_.back().audible_memory = audible_memory_;
        tunes_.back().audible_registers = audible_registers_;
        tunes_.back().audible_offset = audible_offset_;
      }
    }
  }

  snapshot();
  previous_registers_ = registers_;
  frame_path_.clear();
  frame_main_path_.clear();
  frame_wrote_ = frame_rom_ = frame_main_wrote_ = false;
  frame_banks_ = 0;
  frame_all_ram_ = false;
}

namespace {

// A beeper tune's song: INIT puts the registers back as they were in the game and jumps to where it
// was; it never returns (the tune is the game's own loop). INTERRUPT is 0, so if the game takes
// interrupts it finds its own handler, in its own memory, or the .ay's at &0038.
cores::ay::Song beeper_song(const RippedTune& tune, std::string name) {
  cores::ay::Song s;
  s.name = std::move(name);
  s.hi_reg = static_cast<std::uint8_t>(tune.cpu.af >> 8);
  s.lo_reg = static_cast<std::uint8_t>(tune.cpu.af & 0xFF);
  s.stack = 0x0400;  // the stub's own stack, below the game's memory
  s.init = kInitAddress;
  s.interrupt = 0;
  const auto& c = tune.cpu;
  constexpr std::uint16_t kTable = 0x0180;
  std::vector<std::uint8_t> code;
  auto word = [&](std::uint16_t v) {
    code.push_back(static_cast<std::uint8_t>(v & 0xFF));
    code.push_back(static_cast<std::uint8_t>(v >> 8));
  };
  code.push_back(0xF3);  // DI
  code.insert(code.end(), {0x3E, c.i, 0xED, 0x47});  // LD A,i : LD I,A
  code.insert(code.end(), {0xED, static_cast<std::uint8_t>(c.im == 2 ? 0x5E : c.im == 1 ? 0x56 : 0x46)});  // IM n
  code.push_back(0x31);  // LD SP,table
  word(kTable);
  // the shadow set first (popped into the main set, then swapped), then the main set, IX and IY
  code.insert(code.end(), {0xF1, 0xC1, 0xD1, 0xE1, 0xD9, 0x08});  // POP AF,BC,DE,HL : EXX : EX AF,AF'
  code.insert(code.end(), {0xF1, 0xC1, 0xD1, 0xE1});              // POP AF,BC,DE,HL
  code.insert(code.end(), {0xDD, 0xE1, 0xFD, 0xE1});              // POP IX : POP IY
  code.push_back(0x31);  // LD SP,sp
  word(c.sp);
  if (c.iff1) {
    code.push_back(0xFB);  // EI (taking effect after the JP)
  }
  code.push_back(0xC3);  // JP pc
  word(c.pc);
  s.blocks.push_back({kInitAddress, code});
  std::vector<std::uint8_t> table;
  for (const auto v : {c.af_, c.bc_, c.de_, c.hl_, c.af, c.bc, c.de, c.hl, c.ix, c.iy}) {
    table.push_back(static_cast<std::uint8_t>(v & 0xFF));
    table.push_back(static_cast<std::uint8_t>(v >> 8));
  }
  s.blocks.push_back({kTable, table});
  // With interrupts on, the game's handler (often the ROM's, scanning the keyboard) took time from the
  // loop every frame; this one at &0038 takes as long: PUSH AF : PUSH BC : LD BC,n : loop: DEC BC :
  // LD A,B : OR C : JR NZ,loop : POP BC : POP AF : EI : RET (61 + 26n T-states).
  if (c.iff1 && c.im != 2 && tune.interrupt_tstates > 100) {
    const auto n = static_cast<std::uint16_t>(std::clamp<std::uint32_t>((tune.interrupt_tstates - 61) / 26, 1, 0xFFFF));
    s.blocks.push_back({0x0038, {0xF5, 0xC5, 0x01, static_cast<std::uint8_t>(n & 0xFF), static_cast<std::uint8_t>(n >> 8),
                                 0x0B, 0x78, 0xB1, 0x20, 0xFB, 0xC1, 0xF1, 0xFB, 0xC9}});
  }
  return s;
}

} // namespace

cores::ay::Song to_song(const RippedTune& tune, std::string name) {
  if (tune.beeper) {
    auto s = beeper_song(tune, std::move(name));
    // the memory, as for any tune
    RippedTune memory_only = tune;
    memory_only.beeper = false;
    memory_only.pages_memory = false;
    auto rest = to_song(memory_only, "");
    for (std::size_t i = 1; i < rest.blocks.size(); ++i) {  // [0] is the AY INIT, not wanted here
      s.blocks.push_back(std::move(rest.blocks[i]));
    }
    return s;
  }
  if (tune.pages_memory) {
    throw std::runtime_error("the tune's player pages 128K memory: an .ay file can't hold it");
  }
  cores::ay::Song s;
  s.name = std::move(name);
  s.length_frames = static_cast<std::uint16_t>(std::min<std::uint32_t>(tune.length_frames, 0xFFFF));
  s.fade_frames = s.length_frames != 0 ? 50 * 5 : 0;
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
  // The memory as blocks, leaving out long runs of zeros (the player's memory starts zeroed) and the pages the
  // tune never read in its .ay (once that's known).
  auto m = tune.memory;
  if (tune.pages_read.size() == 256) {
    for (std::size_t i = 0; i < m.size(); ++i) {
      if (!tune.pages_read[(0x4000 + i) >> 8]) {
        m[i] = 0;
      }
    }
  }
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

bool same_music(const RippedTune& a, const RippedTune& b) {
  if (a.beeper != b.beeper) {
    return false;
  }
  if (a.beeper) {
    const auto n = std::min(a.beeps.size(), b.beeps.size());
    if (n < 200) {
      return false;
    }
    std::size_t close = 0;
    for (std::size_t i = 0; i < n; ++i) {
      close += std::abs(a.beeps[i] - b.beeps[i]) <= std::max(2, a.beeps[i] / 20) ? 1 : 0;
    }
    return close * 100 >= n * 95;
  }
  if (std::min(a.registers.size(), b.registers.size()) < 200) {
    return a.play == b.play && a.memory == b.memory;
  }
  // One may have been taken a little later than the other (at its first audible frame): the logs are
  // tried against each other up to a second apart, and must agree over at least four seconds.
  auto equal = [](const std::array<std::uint8_t, 14>& x, const std::array<std::uint8_t, 14>& y) {
    for (std::size_t r = 0; r < 14; ++r) {
      if ((x[r] & kRegisterMask[r]) != (y[r] & kRegisterMask[r])) {
        return false;
      }
    }
    return true;
  };
  for (int shift = -50; shift <= 50; ++shift) {
    std::size_t n = 0;
    bool all = true;
    for (std::size_t i = 0; i < a.registers.size() && all; ++i) {
      const auto j = static_cast<std::ptrdiff_t>(i) + shift;
      if (j < 0 || static_cast<std::size_t>(j) >= b.registers.size()) {
        continue;
      }
      all = equal(a.registers[i], b.registers[static_cast<std::size_t>(j)]);
      ++n;
    }
    if (all && n >= 200) {
      return true;
    }
  }
  return false;
}

namespace {

std::uint64_t register_hash(const std::array<std::uint8_t, 14>& r) {
  std::uint64_t hash = 14695981039346656037ull;
  for (std::size_t i = 0; i < 14; ++i) {
    hash = (hash ^ (r[i] & kRegisterMask[i])) * 1099511628211ull;
  }
  return hash;
}

// Whether `part`'s registers, as the game played it (at least 8 seconds of them), are a stretch of `whole`'s
// .ay as it plays.
bool is_part_of(const RippedTune& part, const RippedTune& whole) {
  if (part.beeper || whole.beeper || whole.played.empty() || part.registers.size() < 400) {
    return false;
  }
  std::vector<std::uint64_t> want;
  for (std::size_t i = 0; i < std::min<std::size_t>(part.registers.size(), 500); ++i) {
    want.push_back(register_hash(part.registers[i]));
  }
  return std::search(whole.played.begin(), whole.played.end(), want.begin(), want.end()) != whole.played.end();
}

} // namespace

void remove_duplicates(std::vector<RippedTune>& tunes) {
  std::vector<RippedTune> kept;
  for (auto& t : tunes) {
    const bool repeat = std::any_of(kept.begin(), kept.end(), [&](const RippedTune& k) { return same_music(k, t); });
    if (!repeat) {
      kept.push_back(std::move(t));
    }
  }
  tunes = std::move(kept);
  for (std::size_t j = 1; j < tunes.size(); ++j) {
    for (std::size_t k = 0; k < j; ++k) {
      if (tunes[k].part_of < 0 && is_part_of(tunes[j], tunes[k])) {
        tunes[j].part_of = static_cast<int>(k);
        break;
      }
    }
  }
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

namespace {

// How well each routine on the path plays the tune back from its memory and registers: the best.
std::pair<double, std::uint16_t> best_play(const RippedTune& tune);
std::uint32_t measure_length(RippedTune& tune);

} // namespace

namespace {

double verify_beeper(const RippedTune& tune) {
  const auto& factory = cores::jukebox_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("system", std::string("Spectrum"));
  cores::ay::File f;
  f.songs.push_back(to_song(tune, "check"));
  const auto bytes = cores::ay::write(f);
  if (!bytes) {
    return 0;
  }
  host::Session s(factory, sync, emu::SettingsValues(factory.settings_schema()));
  s.insert_media(0, *bytes, "check.ay");
  auto* beeps = s.core().service<emu::MemoryDomains>()->find("Beeper toggles");
  const auto idle = s.make_input();
  std::vector<int> got;
  for (std::size_t i = 0; i < tune.beeps.size() + 1; ++i) {
    s.run_frame(idle);
    got.push_back(beeps->peek(0) | (beeps->peek(1) << 8));
  }
  // frames whose counts agree within a few percent; the .ay may start a frame early or late
  double best = 0;
  for (int shift = -1; shift <= 1; ++shift) {
    std::size_t same = 0, n = 0;
    for (std::size_t i = 0; i < tune.beeps.size(); ++i) {
      const auto j = static_cast<std::ptrdiff_t>(i) + shift;
      if (j < 0 || static_cast<std::size_t>(j) >= got.size()) {
        continue;
      }
      ++n;
      const int want = tune.beeps[i], have = got[static_cast<std::size_t>(j)];
      same += std::abs(want - have) <= std::max(2, want / 20) ? 1 : 0;
    }
    if (n > 0) {
      best = std::max(best, static_cast<double>(same) / static_cast<double>(n));
    }
  }
  return best;
}

} // namespace

void verify(RippedTune& tune) {
  if (tune.beeper) {
    tune.match = verify_beeper(tune);
    tune.verified = true;
    return;
  }
  if (tune.pages_memory || tune.registers.empty()) {
    return;
  }
  auto [match, play] = best_play(tune);
  // the second start, at the first audible frame, if the first doesn't play back
  if (match < 0.9 && !tune.audible_memory.empty() && tune.audible_offset < tune.registers.size()) {
    RippedTune later = tune;
    later.memory = tune.audible_memory;
    later.start_registers = tune.audible_registers;
    later.registers.erase(later.registers.begin(), later.registers.begin() + static_cast<std::ptrdiff_t>(tune.audible_offset));
    const auto [m2, p2] = best_play(later);
    if (m2 > match) {
      later.first_frame = tune.first_frame + tune.audible_offset;
      later.audible_memory.clear();
      tune = std::move(later);
      match = m2;
      play = p2;
    }
  }
  tune.play = play;
  tune.match = std::max(match, 0.0);
  tune.verified = true;
  tune.length_frames = measure_length(tune);
  // the memory trimmed to the pages it read must play back as well, or it keeps all of it
  if (!tune.pages_read.empty() && best_play(tune).first < tune.match) {
    tune.pages_read.clear();
  }
}

std::uint32_t loop_length(const std::vector<std::uint64_t>& h, std::size_t min_period, std::size_t* period) {
  if (period != nullptr) {
    *period = 0;
  }
  const std::size_t n = h.size();
  if (n < 2 * min_period) {
    return 0;
  }
  // a steady end (the tune stopped): it ends where the steady state starts
  std::size_t steady = n - 1;
  while (steady > 0 && h[steady - 1] == h[n - 1]) {
    --steady;
  }
  if (n - steady >= 2 * min_period) {
    return steady > 0 ? static_cast<std::uint32_t>(steady) : 0;
  }
  for (std::size_t p = min_period; 2 * p <= n; ++p) {
    bool repeats = true;
    for (std::size_t i = n - p; i < n && repeats; ++i) {
      repeats = h[i] == h[i - p];
    }
    if (!repeats) {
      continue;
    }
    // every frame from k on repeats the one p before it: [k - p, k) is one time round the loop
    std::size_t k = n - p;
    while (k > p && h[k - 1] == h[k - 1 - p]) {
      --k;
    }
    if (period != nullptr) {
      *period = p;
    }
    return static_cast<std::uint32_t>(k);
  }
  return 0;
}

namespace {

// Plays the tune's .ay for up to 12 minutes, a hash of its AY registers a frame, and looks for its
// loop every 30 s of music (so a short tune stops early).
std::uint32_t measure_length(RippedTune& tune) {
  if (tune.beeper || tune.pages_memory) {
    return 0;
  }
  cores::ay::File f;
  f.songs.push_back(to_song(tune, "length"));
  const auto bytes = cores::ay::write(f);
  if (!bytes) {
    return 0;
  }
  const auto& factory = cores::jukebox_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("system", std::string("Spectrum"));
  host::Session s(factory, sync, emu::SettingsValues(factory.settings_schema()));
  s.insert_media(0, *bytes, "length.ay");
  auto* ay = s.core().service<emu::MemoryDomains>()->find("AY registers");
  auto* pages = s.core().service<emu::MemoryDomains>()->find("Pages read");
  // the pages the tune has read, kept as the length is found (whatever ends the search)
  const auto note_pages = [&] {
    if (pages != nullptr) {
      tune.pages_read.assign(256, false);
      for (std::size_t p = 0; p < 256; ++p) {
        tune.pages_read[p] = pages->peek(p) != 0;
      }
    }
  };
  const auto idle = s.make_input();
  s.run_frame(idle);  // the stub's frame
  std::vector<std::uint64_t> frames;
  constexpr std::size_t kLimit = 50 * 60 * 12, kStep = 50 * 30;
  frames.reserve(kLimit);
  while (frames.size() < kLimit) {
    s.run_frame(idle);
    std::uint64_t hash = 14695981039346656037ull;
    for (std::size_t r = 0; r < 14; ++r) {
      hash = (hash ^ (ay->peek(r) & kRegisterMask[r])) * 1099511628211ull;
    }
    frames.push_back(hash);
    if (frames.size() % kStep == 0) {
      if (const auto length = loop_length(frames); length != 0) {
        note_pages();
        tune.played = frames;
        return std::min<std::uint32_t>(length, 0xFFFF);  // (an .ay song's length is 16 bits)
      }
    }
  }
  note_pages();
  tune.played = std::move(frames);
  return 0;
}

std::pair<double, std::uint16_t> best_play(const RippedTune& tune) {
  const auto& factory = cores::jukebox_factory();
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
  if (tune.main_loop) {
    // from the main program: the routine nearest the writes first; the outer ones are the game's loops
    candidates.assign(tune.path.rbegin(), tune.path.rend());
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
  return {best, best_play};
}

} // namespace

} // namespace vitrine::jukebox
