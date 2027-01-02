// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/debug/ram_search.h"
#include "host/debug/ram_watch.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::host {
class Debugger;
class Session;
class TraceLogger;
} // namespace vitrine::host

namespace vitrine::frontend {

// The developer tools (plan §12.5), drawn with Dear ImGui over the picture, for every core: Debugger (registers,
// disassembly, stepping, breakpoints and watchpoints), Memory (a hex view of each memory domain), RAM Watch and
// Trace logger. Everything they do goes through host::Debugger and host::RamWatch, which are headless; they use
// the core's Debuggable, Disassembler, MemoryDomains, Tracer and ExecHooks services, and show what a core offers.
//
// The debugger stops between any two instructions, mid-frame (see host::Debugger for how).
class DebugTools {
public:
  struct Callbacks {
    std::function<void(bool paused)> set_paused;
    std::function<void()> frame_advance;
    std::function<std::string()> layout; // where the windows were, as keep_layout() had it; empty: tidy
    std::function<void(const std::string&)> keep_layout;
  };

  DebugTools(SDL_Window* window, SDL_GPUDevice* device, Callbacks callbacks);
  ~DebugTools();
  DebugTools(const DebugTools&) = delete;
  DebugTools& operator=(const DebugTools&) = delete;

  [[nodiscard]] bool visible() const { return visible_; }
  // How much of the window's left and right the docked windows take, in its pixels.
  [[nodiscard]] std::pair<int, int> covered() const { return visible_ ? covered_ : std::pair<int, int>{}; }
  // The machine's debugger has stopped it (a breakpoint, a step): no frames until it goes on.
  [[nodiscard]] bool stopped() const;
  void set_visible(bool visible);

  // The machine the tools look at (null when none runs). Re-attach after a new session starts.
  void attach(host::Session* session);

  // Feeds an event to the tools. True when they take it (it should go no further).
  bool process_event(const SDL_Event& event);

  // Builds this loop's windows. Call before render(), once per loop.
  void build(bool paused, const std::filesystem::path& data_dir);
  // Draws them over `target` (after everything else).
  void render(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target);

  // Why the debugger stopped, once, after the frame in which it did (the app pauses and says so).
  [[nodiscard]] std::optional<std::string> take_break();

private:
  void dock_windows();
  void keep_layout();
  void cpu_window(bool paused);
  void breakpoints_window();
  void memory_window(bool paused);
  void watch_window(const std::filesystem::path& data_dir);
  void search_window();
  void trace_window(const std::filesystem::path& trace_dir);
  void command(int which);  // 0 into, 1 over, 2 out, 3 resume, 4 run to cursor
  void add_watch(std::uint64_t address, const std::string& domain);

  SDL_Window* window_;
  SDL_GPUDevice* device_;
  Callbacks callbacks_;
  bool visible_ = false;
  bool built_ = false;
  std::pair<int, int> covered_{};
  bool tidy_ = false; // the windows go back to their places
  host::Session* session_ = nullptr;
  host::Debugger* debugger_ = nullptr;  // the session's
  bool was_stopped_ = false;

  // Debugger
  bool follow_pc_ = true;
  std::uint64_t disasm_address_ = 0;
  std::uint64_t cursor_ = 0;  // the disassembly line last clicked (Run to cursor)
  bool have_cursor_ = false;
  char goto_text_[16] = {};
  char break_text_[16] = {};
  int break_kind_ = 0;
  int break_domain_ = 0;

  // Memory
  int domain_ = 0;
  std::uint64_t memory_scroll_to_ = ~std::uint64_t{0};
  char memory_goto_[16] = {};
  char poke_address_[16] = {};
  char poke_value_[8] = {};
  std::uint64_t hex_cursor_ = 0;      // the byte selected in the hex view
  bool hex_cursor_set_ = false;
  int hex_nibble_ = 0;                 // 1: the high digit of a byte has been typed
  std::uint8_t hex_high_ = 0;
  char find_text_[64] = {};
  std::string find_message_;
  // the rows on show as of the last frame, and which of their bytes the frame changed (shown in colour)
  std::vector<std::uint8_t> hex_last_;
  std::vector<bool> hex_changed_;
  std::uint64_t hex_last_start_ = 0;
  std::uint64_t hex_last_frame_ = ~std::uint64_t{0};
  int hex_last_domain_ = -1;

  // RAM Watch
  host::RamWatch ram_watch_;
  std::uint64_t watched_frame_ = ~std::uint64_t{0};
  std::uint64_t watched_instruction_ = ~std::uint64_t{0};
  char watch_address_[16] = {};
  char watch_notes_[64] = {};
  int watch_size_ = 0;
  int watch_display_ = 0;
  int watch_domain_ = 0;
  bool watch_big_endian_ = false;
  int watch_edit_ = -1;
  bool watch_focus_ = false;
  char watch_edit_text_[32] = {};
  int previous_mode_ = 0;
  std::string watch_path_;
  std::string watch_message_;

  // RAM Search
  host::RamSearch ram_search_;
  int search_domain_ = 0;
  int search_size_ = 0;
  int search_display_ = 0;
  bool search_aligned_ = false;
  bool search_big_endian_ = false;
  int search_compare_ = 0;
  int search_op_ = 5;  // Not equal: "what changed"
  char search_operand_[24] = {};
  std::string search_message_;

  // Trace
  std::unique_ptr<host::TraceLogger> trace_;
  std::string trace_path_;
  std::string trace_error_;
};

} // namespace vitrine::frontend
