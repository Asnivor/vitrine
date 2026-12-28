// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

class Session;

// A breakpoint or a watchpoint.
struct Breakpoint {
  enum class Kind {
    Execute,  // before the instruction at the address runs
    Change,   // after an instruction changes the byte at the address (any core: compared before each instruction)
    Read,     // after an instruction reads the address (cores with ExecHooks::set_ram_access_hook)
    Write,    // after an instruction writes the address (likewise; a write of the same value counts)
  };
  Kind kind = Kind::Execute;
  std::uint64_t address = 0;
  std::string domain =
      {}; // Change: the memory domain ("" = the core's main memory); Execute, Read, Write: the CPU's bus
  bool enabled = true;

  friend bool operator==(const Breakpoint&, const Breakpoint&) = default;
};

[[nodiscard]] const char* breakpoint_kind_name(Breakpoint::Kind kind);  // "Execute", "Change", ...

// How an instruction's disassembly reads, for stepping over and out on any CPU: a call (CALL, RST, JSR, BSR,
// LBSR, JSL...), a return (RET, RETI, RETN, RTS, RTI, RTL, PULS ...PC), or neither.
enum class FlowKind { Other, Call, Return };
[[nodiscard]] FlowKind classify_flow(std::string_view disassembly);

// A debugger for every core with ExecHooks (plan §12.5). It stops between any two instructions, mid-frame,
// without the core's help: cores are deterministic, so the debugger keeps the state from the start of each
// frame and the frame's input, and reaches the n-th instruction of the frame by loading that state and
// running the frame again until its execute hook has been called n times. There it stops the core by
// throwing from the hook (debug use only: the core is left part-way through run_frame, which the debugger
// knows; it is put back to the frame's end before anything else uses it). Stepping, stepping over and out,
// running to an address and continuing are all searches for the next instruction that meets a condition,
// first in the rest of the frame (by replaying it), then in the frames that follow (by letting the session
// run them).
//
// Memory and register edits while stopped mid-frame are journalled with their instruction and made again
// at the same point whenever the frame is replayed, and when it is finally run to its end.
//
// Everything here is headless: the GUI's debugger window, Lua and tests drive the same object. While it
// exists it owns the core's execute (and step) hook; the trace logger uses the Tracer and is unaffected.
class Debugger {
public:
  explicit Debugger(Session& session);
  ~Debugger();
  Debugger(const Debugger&) = delete;
  Debugger& operator=(const Debugger&) = delete;

  // False when the core has no ExecHooks: nothing can stop.
  [[nodiscard]] bool available() const { return hooks_ != nullptr; }
  // Whether Read and Write watchpoints work on this core.
  [[nodiscard]] bool supports_access_watch() const { return access_hook_; }

  // ---- breakpoints ----
  [[nodiscard]] const std::vector<Breakpoint>& breakpoints() const { return breakpoints_; }
  void add_breakpoint(Breakpoint bp);  // a duplicate is not added twice
  void remove_breakpoint(std::size_t index);
  void set_breakpoint_enabled(std::size_t index, bool enabled);
  void clear_breakpoints();
  // Adds an Execute breakpoint at the address, or removes the ones there.
  void toggle_breakpoint(std::uint64_t address);
  [[nodiscard]] bool has_breakpoint(std::uint64_t address) const;

  // ---- where the machine is stopped ----
  struct Position {
    std::uint64_t frame = 0;        // the core's frame counter at the start of the frame
    std::uint64_t instruction = 0;  // instructions of the frame already run (0: none yet)
  };
  [[nodiscard]] bool stopped() const { return stop_.has_value(); }
  [[nodiscard]] std::optional<Position> position() const { return stop_; }
  // Why it stopped ("Breakpoint at 8000", "Step", ...): for the UI.
  [[nodiscard]] const std::string& stop_reason() const { return stop_reason_; }
  // True while the core is held part-way through a frame (its registers and memory are those at position()).
  [[nodiscard]] bool mid_frame() const { return dirty_; }

  // ---- commands ----
  // Each returns Stopped when the debugger found the place within the frame already run (the core is held
  // there), or Run when the session must run frames (Session::run_frame, with the usual input) until
  // stopped() is true again; Run with no breakpoints and no step pending just means "carry on".
  enum class Next { Stopped, Run };
  Next step_into();
  Next step_over();  // over a call (CALL, JSR, BSR, RST...): stops at the instruction after it
  Next step_out();   // to the instruction after the current routine returns
  Next run_to(std::uint64_t address);
  Next resume();  // to the next breakpoint
  // Stops at the start of the next frame's first instruction (the GUI's Pause while running is a frame end,
  // so this is what "break" means).
  void stop_at_next_instruction();
  // Forgets the stop (as after a state load): the machine is at a frame boundary.
  void forget_stop();

  // ---- edits ----
  // While stopped mid-frame these are journalled (see above); otherwise made straight away.
  bool poke(std::string_view domain, std::uint64_t address, std::uint8_t value);
  bool set_register(std::string_view name, std::uint64_t value);

  // ---- listeners: BizHawk's memory callbacks (Lua's event.onmemoryexecute/read/write) ----
  // Called as the frame runs (never on the debugger's replays), from inside the core: keep them quick. A listener
  // may remove itself (or any other) from inside a call. Ids are never reused.
  using ExecListener = std::function<void(std::uint64_t pc)>;
  using AccessListener = std::function<void(std::uint64_t address, bool write)>;
  int add_exec_listener(ExecListener listener);
  int add_access_listener(AccessListener listener);
  void remove_listener(int id);
  [[nodiscard]] bool has_listeners() const;

  // ---- the session's side (called by Session; not for other callers) ----
  void settle();  // puts a core held mid-frame back to the end of its frame
  void before_frame(const emu::InputFrame& input, emu::RunFlags flags);
  void after_frame();

private:
  enum class Goal { None, Breakpoints, Into, Over, Out, RunTo };
  struct Edit {
    std::uint64_t instruction = 0;
    bool is_register = false;
    std::string name;  // the domain or the register
    std::uint64_t address = 0;
    std::uint64_t value = 0;
  };
  struct DebugStop {};  // thrown from the hook to stop the core; deliberately not a std::exception

  void install_hooks();
  void remove_hooks();
  [[nodiscard]] bool armed() const;    // a breakpoint or a step: frames are kept for replaying
  [[nodiscard]] bool hooked() const;   // armed, or listeners: the core's hooks are needed
  void on_instruction(std::uint64_t pc, bool interrupt);
  [[nodiscard]] bool goal_met(std::uint64_t pc, bool interrupt, bool tracking);
  void apply_edit(const Edit& e);
  void begin_search(Goal goal, std::uint64_t target);
  Next search_rest_of_frame();
  void position_at(std::uint64_t at);
  void replay_to_end();  // from the frame's start, with the journal, to its end (no stop)
  void save_core(std::vector<std::byte>& out);
  void load_core(const std::vector<std::byte>& in);
  void record_watch_values();
  [[nodiscard]] std::optional<std::uint64_t> program_counter() const;
  [[nodiscard]] emu::MemoryDomain* watch_domain(const std::string& name) const;

  Session& session_;
  emu::Core& core_;
  emu::ExecHooks* hooks_ = nullptr;
  bool step_hook_ = false;    // the core gives the step hook (with interrupts), not only the execute hook
  bool access_hook_ = false;  // the core reports memory reads and writes

  std::vector<Breakpoint> breakpoints_;
  struct ExecSlot {
    int id = -1;
    ExecListener f;
  };
  struct AccessSlot {
    int id = -1;
    AccessListener f;
  };
  std::vector<ExecSlot> exec_listeners_;  // a removed one is blanked (id -1), and dropped between frames
  std::vector<AccessSlot> access_listeners_;
  int next_listener_ = 1;

  // the frame being run or replayed
  std::vector<std::byte> start_state_;  // before the frame
  std::vector<std::byte> end_state_;    // after it (valid while end_valid_)
  bool have_frame_ = false;
  bool end_valid_ = false;
  std::uint64_t frame_ = 0;
  emu::InputFrame input_;
  emu::RunFlags flags_{};
  std::vector<Edit> journal_;  // for the frame held

  // the hook's view
  bool replaying_ = false;
  bool throw_on_goal_ = false;
  std::optional<std::uint64_t> stop_at_;  // a replay to a known place stops before this instruction
  std::uint64_t index_ = 0;               // instructions of this frame seen so far
  std::uint64_t thrown_at_ = 0;
  std::optional<std::uint64_t> hit_;  // where the goal was met in a normal run of the frame
  std::string hit_reason_;            // why, as goal_met last judged
  std::string hit_at_reason_;         // why, for hit_
  std::vector<std::uint8_t> watch_values_;  // per Change breakpoint, the byte last seen
  bool access_hit_ = false;
  std::string access_reason_;

  // the search
  Goal goal_ = Goal::None;
  std::optional<std::uint64_t> after_frame_;  // in this frame, only instructions after after_ count
  std::uint64_t after_ = 0;
  std::uint64_t target_ = 0;  // RunTo and Over: the address
  // Out: calls and returns seen since the search began
  int depth_ = 0;
  std::optional<std::uint64_t> last_pc_;
  FlowKind last_kind_ = FlowKind::Other;
  std::uint64_t last_fallthrough_ = 0;

  std::optional<Position> stop_;
  std::string stop_reason_;
  bool dirty_ = false;
};

} // namespace vitrine::host
