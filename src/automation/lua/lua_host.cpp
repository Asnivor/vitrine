// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "automation/lua/lua_host.h"

#include "common/hash.h"
#include "host/debug/debugger.h"
#include "host/session.h"

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace vitrine::automation {

namespace {

// emu.frameadvance / emu.yield are plain coroutine yields, defined in Lua so they work from any
// depth of the script's own calls. The host reads the yielded word to know what was asked for.
constexpr const char* kPrelude = R"lua(
function emu.frameadvance() coroutine.yield("frame") end
function emu.yield() coroutine.yield("tick") end
function client.exit(code)
  __vitrine_exit(code or 0)
  -- a callback can't yield: an error ends it, and the host knows that it was asked for
  if coroutine.isyieldable() then coroutine.yield("exit") else error("exit", 0) end
end
print = console.log
)lua";

std::uint64_t read_int(Api& api, const std::string& domain, std::uint64_t addr, int bytes, bool big_endian) {
  const auto data = api.read(domain, addr, static_cast<std::uint64_t>(bytes));
  std::uint64_t v = 0;
  for (int i = 0; i < bytes; ++i) {
    const int shift = big_endian ? 8 * (bytes - 1 - i) : 8 * i;
    v |= static_cast<std::uint64_t>(data[static_cast<std::size_t>(i)]) << shift;
  }
  return v;
}

void write_int(Api& api, const std::string& domain, std::uint64_t addr, std::uint64_t value, int bytes,
               bool big_endian) {
  std::vector<std::uint8_t> data(static_cast<std::size_t>(bytes));
  for (int i = 0; i < bytes; ++i) {
    const int shift = big_endian ? 8 * (bytes - 1 - i) : 8 * i;
    data[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> shift);
  }
  api.write(domain, addr, data);
}

} // namespace

struct LuaHost::Impl {
  Api* api;
  Log log;
  sol::state lua;
  sol::thread thread;
  sol::coroutine coroutine;
  enum class Wait { None, Frame, Tick, Done } wait = Wait::Done;
  std::optional<int> exit_code;
  std::map<std::string, std::string> userdata;
  std::vector<std::pair<std::string, sol::protected_function>> on_frame_start;
  std::vector<std::pair<std::string, sol::protected_function>> on_frame_end;
  // BizHawk's memory callbacks, as the session debugger's listeners
  struct MemHook {
    std::string id;    // what the registration returned (unregisterbyid)
    std::string name;  // (unregisterbyname)
    int listener = -1;
    host::Session* session = nullptr;  // the machine it was set on (a new machine has none of them)
  };
  std::vector<MemHook> mem_hooks;
  int next_mem_hook = 1;
  // Cleared as the script's host goes: a callback left in the debugger then does nothing (the session may already
  // be gone when the host is, so its listeners can't always be removed).
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);

  void drop_mem_hook(const MemHook& h) {
    if (h.session == &api->session()) {
      h.session->debugger().remove_listener(h.listener);
    }
  }
  void drop_mem_hooks() {
    for (const auto& h : mem_hooks) {
      drop_mem_hook(h);
    }
    mem_hooks.clear();
  }

  // The script ends on an error, or as a callback called client.exit().
  void fail(const std::string& what) {
    if (!exit_code) {
      log("lua error: " + what);
      exit_code = 1;
    }
    wait = Wait::Done;
    on_frame_start.clear();
    on_frame_end.clear();
    drop_mem_hooks();
  }

  // Resumes the main coroutine and records what it is waiting for next.
  void resume() {
    if (!coroutine.valid() || wait == Wait::Done) {
      return;
    }
    const sol::protected_function_result r = coroutine();
    if (!r.valid()) {
      const sol::error err = r;
      fail(err.what());
      return;
    }
    if (coroutine.status() == sol::call_status::yielded) {
      const std::string why = r.get_type() == sol::type::string ? r.get<std::string>() : std::string("frame");
      wait = why == "tick" ? Wait::Tick : why == "exit" ? Wait::Done : Wait::Frame;
    } else {
      wait = Wait::Done;  // main body returned; event callbacks may keep it alive
    }
  }

  // (by value: a callback may register others, or unregister itself)
  void fire(std::vector<std::pair<std::string, sol::protected_function>> handlers) {
    for (const auto& [name, fn] : handlers) {
      const auto r = fn();
      if (!r.valid()) {
        const sol::error err = r;
        fail(err.what());
        return;
      }
    }
  }

  void bind();
};

void LuaHost::Impl::bind() {
  lua.open_libraries(sol::lib::base, sol::lib::coroutine, sol::lib::string, sol::lib::math, sol::lib::table,
                     sol::lib::utf8, sol::lib::os, sol::lib::io);
  Api& a = *api;

  auto console = lua.create_named_table("console");
  console["log"] = [this](sol::variadic_args args) {
    std::string line;
    for (auto arg : args) {
      if (!line.empty()) {
        line += '\t';
      }
      line += lua["tostring"](arg.get<sol::object>()).get<std::string>();
    }
    log(line);
  };

  auto emu = lua.create_named_table("emu");
  emu["framecount"] = [&a] { return static_cast<std::int64_t>(a.info().frame); };
  emu["lagcount"] = [&a] { return static_cast<std::int64_t>(a.info().lag_count); };
  emu["islagged"] = [&a] { return a.info().lagged; };
  emu["totalexecutedcycles"] = [&a] { return static_cast<std::int64_t>(a.info().cycles); };
  emu["getsystemid"] = [&a] { return a.session().factory().info().system_id; };
  emu["getregisters"] = [&a, this] {
    sol::table t = lua.create_table();
    for (const auto& [k, v] : a.registers()) {
      t[k] = static_cast<std::int64_t>(v);  // Lua integers are signed 64-bit; the bits are kept
    }
    return t;
  };
  emu["setregister"] = [&a](const std::string& name, std::uint64_t value) { a.set_register(name, value); };
  // BizHawk: emu.disassemble(pc) returns { disasm = "...", length = n }
  emu["disassemble"] = [&a, this](std::uint64_t address) {
    const auto d = a.disassemble(address);
    sol::table t = lua.create_table();
    t["disasm"] = d.text;
    t["length"] = d.length;
    return t;
  };

  auto memory = lua.create_named_table("memory");
  memory["getmemorydomainlist"] = [&a] { return sol::as_table(a.memory_domains()); };
  memory["getmemorydomainsize"] = [&a](sol::optional<std::string> d) { return a.domain_size(d.value_or("")); };
  memory["read_u8"] = [&a](std::uint64_t addr, sol::optional<std::string> d) { return read_int(a, d.value_or(""), addr, 1, false); };
  memory["read_u16_le"] = [&a](std::uint64_t addr, sol::optional<std::string> d) { return read_int(a, d.value_or(""), addr, 2, false); };
  memory["read_u16_be"] = [&a](std::uint64_t addr, sol::optional<std::string> d) { return read_int(a, d.value_or(""), addr, 2, true); };
  memory["read_u32_le"] = [&a](std::uint64_t addr, sol::optional<std::string> d) { return read_int(a, d.value_or(""), addr, 4, false); };
  memory["read_u32_be"] = [&a](std::uint64_t addr, sol::optional<std::string> d) { return read_int(a, d.value_or(""), addr, 4, true); };
  memory["write_u8"] = [&a](std::uint64_t addr, std::uint64_t v, sol::optional<std::string> d) { write_int(a, d.value_or(""), addr, v, 1, false); };
  memory["write_u16_le"] = [&a](std::uint64_t addr, std::uint64_t v, sol::optional<std::string> d) { write_int(a, d.value_or(""), addr, v, 2, false); };
  memory["write_u16_be"] = [&a](std::uint64_t addr, std::uint64_t v, sol::optional<std::string> d) { write_int(a, d.value_or(""), addr, v, 2, true); };
  memory["write_u32_le"] = [&a](std::uint64_t addr, std::uint64_t v, sol::optional<std::string> d) { write_int(a, d.value_or(""), addr, v, 4, false); };
  memory["write_u32_be"] = [&a](std::uint64_t addr, std::uint64_t v, sol::optional<std::string> d) { write_int(a, d.value_or(""), addr, v, 4, true); };
  memory["readbyterange"] = [&a, this](std::uint64_t addr, std::uint64_t len, sol::optional<std::string> d) {
    const auto bytes = a.read(d.value_or(""), addr, len);
    sol::table t = lua.create_table();
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      t[i] = bytes[i];  // BizHawk: 0-based keys
    }
    return t;
  };
  memory["writebyterange"] = [&a](sol::table values, sol::optional<std::string> d) {
    for (auto& [k, v] : values) {
      const std::uint8_t b = static_cast<std::uint8_t>(v.as<std::uint64_t>());
      a.write(d.value_or(""), k.as<std::uint64_t>(), std::span(&b, 1));
    }
  };
  memory["hash_region"] = [&a](std::uint64_t addr, std::uint64_t len, sol::optional<std::string> d) {
    return to_hex(a.hash(d.value_or(""), addr, len));  // a hex string, as BizHawk's
  };

  auto joypad = lua.create_named_table("joypad");
  joypad["set"] = [&a](sol::table buttons) {
    for (auto& [k, v] : buttons) {
      a.set_button(k.as<std::string>(), v.as<bool>());
    }
  };
  joypad["setanalog"] = [&a](sol::table axes) {
    for (auto& [k, v] : axes) {
      a.set_axis(k.as<std::string>(), static_cast<std::int32_t>(v.as<std::int64_t>()));
    }
  };
  joypad["get"] = [&a, this] {
    sol::table t = lua.create_table();
    for (const auto& [k, v] : a.buttons()) {
      t[k] = v;
    }
    return t;
  };
  joypad["getbuttons"] = [&a] { return sol::as_table(a.button_names()); };

  auto savestate = lua.create_named_table("savestate");
  savestate["save"] = [&a](const std::string& path) { a.save_state_file(path); };
  savestate["load"] = [&a](const std::string& path) { a.load_state_file(path); };
  savestate["memorysave"] = [&a] {
    const auto s = a.save_state();
    return std::string(reinterpret_cast<const char*>(s.data()), s.size());
  };
  savestate["memoryload"] = [&a](const std::string& blob) {
    a.load_state(std::as_bytes(std::span(blob.data(), blob.size())));
  };

  // The session's timeline (host/timeline/timeline.h); takes are numbered from 0.
  auto timeline = lua.create_named_table("timeline");
  timeline["enable"] = [&a] { a.enable_timeline(); };
  timeline["now"] = [&a] {
    const auto now = a.timeline().now();
    return std::make_tuple(now.take, now.frame);
  };
  timeline["go"] = [&a](std::size_t take, std::uint64_t frame) { a.go_to({take, frame}); };
  timeline["takes"] = [&a] { return a.timeline().takes().size(); };
  // From the start of what can be replayed, or from a frame of the same take.
  timeline["savemovie"] = [&a](const std::string& path, std::size_t take, std::uint64_t to, sol::optional<std::uint64_t> from) {
    a.save_timeline_movie(path, {take, to}, from ? std::optional(host::Timeline::Position{take, *from}) : std::nullopt);
  };

  auto client = lua.create_named_table("client");
  client["screenshot"] = [&a](const std::string& path) { a.screenshot(path); };
  lua["__vitrine_exit"] = [this](int code) { exit_code = code; };

  auto media = lua.create_named_table("media");
  media["insert"] = [&a](std::size_t slot, const std::string& path) { a.insert_media(slot, path); };
  media["eject"] = [&a](std::size_t slot) { a.eject_media(slot); };
  // The slot's queue (0-based entries, like the slots): add, select (nil ejects), remove, list.
  media["add"] = [&a](std::size_t slot, const std::string& path) { a.add_media(slot, path); };
  media["select"] = [&a](std::size_t slot, sol::optional<std::size_t> index) {
    a.select_media(slot, index ? std::optional<std::size_t>(*index) : std::nullopt);
  };
  media["remove"] = [&a](std::size_t slot, std::size_t index) { a.remove_media(slot, index); };
  // The inserted disk's write-protect tab: protect(slot, true/false); protected(slot) is nil where
  // the slot has none.
  media["protect"] = [&a](std::size_t slot, bool on) { a.protect_media(slot, on); };
  media["protected"] = [&a](std::size_t slot) -> sol::optional<bool> {
    const auto on = a.media_protected(slot);
    return on ? sol::optional<bool>(*on) : sol::nullopt;
  };
  media["queue"] = [&a](std::size_t slot) { return sol::as_table(a.media_queue(slot)); };
  media["current"] = [&a](std::size_t slot) -> sol::optional<std::size_t> {
    const auto c = a.media_current(slot);
    return c ? sol::optional<std::size_t>(*c) : sol::nullopt;
  };

  // The tape as the tape panel sees it (0-based blocks): tape.blocks(), tape.position(),
  // tape.playing(), tape.loader(), tape.seek(n).
  auto tape = lua.create_named_table("tape");
  tape["blocks"] = [&a, this]() {
    auto list = lua.create_table();
    int i = 1;
    for (const auto& b : a.tape_blocks()) {
      auto t = lua.create_table();
      t["title"] = b.title;
      t["type"] = b.type;
      t["program"] = b.program;
      t["program_name"] = b.program_name;
      t["starts_program"] = b.starts_program;
      t["start_seconds"] = b.start_seconds;
      t["length_seconds"] = b.length_seconds;
      t["screen"] = b.screen;
      if (b.checksum_ok) {
        t["checksum_ok"] = *b.checksum_ok;
      }
      list[i++] = t;
    }
    return list;
  };
  tape["position"] = [&a]() { return a.tape_position(); };
  tape["playing"] = [&a]() { return a.tape_playing(); };
  tape["loader"] = [&a]() { return a.tape_loader(); };
  tape["seek"] = [&a](std::size_t block) { a.tape_seek(block); };
  tape["armcapture"] = [&a] { a.arm_load_capture(); };

  // the system's own input recordings (the Spectrum's .rzx)
  auto rzx = lua.create_named_table("rzx");
  rzx["play"] = [&a](const std::string& path) { a.rzx_play(std::filesystem::path(std::u8string(path.begin(), path.end()))); };
  rzx["status"] = [&a, this]() {
    const auto p = a.rzx_playback();
    sol::table t = lua.create_table();
    t["loaded"] = p.loaded;
    t["playing"] = p.playing;
    t["frame"] = p.frame;
    t["frames"] = p.frames;
    t["outofstep"] = p.out_of_step;
    t["creator"] = p.creator;
    t["recording"] = a.rzx_recording();
    return t;
  };
  rzx["stop"] = [&a] { a.rzx_stop_playback(); };
  rzx["record"] = [&a] { a.rzx_record(); };
  rzx["takeover"] = [&a] { a.rzx_take_over(); };
  rzx["finish"] = [&a](const std::string& path) { return a.rzx_finish(path); };
  // the capture once loading has ended: the next block's index, or nil while not done
  tape["takecapture"] = [&a](const std::string& path) -> sol::optional<int> {
    const auto next = a.take_load_capture(path);
    return next ? sol::optional<int>(*next) : sol::nullopt;
  };

  auto event = lua.create_named_table("event");
  event["onframestart"] = [this](sol::protected_function fn, sol::optional<std::string> name) {
    on_frame_start.emplace_back(name.value_or(""), std::move(fn));
  };
  event["onframeend"] = [this](sol::protected_function fn, sol::optional<std::string> name) {
    on_frame_end.emplace_back(name.value_or(""), std::move(fn));
  };
  event["unregisterbyname"] = [this](const std::string& name) {
    const auto before = on_frame_start.size() + on_frame_end.size() + mem_hooks.size();
    std::erase_if(on_frame_start, [&](const auto& h) { return h.first == name; });
    std::erase_if(on_frame_end, [&](const auto& h) { return h.first == name; });
    std::erase_if(mem_hooks, [&](const MemHook& h) {
      if (h.name != name) {
        return false;
      }
      drop_mem_hook(h);
      return true;
    });
    return before != on_frame_start.size() + on_frame_end.size() + mem_hooks.size();
  };
  // BizHawk's memory callbacks: called from inside the frame as the machine runs (keep them quick). Each returns
  // an id for unregisterbyid. The execute callback gets the address; read and write callbacks the address too
  // (the value is the one the read returns or the write stores: read it with memory.read_u8 after the frame, or
  // the domain at once for a write's old value).
  auto add_mem_hook = [this](std::string name, const std::function<int(host::Debugger&)>& add) {
    MemHook h;
    h.id = "vitrine-mem-" + std::to_string(next_mem_hook++);
    h.name = std::move(name);
    h.session = &api->session();
    h.listener = add(h.session->debugger());
    mem_hooks.push_back(h);
    return h.id;
  };
  event["onmemoryexecute"] = [this, add_mem_hook](sol::protected_function fn, std::uint64_t address,
                                                  sol::optional<std::string> name, sol::optional<std::string>) {
    return add_mem_hook(name.value_or(""), [this, fn, address](host::Debugger& d) {
      return d.add_exec_listener([this, fn, address, still = alive](std::uint64_t pc) {
        if (*still && pc == address) {
          if (const auto r = fn(pc); !r.valid()) {
            const sol::error err = r;
            fail(err.what());
          }
        }
      });
    });
  };
  auto access = [this, add_mem_hook](bool want_write) {
    return [this, add_mem_hook, want_write](sol::protected_function fn, sol::optional<std::uint64_t> address,
                                            sol::optional<std::string> name, sol::optional<std::string>) {
      return add_mem_hook(name.value_or(""), [this, fn, address, want_write](host::Debugger& d) {
        return d.add_access_listener([this, fn, address, want_write, still = alive](std::uint64_t a, bool write) {
          if (*still && write == want_write && (!address || *address == a)) {
            if (const auto r = fn(a); !r.valid()) {
              const sol::error err = r;
              fail(err.what());
            }
          }
        });
      });
    };
  };
  event["onmemoryread"] = access(false);
  event["onmemorywrite"] = access(true);
  event["unregisterbyid"] = [this](const std::string& id) {
    const auto before = mem_hooks.size();
    std::erase_if(mem_hooks, [&](const MemHook& h) {
      if (h.id != id) {
        return false;
      }
      drop_mem_hook(h);
      return true;
    });
    return before != mem_hooks.size();
  };

  auto ud = lua.create_named_table("userdata");
  ud["get"] = [this](const std::string& key) -> sol::optional<std::string> {
    const auto it = userdata.find(key);
    return it != userdata.end() ? sol::optional<std::string>(it->second) : sol::nullopt;
  };
  ud["set"] = [this](const std::string& key, const std::string& value) { userdata[key] = value; };

  lua.script(kPrelude);
}

LuaHost::LuaHost(Api& api, Log log) : impl_(std::make_unique<Impl>()) {
  impl_->api = &api;
  impl_->log = std::move(log);
  impl_->bind();
}

LuaHost::~LuaHost() { *impl_->alive = false; }

void LuaHost::set_userdata(const std::string& key, const std::string& value) { impl_->userdata[key] = value; }

void LuaHost::start_source(std::string_view source, std::string_view chunk_name) {
  auto& s = *impl_;
  sol::load_result chunk = s.lua.load(source, std::string(chunk_name));
  if (!chunk.valid()) {
    const sol::error err = chunk;
    throw std::runtime_error(err.what());
  }
  s.thread = sol::thread::create(s.lua.lua_state());
  s.coroutine = sol::coroutine(s.thread.state(), sol::protected_function(chunk));
  s.exit_code.reset();
  s.wait = Impl::Wait::None;
  s.resume();
}

void LuaHost::start(const std::filesystem::path& script) {
  std::ifstream in(script, std::ios::binary);
  if (!in) {
    throw std::runtime_error("could not open " + script.string());
  }
  const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  start_source(source, "@" + script.filename().string());
}

void LuaHost::before_frame() { impl_->fire(impl_->on_frame_start); }

void LuaHost::after_frame() {
  impl_->fire(impl_->on_frame_end);
  if (impl_->wait == Impl::Wait::Frame) {
    impl_->resume();
  }
}

void LuaHost::tick() {
  if (impl_->wait == Impl::Wait::Tick) {
    impl_->resume();
  }
}

bool LuaHost::running() const {
  if (impl_->exit_code) {
    return false;
  }
  return impl_->wait == Impl::Wait::Frame || impl_->wait == Impl::Wait::Tick || !impl_->on_frame_start.empty() ||
         !impl_->on_frame_end.empty() || !impl_->mem_hooks.empty();
}

std::optional<int> LuaHost::exit_code() const { return impl_->exit_code; }

} // namespace vitrine::automation
