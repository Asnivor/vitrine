// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/debug/debugger.h"

#include "emu/state_archive.h"
#include "host/session.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace vitrine::host {

namespace {

std::string upper_word(std::string_view text, std::size_t& at) {
  while (at < text.size() && (text[at] == ' ' || text[at] == '\t')) {
    ++at;
  }
  std::string word;
  while (at < text.size() && text[at] != ' ' && text[at] != '\t') {
    word.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(text[at]))));
    ++at;
  }
  return word;
}

std::string hex(std::uint64_t value) { return std::format("{:04X}", value); }

} // namespace

const char* breakpoint_kind_name(Breakpoint::Kind kind) {
  switch (kind) {
  case Breakpoint::Kind::Execute: return "Execute";
  case Breakpoint::Kind::Change: return "Change";
  case Breakpoint::Kind::Read: return "Read";
  case Breakpoint::Kind::Write: return "Write";
  }
  return "?";
}

FlowKind classify_flow(std::string_view disassembly) {
  std::size_t at = 0;
  const auto first = upper_word(disassembly, at);
  static constexpr std::string_view kCalls[] = {"CALL", "RST", "JSR", "BSR", "LBSR", "JSL", "CALLF", "SWI", "SWI2", "SWI3", "BRK"};
  static constexpr std::string_view kReturns[] = {"RET", "RETI", "RETN", "RTS", "RTI", "RTL", "RETF"};
  for (const auto c : kCalls) {
    if (first == c) {
      return FlowKind::Call;
    }
  }
  for (const auto r : kReturns) {
    if (first == r) {
      return FlowKind::Return;
    }
  }
  // the 6809's PULS/PULU with PC in the register list is a return
  if (first == "PULS" || first == "PULU") {
    const auto rest = upper_word(disassembly, at);
    std::size_t start = 0;
    while (start <= rest.size()) {
      const auto comma = rest.find(',', start);
      const auto item = rest.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
      if (item == "PC") {
        return FlowKind::Return;
      }
      if (comma == std::string::npos) {
        break;
      }
      start = comma + 1;
    }
  }
  return FlowKind::Other;
}

Debugger::Debugger(Session& session) : session_(session), core_(session.core()) {
  hooks_ = core_.service<emu::ExecHooks>();
  if (hooks_ != nullptr) {
    // Probe the optional hooks once (an empty hook is no hook).
    step_hook_ = hooks_->set_step_hook({});
    access_hook_ = hooks_->set_ram_access_hook({});
  }
  session_.set_debugger(this);
}

Debugger::~Debugger() {
  settle();
  remove_hooks();
  session_.set_debugger(nullptr);
}

// ---- breakpoints ----

void Debugger::add_breakpoint(Breakpoint bp) {
  if (std::ranges::find(breakpoints_, bp) == breakpoints_.end()) {
    breakpoints_.push_back(std::move(bp));
  }
  install_hooks();
}

void Debugger::remove_breakpoint(std::size_t index) {
  if (index < breakpoints_.size()) {
    breakpoints_.erase(breakpoints_.begin() + static_cast<std::ptrdiff_t>(index));
  }
  install_hooks();
}

void Debugger::set_breakpoint_enabled(std::size_t index, bool enabled) {
  if (index < breakpoints_.size()) {
    breakpoints_[index].enabled = enabled;
  }
  install_hooks();
}

void Debugger::clear_breakpoints() {
  breakpoints_.clear();
  install_hooks();
}

void Debugger::toggle_breakpoint(std::uint64_t address) {
  const auto before = breakpoints_.size();
  std::erase_if(breakpoints_, [&](const Breakpoint& b) { return b.kind == Breakpoint::Kind::Execute && b.address == address; });
  if (breakpoints_.size() == before) {
    breakpoints_.push_back({Breakpoint::Kind::Execute, address, {}, true});
  }
  install_hooks();
}

bool Debugger::has_breakpoint(std::uint64_t address) const {
  return std::ranges::any_of(breakpoints_, [&](const Breakpoint& b) {
    return b.enabled && b.kind == Breakpoint::Kind::Execute && b.address == address;
  });
}

// ---- hooks ----

bool Debugger::armed() const {
  return goal_ != Goal::None || std::ranges::any_of(breakpoints_, [](const Breakpoint& b) { return b.enabled; });
}

bool Debugger::hooked() const { return armed() || has_listeners(); }

bool Debugger::has_listeners() const {
  return std::ranges::any_of(exec_listeners_, [](const ExecSlot& s) { return s.id >= 0; }) ||
         std::ranges::any_of(access_listeners_, [](const AccessSlot& s) { return s.id >= 0; });
}

int Debugger::add_exec_listener(ExecListener listener) {
  const int id = next_listener_++;
  exec_listeners_.push_back({id, std::move(listener)});
  install_hooks();
  return id;
}

int Debugger::add_access_listener(AccessListener listener) {
  const int id = next_listener_++;
  access_listeners_.push_back({id, std::move(listener)});
  install_hooks();
  return id;
}

void Debugger::remove_listener(int id) {
  // blanked, not erased: this may be called from inside a listener while the list is being walked
  for (auto& s : exec_listeners_) {
    if (s.id == id) {
      s.id = -1;
    }
  }
  for (auto& s : access_listeners_) {
    if (s.id == id) {
      s.id = -1;
    }
  }
}

void Debugger::install_hooks() {
  if (hooks_ == nullptr) {
    return;
  }
  if (!hooked() && !replaying_) {
    remove_hooks();
    return;
  }
  if (step_hook_) {
    hooks_->set_step_hook([this](const emu::ExecHooks::Step& s) { on_instruction(s.pc, s.interrupt); });
  } else {
    hooks_->set_exec_hook([this](std::uint64_t pc) { on_instruction(pc, false); });
  }
  if (access_hook_) {
    hooks_->set_ram_access_hook([this](std::uint64_t address, bool write) {
      if (!replaying_) {
        for (std::size_t i = 0; i < access_listeners_.size(); ++i) {  // (by index: a call may add one)
          if (access_listeners_[i].id >= 0) {
            access_listeners_[i].f(address, write);
          }
        }
      }
      for (const auto& b : breakpoints_) {
        if (b.enabled && b.address == address &&
            ((write && b.kind == Breakpoint::Kind::Write) || (!write && b.kind == Breakpoint::Kind::Read))) {
          access_hit_ = true;
          access_reason_ = std::format("{} {}", write ? "Write" : "Read", hex(address));
        }
      }
    });
  }
}

void Debugger::remove_hooks() {
  if (hooks_ == nullptr) {
    return;
  }
  if (step_hook_) {
    hooks_->set_step_hook({});
  } else {
    hooks_->set_exec_hook({});
  }
  if (access_hook_) {
    hooks_->set_ram_access_hook({});
  }
}

emu::MemoryDomain* Debugger::watch_domain(const std::string& name) const {
  auto* domains = core_.service<emu::MemoryDomains>();
  if (domains == nullptr) {
    return nullptr;
  }
  if (name.empty()) {
    return domains->main_memory();
  }
  for (auto* d : domains->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

void Debugger::record_watch_values() {
  watch_values_.assign(breakpoints_.size(), 0);
  for (std::size_t i = 0; i < breakpoints_.size(); ++i) {
    const auto& b = breakpoints_[i];
    if (b.kind == Breakpoint::Kind::Change) {
      if (auto* d = watch_domain(b.domain); d != nullptr && b.address < d->size()) {
        watch_values_[i] = d->peek(b.address);
      }
    }
  }
  access_hit_ = false;
}

std::optional<std::uint64_t> Debugger::program_counter() const {
  const auto* dbg = core_.service<emu::Debuggable>();
  const auto* dis = core_.service<emu::Disassembler>();
  if (dbg == nullptr || dis == nullptr) {
    return std::nullopt;
  }
  const auto name = dis->pc_register();
  for (const auto& r : dbg->registers()) {
    if (r.name == name) {
      return r.value;
    }
  }
  return std::nullopt;
}

// Called before every instruction while armed or replaying.
void Debugger::on_instruction(std::uint64_t pc, bool interrupt) {
  const std::uint64_t i = index_++;
  if (!replaying_) {
    for (std::size_t n = 0; n < exec_listeners_.size(); ++n) {  // (by index: a call may add one)
      if (exec_listeners_[n].id >= 0) {
        exec_listeners_[n].f(pc);
      }
    }
  }
  if (replaying_) {
    for (const auto& e : journal_) {
      if (e.instruction == i) {
        apply_edit(e);
      }
    }
    if (stop_at_ && i == *stop_at_) {
      thrown_at_ = i;
      throw DebugStop{};
    }
  }
  const bool too_early = after_frame_ && *after_frame_ == frame_ && i <= after_;
  const bool tracking = !(after_frame_ && *after_frame_ == frame_ && i < after_);
  bool met = goal_met(pc, interrupt, tracking);
  if (too_early) {
    met = false;
  }
  if (!met) {
    return;
  }
  if (throw_on_goal_) {
    thrown_at_ = i;
    stop_reason_ = hit_reason_;
    throw DebugStop{};
  }
  if (!hit_) {
    hit_ = i;
    hit_at_reason_ = hit_reason_;
  }
}

bool Debugger::goal_met(std::uint64_t pc, bool interrupt, bool tracking) {
  bool met = false;
  // Out: follow calls and returns (each judged by where the next instruction is: a conditional one not taken
  // falls through)
  bool returned = false;
  if (goal_ == Goal::Out && tracking) {
    if (last_pc_) {
      const bool taken = pc != last_fallthrough_;
      if (last_kind_ == FlowKind::Call && taken) {
        ++depth_;
      } else if (last_kind_ == FlowKind::Return && taken) {
        if (depth_ == 0) {
          returned = true;
        } else {
          --depth_;
        }
      }
    }
    if (interrupt && !returned) {
      ++depth_;  // the handler's return balances it
    }
    last_pc_ = pc;
    last_kind_ = FlowKind::Other;
    last_fallthrough_ = pc + 1;
    if (const auto* dis = core_.service<emu::Disassembler>(); dis != nullptr) {
      const auto d = dis->disassemble(pc);
      last_kind_ = classify_flow(d.text);
      last_fallthrough_ = pc + static_cast<std::uint64_t>(std::max(d.length, 1));
    }
  }
  switch (goal_) {
  case Goal::Into:
    met = true;
    hit_reason_ = "Step";
    break;
  case Goal::Over:
    met = pc == target_;
    hit_reason_ = "Step over";
    break;
  case Goal::RunTo:
    met = pc == target_;
    hit_reason_ = "Run to " + hex(target_);
    break;
  case Goal::Out:
    met = returned;
    hit_reason_ = "Step out";
    break;
  case Goal::None:
  case Goal::Breakpoints: break;
  }
  // breakpoints stop every kind of run
  for (std::size_t b = 0; b < breakpoints_.size(); ++b) {
    const auto& bp = breakpoints_[b];
    if (!bp.enabled) {
      continue;
    }
    if (bp.kind == Breakpoint::Kind::Execute && bp.address == pc) {
      if (!met) {
        hit_reason_ = "Breakpoint at " + hex(pc);
      }
      met = true;
    } else if (bp.kind == Breakpoint::Kind::Change && b < watch_values_.size()) {
      if (auto* d = watch_domain(bp.domain); d != nullptr && bp.address < d->size()) {
        const auto v = d->peek(bp.address);
        if (v != watch_values_[b]) {
          if (!met) {
            hit_reason_ = std::format("{} {} changed: {:02X} to {:02X}", d->name(), hex(bp.address), watch_values_[b], v);
          }
          watch_values_[b] = v;
          met = true;
        }
      }
    }
  }
  if (access_hit_) {
    access_hit_ = false;
    if (!met) {
      hit_reason_ = access_reason_;
    }
    met = true;
  }
  return met;
}

// ---- the session's side ----

void Debugger::save_core(std::vector<std::byte>& out) {
  out.clear();
  auto ar = emu::StateArchive::writer(out);
  core_.sync_state(ar);
}

void Debugger::load_core(const std::vector<std::byte>& in) {
  auto ar = emu::StateArchive::reader(in);
  core_.sync_state(ar);
}

void Debugger::before_frame(const emu::InputFrame& input, emu::RunFlags flags) {
  std::erase_if(exec_listeners_, [](const ExecSlot& s) { return s.id < 0; });
  std::erase_if(access_listeners_, [](const AccessSlot& s) { return s.id < 0; });
  if (!hooked()) {
    remove_hooks();
  }
  have_frame_ = false;
  if (hooks_ == nullptr || !armed()) {
    return;
  }
  frame_ = core_.counters().frame;
  save_core(start_state_);
  input_ = input;
  flags_ = flags;
  have_frame_ = true;
  end_valid_ = false;
  journal_.clear();
  index_ = 0;
  hit_.reset();
  replaying_ = false;
  throw_on_goal_ = false;
  record_watch_values();
  install_hooks();
}

void Debugger::after_frame() {
  if (!have_frame_ || !hit_) {
    return;
  }
  save_core(end_state_);
  end_valid_ = true;
  const auto at = *hit_;
  stop_reason_ = hit_at_reason_;
  goal_ = Goal::None;
  after_frame_.reset();
  hit_.reset();
  position_at(at);
}

// Loads the frame's start and replays it to instruction `at`, holding the core there.
void Debugger::position_at(std::uint64_t at) {
  load_core(start_state_);
  index_ = 0;
  replaying_ = true;
  stop_at_ = at;
  record_watch_values();
  install_hooks();
  bool stopped = false;
  try {
    core_.run_frame(input_, flags_);
  } catch (const DebugStop&) {
    stopped = true;
  }
  replaying_ = false;
  stop_at_.reset();
  install_hooks();
  if (stopped) {
    dirty_ = true;
    stop_ = Position{frame_, at};
  } else {
    // the frame ended first (it can't, for a place found in it): the core is at its end
    dirty_ = false;
    have_frame_ = false;
    stop_ = Position{core_.counters().frame, 0};
  }
}

void Debugger::replay_to_end() {
  load_core(start_state_);
  index_ = 0;
  replaying_ = true;
  stop_at_.reset();
  const auto saved_goal = goal_;
  goal_ = Goal::None;
  const bool saved_throw = throw_on_goal_;
  throw_on_goal_ = false;
  record_watch_values();
  install_hooks();
  core_.run_frame(input_, flags_);
  goal_ = saved_goal;
  throw_on_goal_ = saved_throw;
  replaying_ = false;
  install_hooks();
}

void Debugger::settle() {
  if (!dirty_) {
    return;
  }
  if (end_valid_ && journal_.empty()) {
    load_core(end_state_);
  } else {
    replay_to_end();
  }
  dirty_ = false;
  have_frame_ = false;
  journal_.clear();
  stop_.reset();
}

void Debugger::forget_stop() {
  dirty_ = false;
  have_frame_ = false;
  journal_.clear();
  stop_.reset();
  goal_ = Goal::None;
  after_frame_.reset();
  install_hooks();
}

// ---- commands ----

void Debugger::begin_search(Goal goal, std::uint64_t target) {
  goal_ = goal;
  target_ = target;
  depth_ = 0;
  last_pc_.reset();
  last_kind_ = FlowKind::Other;
  if (stop_) {
    // from the place held: only instructions after it
    after_frame_ = stop_->frame;
    after_ = stop_->instruction;
  } else {
    // from a frame boundary (paused): the next frame's first instruction is the one "at" the PC, so it is
    // passed over too, except when breaking in
    after_frame_ = core_.counters().frame;
    after_ = 0;
  }
  install_hooks();
}

Debugger::Next Debugger::search_rest_of_frame() {
  if (!stop_ || !dirty_) {
    // at a frame boundary: the search runs with the frames the session runs next
    stop_.reset();
    return Next::Run;
  }
  load_core(start_state_);
  index_ = 0;
  replaying_ = true;
  throw_on_goal_ = true;
  record_watch_values();
  install_hooks();
  bool stopped = false;
  try {
    core_.run_frame(input_, flags_);
  } catch (const DebugStop&) {
    stopped = true;
  }
  replaying_ = false;
  throw_on_goal_ = false;
  if (stopped) {
    stop_ = Position{frame_, thrown_at_};
    dirty_ = true;
    goal_ = Goal::None;
    after_frame_.reset();
    install_hooks();
    return Next::Stopped;
  }
  // Not in this frame: the replay ran it to its end (its edits made), so the core is at the boundary.
  dirty_ = false;
  have_frame_ = false;
  journal_.clear();
  stop_.reset();
  install_hooks();
  return Next::Run;
}

Debugger::Next Debugger::step_into() {
  begin_search(Goal::Into, 0);
  return search_rest_of_frame();
}

Debugger::Next Debugger::step_over() {
  const auto pc = program_counter();
  const auto* dis = core_.service<emu::Disassembler>();
  if (pc && dis != nullptr) {
    const auto d = dis->disassemble(*pc);
    if (classify_flow(d.text) == FlowKind::Call) {
      begin_search(Goal::Over, *pc + static_cast<std::uint64_t>(std::max(d.length, 1)));
      return search_rest_of_frame();
    }
  }
  return step_into();
}

Debugger::Next Debugger::step_out() {
  begin_search(Goal::Out, 0);
  return search_rest_of_frame();
}

Debugger::Next Debugger::run_to(std::uint64_t address) {
  begin_search(Goal::RunTo, address);
  return search_rest_of_frame();
}

Debugger::Next Debugger::resume() {
  begin_search(Goal::Breakpoints, 0);
  const auto next = search_rest_of_frame();
  if (next == Next::Run) {
    goal_ = Goal::None;  // the breakpoints alone keep it armed
    install_hooks();
  }
  return next;
}

void Debugger::stop_at_next_instruction() {
  settle();
  goal_ = Goal::Into;
  depth_ = 0;
  after_frame_.reset();
  install_hooks();
}

// ---- edits ----

void Debugger::apply_edit(const Edit& e) {
  if (e.is_register) {
    if (auto* dbg = core_.service<emu::Debuggable>()) {
      dbg->set_register(e.name, e.value);
    }
  } else if (auto* d = watch_domain(e.name); d != nullptr && e.address < d->size()) {
    d->poke(e.address, static_cast<std::uint8_t>(e.value));
  }
}

bool Debugger::poke(std::string_view domain, std::uint64_t address, std::uint8_t value) {
  auto* d = watch_domain(std::string(domain));
  if (d == nullptr || address >= d->size() || !d->writable()) {
    return false;
  }
  Edit e{0, false, std::string(domain), address, value};
  if (dirty_ && stop_) {
    e.instruction = stop_->instruction;
    journal_.push_back(e);
    end_valid_ = false;
  }
  apply_edit(e);
  session_.machine_changed();
  return true;
}

bool Debugger::set_register(std::string_view name, std::uint64_t value) {
  auto* dbg = core_.service<emu::Debuggable>();
  if (dbg == nullptr) {
    return false;
  }
  Edit e{0, true, std::string(name), 0, value};
  if (dirty_ && stop_) {
    e.instruction = stop_->instruction;
    journal_.push_back(e);
    end_valid_ = false;
  }
  session_.machine_changed();
  return dbg->set_register(e.name, e.value);
}

} // namespace vitrine::host
