// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Tapes/TapeDataBlock.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/tape/tape_block.h"

namespace vitrine::devices {

const char* tape_block_type_name(TapeBlockType type) {
  switch (type) {
  case TapeBlockType::StandardSpeedData: return "Standard Speed Data Block";
  case TapeBlockType::TurboSpeedData: return "Turbo Speed Data Block";
  case TapeBlockType::PureTone: return "Pure Tone";
  case TapeBlockType::PulseSequence: return "Pulse Sequence";
  case TapeBlockType::PureData: return "Pure Data Block";
  case TapeBlockType::DirectRecording: return "Direct Recording";
  case TapeBlockType::C64RomData: return "C64 ROM Type Data Block";
  case TapeBlockType::C64TurboData: return "C64 Turbo Tape Data Block";
  case TapeBlockType::CswRecording: return "CSW Recording";
  case TapeBlockType::GeneralizedData: return "Generalized Data Block";
  case TapeBlockType::PauseOrStop: return "Pause or Stop the Tape";
  case TapeBlockType::GroupStart: return "Group Start";
  case TapeBlockType::GroupEnd: return "Group End";
  case TapeBlockType::JumpToBlock: return "Jump to Block";
  case TapeBlockType::LoopStart: return "Loop Start";
  case TapeBlockType::LoopEnd: return "Loop End";
  case TapeBlockType::CallSequence: return "Call Sequence";
  case TapeBlockType::ReturnFromSequence: return "Return From Sequence";
  case TapeBlockType::SelectBlock: return "Select Block";
  case TapeBlockType::StopTheTape48K: return "Stop the Tape 48K";
  case TapeBlockType::SetSignalLevel: return "Set Signal Level";
  case TapeBlockType::TextDescription: return "Text Description";
  case TapeBlockType::MessageBlock: return "Message Block";
  case TapeBlockType::ArchiveInfo: return "Archive Info";
  case TapeBlockType::HardwareType: return "Hardware Type";
  case TapeBlockType::EmulationInfo: return "Emulation Info";
  case TapeBlockType::CustomInfo: return "Custom Info Block";
  case TapeBlockType::Snapshot: return "Snapshot Block";
  case TapeBlockType::Glue: return "Glue Block";
  case TapeBlockType::Unsupported: return "Unsupported";
  case TapeBlockType::PzxHeader: return "PZXT";
  case TapeBlockType::PzxPulses: return "PULS";
  case TapeBlockType::PzxData: return "DATA";
  case TapeBlockType::PzxBrowse: return "BRWS";
  case TapeBlockType::PzxPause: return "PAUS";
  case TapeBlockType::Pause: return "Pause";
  case TapeBlockType::WavRecording: return "WAV Recording";
  case TapeBlockType::UefData: return "Data";
  case TapeBlockType::UefCarrier: return "Carrier Tone";
  case TapeBlockType::UefGap: return "Gap";
  case TapeBlockType::OricData: return "Oric File";
  case TapeBlockType::CasData: return "CAS data";
  case TapeBlockType::MsxCasData: return "MSX CAS data";
  case TapeBlockType::SviCasData: return "SVI CAS data";
  }
  return "Unknown";
}

const char* tape_info_name(TapeInfo info) {
  switch (info) {
  case TapeInfo::Undefined: return "Undefined";
  case TapeInfo::BlockId: return "Block ID";
  case TapeInfo::Program: return "Program";
  case TapeInfo::DataBytes: return "Data Bytes";
  case TapeInfo::Bytes: return "Bytes";
  case TapeInfo::PilotPulseLength: return "Pilot Pulse Length";
  case TapeInfo::PilotPulseCount: return "Pilot Pulse Count";
  case TapeInfo::FirstSyncLength: return "First Sync Length";
  case TapeInfo::SecondSyncLength: return "Second Sync Length";
  case TapeInfo::ZeroBitLength: return "Zero Bit Length";
  case TapeInfo::OneBitLength: return "One Bit Length";
  case TapeInfo::DataLength: return "Data Length";
  case TapeInfo::BitsInLastByte: return "Bits In Last Byte";
  case TapeInfo::PauseAfterData: return "Pause After Data";
  case TapeInfo::PulseLength: return "Pulse Length";
  case TapeInfo::PulseCount: return "Pulse Count";
  case TapeInfo::TStatesPerSample: return "T-States Per Sample";
  case TapeInfo::ArchiveInfo: return "Archive Info";
  case TapeInfo::CustomInfo: return "Custom Info";
  case TapeInfo::TextDescription: return "Text Description";
  case TapeInfo::Title: return "Title";
  case TapeInfo::Publisher: return "Publisher";
  case TapeInfo::Author: return "Author";
  case TapeInfo::Year: return "Year";
  case TapeInfo::Language: return "Language";
  case TapeInfo::Type: return "Type";
  case TapeInfo::Price: return "Price";
  case TapeInfo::Protection: return "Protection";
  case TapeInfo::Origin: return "Origin";
  case TapeInfo::Comments: return "Comments";
  case TapeInfo::NeedsParsing: return "Info";
  }
  return "Unknown";
}

} // namespace vitrine::devices
