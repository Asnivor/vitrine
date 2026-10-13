// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace vitrine::host {
class Session;
class TraceLogger;
} // namespace vitrine::host

namespace vitrine::frontend {

// The developer tools (plan phase 8), drawn with Dear ImGui over the picture: CPU (registers,
// disassembly, breakpoints), Memory (a hex view of each memory domain) and Trace logger. They use
// the core's Debuggable, Disassembler, MemoryDomains, Tracer and ExecHooks services, and show what
// a core offers.
//
// Breakpoints work as BizHawk's do: the frame in which execution reaches one runs to its end, then
// the machine pauses and the tools show where it stopped.
class DebugTools {
public:
  struct Callbacks {
    std::function<void(bool paused)> set_paused;
    std::function<void()> frame_advance;
  };

  DebugTools(SDL_Window* window, SDL_GPUDevice* device, Callbacks callbacks);
  ~DebugTools();
  DebugTools(const DebugTools&) = delete;
  DebugTools& operator=(const DebugTools&) = delete;

  [[nodiscard]] bool visible() const { return visible_; }
  void set_visible(bool visible);

  // The machine the tools look at (null when none runs). Re-attach after a new session starts.
  void attach(host::Session* session);

  // Feeds an event to the tools. True when they take it (it should go no further).
  bool process_event(const SDL_Event& event);

  // Builds this loop's windows. Call before render(), once per loop.
  void build(bool paused, const std::filesystem::path& trace_dir);
  // Draws them over `target` (after everything else).
  void render(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target);

  // A breakpoint reached since the last call, if any.
  [[nodiscard]] std::optional<std::uint64_t> take_break();

private:
  void install_hook();
  void cpu_window(bool paused);
  void memory_window(bool paused);
  void trace_window(const std::filesystem::path& trace_dir);

  SDL_Window* window_;
  SDL_GPUDevice* device_;
  Callbacks callbacks_;
  bool visible_ = false;
  bool built_ = false;
  host::Session* session_ = nullptr;

  // CPU
  std::set<std::uint64_t> breakpoints_;
  std::optional<std::uint64_t> hit_;
  bool follow_pc_ = true;
  std::uint64_t disasm_address_ = 0;
  char goto_text_[16] = {};
  char break_text_[16] = {};

  // Memory
  int domain_ = 0;
  std::uint64_t memory_scroll_to_ = ~std::uint64_t{0};
  char memory_goto_[16] = {};
  char poke_address_[16] = {};
  char poke_value_[8] = {};

  // Trace
  std::unique_ptr<host::TraceLogger> trace_;
  std::string trace_path_;
  std::string trace_error_;
};

} // namespace vitrine::frontend
