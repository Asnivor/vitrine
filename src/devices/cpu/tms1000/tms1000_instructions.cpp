// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol, hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/tms1000/ (tms1k_base, tms1000, tms1100, tms1400, tms0970 and tms0980)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The TMS1000's and TMS1100's standard
// instructions are tables here; the TMS0980's micro-instructions are looked up once for each state of its branch latch;
// a short disassembler.

#include "devices/cpu/tms1000/tms1000_instructions.h"

#include "devices/logic/pla/berkeley_pla.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

using Do = Tms1000Instruction;

constexpr std::array<Tms1000Traits, 10> kTraits = {{
    {"TMS1000", 6, 2, 1, 0x400, 64, 0x7FF, false, false, false, false, false, false},
    {"TMS1100", 6, 3, 1, 0x800, 128, 0x7FF, false, false, false, false, false, true},
    {"TMS1400", 6, 3, 3, 0x1000, 128, 0x7FF, false, false, false, false, false, false},
    {"TMS0970", 6, 2, 1, 0x400, 64, 0x7FF, false, true, true, false, false, false},
    {"TMS0980", 7, 4, 1, 0x800, 144, 0x1FF, true, true, true, true, false, false},
    {"TMS1700", 6, 2, 1, 0x200, 64, 0x1FF, false, false, false, false, true, false},
    {"TMS1200", 6, 2, 1, 0x400, 64, 0x1FFF, false, false, false, false, false, false},
    {"TMS1370", 6, 3, 1, 0x800, 128, 0xFFFF, false, false, false, false, false, true},
    {"TMS1000C", 6, 2, 3, 0x400, 64, 0x3FF, false, false, false, false, false, false},
    {"TMS1670", 6, 3, 3, 0x1000, 128, 0xFFFF, false, false, false, false, false, false},
}};

// Opcodes that do the same, from `first` to `last`.
struct Run {
  std::uint8_t first;
  std::uint8_t last;
  std::uint32_t micro;
  std::uint32_t fixed;
  std::string_view name;
};

constexpr std::uint32_t kDecrement = Do::kC8 | Do::k15Tn;
constexpr std::uint32_t kIncrement = Do::kC8 | Do::kCin;
constexpr std::uint32_t kNotBelow = Do::kC8 | Do::kCin | Do::kNatn; // P >= A: P + ~A + 1 carries

constexpr Run kTms1000Set[] = {
    {0x00, 0x00, 0, Do::kComplementX, "COMX"},
    {0x01, 0x01, Do::kCkp | Do::kAtn | Do::kC8 | Do::kAuta, 0, "A8AAC"},
    {0x02, 0x02, Do::kYtp | Do::kAtn | Do::kNe | Do::kStsl, 0, "YNEA"},
    {0x03, 0x03, Do::kSto, 0, "TAM"},
    {0x04, 0x04, Do::kSto | Do::kAuta, 0, "TAMZA"},
    {0x05, 0x05, Do::kCkp | Do::kAtn | Do::kC8 | Do::kAuta, 0, "A10AAC"},
    {0x06, 0x06, Do::kCkp | Do::kAtn | Do::kC8 | Do::kAuta, 0, "A6AAC"},
    {0x07, 0x07, Do::kCkp | Do::kAtn | kIncrement | Do::kAuta, 0, "DAN"},
    {0x08, 0x08, Do::kCkp | Do::kAuta, 0, "TKA"},
    {0x09, 0x09, Do::kCkp | Do::kNe, 0, "KNEZ"},
    {0x0A, 0x0A, 0, Do::kToOutputs, "TDO"},
    {0x0B, 0x0B, 0, Do::kClearOutputs, "CLO"},
    {0x0C, 0x0C, 0, Do::kResetR, "RSTR"},
    {0x0D, 0x0D, 0, Do::kSetR, "SETR"},
    {0x0E, 0x0E, Do::kAtn | Do::kCin | Do::kAuta, 0, "IA"},
    {0x0F, 0x0F, 0, Do::kReturn, "RETN"},
    {0x10, 0x1F, 0, Do::kLoadPage, "LDP"},
    {0x20, 0x20, Do::kYtp | Do::kCin | Do::kAuty | Do::kSto, 0, "TAMIY"},
    {0x21, 0x21, Do::kMtp | Do::kAuta, 0, "TMA"},
    {0x22, 0x22, Do::kMtp | Do::kAuty, 0, "TMY"},
    {0x23, 0x23, Do::kYtp | Do::kAuta, 0, "TYA"},
    {0x24, 0x24, Do::kAtn | Do::kAuty, 0, "TAY"},
    {0x25, 0x25, Do::kMtp | Do::kAtn | Do::kC8 | Do::kAuta, 0, "AMAAC"},
    {0x26, 0x26, Do::kMtp | Do::kNe, 0, "MNEZ"},
    {0x27, 0x27, Do::kMtp | kNotBelow | Do::kAuta, 0, "SAMAN"},
    {0x28, 0x28, Do::kMtp | kIncrement | Do::kAuta, 0, "IMAC"},
    {0x29, 0x29, Do::kMtp | kNotBelow, 0, "ALEM"},
    {0x2A, 0x2A, Do::kMtp | kDecrement | Do::kAuta, 0, "DMAN"},
    {0x2B, 0x2B, Do::kYtp | kIncrement | Do::kAuty, 0, "IYC"},
    {0x2C, 0x2C, Do::kYtp | kDecrement | Do::kAuty, 0, "DYN"},
    {0x2D, 0x2D, kNotBelow | Do::kAuta, 0, "CPAIZ"},
    {0x2E, 0x2E, Do::kMtp | Do::kAuta | Do::kSto, 0, "XMA"},
    {0x2F, 0x2F, Do::kAuta, 0, "CLA"},
    {0x30, 0x33, 0, Do::kSetBit, "SBIT"},
    {0x34, 0x37, 0, Do::kResetBit, "RBIT"},
    {0x38, 0x3B, Do::kCkp | Do::kMtp | Do::kCkn | Do::kNe, 0, "TBIT1"},
    {0x3C, 0x3F, 0, Do::kLoadX, "LDX"},
    {0x40, 0x4F, Do::kCkp | Do::kAuty, 0, "TCY"},
    {0x50, 0x5F, Do::kYtp | Do::kCkn | Do::kNe, 0, "YNEC"},
    {0x60, 0x6F, Do::kYtp | Do::kCin | Do::kAuty | Do::kCkm, 0, "TCMIY"},
    {0x70, 0x7F, Do::kCkp | kNotBelow, 0, "ALEC"},
    {0x80, 0xBF, 0, Do::kBranch, "BR"},
    {0xC0, 0xFF, 0, Do::kCall, "CALL"},
};

constexpr Run kTms1100Set[] = {
    {0x00, 0x00, Do::kMtp | Do::kAtn | Do::kNe, 0, "MNEA"},
    {0x01, 0x01, Do::kMtp | kNotBelow, 0, "ALEM"},
    {0x02, 0x02, Do::kYtp | Do::kAtn | Do::kNe | Do::kStsl, 0, "YNEA"},
    {0x03, 0x03, Do::kMtp | Do::kAuta | Do::kSto, 0, "XMA"},
    {0x04, 0x04, Do::kYtp | kDecrement | Do::kAuty, 0, "DYN"},
    {0x05, 0x05, Do::kYtp | kIncrement | Do::kAuty, 0, "IYC"},
    {0x06, 0x06, Do::kMtp | Do::kAtn | Do::kC8 | Do::kAuta, 0, "AMAAC"},
    {0x07, 0x07, Do::kMtp | kDecrement | Do::kAuta, 0, "DMAN"},
    {0x08, 0x08, Do::kCkp | Do::kAuta, 0, "TKA"},
    {0x09, 0x09, 0, Do::kComplementXHigh, "COMX"},
    {0x0A, 0x0A, 0, Do::kToOutputs, "TDO"},
    {0x0B, 0x0B, 0, Do::kComplementChapter, "COMC"},
    {0x0C, 0x0C, 0, Do::kResetR, "RSTR"},
    {0x0D, 0x0D, 0, Do::kSetR, "SETR"},
    {0x0E, 0x0E, Do::kCkp | Do::kNe, 0, "KNEZ"},
    {0x0F, 0x0F, 0, Do::kReturn, "RETN"},
    {0x10, 0x1F, 0, Do::kLoadPage, "LDP"},
    {0x20, 0x20, Do::kAtn | Do::kAuty, 0, "TAY"},
    {0x21, 0x21, Do::kMtp | Do::kAuta, 0, "TMA"},
    {0x22, 0x22, Do::kMtp | Do::kAuty, 0, "TMY"},
    {0x23, 0x23, Do::kYtp | Do::kAuta, 0, "TYA"},
    {0x24, 0x24, Do::kYtp | kDecrement | Do::kAuty | Do::kSto, 0, "TAMDYN"},
    {0x25, 0x25, Do::kYtp | kIncrement | Do::kAuty | Do::kSto, 0, "TAMIYC"},
    {0x26, 0x26, Do::kSto | Do::kAuta, 0, "TAMZA"},
    {0x27, 0x27, Do::kSto, 0, "TAM"},
    {0x28, 0x2F, 0, Do::kLoadX, "LDX"},
    {0x30, 0x33, 0, Do::kSetBit, "SBIT"},
    {0x34, 0x37, 0, Do::kResetBit, "RBIT"},
    {0x38, 0x3B, Do::kCkp | Do::kMtp | Do::kCkn | Do::kNe, 0, "TBIT1"},
    {0x3C, 0x3C, Do::kMtp | kNotBelow | Do::kAuta, 0, "SAMAN"},
    {0x3D, 0x3D, kNotBelow | Do::kAuta, 0, "CPAIZ"},
    {0x3E, 0x3E, Do::kMtp | kIncrement | Do::kAuta, 0, "IMAC"},
    {0x3F, 0x3F, Do::kMtp | Do::kNe, 0, "MNEZ"},
    {0x40, 0x4F, Do::kCkp | Do::kAuty, 0, "TCY"},
    {0x50, 0x5F, Do::kYtp | Do::kCkn | Do::kNe, 0, "YNEC"},
    {0x60, 0x6F, Do::kYtp | Do::kCin | Do::kAuty | Do::kCkm, 0, "TCMIY"},
    {0x70, 0x7E, Do::kCkp | Do::kAtn | kIncrement | Do::kAuta, 0, "AC1AC"},
    {0x7F, 0x7F, Do::kCkp | kIncrement | Do::kAuta, 0, "CLA"},
    {0x80, 0xBF, 0, Do::kBranch, "BR"},
    {0xC0, 0xFF, 0, Do::kCall, "CALL"},
};

// The TMS0980's usual names; its opcodes are nine bits.
struct Name {
  std::uint16_t first;
  std::uint16_t last;
  std::string_view name;
};
constexpr Name kTms0980Names[] = {
    {0x000, 0x000, "COMX"},  {0x001, 0x001, "ALEM"},   {0x002, 0x002, "YNEA"},   {0x003, 0x003, "XMA"},
    {0x004, 0x004, "DYN"},   {0x005, 0x005, "IYC"},    {0x006, 0x006, "CLA"},    {0x007, 0x007, "DMAN"},
    {0x008, 0x008, "TKA"},   {0x009, 0x009, "MNEA"},   {0x00A, 0x00A, "TKM"},    {0x00D, 0x00D, "SETR"},
    {0x00E, 0x00E, "KNEZ"},  {0x010, 0x010, "DMEA"},   {0x011, 0x011, "DNAA"},   {0x012, 0x012, "CCLA"},
    {0x013, 0x013, "NDMEA"}, {0x015, 0x015, "AMAAC"},  {0x018, 0x018, "CTMDYN"}, {0x019, 0x019, "XDA"},
    {0x020, 0x023, "TBIT"},  {0x028, 0x028, "TAY"},    {0x029, 0x029, "TMA"},    {0x02A, 0x02A, "TMY"},
    {0x02B, 0x02B, "TYA"},   {0x02C, 0x02C, "TAMDYN"}, {0x02D, 0x02D, "TAMIYC"}, {0x02E, 0x02E, "TAMZA"},
    {0x02F, 0x02F, "TAM"},   {0x030, 0x030, "SAMAN"},  {0x031, 0x031, "CPAIZ"},  {0x032, 0x032, "IMAC"},
    {0x033, 0x033, "MNEZ"},  {0x038, 0x038, "TCY"},    {0x039, 0x039, "YNEC"},   {0x03A, 0x03A, "TCMIY"},
    {0x03B, 0x03B, "ACACC"}, {0x03C, 0x03C, "ACNAA"},  {0x03D, 0x03D, "TAMACS"}, {0x03E, 0x03E, "ALEC"},
    {0x03F, 0x03F, "YMCY"},  {0x040, 0x04F, "TCY"},    {0x050, 0x05F, "YNEC"},   {0x060, 0x06F, "TCMIY"},
    {0x070, 0x07F, "ACACC"}, {0x080, 0x08F, "LDP"},    {0x090, 0x09F, "LDX"},    {0x0A0, 0x0A3, "SBIT"},
    {0x0A4, 0x0A7, "RBIT"},  {0x0B0, 0x0B0, "TDO"},    {0x0B1, 0x0B1, "SAL"},    {0x0B2, 0x0B2, "COMX8"},
    {0x0B3, 0x0B3, "SBL"},   {0x0B4, 0x0B4, "REAC"},   {0x0B5, 0x0B5, "SEAC"},   {0x0B6, 0x0B6, "OFF"},
    {0x0BF, 0x0BF, "RETN"},  {0x0C0, 0x0CF, "ACNAA"},  {0x0D0, 0x0DF, "TAMACS"}, {0x0E0, 0x0EF, "ALEC"},
    {0x0F0, 0x0FF, "YMCY"},  {0x100, 0x17F, "BR"},     {0x180, 0x1FF, "CALL"},
};

[[nodiscard]] std::span<const Run> standard_set(Tms1000Model model) {
  const bool small = tms1000_traits(model).x_bits == 2; // the TMS1000 and those with its memory
  return small ? std::span<const Run>(kTms1000Set) : std::span<const Run>(kTms1100Set);
}

// COMC is TPC in the chips with four chapters.
[[nodiscard]] bool pages_to_chapters(Tms1000Model model) {
  return model == Tms1000Model::Tms1400 || model == Tms1000Model::Tms1670;
}

// What the bus CKI carries is wired to the opcode.
[[nodiscard]] Do::Source source_of(const Tms1000Traits& chip, std::uint16_t opcode) {
  const unsigned group = opcode & (chip.nine_bits ? 0x1F8u : 0xF8u);
  if (group == 0x08) {
    return Do::Source::Inputs;
  }
  if (chip.nine_bits) {
    if (group == 0x20 || group == 0xA0) {
      return Do::Source::Bit;
    }
    return (group & 0x140) == 0x40 ? Do::Source::Constant : Do::Source::Nothing;
  }
  if (group == 0x30 || group == 0x38) {
    return Do::Source::Bit;
  }
  return group == 0 || (group & 0xC0) == 0x40 ? Do::Source::Constant : Do::Source::Nothing;
}

// A number's lowest bits the other way round.
[[nodiscard]] unsigned reversed(unsigned value, int bits) {
  unsigned out = 0;
  for (int bit = 0; bit < bits; ++bit) {
    out = (out << 1) | ((value >> bit) & 1u);
  }
  return out;
}

// The micro-instructions on the outputs of a calculator chip's array, from its bit 0 on, and those of them that are
// marked by a 0.
constexpr std::array<std::uint32_t, 15> kTms0970Micro = {Do::kCkm,  Do::kCkp, Do::kYtp,  Do::kMtp,  Do::kAtn,
                                                         Do::kNatn, Do::kMtn, Do::k15Tn, Do::kCkn,  Do::kNe,
                                                         Do::kC8,   Do::kCin, Do::kAuta, Do::kAuty, Do::kSto};
constexpr std::uint32_t kTms0970Low = 0x09FE;
constexpr std::array<std::uint32_t, 20> kTms0980Micro = {
    Do::kNdmtp, Do::kDmtp, Do::kAuty, Do::kAuta, Do::kCkm, Do::kSse, Do::kCkp, Do::kYtp, Do::kMtp, Do::kAtn,
    Do::kNatn,  Do::kMtn,  Do::k15Tn, Do::kCkn,  Do::kNe,  Do::kC8,  Do::kSss, Do::kCme, Do::kCin, Do::kSto};
constexpr std::uint32_t kTms0980Low = 0x43FC3;

// The wired jobs on the outputs of the instruction array, from its bit 7 on.
constexpr int kFirstJob = 7;
constexpr std::array<std::uint32_t, 8> kTms0970Jobs = {Do::kLoadPage, Do::kToOutputs, Do::kComplementX, Do::kLoadX,
                                                       Do::kSetBit,   Do::kResetBit,  Do::kSetR,        Do::kReturn};
constexpr std::array<std::uint32_t, 15> kTms0980Jobs = {
    Do::kLoadPage,       Do::kSetBranchLatch,      Do::kPowerOff,    Do::kResetBit, Do::kSetAddLatch,
    Do::kExchangeDirect, Do::kResetEndAroundCarry, Do::kSetR,        Do::kReturn,   Do::kSetBit,
    Do::kToOutputs,      Do::kComplementXHigh,     Do::kComplementX, Do::kLoadX,    Do::kSetEndAroundCarry};

// The lines of an array that are active, as `meanings` has them. The lines in `low` are active when they are 0.
[[nodiscard]] std::uint32_t gather(std::uint32_t lines, std::uint32_t low, std::span<const std::uint32_t> meanings) {
  std::uint32_t out = 0;
  for (std::size_t line = 0; line < meanings.size(); ++line) {
    out |= (((lines ^ low) >> line) & 1) != 0 ? meanings[line] : 0u;
  }
  return out;
}

} // namespace

const Tms1000Traits& tms1000_traits(Tms1000Model model) { return kTraits[static_cast<std::size_t>(model)]; }

Tms1000Program::Tms1000Program(Tms1000Model model, const Tms1000Files& files) : model_(model) {
  const Tms1000Traits& chip = traits();
  const std::size_t bytes = chip.nine_bits ? chip.rom_size * 2 : chip.rom_size;
  if (files.rom.size() != bytes) {
    throw std::runtime_error(std::string("A ") + chip.name + "'s program is " + std::to_string(bytes) + " bytes.");
  }
  rom_.resize(chip.rom_size);
  for (std::size_t address = 0; address < rom_.size(); ++address) {
    const auto high = static_cast<std::uint16_t>(chip.nine_bits ? (files.rom[address * 2] & 1) << 8 : 0);
    rom_[address] = static_cast<std::uint16_t>(high | files.rom[chip.nine_bits ? address * 2 + 1 : address]);
  }
  if (files.output_array.size() == outputs_.size()) {
    std::ranges::copy(files.output_array, outputs_.begin());
  } else if (!files.output_array.empty()) {
    const BerkeleyPla outputs(files.output_array);
    for (std::size_t index = 0; index < outputs_.size(); ++index) {
      outputs_[index] = static_cast<std::uint16_t>(outputs.read(static_cast<std::uint32_t>(index)));
    }
  }
  std::copy_n(files.outputs.begin(), std::min(files.outputs.size(), outputs_.size()), outputs_.begin());
  if (chip.programmed_decoder) {
    decode_arrays(files);
  } else {
    decode_standard();
  }
}

void Tms1000Program::decode_standard() {
  instructions_.resize(0x100);
  for (const Run& run : standard_set(model_)) {
    for (std::size_t opcode = run.first; opcode <= run.last; ++opcode) {
      instructions_[opcode] = {run.micro, run.fixed, source_of(traits(), static_cast<std::uint16_t>(opcode))};
    }
  }
  if (pages_to_chapters(model_)) {
    constexpr std::size_t kTpc = 0x0B;
    instructions_[kTpc].fixed = Do::kPageToChapter;
  }
}

void Tms1000Program::decode_arrays(const Tms1000Files& files) {
  const BerkeleyPla instructions(files.instruction_array);
  const BerkeleyPla micro(files.micro_array);
  const BerkeleyPla segments(files.segment_array);
  for (std::size_t index = 0; index < segments_.size(); ++index) {
    segments_[index] = static_cast<std::uint16_t>(segments.read(static_cast<std::uint32_t>(index)));
  }
  // The array's first six (or five) outputs choose a word of micro-instructions. When the next says so, bits of the
  // opcode choose it instead.
  constexpr std::uint32_t kDirect = 0x40;
  const bool nine = traits().nine_bits;
  const auto word = [&](unsigned index) {
    return nine ? gather(micro.read(reversed(index, 6)), kTms0980Low, kTms0980Micro)
                : gather(micro.read(reversed(index, 5)), kTms0970Low, kTms0970Micro);
  };
  instructions_.resize(nine ? 0x200 : 0x100);
  for (std::size_t index = 0; index < instructions_.size(); ++index) {
    const auto opcode = static_cast<std::uint16_t>(index);
    const std::uint32_t lines = instructions.read(opcode);
    Tms1000Instruction& made = instructions_[index];
    made.source = source_of(traits(), opcode);
    made.fixed = nine ? gather(lines >> kFirstJob, 0, kTms0980Jobs) : gather(lines >> kFirstJob, 0, kTms0970Jobs);
    const unsigned half = nine ? 0x100 : 0x80;
    const bool flow = (opcode & half) != 0;
    if (flow) {
      made.fixed |= (opcode & (half >> 1)) != 0 ? Do::kCall : Do::kBranch;
    }
    if (nine) {
      const bool direct = (lines & kDirect) != 0;
      made.micro = word(direct && !flow ? opcode & 0x3Fu : lines & 0x3F);
      latched_.push_back(made);
      if (direct) {
        latched_.back().micro = word(opcode & 0x3Fu);
      }
    } else {
      const bool direct = (lines & (kDirect | 0x20)) == kDirect;
      made.micro = word(direct ? (opcode & 0x0Fu) | ((opcode >> 1) & 0x10u) : lines & 0x1F);
    }
  }
}

std::string disassemble_tms1000(Tms1000Model model, std::uint16_t opcode) {
  const Tms1000Traits& chip = tms1000_traits(model);
  std::string name = "?";
  if (chip.nine_bits) {
    for (const Name& entry : kTms0980Names) {
      if (opcode >= entry.first && opcode <= entry.last) {
        name = entry.name;
      }
    }
  } else {
    for (const Run& run : standard_set(model)) {
      if (opcode >= run.first && opcode <= run.last) {
        name = run.name;
      }
    }
    if (pages_to_chapters(model) && name == "COMC") {
      name = "TPC";
    }
  }
  const unsigned constant = reversed(opcode & 0x0Fu, 4);
  const auto with = [&](unsigned value) { return name + " " + std::to_string(value); };
  if (name == "BR" || name == "CALL") {
    constexpr std::string_view kDigits = "0123456789ABCDEF";
    const unsigned to = opcode & ((1u << chip.counter_bits) - 1);
    return name + " $" + kDigits[to >> 4] + kDigits[to & 0x0F];
  }
  if (name == "LDX") {
    return with(constant >> (4 - chip.x_bits));
  }
  if (name.ends_with("BIT") || name == "TBIT1") {
    return with(constant >> 2);
  }
  constexpr std::array<std::string_view, 9> kWithConstant = {"LDP",   "TCY",    "YNEC", "TCMIY", "ALEC",
                                                             "AC1AC", "TAMACS", "YMCY", "ACACC"};
  return std::ranges::find(kWithConstant, std::string_view(name)) != kWithConstant.end() || name == "ACNAA"
             ? with(constant)
             : name;
}

} // namespace vitrine::devices
