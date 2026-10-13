// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/debug/debug_tools.h"

#include "host/session.h"
#include "host/trace/trace_logger.h"

#include <imgui.h>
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

} // namespace

DebugTools::DebugTools(SDL_Window* window, SDL_GPUDevice* device, Callbacks callbacks)
    : window_(window), device_(device), callbacks_(std::move(callbacks)) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  auto& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
  io.IniFilename = nullptr;  // windows open where they were placed first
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
}

DebugTools::~DebugTools() {
  trace_.reset();
  if (session_ != nullptr) {
    if (auto* hooks = session_->core().service<emu::ExecHooks>()) {
      hooks->set_exec_hook({});
    }
  }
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
  session_ = session;
  hit_.reset();
  install_hook();
}

void DebugTools::install_hook() {
  if (session_ == nullptr) {
    return;
  }
  auto* hooks = session_->core().service<emu::ExecHooks>();
  if (hooks == nullptr) {
    return;
  }
  if (breakpoints_.empty()) {
    hooks->set_exec_hook({});
    return;
  }
  hooks->set_exec_hook([this](std::uint64_t address) {
    if (!hit_ && breakpoints_.contains(address)) {
      hit_ = address;
    }
  });
}

std::optional<std::uint64_t> DebugTools::take_break() {
  auto hit = hit_;
  hit_.reset();
  return hit;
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
    cpu_window(paused);
    memory_window(paused);
    trace_window(trace_dir);
  }
  ImGui::Render();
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

// ---- CPU: registers, disassembly, breakpoints ----------------------------------------------------

void DebugTools::cpu_window(bool paused) {
  auto& core = session_->core();
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em, em * 2}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 34, em * 44}, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("CPU")) {
    ImGui::End();
    return;
  }
  if (ImGui::Button(paused ? "Run" : "Pause")) {
    callbacks_.set_paused(!paused);
  }
  ImGui::SameLine();
  if (ImGui::Button("Frame advance")) {
    callbacks_.frame_advance();
  }
  ImGui::SameLine();
  ImGui::Text("frame %llu", static_cast<unsigned long long>(core.counters().frame));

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
          // editable while paused: Enter writes the value
          std::uint64_t value = r.value;
          ImGui::PushID(r.name.c_str());
          ImGui::SetNextItemWidth(em * (digits + 2));
          if (ImGui::InputScalar("##v", ImGuiDataType_U64, &value, nullptr, nullptr, format,
                                 ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
            dbg->set_register(r.name, value);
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
    if (follow_pc_ && pc) {
      disasm_address_ = *pc;
    }
    ImGui::TextDisabled("Click a line to set or clear a breakpoint.");
    std::uint64_t address = disasm_address_;
    for (int line = 0; line < 24; ++line) {
      const auto d = dis->disassemble(address);
      const bool at_pc = pc && *pc == address;
      const bool bp = breakpoints_.contains(address);
      char text[128];
      std::snprintf(text, sizeof text, "%s %s %04llX  %s", bp ? "o" : " ", at_pc ? ">" : " ",
                    static_cast<unsigned long long>(address), d.text.c_str());
      ImGui::PushID(line);
      if (bp) {
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 110, 110, 255));
      }
      if (ImGui::Selectable(text, at_pc)) {
        if (bp) {
          breakpoints_.erase(address);
        } else {
          breakpoints_.insert(address);
        }
        install_hook();
      }
      if (bp) {
        ImGui::PopStyleColor();
      }
      ImGui::PopID();
      address = (address + static_cast<std::uint64_t>(std::max(d.length, 1))) & 0xFFFF'FFFF;
    }
  }

  if (core.service<emu::ExecHooks>() != nullptr && ImGui::CollapsingHeader("Breakpoints", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::SetNextItemWidth(em * 6);
    const bool entered = ImGui::InputTextWithHint("##bp", "address", break_text_, sizeof break_text_,
                                                  ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if ((ImGui::Button("Add") || entered)) {
      if (const auto a = parse_hex(break_text_)) {
        breakpoints_.insert(*a);
        install_hook();
        break_text_[0] = '\0';
      }
    }
    std::optional<std::uint64_t> remove;
    for (const auto a : breakpoints_) {
      ImGui::PushID(static_cast<int>(a));
      ImGui::Text("%04llX", static_cast<unsigned long long>(a));
      ImGui::SameLine();
      if (ImGui::SmallButton("Remove")) {
        remove = a;
      }
      ImGui::PopID();
    }
    if (remove) {
      breakpoints_.erase(*remove);
      install_hook();
    }
    if (breakpoints_.empty()) {
      ImGui::TextDisabled("None. The machine pauses at the end of the frame that reaches one.");
    }
  }
  ImGui::End();
}

// ---- Memory: a hex view per domain -------------------------------------------------------------

void DebugTools::memory_window(bool paused) {
  auto* domains = session_->core().service<emu::MemoryDomains>();
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em * 36, em * 2}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({em * 46, em * 30}, ImGuiCond_FirstUseEver);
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
  if (paused && domain.writable()) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 6);
    ImGui::InputTextWithHint("##pa", "address", poke_address_, sizeof poke_address_, ImGuiInputTextFlags_CharsHexadecimal);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 3);
    ImGui::InputTextWithHint("##pv", "value", poke_value_, sizeof poke_value_, ImGuiInputTextFlags_CharsHexadecimal);
    ImGui::SameLine();
    if (ImGui::Button("Poke")) {
      const auto a = parse_hex(poke_address_);
      const auto v = parse_hex(poke_value_);
      if (a && v && *a < domain.size() && *v <= 0xFF) {
        domain.poke(*a, static_cast<std::uint8_t>(*v));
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
    ImGuiListClipper clipper;
    clipper.Begin(rows, line);
    while (clipper.Step()) {
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
        const std::uint64_t base = static_cast<std::uint64_t>(row) * kColumns;
        char text[160];
        int at = std::snprintf(text, sizeof text, "%0*llX ", digits, static_cast<unsigned long long>(base));
        char ascii[kColumns + 1] = {};
        for (int c = 0; c < kColumns; ++c) {
          const auto a = base + static_cast<std::uint64_t>(c);
          if (a < domain.size()) {
            const auto b = domain.peek(a);
            at += std::snprintf(text + at, sizeof text - static_cast<std::size_t>(at), "%s%02X", c == 8 ? "  " : " ", b);
            ascii[c] = b >= 32 && b < 127 ? static_cast<char>(b) : '.';
          } else {
            at += std::snprintf(text + at, sizeof text - static_cast<std::size_t>(at), "%s  ", c == 8 ? "   " : " ");
            ascii[c] = ' ';
          }
        }
        std::snprintf(text + at, sizeof text - static_cast<std::size_t>(at), "  %s", ascii);
        ImGui::TextUnformatted(text);
      }
    }
  }
  ImGui::EndChild();
  ImGui::End();
}

// ---- Trace logger --------------------------------------------------------------------------------

void DebugTools::trace_window(const std::filesystem::path& trace_dir) {
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos({em * 36, em * 33}, ImGuiCond_FirstUseEver);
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
