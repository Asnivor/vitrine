// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "automation/api.h"
#include "automation/remote/server.h"

#include <cstdint>
#include <functional>
#include <optional>

namespace vitrine::automation {

// What the embedding app does for requests that need more than the Api: running frames (it owns
// pacing and input) and leaving.
struct RemoteHost {
  // Runs `count` frames, returning the digest of the last.
  std::function<host::FrameDigest(std::uint64_t count)> run_frames;
  std::function<void(int code)> exit;
};

// Executes one request against the Api and returns the response. Never throws: errors become
// {"error": "..."} responses. Methods (params in brackets):
//   emu.info · emu.frame_advance [n=1] · emu.run_to_frame [frame] · emu.digest · emu.registers
//   emu.set_register [name, value] · emu.verify_determinism [frames=600, seed=1]
//   joypad.definition · joypad.set [buttons{name:bool}, axes{name:int}] (next frame only)
//   memory.domains · memory.read [domain, address, length] -> 1 attachment
//   memory.write [domain, address] + 1 attachment · memory.hash [domain, address, length]
//   video.frame -> attachment (ARGB words, width, height) · video.png -> attachment · video.save_png [path]
//   state.save -> attachment · state.load + attachment · state.save_file [path] · state.load_file [path]
//   timeline.enable · timeline.status -> {now{take, frame}, takes[{start, end, parent|null, own_state, exact, checkpoints}]}
//   timeline.go_to [take, frame] · timeline.save_movie [path, to{take, frame}, from{take, frame}|absent]
//   media.insert [slot, path] · media.eject [slot] · media.add [slot, path] · media.protect [slot, on]
//   media.select [slot, index|null] · media.remove [slot, index] · media.queue [slot] -> {queue, current}
//   tape.blocks -> {blocks[{title, type, program, program_name, starts_program, start_seconds,
//   length_seconds, checksum_ok, screen, fields}], position, playing, loader} · tape.seek [block]
//   debug.breakpoints -> [{kind, address, domain, enabled}] · debug.add_breakpoint [kind=execute|change|read|write,
//   address, domain] · debug.remove_breakpoint [index] · debug.clear_breakpoints
//   debug.step [how=into|over|out, max_frames=600] · debug.run_to [address, max_frames=600]
//   debug.resume [max_frames=0] -> each {stopped, frame, instruction, reason, frames_run}: frames are run here, until
//   the debugger stops or max_frames have run · debug.position -> the same · debug.disassemble [address, count=16]
//   -> [{address, length, text}] (host/debug/debugger.h: it stops mid-frame)
//   client.exit [code=0]
[[nodiscard]] RemoteMessage dispatch(const RemoteMessage& request, Api& api, const RemoteHost& host);

} // namespace vitrine::automation
