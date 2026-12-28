// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Tapes/TapeDataBlock.cs, Tapes/TapeCommand.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::devices {

// Commands a block raises when playback reaches its end.
enum class TapeCommand {
  None,
  StopTheTape,
  StopTheTape48K,
  BeginGroup,
  EndGroup,
  ShowMessage,
  // Control flow, consumed while a format expands the tape into its final linear list.
  Jump,
  LoopStart,
  LoopEnd,
  CallSequence,
  ReturnFromSequence,
  SelectBlock,
};

// TZX block IDs, plus the other formats' block kinds.
enum class TapeBlockType {
  StandardSpeedData = 0x10,
  TurboSpeedData = 0x11,
  PureTone = 0x12,
  PulseSequence = 0x13,
  PureData = 0x14,
  DirectRecording = 0x15,
  C64RomData = 0x16,
  C64TurboData = 0x17,
  CswRecording = 0x18,
  GeneralizedData = 0x19,
  PauseOrStop = 0x20,
  GroupStart = 0x21,
  GroupEnd = 0x22,
  JumpToBlock = 0x23,
  LoopStart = 0x24,
  LoopEnd = 0x25,
  CallSequence = 0x26,
  ReturnFromSequence = 0x27,
  SelectBlock = 0x28,
  StopTheTape48K = 0x2A,
  SetSignalLevel = 0x2B,
  TextDescription = 0x30,
  MessageBlock = 0x31,
  ArchiveInfo = 0x32,
  HardwareType = 0x33,
  EmulationInfo = 0x34,
  CustomInfo = 0x35,
  Snapshot = 0x40,
  Glue = 0x5A,
  Unsupported = 0x100,
  // PZX
  PzxHeader,
  PzxPulses,
  PzxData,
  PzxBrowse,
  PzxPause,
  // others
  Pause,
  WavRecording,
  // UEF (the Acorn machines)
  UefData,
  UefCarrier,
  UefGap,
  // the Oric (formats/oric_tap)
  OricData,
  // CAS (the Dragon and the Tandy Color Computer)
  CasData,
  // the MSX's CAS (formats/msx_cas)
  MsxCasData,
  // the Spectravideo SVI's CAS (formats/svi_cas)
  SviCasData,
};

[[nodiscard]] const char* tape_block_type_name(TapeBlockType type);

// What a block's descriptive entries are.
enum class TapeInfo {
  Undefined,
  BlockId,
  Program,
  DataBytes,
  Bytes,
  PilotPulseLength,
  PilotPulseCount,
  FirstSyncLength,
  SecondSyncLength,
  ZeroBitLength,
  OneBitLength,
  DataLength,
  BitsInLastByte,
  PauseAfterData,
  PulseLength,
  PulseCount,
  TStatesPerSample,
  ArchiveInfo,
  CustomInfo,
  TextDescription,
  Title,
  Publisher,
  Author,
  Year,
  Language,
  Type,
  Price,
  Protection,
  Origin,
  Comments,
  NeedsParsing,
};

[[nodiscard]] const char* tape_info_name(TapeInfo info);

// One block of a tape: the signal as a list of pulse periods (in 3.5 MHz T-states, the formats'
// common reference) with the level of each, plus the decoded payload and descriptive entries.
struct TapeBlock {
  int block_id = -1;  // the TZX ID, or -1
  TapeBlockType type = TapeBlockType::Unsupported;
  std::vector<std::uint8_t> data;  // the raw payload (as a .tap block) where there is one
  std::vector<std::pair<TapeInfo, std::string>> info;  // in insertion order, one per kind
  std::vector<int> periods;
  std::vector<std::uint8_t> levels;  // 0/1, one per period (or fewer: missing levels toggle)
  bool initial_level = false;
  bool recorded = false;  // recorded by the machine (TapeDeck::record), not from the image
  TapeCommand command = TapeCommand::None;
  int pause_ms = 0;
  int pause_tstates = 0;
  // Control flow (consumed during expansion): jump offset or loop count, call/select offsets.
  int control_value = 0;
  std::vector<int> control_offsets;

  // As BizHawk's BlockID setter: also records the ID as the first descriptive entry.
  void set_block_id(int id) {
    block_id = id;
    add_info(TapeInfo::BlockId, std::to_string(id));
  }
  // Adds or replaces an entry.
  void add_info(TapeInfo kind, std::string value) {
    for (auto& [k, v] : info) {
      if (k == kind) {
        v = std::move(value);
        return;
      }
    }
    info.emplace_back(kind, std::move(value));
  }
  void add_period(int period, bool level) {
    periods.push_back(period);
    levels.push_back(level ? 1 : 0);
  }
};

} // namespace vitrine::devices
