// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Default definitions of Moira's optional hooks, for a machine's own copy of the 68000.
//
// Moira is built with MOIRA_VIRTUAL_API false (see vitrine_add_moira in src/devices/CMakeLists.txt): its interface
// functions are then plain member declarations that the machine must define, once, in Moira's namespace. A machine
// defines the ones it needs (always read8/16/32 and write8/16/32), sets the matching VITRINE_MOIRA_HOST_<NAME> macro
// for each optional hook it defines itself, and includes this file at the end of that one .cpp, inside
// `namespace MOIRA_NAMESPACE { ... }`. The defaults are those of MoiraInterface.h's MOIRA_DEFAULT and MOIRA_DELEGATE.

// Not #pragma once: it holds definitions and is included once per machine, by design.

#ifndef VITRINE_MOIRA_HOST_SYNC
void Moira::sync(int cycles) { clock += cycles; }
#endif

#ifndef VITRINE_MOIRA_HOST_READ16_ON_RESET
u16 Moira::read16OnReset(u32 addr) const { return read16(addr); }
#endif

#ifndef VITRINE_MOIRA_HOST_READ16_DASM
u16 Moira::read16Dasm(u32 addr) const { return read16(addr); }
#endif

#ifndef VITRINE_MOIRA_HOST_DSACK
u8 Moira::dsack(u32) const { return DSACK_16; }
#endif

#ifndef VITRINE_MOIRA_HOST_CIIN
bool Moira::ciin(u32) const { return false; }
#endif

#ifndef VITRINE_MOIRA_HOST_ACCEPTS_TAS_WRITE
bool Moira::acceptsTasWrite(u32) const { return true; }
#endif

#ifndef VITRINE_MOIRA_HOST_HANDLE_ILLEGAL
bool Moira::handleIllegal(u16, u32&) { return false; }
#endif

#ifndef VITRINE_MOIRA_HOST_HANDLE_TRAP
bool Moira::handleTrap(u8, u32&) { return false; }
#endif

#ifndef VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
IrqMode Moira::readIrqVector(u8, u8*) const { return IrqMode::AUTO; }
#endif

#ifndef VITRINE_MOIRA_HOST_DID_RESET_CPU
void Moira::didResetCPU() {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_HALT_CPU
void Moira::didHaltCPU() {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_ENABLE_MMU
void Moira::didEnableMMU() {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_DISABLE_MMU
void Moira::didDisableMMU() {}
#endif

#ifndef VITRINE_MOIRA_HOST_WILL_EXECUTE_INSTRUCTION
void Moira::willExecute(const char*, Instr, Mode, Size, u16) {}
#endif

#ifndef VITRINE_MOIRA_HOST_WILL_ACCESS_BUS
void Moira::willAccessBus(u32, Size, bool) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_EXECUTE_INSTRUCTION
void Moira::didExecute(const char*, Instr, Mode, Size, u16) {}
#endif

#ifndef VITRINE_MOIRA_HOST_WILL_EXECUTE_EXCEPTION
void Moira::willExecute(M68kException, u16) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_EXECUTE_EXCEPTION
void Moira::didExecute(M68kException, u16) {}
#endif

#ifndef VITRINE_MOIRA_HOST_WILL_INTERRUPT
void Moira::willInterrupt(u8) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_JUMP_TO_VECTOR
void Moira::didJumpToVector(int, u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_CHANGE_PC
void Moira::didChangePC(u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_WILL_EXECUTE_CPU_SPACE
void Moira::willExecute(CpuSpaceType, u8) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_EXECUTE_CPU_SPACE
void Moira::didExecute(CpuSpaceType, u8) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_CHANGE_CACR
void Moira::didChangeCACR(u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_CHANGE_CAAR
void Moira::didChangeCAAR(u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_REACH_SOFTSTOP
void Moira::didReachSoftstop(u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_REACH_BREAKPOINT
void Moira::didReachBreakpoint(u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_REACH_WATCHPOINT
void Moira::didReachWatchpoint(u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_REACH_CATCHPOINT
void Moira::didReachCatchpoint(u8) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_REACH_SOFTWARE_TRAP
void Moira::didReachSoftwareTrap(u32) {}
#endif

#ifndef VITRINE_MOIRA_HOST_DID_LOG_INSTRUCTION
void Moira::didLogInstruction(const Registers&) {}
#endif
