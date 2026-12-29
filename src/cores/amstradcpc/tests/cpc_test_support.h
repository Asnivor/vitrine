// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Shared by the CPC tests: machines and sessions built from the shipped firmware, the screen read back as
// text (the firmware's font matched against screen memory), and typing at BASIC.

#pragma once

#include "cores/amstradcpc/machine.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <functional>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace cpc_test {

using namespace vitrine;

inline std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

inline std::filesystem::path firmware_dir() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware" / "amstradcpc"; }
inline std::filesystem::path local_dir() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }

// A machine built straight from its parts, for tests that look inside.
inline cores::cpc::Config config_for(cores::cpc::Model model) {
  using cores::cpc::Model;
  cores::cpc::Config c;
  c.model = model;
  c.crtc_type = model == Model::Cpc6128 ? 1 : cores::cpc::is_plus(model) ? 3 : 0;
  switch (model) {
  case Model::Cpc464:
    c.os_rom = read_file(firmware_dir() / "os464.rom");
    c.basic_rom = read_file(firmware_dir() / "basic10.rom");
    break;
  case Model::Cpc664:
    c.os_rom = read_file(firmware_dir() / "os664.rom");
    c.basic_rom = read_file(firmware_dir() / "basic664.rom");
    c.amsdos_rom = read_file(firmware_dir() / "amsdos05.rom");
    break;
  case Model::Cpc6128:
    c.os_rom = read_file(firmware_dir() / "os6128.rom");
    c.basic_rom = read_file(firmware_dir() / "basic11.rom");
    c.amsdos_rom = read_file(firmware_dir() / "amsdos05.rom");
    break;
  default: break;
  }
  return c;
}

// A Plus machine has no ROM: the system cartridge, as the core fits one.
inline void fit_system_cartridge(cores::cpc::Machine& m) {
  using cores::cpc::Model;
  std::array<std::vector<std::uint8_t>, 32> banks;
  if (m.model() == Model::Cpc464Plus) {
    banks[0] = read_file(firmware_dir() / "os464.rom");
    banks[1] = read_file(firmware_dir() / "basic10.rom");
  } else if (m.model() == Model::Cpc6128Plus) {
    banks[0] = read_file(firmware_dir() / "os6128.rom");
    banks[1] = read_file(firmware_dir() / "basic11.rom");
    banks[3] = read_file(firmware_dir() / "amsdos05.rom");
  }
  m.insert_cartridge(std::move(banks));
  m.hard_reset();
}

inline std::unique_ptr<cores::cpc::Machine> make_machine(cores::cpc::Model model) {
  auto m = std::make_unique<cores::cpc::Machine>(config_for(model));
  if (cores::cpc::is_plus(model)) {
    fit_system_cartridge(*m);
  }
  return m;
}

// ---- programs run from a cartridge (CPCHawk's CpcAsicTests.Boot) ----

// A machine with `code` as cartridge bank 0 (the lower ROM at reset) and zeroed RAM: the programs lay
// out the screen assuming what they do not write is zero.
inline std::unique_ptr<cores::cpc::Machine> boot_cart(const std::vector<std::uint8_t>& code,
                                                      cores::cpc::Model model = cores::cpc::Model::Gx4000,
                                                      int crtc_type = -1, int ram_banks = 1,
                                                      cores::cpc::LightGun gun = cores::cpc::LightGun::None,
                                                      bool amx_mouse = false) {
  auto c = config_for(model);
  if (crtc_type >= 0) {
    c.crtc_type = crtc_type;
  }
  c.power_on_zeroed = true;
  c.ram_banks = ram_banks;
  c.light_gun = gun;
  c.amx_mouse = amx_mouse;
  auto m = std::make_unique<cores::cpc::Machine>(std::move(c));
  std::array<std::vector<std::uint8_t>, 32> banks;
  banks[0].assign(0x4000, 0);
  std::copy_n(code.begin(), std::min<std::size_t>(code.size(), 0x4000), banks[0].begin());
  m->insert_cartridge(std::move(banks));
  m->hard_reset();
  return m;
}

inline void frames(cores::cpc::Machine& m, int n, bool render = true) {
  for (int i = 0; i < n; ++i) {
    m.execute_frame(render);
    (void)m.end_audio_frame();
  }
}

inline std::unique_ptr<cores::cpc::Machine> run_cart(const std::vector<std::uint8_t>& code, int n = 2,
                                                     cores::cpc::Model model = cores::cpc::Model::Gx4000) {
  auto m = boot_cart(code, model);
  frames(*m, n);
  return m;
}

// Calls `f(cycles)` each time the CPU is about to execute the instruction at `pc`.
inline void on_exec(cores::cpc::Machine& m, std::uint16_t pc, std::function<void(std::int64_t)> f) {
  m.cpu.TraceCallback = [&m, pc, f = std::move(f)](const char* event) {
    if (event == nullptr && m.cpu.reg16(cores::cpc::Cpu::PCl, cores::cpc::Cpu::PCh) == pc) {
      f(m.cpu.TotalExecutedCycles);
    }
  };
}

// Calls `f(pc, cycles)` before every instruction.
inline void on_each_exec(cores::cpc::Machine& m, std::function<void(std::uint16_t, std::int64_t)> f) {
  m.cpu.TraceCallback = [&m, f = std::move(f)](const char* event) {
    if (event == nullptr) {
      f(m.cpu.reg16(cores::cpc::Cpu::PCl, cores::cpc::Cpu::PCh), m.cpu.TotalExecutedCycles);
    }
  };
}

// The picture's bright white pixels' box: x, y, w, h (w = 0: none).
struct Box {
  int x = 0, y = 0, w = 0, h = 0;
};
inline Box white_box(const cores::cpc::Machine& m) {
  const auto& pic = m.monitor.picture();
  const int w = m.monitor.width(), h = m.monitor.height();
  int minx = 1 << 30, miny = 1 << 30, maxx = -1, maxy = -1;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const auto c = pic[static_cast<std::size_t>(y * w + x)];
      if (((c >> 16) & 0xFF) > 0xC0 && ((c >> 8) & 0xFF) > 0xC0 && (c & 0xFF) > 0xC0) {
        minx = std::min(minx, x);
        maxx = std::max(maxx, x);
        miny = std::min(miny, y);
        maxy = std::max(maxy, y);
      }
    }
  }
  return maxx < 0 ? Box{} : Box{minx, miny, maxx - minx + 1, maxy - miny + 1};
}

// ---- the screen as text ----

// The firmware's font (the OS ROM's character matrices at &3900), matched against screen memory at &C000
// in the current mode.
inline std::string screen_text(const std::vector<std::uint8_t>& ram, const std::vector<std::uint8_t>& os_rom, int mode) {
  static constexpr int kBytesPerCell[] = {4, 2, 1, 2};
  static constexpr int kColumns[] = {20, 40, 80, 40};
  std::map<std::uint64_t, char> font;
  for (int ch = 0x20; ch <= 0xFF; ++ch) {
    std::uint64_t key = 0;
    for (int r = 0; r < 8; ++r) {
      key = (key << 8) | os_rom[static_cast<std::size_t>(0x3900 + (ch - 0x20) * 8 + r)];
    }
    font.try_emplace(key, static_cast<char>(ch));
  }
  const int bpc = kBytesPerCell[mode & 3];
  const auto row_bits = [&](int addr) {
    int bits = 0;
    const auto b = [&](int i) { return ram[static_cast<std::size_t>(0xC000 + ((addr + i) & 0x3FFF))]; };
    switch (bpc) {
    case 1: bits = b(0); break;
    case 2:
      for (int k = 0; k < 2; ++k) {
        const int v = b(k);
        for (int i = 0; i < 4; ++i) {
          if ((((v >> (7 - i)) | (v >> (3 - i))) & 1) != 0) {
            bits |= 0x80 >> (k * 4 + i);
          }
        }
      }
      break;
    default:
      for (int k = 0; k < 4; ++k) {
        const int v = b(k);
        for (int i = 0; i < 2; ++i) {
          const int shift = 1 - i;
          const int planes = (v >> (6 + shift)) | (v >> (2 + shift)) | (v >> (4 + shift)) | (v >> shift);
          if ((planes & 1) != 0) {
            bits |= 0xC0 >> (k * 2 + i);
          }
        }
      }
      break;
    }
    return static_cast<std::uint64_t>(bits & 0xFF);
  };
  std::string out;
  for (int cr = 0; cr < 25; ++cr) {
    std::string line;
    for (int c = 0; c < kColumns[mode & 3]; ++c) {
      std::uint64_t key = 0;
      for (int r = 0; r < 8; ++r) {
        key = (key << 8) | row_bits(0x800 * r + 0x50 * cr + bpc * c);
      }
      const auto it = font.find(key);
      line += it != font.end() ? it->second : '?';
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    out += line + "\n";
  }
  return out;
}

inline std::string collapse(const std::string& s) {
  std::string out;
  bool space = false;
  for (const char c : s) {
    const bool is_space = c == ' ' || c == '\n';
    if (is_space && space) {
      continue;
    }
    out += is_space ? ' ' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    space = is_space;
  }
  return out;
}

// The screen in any of the three modes contains `needle` (case and spacing aside).
inline bool screen_contains(const std::vector<std::uint8_t>& ram, const std::vector<std::uint8_t>& os_rom,
                            const std::string& needle) {
  for (int mode : {1, 2, 0}) {
    if (collapse(screen_text(ram, os_rom, mode)).find(collapse(needle)) != std::string::npos) {
      return true;
    }
  }
  return false;
}

inline std::string screen_dump(const std::vector<std::uint8_t>& ram, const std::vector<std::uint8_t>& os_rom) {
  return screen_text(ram, os_rom, 1);
}

// ---- sessions ----

inline std::unique_ptr<host::Session> boot(const std::string& machine = "CPC6128",
                                           std::initializer_list<std::pair<const char*, const char*>> settings = {},
                                           std::initializer_list<std::pair<const char*, const char*>> cosmetic = {}) {
  const auto* f = cores::find_core("amstradcpc");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(local_dir() / "firmware" / "amstradcpc", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", machine);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  emu::SettingsValues s(f->settings_schema());
  for (const auto& [k, v] : cosmetic) {
    s.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, s, o);
}

inline emu::InputFrame input_of(host::Session& s, std::initializer_list<std::string> names) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  return in;
}

inline void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

inline void press(host::Session& s, std::initializer_list<std::string> names, int hold = 4, int gap = 4) {
  const auto in = input_of(s, names);
  for (int i = 0; i < hold; ++i) {
    s.run_frame(in);
  }
  run(s, gap);
}

// Types at BASIC, as CPCHawk's tests do (a key held four frames, four frames between).
inline void type(host::Session& s, const std::string& text, bool enter = true) {
  for (const char raw : text) {
    const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
    switch (c) {
    case ' ': press(s, {"Key SPACE"}); break;
    case '"': press(s, {"Key SHIFT", "Key 2"}); break;
    case '|': press(s, {"Key SHIFT", "Key @"}); break;
    case '.': press(s, {"Key Period"}); break;
    case ',': press(s, {"Key Comma"}); break;
    case ':': press(s, {"Key Colon"}); break;
    case ';': press(s, {"Key SemiColon"}); break;
    case '+': press(s, {"Key SHIFT", "Key SemiColon"}); break;
    case '*': press(s, {"Key SHIFT", "Key Colon"}); break;
    case '-': press(s, {"Key Dash"}); break;
    case '&': press(s, {"Key SHIFT", "Key 6"}); break;
    case '(': press(s, {"Key SHIFT", "Key 8"}); break;
    case ')': press(s, {"Key SHIFT", "Key 9"}); break;
    case '=': press(s, {"Key SHIFT", "Key Dash"}); break;
    case '#': press(s, {"Key SHIFT", "Key 3"}); break;
    case '$': press(s, {"Key SHIFT", "Key 4"}); break;
    case '/': press(s, {"Key ForwardSlash"}); break;
    default: press(s, {std::string("Key ") + c}); break;
    }
  }
  if (enter) {
    press(s, {"Key RETURN"});
  }
}

inline std::vector<std::uint8_t> ram_of(host::Session& s) {
  auto* d = s.core().service<emu::MemoryDomains>();
  REQUIRE(d != nullptr);
  auto* ram = d->main_memory();
  std::vector<std::uint8_t> out(static_cast<std::size_t>(ram->size()));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = ram->peek(i);
  }
  return out;
}

inline std::uint64_t cycles_of(host::Session& s) { return s.core().service<emu::Debuggable>()->total_cycles(); }

} // namespace cpc_test
