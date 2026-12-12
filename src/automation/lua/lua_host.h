// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "automation/api.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace vitrine::automation {

// Lua 5.4 scripting (plan §12.2), modelled on BizHawk's: the script runs as a coroutine;
// emu.frameadvance() yields until the next frame has run, so a script and the emulator move in
// lockstep. Event callbacks (event.onframestart / onframeend) run outside the coroutine, so they
// cannot frame-advance or yield (BizHawk's PROHIBITED_MID_FRAME, enforced by Lua itself).
//
// Libraries, with BizHawk's names where they exist:
//   emu       frameadvance, yield, framecount, lagcount, islagged, totalexecutedcycles,
//             getregisters, setregister, getsystemid
//   memory    getmemorydomainlist, getmemorydomainsize, read_u8/u16_le/u16_be/u32_le/u32_be,
//             write_u8/..., readbyterange, writebyterange, hash_region
//   joypad    get, set, setanalog, getbuttons
//   savestate save, load (files), memorysave / memoryload (in-memory)
//   client    screenshot, exit
//   media     insert, eject
//   event     onframestart, onframeend, onmemoryexecute, onmemoryread, onmemorywrite (BizHawk's memory
//             callbacks, through the session's debugger), unregisterbyname, unregisterbyid
//   console   log (also print)
//   userdata  get, set (values passed in from the command line)
class LuaHost {
public:
  using Log = std::function<void(std::string_view)>;

  LuaHost(Api& api, Log log);
  ~LuaHost();
  LuaHost(const LuaHost&) = delete;
  LuaHost& operator=(const LuaHost&) = delete;

  void set_userdata(const std::string& key, const std::string& value);

  // Loads a script and runs it up to its first yield. Throws std::runtime_error on a load error.
  void start(const std::filesystem::path& script);
  // Runs Lua source the same way (tests, one-liners).
  void start_source(std::string_view source, std::string_view chunk_name = "script");

  // Around every frame the app runs. after_frame() resumes a script waiting in frameadvance().
  void before_frame();
  void after_frame();
  // Resumes a script waiting in emu.yield() (call once per app loop pass, e.g. while paused).
  void tick();

  // True while the script wants frames: its main body is waiting in frameadvance(), or it has
  // returned but left event callbacks registered.
  [[nodiscard]] bool running() const;
  [[nodiscard]] std::optional<int> exit_code() const;  // set by client.exit() or a script error

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::automation
