-- SPDX-License-Identifier: GPL-3.0-or-later
-- Smoke test for vitrine-cli run --script: exercises each library and exits with a code.
local frames = tonumber(userdata.get("frames") or "100")
local ends = 0
event.onframeend(function() ends = ends + 1 end, "counter")

console.log("system", emu.getsystemid(), "domains", table.concat(memory.getmemorydomainlist(), ","))
memory.write_u8(0x10, 0xAB, "RAM")
assert(memory.read_u8(0x10, "RAM") == 0xAB, "memory round trip")

local state = savestate.memorysave()
for i = 1, frames do
  joypad.set({["P1 Right"] = (i % 2 == 0)})
  emu.frameadvance()
end
assert(emu.framecount() == frames, "framecount " .. emu.framecount())
assert(ends == frames, "onframeend fired " .. ends .. " times")

local regs = emu.getregisters()
console.log("ball", regs["BALL_X"], regs["BALL_Y"], "hash", memory.hash_region(0, 256, "RAM"))
savestate.memoryload(state)
assert(emu.framecount() == 0, "memory state restores the frame counter")
client.exit(7)
