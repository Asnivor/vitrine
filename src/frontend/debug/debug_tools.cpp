// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/debug/debug_tools.h"

#include "host/debug/debugger.h"
#include "host/session.h"
#include "host/trace/trace_logger.h"

#include <imgui.h>
#include <imgui_internal.h> // DockBuilder
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <exception>
#include <vector>

namespace vitrine::frontend {

namespace {

std::optional<std::uint64_t> parse_hex(const char* text) {
  std::string_view s(text);
  while (!s.empty() && (s.front() == ' ' || s.front() == '$' || s.front() == '&' || s.front() == '#')) {
    s.remove_prefix(1);
  }
  if (s.starts_with("0x") || s.starts_with("0X")) {
    s.remove_prefix(2);
  }
  if (!s.empty() && (s.back() == 'h' || s.back() == 'H')) {
    s.remove_suffix(1);
  }
  std::uint64_t v = 0;
  const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v, 16);
  if (s.empty() || ec != std::errc{} || ptr != s.data() + s.size()) {
    return std::nullopt;
  }
  return v;
}

int hex_digits(std::uint64_t size) {
  int digits = 1;
  while (size > (std::uint64_t{1} << (4 * digits)) && digits < 16) {
    ++digits;
  }
  return std::max(digits, 4);
}

// The program counter, by the name the core's disassembler gives.
std::optional<std::uint64_t> program_counter(emu::Core& core) {
  const auto* dbg = core.service<emu::Debuggable>();
  const auto* dis = core.service<emu::Disassembler>();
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

std::vector<std::string> domain_names(emu::Core& core) {
  std::vector<std::string> out;
  if (auto* domains = core.service<emu::MemoryDomains>()) {
    for (auto* d : domains->domains()) {
      out.emplace_back(d->name());
    }
  }
  return out;
}

bool combo(const char* label, int& index, const std::vector<std::string>& items) {
  if (items.empty()) {
    return false;
  }
  index = std::clamp(index, 0, static_cast<int>(items.size()) - 1);
  bool changed = false;
  if (ImGui::BeginCombo(label, items[static_cast<std::size_t>(index)].c_str())) {
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (ImGui::Selectable(items[i].c_str(), static_cast<int>(i) == index)) {
        index = static_cast<int>(i);
        changed = true;
      }
    }
    ImGui::EndCombo();
  }
  return changed;
}

constexpr ImU32 kBreakColour = IM_COL32(255, 110, 110, 255);
constexpr ImU32 kChangedColour = IM_COL32(255, 200, 90, 255);

} // namespace

DebugTools::DebugTools(SDL_Window* window, SDL_GPUDevice* device, Callbacks callbacks)
    : window_(window), device_(device), callbacks_(std::move(callbacks)) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  auto& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
  io.IniFilename = nullptr; // the places of the windows are kept in the config
  ImGui::StyleColorsDark();
  const float scale = std::max(SDL_GetWindowDisplayScale(window), 1.0f);
  auto& style = ImGui::GetStyle();
  style.ScaleAllSizes(scale);
  style.FontScaleDpi = scale;
  style.WindowRounding = 6.0f * scale;
  style.FrameRounding = 3.0f * scale;
  io.Fonts->AddFontDefault();  // monospaced: the hex and disassembly columns line up

  ImGui_ImplSDL3_InitForSDLGPU(window);
  ImGui_ImplSDLGPU3_InitInfo info{};
  info.Device = device;
  info.ColorTargetFormat = SDL_GetGPUSwapchainTextureFormat(device, window);
  info.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
  ImGui_ImplSDLGPU3_Init(&info);

  const auto layout = callbacks_.layout ? callbacks_.layout() : std::string{};
  tidy_ = layout.empty();
  ImGui::LoadIniSettingsFromMemory(layout.c_str(), layout.size());
}

// The windows lie round the picture, docked to the sides; each can be dragged out, or into another.
void DebugTools::dock_windows() {
  const float em = ImGui::GetFontSize();
  const float below_menu = em * 3; // Vitrine's own menu bar is there
  const auto* viewport = ImGui::GetMainViewport();
  const ImVec2 size{viewport->WorkSize.x, viewport->WorkSize.y - below_menu};
  ImGui::SetNextWindowPos({viewport->WorkPos.x, viewport->WorkPos.y + below_menu});
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
  ImGui::Begin("##debug", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus |
                   ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoSavedSettings);
  ImGui::PopStyleVar(2);
  const ImGuiID space = ImGui::GetID("windows");
  if (tidy_ && size.x > 0 && size.y > 0) {
    tidy_ = false;
    constexpr float kLeft = 0.3f, kRight = 0.5f, kUpperLeft = 0.72f, kUpperRight = 0.55f; // of what is left each time
    ImGui::DockBuilderRemoveNode(space);
    ImGui::DockBuilderAddNode(space, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(space, size);
    ImGuiID middle = space;
    ImGuiID left = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, kLeft, nullptr, &middle);
    ImGuiID right = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, kRight, nullptr, &middle);
    const ImGuiID upper_left = ImGui::DockBuilderSplitNode(left, ImGuiDir_Up, kUpperLeft, nullptr, &left);
    const ImGuiID upper_right = ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, kUpperRight, nullptr, &right);
    ImGui::DockBuilderDockWindow("Debugger", upper_left);
    ImGui::DockBuilderDockWindow("Breakpoints", left);
    ImGui::DockBuilderDockWindow("Memory", upper_right);
    ImGui::DockBuilderDockWindow("RAM Search", upper_right);
    ImGui::DockBuilderDockWindow("RAM Watch", right);
    ImGui::DockBuilderDockWindow("Trace logger", right);
    ImGui::DockBuilderFinish(space);
  }
  ImGui::DockSpace(space, {0, 0}, ImGuiDockNodeFlags_PassthruCentralNode);
  ImGui::End();
  covered_ = {};
  constexpr float kLeast = 0.2f; // of the window: in less the picture would be too small to be of use
  if (const auto* free = ImGui::DockBuilderGetCentralNode(space);
      free != nullptr && free->Windows.empty() && free->Size.x > size.x * kLeast) {
    const float scale = ImGui::GetIO().DisplayFramebufferScale.x;
    const float left = free->Pos.x - viewport->WorkPos.x;
    covered_ = {static_cast<int>(left * scale), static_cast<int>((size.x - left - free->Size.x) * scale)};
  }
}

void DebugTools::keep_layout() {
  auto& io = ImGui::GetIO();
  if (io.WantSaveIniSettings && callbacks_.keep_layout) {
    io.WantSaveIniSettings = false;
    callbacks_.keep_layout(ImGui::SaveIniSettingsToMemory());
  }
}

DebugTools::~DebugTools() {
  attach(nullptr);
  ImGui_ImplSDLGPU3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
}

void DebugTools::set_visible(bool visible) { visible_ = visible; }

void DebugTools::attach(host::Session* session) {
  if (session == session_) {
    return;
  }
  trace_.reset();  // its tracer belongs to the old machine
  if (session_ != nullptr) {
    session_->set_before_frame({});
  }
  // The session's debugger: its breakpoints belong to that machine.
  debugger_ = nullptr;
  ram_search_.reset();
  session_ = session;
  was_stopped_ = false;
  if (session_ != nullptr) {
    const auto names = domain_names(session_->core());
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (names[i] == "System Bus") {
        domain_ = watch_domain_ = break_domain_ = search_domain_ = static_cast<int>(i);
      }
    }
  }
  watched_frame_ = ~std::uint64_t{0};
  for (auto& w : ram_watch_.watches()) {
    w.valid = false;
  }
  if (session_ != nullptr) {
    debugger_ = &session_->debugger();
    session_->set_before_frame([this] {
      if (ram_watch_.apply_freezes(session_->core().service<emu::MemoryDomains>())) {
        session_->machine_changed();
      }
    });
  }
}

bool DebugTools::stopped() const { return debugger_ != nullptr && debugger_->stopped(); }

std::optional<std::string> DebugTools::take_break() {
  const bool stopped = debugger_ != nullptr && debugger_->stopped();
  const bool fresh = stopped && !was_stopped_;
  was_stopped_ = stopped;
  if (!fresh) {
    return std::nullopt;
  }
  visible_ = true;  // a stop shows where it is
  return debugger_->stop_reason();
}

bool DebugTools::process_event(const SDL_Event& event) {
  if (!visible_) {
    return false;
  }
  ImGui_ImplSDL3_ProcessEvent(&event);
  const auto& io = ImGui::GetIO();
  switch (event.type) {
  case SDL_EVENT_MOUSE_MOTION:
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
  case SDL_EVENT_MOUSE_WHEEL: return io.WantCaptureMouse;
  // Keys go to the machine unless a field is being typed into; releases always do, so none stick.
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_TEXT_INPUT: return io.WantTextInput;
  default: return false;
  }
}

void DebugTools::build(bool paused, const std::filesystem::path& trace_dir) {
  built_ = false;
  // RAM Watch follows the machine even while hidden (change counts), once a frame or stop
  if (session_ != nullptr && (!ram_watch_.watches().empty() || ram_search_.started())) {
    const auto frame = session_->core().counters().frame;
    const auto at = debugger_ && debugger_->position() ? debugger_->position()->instruction : ~std::uint64_t{0};
    if (frame != watched_frame_ || at != watched_instruction_) {
      watched_frame_ = frame;
      watched_instruction_ = at;
      ram_watch_.update(session_->core().service<emu::MemoryDomains>());
      ram_search_.update(session_->core().service<emu::MemoryDomains>());
    }
  }
  if (!visible_) {
    return;
  }
  ImGui_ImplSDLGPU3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  if (session_ == nullptr) {
    ImGui::SetNextWindowPos({20, 20}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Debug tools");
    ImGui::TextUnformatted("Start a machine to debug it.");
    ImGui::End();
  } else {
    dock_windows();
    cpu_window(paused);
    breakpoints_window();
    memory_window(paused);
    watch_window(trace_dir.parent_path() / "watches");
    search_window();
    trace_window(trace_dir);
  }
  ImGui::Render();
  keep_layout();
  built_ = true;
}

void DebugTools::render(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target) {
  if (!built_) {
    return;
  }
  ImDrawData* data = ImGui::GetDrawData();
  if (data == nullptr || data->DisplaySize.x <= 0 || data->DisplaySize.y <= 0) {
    return;
  }
  ImGui_ImplSDLGPU3_PrepareDrawData(data, cmd);
  SDL_GPUColorTargetInfo color{};
  color.texture = target;
  color.load_op = SDL_GPU_LOADOP_LOAD;
  color.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &color, 1, nullptr);
  ImGui_ImplSDLGPU3_RenderDrawData(data, cmd, pass);
  SDL_EndGPURenderPass(pass);
}

// ---- Debugger: registers, disassembly, stepping ------------------------------------------------

void DebugTools::command(int which) {
  if (!debugger_) {
    return;
  }
  using Next = host::Debugger::Next;
  Next next = Next::Run;
  switch (which) {
  case 0: next = debugger_->step_into(); break;
  case 1: next = debugger_->step_over(); break;
  case 2: next = debugger_->step_out(); break;
  case 3: next = debugger_->resume(); break;
  case 4: next = debugger_->run_to(cursor_); break;
  default: return;
  }
  follow_pc_ = true;
  if (next == Next::Stopped) {
    was_stopped_ = true;  // (not a fresh stop to announce: the user asked for it)
    callbacks_.set_paused(true);
  } else {
    was_stopped_ = false;
    callbacks_.set_paused(false);  // the machine runs until the debugger stops it again
  }
}

void DebugTools::cpu_window(bool paused) {
  auto& core = session_->core();
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em, em * 2}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 36, em * 46}, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Debugger")) {
    ImGui::End();
    return;
  }
  const bool can_step = debugger_ && debugger_->available();
  // the transport
  if (!paused) {
    if (ImGui::Button("Break")) {
      if (can_step) {
        debugger_->stop_at_next_instruction();
      } else {
        callbacks_.set_paused(true);
      }
    }
  } else if (ImGui::Button("Run")) {
    if (can_step) {
      command(3);
    } else {
      callbacks_.set_paused(false);
    }
  }
  ImGui::SetItemTooltip("Runs to the next breakpoint");
  if (can_step) {
    ImGui::SameLine();
    if (ImGui::Button("Step into")) {
      command(0);
    }
    ImGui::SameLine();
    if (ImGui::Button("Over")) {
      command(1);
    }
    ImGui::SetItemTooltip("Steps over a call");
    ImGui::SameLine();
    if (ImGui::Button("Out")) {
      command(2);
    }
    ImGui::SetItemTooltip("Runs until the current routine returns");
  }
  ImGui::SameLine();
  if (ImGui::Button("Frame")) {
    callbacks_.frame_advance();
  }
  ImGui::SetItemTooltip("Frame advance");
  ImGui::SameLine();
  tidy_ |= ImGui::Button("Tidy");
  ImGui::SetItemTooltip("Puts these windows back round the picture");

  if (debugger_ && debugger_->position()) {
    const auto p = *debugger_->position();
    ImGui::TextColored({1.0f, 0.75f, 0.35f, 1.0f}, "%s", debugger_->stop_reason().c_str());
    ImGui::Text("frame %llu, instruction %llu", static_cast<unsigned long long>(p.frame),
                static_cast<unsigned long long>(p.instruction));
  } else {
    ImGui::Text("frame %llu%s", static_cast<unsigned long long>(core.counters().frame), paused ? ", paused" : "");
  }
  if (!can_step) {
    ImGui::TextDisabled("This machine has no CPU to step.");
  }

  auto* dbg = core.service<emu::Debuggable>();
  if (dbg != nullptr && ImGui::CollapsingHeader("Registers", ImGuiTreeNodeFlags_DefaultOpen)) {
    if (ImGui::BeginTable("registers", 4, ImGuiTableFlags_SizingFixedFit)) {
      int column = 0;
      for (const auto& r : dbg->registers()) {
        if (column % 2 == 0) {
          ImGui::TableNextRow();
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(r.name.c_str());
        ImGui::TableNextColumn();
        const int digits = std::max(1, (r.bits + 3) / 4);
        char format[16];
        std::snprintf(format, sizeof format, "%%0%dllX", digits);
        if (paused) {
          // editable while paused: Enter writes the value (mid-frame, at the instruction stopped at)
          std::uint64_t value = r.value;
          ImGui::PushID(r.name.c_str());
          ImGui::SetNextItemWidth(em * (static_cast<float>(digits) + 2));
          if (ImGui::InputScalar("##v", ImGuiDataType_U64, &value, nullptr, nullptr, format,
                                 ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
            if (debugger_) {
              debugger_->set_register(r.name, value);
            } else {
              dbg->set_register(r.name, value);
              session_->machine_changed();
            }
          }
          ImGui::PopID();
        } else {
          ImGui::Text(format, static_cast<unsigned long long>(r.value));
        }
        ++column;
      }
      ImGui::EndTable();
    }
    ImGui::Text("cycles %llu", static_cast<unsigned long long>(dbg->total_cycles()));
  }

  const auto* dis = core.service<emu::Disassembler>();
  if (dis != nullptr && ImGui::CollapsingHeader("Disassembly", ImGuiTreeNodeFlags_DefaultOpen)) {
    const auto pc = program_counter(core);
    ImGui::Checkbox("Follow PC", &follow_pc_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 6);
    if (ImGui::InputTextWithHint("##goto", "address", goto_text_, sizeof goto_text_,
                                 ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
      if (const auto a = parse_hex(goto_text_)) {
        disasm_address_ = *a;
        follow_pc_ = false;
      }
    }
    if (can_step && have_cursor_ && paused) {
      ImGui::SameLine();
      char label[32];
      std::snprintf(label, sizeof label, "Run to %04llX", static_cast<unsigned long long>(cursor_));
      if (ImGui::Button(label)) {
        command(4);
      }
    }
    if (follow_pc_ && pc) {
      // Keep the PC a few lines down, so what led to it shows too: a start a few bytes back that disassembles
      // onto the PC. Between frames a CPU can be part-way through an instruction (the PC past its prefix), so
      // failing that, a start whose instructions cover the PC: the one being executed shows.
      std::optional<std::uint64_t> exact;
      std::optional<std::uint64_t> covering;
      for (std::uint64_t back = 16; back > 0 && !exact; --back) {
        if (*pc < back) {
          continue;
        }
        std::uint64_t a = *pc - back;
        int lines = 0;
        while (a < *pc && lines < 8) {
          a += static_cast<std::uint64_t>(std::max(dis->disassemble(a).length, 1));
          ++lines;
        }
        if (lines >= 2 && lines <= 6) {
          if (a == *pc) {
            exact = *pc - back;
          } else if (!covering) {
            covering = *pc - back;
          }
        }
      }
      disasm_address_ = exact ? *exact : covering ? *covering : *pc;
    }
    ImGui::TextDisabled("Click: cursor. Double-click: breakpoint.");
    std::uint64_t address = disasm_address_;
    for (int line = 0; line < 26; ++line) {
      const auto d = dis->disassemble(address);
      const bool at_pc = pc && *pc >= address && *pc < address + static_cast<std::uint64_t>(std::max(d.length, 1));
      const bool bp = debugger_ && debugger_->has_breakpoint(address);
      const bool cursor = have_cursor_ && cursor_ == address;
      char text[128];
      std::snprintf(text, sizeof text, "%s %s %04llX  %s", bp ? "o" : " ", at_pc ? ">" : cursor ? "-" : " ",
                    static_cast<unsigned long long>(address), d.text.c_str());
      ImGui::PushID(line);
      if (bp) {
        ImGui::PushStyleColor(ImGuiCol_Text, kBreakColour);
      }
      if (ImGui::Selectable(text, at_pc || cursor, ImGuiSelectableFlags_AllowDoubleClick)) {
        cursor_ = address;
        have_cursor_ = true;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && debugger_) {
          debugger_->toggle_breakpoint(address);
        }
      }
      if (bp) {
        ImGui::PopStyleColor();
      }
      if (ImGui::BeginPopupContextItem("line")) {
        if (debugger_ && ImGui::MenuItem(bp ? "Remove breakpoint" : "Set breakpoint")) {
          debugger_->toggle_breakpoint(address);
        }
        if (can_step && ImGui::MenuItem("Run to here")) {
          cursor_ = address;
          have_cursor_ = true;
          command(4);
        }
        ImGui::EndPopup();
      }
      ImGui::PopID();
      address = (address + static_cast<std::uint64_t>(std::max(d.length, 1))) & 0xFFFF'FFFF;
    }
  }
  ImGui::End();
}

// ---- Breakpoints and watchpoints -----------------------------------------------------------------

void DebugTools::breakpoints_window() {
  if (!debugger_ || !debugger_->available()) {
    return;
  }
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em, em * 49}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 36, em * 14}, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Breakpoints")) {
    ImGui::End();
    return;
  }
  std::vector<std::string> kinds = {"Execute", "Change"};
  if (debugger_->supports_access_watch()) {
    kinds.emplace_back("Read");
    kinds.emplace_back("Write");
  }
  ImGui::SetNextItemWidth(em * 7);
  combo("##kind", break_kind_, kinds);
  const auto kind = static_cast<host::Breakpoint::Kind>(break_kind_);
  const auto domains = domain_names(session_->core());
  if (kind == host::Breakpoint::Kind::Change && !domains.empty()) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 10);
    combo("##domain", break_domain_, domains);
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 6);
  const bool entered = ImGui::InputTextWithHint("##bp", "address", break_text_, sizeof break_text_,
                                                ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  if (ImGui::Button("Add") || entered) {
    if (const auto a = parse_hex(break_text_)) {
      host::Breakpoint bp{kind, *a, {}, true};
      if (kind == host::Breakpoint::Kind::Change && !domains.empty()) {
        bp.domain = domains[static_cast<std::size_t>(std::clamp(break_domain_, 0, static_cast<int>(domains.size()) - 1))];
      }
      debugger_->add_breakpoint(bp);
      break_text_[0] = '\0';
    }
  }
  const auto& list = debugger_->breakpoints();
  std::optional<std::size_t> remove;
  if (ImGui::BeginTable("bps", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
    for (std::size_t i = 0; i < list.size(); ++i) {
      const auto& b = list[i];
      ImGui::PushID(static_cast<int>(i));
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      bool on = b.enabled;
      if (ImGui::Checkbox("##on", &on)) {
        debugger_->set_breakpoint_enabled(i, on);
      }
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(host::breakpoint_kind_name(b.kind));
      ImGui::TableNextColumn();
      if (b.kind == host::Breakpoint::Kind::Change) {
        ImGui::Text("%s %04llX", b.domain.empty() ? "main" : b.domain.c_str(), static_cast<unsigned long long>(b.address));
      } else {
        ImGui::Text("%04llX", static_cast<unsigned long long>(b.address));
      }
      ImGui::TableNextColumn();
      if (ImGui::SmallButton("Remove")) {
        remove = i;
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (remove) {
    debugger_->remove_breakpoint(*remove);
  }
  if (list.empty()) {
    ImGui::TextDisabled("None. Execute stops before the instruction; Change after one changes the byte.");
  }
  ImGui::End();
}

// ---- Memory: a hex view per domain -------------------------------------------------------------

void DebugTools::memory_window(bool paused) {
  auto* domains = session_->core().service<emu::MemoryDomains>();
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em * 38, em * 2}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 46, em * 26}, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Memory")) {
    ImGui::End();
    return;
  }
  if (domains == nullptr || domains->domains().empty()) {
    ImGui::TextUnformatted("This machine has no memory domains.");
    ImGui::End();
    return;
  }
  const auto list = domains->domains();
  domain_ = std::clamp(domain_, 0, static_cast<int>(list.size()) - 1);
  ImGui::SetNextItemWidth(em * 14);
  if (ImGui::BeginCombo("##domain", std::string(list[static_cast<std::size_t>(domain_)]->name()).c_str())) {
    for (std::size_t i = 0; i < list.size(); ++i) {
      if (ImGui::Selectable(std::string(list[i]->name()).c_str(), static_cast<int>(i) == domain_)) {
        domain_ = static_cast<int>(i);
      }
    }
    ImGui::EndCombo();
  }
  auto& domain = *list[static_cast<std::size_t>(domain_)];
  const int digits = hex_digits(domain.size());
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 6);
  if (ImGui::InputTextWithHint("##goto", "go to", memory_goto_, sizeof memory_goto_,
                               ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
    if (const auto a = parse_hex(memory_goto_); a && *a < domain.size()) {
      memory_scroll_to_ = *a;
    }
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 6);
  ImGui::InputTextWithHint("##pa", "address", poke_address_, sizeof poke_address_, ImGuiInputTextFlags_CharsHexadecimal);
  if (paused && domain.writable()) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 3);
    ImGui::InputTextWithHint("##pv", "value", poke_value_, sizeof poke_value_, ImGuiInputTextFlags_CharsHexadecimal);
    ImGui::SameLine();
    if (ImGui::Button("Poke")) {
      const auto a = parse_hex(poke_address_);
      const auto v = parse_hex(poke_value_);
      if (a && v && *a < domain.size() && *v <= 0xFF) {
        if (debugger_) {
          debugger_->poke(domain.name(), *a, static_cast<std::uint8_t>(*v));
        } else {
          domain.poke(*a, static_cast<std::uint8_t>(*v));
          session_->machine_changed();
        }
      }
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Watch")) {
    const auto typed = parse_hex(poke_address_);
    if (const auto a = typed ? typed : hex_cursor_set_ ? std::optional(hex_cursor_) : std::nullopt; a && *a < domain.size()) {
      add_watch(*a, std::string(domain.name()));
    }
  }
  ImGui::SetItemTooltip("Adds the selected byte (or the address typed) to RAM Watch");

  // Find: a byte sequence, from after the selected byte, round to the start
  ImGui::SetNextItemWidth(em * 14);
  const bool find_entered = ImGui::InputTextWithHint("##find", "find bytes, e.g. 3E 00 D3", find_text_, sizeof find_text_,
                                                     ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  if (ImGui::Button("Find next") || find_entered) {
    std::vector<std::uint8_t> pattern;
    bool ok = true;
    std::string digits_only;
    for (const char c : std::string_view(find_text_)) {
      if (c != ' ' && c != ',') {
        digits_only.push_back(c);
      }
    }
    if (digits_only.empty() || digits_only.size() % 2 != 0) {
      ok = false;
    }
    for (std::size_t i = 0; ok && i + 1 < digits_only.size(); i += 2) {
      unsigned v = 0;
      const auto [q, ec] = std::from_chars(digits_only.data() + i, digits_only.data() + i + 2, v, 16);
      ok = ec == std::errc{} && q == digits_only.data() + i + 2;
      pattern.push_back(static_cast<std::uint8_t>(v));
    }
    if (!ok) {
      find_message_ = "Hex bytes, please";
    } else {
      const auto size = domain.size();
      const std::uint64_t from = hex_cursor_set_ ? hex_cursor_ + 1 : 0;
      std::optional<std::uint64_t> found;
      for (std::uint64_t n = 0; n < size && !found; ++n) {
        const auto a = (from + n) % size;
        if (a + pattern.size() > size) {
          continue;
        }
        bool match = true;
        for (std::size_t i = 0; i < pattern.size() && match; ++i) {
          match = domain.peek(a + i) == pattern[i];
        }
        if (match) {
          found = a;
        }
      }
      if (found) {
        hex_cursor_ = *found;
        hex_cursor_set_ = true;
        hex_nibble_ = 0;
        memory_scroll_to_ = *found;
        char m[48];
        std::snprintf(m, sizeof m, "at %0*llX", digits, static_cast<unsigned long long>(*found));
        find_message_ = m;
      } else {
        find_message_ = "Not found";
      }
    }
  }
  if (!find_message_.empty()) {
    ImGui::SameLine();
    ImGui::TextDisabled("%s", find_message_.c_str());
  }

  // Editing in place, while paused: click a byte, type two hex digits; the arrows move the selection.
  const bool can_edit = paused && domain.writable();
  if (hex_cursor_set_ && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput) {
    auto move = [&](std::int64_t by) {
      const auto n = static_cast<std::int64_t>(hex_cursor_) + by;
      if (n >= 0 && static_cast<std::uint64_t>(n) < domain.size()) {
        hex_cursor_ = static_cast<std::uint64_t>(n);
        hex_nibble_ = 0;
      }
    };
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
      move(-1);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
      move(1);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
      move(-16);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
      move(16);
    }
    if (can_edit) {
      static constexpr ImGuiKey kDigitKeys[16] = {ImGuiKey_0, ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5,
                                                  ImGuiKey_6, ImGuiKey_7, ImGuiKey_8, ImGuiKey_9, ImGuiKey_A, ImGuiKey_B,
                                                  ImGuiKey_C, ImGuiKey_D, ImGuiKey_E, ImGuiKey_F};
      for (int d = 0; d < 16; ++d) {
        if (!ImGui::IsKeyPressed(kDigitKeys[d], false)) {
          continue;
        }
        if (hex_nibble_ == 0) {
          hex_high_ = static_cast<std::uint8_t>(d);
          hex_nibble_ = 1;
        } else {
          const auto v = static_cast<std::uint8_t>(hex_high_ << 4 | d);
          if (debugger_) {
            debugger_->poke(domain.name(), hex_cursor_, v);
          } else {
            domain.poke(hex_cursor_, v);
            session_->machine_changed();
          }
          hex_nibble_ = 0;
          move(1);
        }
      }
    }
  }

  constexpr int kColumns = 16;
  const auto rows = static_cast<int>((domain.size() + kColumns - 1) / kColumns);
  if (ImGui::BeginChild("hex", {0, 0}, ImGuiChildFlags_Borders)) {
    const float line = ImGui::GetTextLineHeightWithSpacing();
    if (memory_scroll_to_ != ~std::uint64_t{0}) {
      ImGui::SetScrollY(static_cast<float>(memory_scroll_to_ / kColumns) * line);
      memory_scroll_to_ = ~std::uint64_t{0};
    }
    const float glyph = ImGui::CalcTextSize("0").x;
    ImGuiListClipper clipper;
    clipper.Begin(rows, line);
    std::uint64_t shown_start = ~std::uint64_t{0};
    std::vector<std::uint8_t> shown;
    while (clipper.Step()) {
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
        const std::uint64_t base = static_cast<std::uint64_t>(row) * kColumns;
        if (shown_start == ~std::uint64_t{0}) {
          shown_start = base;
        }
        ImGui::Text("%0*llX ", digits, static_cast<unsigned long long>(base));
        char ascii[kColumns + 1] = {};
        for (int c = 0; c < kColumns; ++c) {
          const auto a = base + static_cast<std::uint64_t>(c);
          ImGui::SameLine(0.0f, c == 8 ? glyph * 2 : glyph);
          if (a >= domain.size()) {
            ImGui::TextUnformatted("  ");
            ascii[c] = ' ';
            continue;
          }
          const auto b = domain.peek(a);
          shown.push_back(b);
          ascii[c] = b >= 32 && b < 127 ? static_cast<char>(b) : '.';
          const bool selected = hex_cursor_set_ && hex_cursor_ == a;
          // changed by the last frame (the rows shown then)
          const auto at = a - hex_last_start_;
          const bool changed = hex_last_domain_ == domain_ && a >= hex_last_start_ && at < hex_changed_.size() && hex_changed_[at];
          char label[16];
          if (selected && hex_nibble_ == 1) {
            std::snprintf(label, sizeof label, "%X_##%llu", hex_high_, static_cast<unsigned long long>(a));
          } else {
            std::snprintf(label, sizeof label, "%02X##%llu", b, static_cast<unsigned long long>(a));
          }
          if (changed) {
            ImGui::PushStyleColor(ImGuiCol_Text, kChangedColour);
          }
          if (ImGui::Selectable(label, selected, 0, {glyph * 2, 0})) {
            hex_cursor_ = a;
            hex_cursor_set_ = true;
            hex_nibble_ = 0;
            std::snprintf(poke_address_, sizeof poke_address_, "%llX", static_cast<unsigned long long>(a));
          }
          if (changed) {
            ImGui::PopStyleColor();
          }
        }
        ImGui::SameLine(0.0f, glyph * 2);
        ImGui::TextUnformatted(ascii);
      }
    }
    // what changed: the rows shown, compared with what they held at the last frame
    const auto frame = session_->core().counters().frame;
    if (frame != hex_last_frame_ || hex_last_domain_ != domain_ || shown_start != hex_last_start_ || shown.size() != hex_last_.size()) {
      const bool comparable = frame != hex_last_frame_ && hex_last_domain_ == domain_ && shown_start == hex_last_start_ &&
                              shown.size() == hex_last_.size();
      hex_changed_.assign(shown.size(), false);
      if (comparable) {
        for (std::size_t i = 0; i < shown.size(); ++i) {
          hex_changed_[i] = shown[i] != hex_last_[i];
        }
      }
      hex_last_ = std::move(shown);
      hex_last_start_ = shown_start;
      hex_last_frame_ = frame;
      hex_last_domain_ = domain_;
    }
  }
  ImGui::EndChild();
  if (can_edit) {
    ImGui::TextDisabled("Click a byte and type to change it; the arrows move. Bytes the last frame changed are in amber.");
  }
  ImGui::End();
}

// ---- RAM Watch -------------------------------------------------------------------------------------

void DebugTools::add_watch(std::uint64_t address, const std::string& domain) {
  host::Watch w;
  w.address = address;
  w.domain = domain;
  ram_watch_.add(w);
  watched_frame_ = ~std::uint64_t{0};  // read it straight away
}

void DebugTools::watch_window(const std::filesystem::path& watch_dir) {
  auto* domains = session_->core().service<emu::MemoryDomains>();
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em * 38, em * 30}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 46, em * 20}, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("RAM Watch")) {
    ImGui::End();
    return;
  }
  if (domains == nullptr) {
    ImGui::TextUnformatted("This machine has no memory domains.");
    ImGui::End();
    return;
  }
  const auto names = domain_names(session_->core());
  static const std::vector<std::string> kSizes = {"Byte", "Word", "Dword"};
  static const std::vector<std::string> kDisplays = {"Unsigned", "Signed", "Hex", "Binary", "Fixed 12.4", "Fixed 20.12", "Fixed 16.16", "Float"};
  // add
  ImGui::SetNextItemWidth(em * 9);
  combo("##wdomain", watch_domain_, names);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 6);
  const bool entered = ImGui::InputTextWithHint("##waddr", "address", watch_address_, sizeof watch_address_,
                                                ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 5);
  combo("##wsize", watch_size_, kSizes);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 7);
  combo("##wdisplay", watch_display_, kDisplays);
  ImGui::SameLine();
  ImGui::Checkbox("BE", &watch_big_endian_);
  ImGui::SetItemTooltip("Big-endian");
  ImGui::SetNextItemWidth(em * 14);
  ImGui::InputTextWithHint("##wnotes", "notes", watch_notes_, sizeof watch_notes_);
  ImGui::SameLine();
  if (ImGui::Button("Add") || entered) {
    if (const auto a = parse_hex(watch_address_); a && !names.empty()) {
      host::Watch w;
      w.address = *a;
      w.domain = names[static_cast<std::size_t>(std::clamp(watch_domain_, 0, static_cast<int>(names.size()) - 1))];
      w.size = static_cast<host::Watch::Size>(watch_size_ + 1);
      w.display = static_cast<host::Watch::Display>(watch_display_);
      w.big_endian = watch_big_endian_;
      w.notes = watch_notes_;
      ram_watch_.add(w);
      watched_frame_ = ~std::uint64_t{0};
      watch_address_[0] = '\0';
      watch_notes_[0] = '\0';
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Separator")) {
    ram_watch_.add({host::Watch::Size::Separator});
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 7);
  static const std::vector<std::string> kPrevious = {"Last frame", "Last change", "Original"};
  if (combo("##prev", previous_mode_, kPrevious)) {
    ram_watch_.set_previous_mode(static_cast<host::RamWatch::PreviousMode>(previous_mode_));
  }
  ImGui::SetItemTooltip("What Previous shows");

  // the list
  auto& list = ram_watch_.watches();
  std::optional<std::size_t> remove;
  std::optional<std::pair<std::size_t, std::size_t>> move;
  const float footer = ImGui::GetFrameHeightWithSpacing() * 2.2f;
  if (ImGui::BeginTable("watches", 8, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                        {0, -footer})) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Address");
    ImGui::TableSetupColumn("Value");
    ImGui::TableSetupColumn("Prev");
    ImGui::TableSetupColumn("Chg");
    ImGui::TableSetupColumn("Freeze");
    ImGui::TableSetupColumn("Domain");
    ImGui::TableSetupColumn("Notes", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (std::size_t i = 0; i < list.size(); ++i) {
      auto& w = list[i];
      ImGui::PushID(static_cast<int>(i));
      ImGui::TableNextRow();
      if (w.is_separator()) {
        ImGui::TableNextColumn();
        ImGui::TextDisabled("----");
        for (int c = 0; c < 5; ++c) {
          ImGui::TableNextColumn();
        }
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", w.notes.c_str());
      } else {
        ImGui::TableNextColumn();
        ImGui::Text("%04llX%s", static_cast<unsigned long long>(w.address),
                    w.size == host::Watch::Size::Word ? " w" : w.size == host::Watch::Size::DWord ? " d" : "");
        ImGui::TableNextColumn();
        if (static_cast<int>(i) == watch_edit_) {
          ImGui::SetNextItemWidth(em * 8);
          if (watch_focus_) {
            ImGui::SetKeyboardFocusHere();
            watch_focus_ = false;
          }
          if (ImGui::InputText("##edit", watch_edit_text_, sizeof watch_edit_text_,
                               ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
            if (const auto v = host::parse_watch_value(w, watch_edit_text_)) {
              if (w.frozen) {
                w.freeze_value = *v;
              }
              if (ram_watch_.write(domains, i, *v) && session_ != nullptr) {
                session_->machine_changed();
              }
              watched_frame_ = ~std::uint64_t{0};
            }
            watch_edit_ = -1;
          }
          if (ImGui::IsItemDeactivated() && !ImGui::IsItemDeactivatedAfterEdit()) {
            watch_edit_ = -1;
          }
        } else if (!w.valid) {
          ImGui::TextDisabled("-");
        } else {
          const auto text = host::format_watch_value(w, w.value);
          const bool changed = w.value != w.previous;
          if (changed) {
            ImGui::PushStyleColor(ImGuiCol_Text, kChangedColour);
          }
          if (ImGui::Selectable(text.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
              ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            watch_edit_ = static_cast<int>(i);
            watch_focus_ = true;
            std::snprintf(watch_edit_text_, sizeof watch_edit_text_, "%s", text.c_str());
          }
          if (changed) {
            ImGui::PopStyleColor();
          }
          ImGui::SetItemTooltip("Double-click to write a value");
        }
        ImGui::TableNextColumn();
        if (w.valid) {
          ImGui::TextUnformatted(host::format_watch_value(w, w.previous).c_str());
        }
        ImGui::TableNextColumn();
        ImGui::Text("%u", w.changes);
        ImGui::TableNextColumn();
        if (ImGui::Checkbox("##freeze", &w.frozen) && w.frozen) {
          w.freeze_value = w.value;
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(w.domain.empty() ? "main" : w.domain.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(w.notes.c_str());
      }
      ImGui::TableNextColumn();
      if (ImGui::ArrowButton("##up", ImGuiDir_Up) && i > 0) {
        move = std::pair{i, i - 1};
      }
      ImGui::SameLine();
      if (ImGui::ArrowButton("##down", ImGuiDir_Down) && i + 1 < list.size()) {
        move = std::pair{i, i + 1};
      }
      ImGui::SameLine();
      if (ImGui::SmallButton("x")) {
        remove = i;
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (move) {
    ram_watch_.move(move->first, move->second);
  }
  if (remove) {
    ram_watch_.remove(*remove);
    watch_edit_ = -1;
  }

  // files: BizHawk's .wch
  if (watch_path_.empty()) {
    watch_path_ = (watch_dir / (session_->factory().info().id + ".wch")).string();
  }
  char path[512];
  std::snprintf(path, sizeof path, "%s", watch_path_.c_str());
  ImGui::SetNextItemWidth(-em * 18);
  if (ImGui::InputText("##wpath", path, sizeof path)) {
    watch_path_ = path;
  }
  ImGui::SameLine();
  if (ImGui::Button("Load")) {
    try {
      const auto n = ram_watch_.load(watch_path_);
      watch_message_ = std::to_string(n) + " loaded";
      watched_frame_ = ~std::uint64_t{0};
    } catch (const std::exception& e) {
      watch_message_ = e.what();
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Save")) {
    try {
      std::error_code ec;
      std::filesystem::create_directories(std::filesystem::path(watch_path_).parent_path(), ec);
      ram_watch_.save(watch_path_, session_->factory().info().system_id);
      watch_message_ = "saved";
    } catch (const std::exception& e) {
      watch_message_ = e.what();
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear counts")) {
    ram_watch_.clear_change_counts();
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear")) {
    ram_watch_.clear();
    watch_edit_ = -1;
  }
  if (!watch_message_.empty()) {
    ImGui::TextDisabled("%s", watch_message_.c_str());
  }
  ImGui::End();
}

// ---- RAM Search ------------------------------------------------------------------------------------

void DebugTools::search_window() {
  auto* domains = session_->core().service<emu::MemoryDomains>();
  if (domains == nullptr) {
    return;
  }
  const float em = ImGui::GetFontSize();
  // out of the way until wanted: collapsed, under the trace logger
  ImGui::SetNextWindowPos({em * 38, em * 62}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 46, em * 30}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("RAM Search")) {
    ImGui::End();
    return;
  }
  const auto names = domain_names(session_->core());
  static const std::vector<std::string> kSizes = {"Byte", "Word", "Dword"};
  static const std::vector<std::string> kDisplays = {"Unsigned", "Signed", "Hex"};
  ImGui::SetNextItemWidth(em * 10);
  combo("##sdomain", search_domain_, names);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 5);
  combo("##ssize", search_size_, kSizes);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 6);
  combo("##sdisplay", search_display_, kDisplays);
  ImGui::Checkbox("Aligned", &search_aligned_);
  ImGui::SameLine();
  ImGui::Checkbox("Big-endian", &search_big_endian_);
  ImGui::SameLine();
  if (ImGui::Button(ram_search_.started() ? "Restart" : "Start") && !names.empty()) {
    const auto& name = names[static_cast<std::size_t>(std::clamp(search_domain_, 0, static_cast<int>(names.size()) - 1))];
    ram_search_.start(domains, name, static_cast<host::Watch::Size>(search_size_ + 1),
                      static_cast<host::Watch::Display>(search_display_), search_big_endian_, search_aligned_);
    search_message_.clear();
  }
  if (!ram_search_.started()) {
    ImGui::TextDisabled("Start takes every address of the domain; each search keeps those that compare as asked.");
    ImGui::End();
    return;
  }
  static const std::vector<std::string> kCompare = {"Previous value", "Specific value", "Specific address", "Change count", "Difference"};
  static const std::vector<std::string> kOps = {"<", ">", "<=", ">=", "=", "!=", "differs by"};
  ImGui::SetNextItemWidth(em * 9);
  combo("##scompare", search_compare_, kCompare);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(em * 6);
  combo("##sop", search_op_, kOps);
  const auto compare = static_cast<host::RamSearch::Compare>(search_compare_);
  const auto op = static_cast<host::RamSearch::Op>(search_op_);
  const bool needs_operand = compare != host::RamSearch::Compare::Previous || op == host::RamSearch::Op::DifferentBy;
  if (needs_operand) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 6);
    ImGui::InputTextWithHint("##soperand", compare == host::RamSearch::Compare::Address ? "hex" : "number",
                             search_operand_, sizeof search_operand_);
  }
  if (ImGui::Button("Search")) {
    std::optional<std::int64_t> operand = 0;
    if (needs_operand) {
      std::string_view text(search_operand_);
      std::int64_t v = 0;
      const bool hex = compare == host::RamSearch::Compare::Address ||
                       (ram_search_.display() == host::Watch::Display::Hex && compare == host::RamSearch::Compare::Value);
      if (text.starts_with("$") || text.starts_with("&")) {
        text.remove_prefix(1);
      }
      const auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), v, hex ? 16 : 10);
      operand = (text.empty() || ec != std::errc{} || p != text.data() + text.size()) ? std::nullopt : std::optional(v);
    }
    if (operand) {
      const auto left = ram_search_.search(compare, op, *operand);
      search_message_ = std::to_string(left) + " left";
    } else {
      search_message_ = "Not a number";
    }
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(!ram_search_.can_undo());
  if (ImGui::Button("Undo")) {
    ram_search_.undo();
    search_message_ = std::to_string(ram_search_.candidates().size()) + " left";
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (ImGui::Button("Clear changes")) {
    ram_search_.clear_changes();
  }
  ImGui::SameLine();
  ImGui::Text("%zu candidates  %s", ram_search_.candidates().size(), search_message_.c_str());

  const auto& list = ram_search_.candidates();
  host::Watch shape = ram_search_.watch({});
  if (ImGui::BeginTable("candidates", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Address");
    ImGui::TableSetupColumn("Value");
    ImGui::TableSetupColumn("Prev");
    ImGui::TableSetupColumn("Chg");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(list.size()));
    while (clipper.Step()) {
      for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
        const auto& c = list[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%04llX", static_cast<unsigned long long>(c.address));
        ImGui::TableNextColumn();
        if (c.value != c.previous) {
          ImGui::PushStyleColor(ImGuiCol_Text, kChangedColour);
        }
        ImGui::TextUnformatted(host::format_watch_value(shape, c.value).c_str());
        if (c.value != c.previous) {
          ImGui::PopStyleColor();
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(host::format_watch_value(shape, c.previous).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%u", c.changes);
        ImGui::TableNextColumn();
        if (ImGui::SmallButton("Watch")) {
          ram_watch_.add(ram_search_.watch(c));
          watched_frame_ = ~std::uint64_t{0};
        }
        ImGui::PopID();
      }
    }
    ImGui::EndTable();
  }
  ImGui::End();
}

// ---- Trace logger --------------------------------------------------------------------------------

void DebugTools::trace_window(const std::filesystem::path& trace_dir) {
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em * 38, em * 52}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 46, em * 9}, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Trace logger")) {
    ImGui::End();
    return;
  }
  if (session_->core().service<emu::Tracer>() == nullptr) {
    ImGui::TextUnformatted("This machine has no CPU trace.");
    ImGui::End();
    return;
  }
  if (trace_path_.empty()) {
    trace_path_ = (trace_dir / "trace.log").string();
  }
  char path[512];
  std::snprintf(path, sizeof path, "%s", trace_path_.c_str());
  ImGui::SetNextItemWidth(-1);
  if (ImGui::InputText("##path", path, sizeof path, trace_ ? ImGuiInputTextFlags_ReadOnly : 0)) {
    trace_path_ = path;
  }
  if (trace_) {
    if (ImGui::Button("Stop")) {
      trace_.reset();
    } else {
      ImGui::SameLine();
      ImGui::Text("%llu lines", static_cast<unsigned long long>(trace_->lines()));
    }
  } else if (ImGui::Button("Start")) {
    try {
      std::error_code ec;
      std::filesystem::create_directories(std::filesystem::path(trace_path_).parent_path(), ec);
      trace_ = std::make_unique<host::TraceLogger>(session_->core(), trace_path_);
      trace_error_.clear();
    } catch (const std::exception& e) {
      trace_error_ = e.what();
    }
  }
  if (!trace_error_.empty()) {
    ImGui::TextColored({1.0f, 0.45f, 0.45f, 1.0f}, "%s", trace_error_.c_str());
  }
  ImGui::TextDisabled("BizHawk's format. Large: over 1 MB per frame on a Spectrum.");
  ImGui::End();
}

} // namespace vitrine::frontend
