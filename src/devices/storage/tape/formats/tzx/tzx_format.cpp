// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/Tape/TZX/TzxConverter.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// .tzx (and the CPC's .cdt, the same format): https://worldofspectrum.net/TZXformat.html
// Every block is converted to pulses; the control-flow blocks (jump, loop, call, select) are then
// resolved into one linear list, so the deck never interprets them.

#include "devices/storage/tape/formats/tape_formats.h"

#include <format>

namespace vitrine::devices {

namespace {

using namespace tape_detail;

class TzxReader {
public:
  explicit TzxReader(std::span<const std::uint8_t> data) : data_(data) {}

  std::vector<TapeBlock> read() {
    if (!is_tzx(data_)) {
      throw TapeFormatError("this is not a TZX file");
    }
    pos_ = 10;
    while (pos_ < data_.size()) {
      const int id = data_[pos_++];
      process(id);
    }
    expand_control_flow();

    // A final second of silence as its own block: some loaders need trailing silence to finish.
    t_ = {};
    t_.set_block_id(0x20);
    t_.type = TapeBlockType::PauseOrStop;
    t_.pause_ms = 1000;
    t_.pause_tstates = translate_pause(1000);
    pause_len_ = 1000;
    do_pause();
    blocks_.push_back(std::move(t_));
    return std::move(blocks_);
  }

private:
  void toggle() { signal_ = !signal_; }

  void zero_vars() {
    pilot_tone_length_ = pilot_count_ = sync1_ = sync2_ = bit0_ = bit1_ = 0;
    bits_in_last_byte_ = pause_len_ = block_len_ = 0;
  }

  void process(int id) {
    switch (id) {
    case 0x10: block10(); break;
    case 0x11: block11(); break;
    case 0x12: block12(); break;
    case 0x13: block13(); break;
    case 0x14: block14(); break;
    case 0x15: block15(); break;
    case 0x18: block18(); break;
    case 0x19: block19(); break;
    case 0x20: block20(); break;
    case 0x21: simple(0x21, TapeBlockType::GroupStart, TapeCommand::BeginGroup, 1 + byte(data_, pos_)); break;
    case 0x22: simple(0x22, TapeBlockType::GroupEnd, TapeCommand::EndGroup, 0); break;
    case 0x23: {
      TapeBlock t;
      t.set_block_id(0x23);
      t.type = TapeBlockType::JumpToBlock;
      t.command = TapeCommand::Jump;
      t.control_value = static_cast<std::int16_t>(word(data_, pos_));
      blocks_.push_back(std::move(t));
      pos_ += 2;
      zero_vars();
      break;
    }
    case 0x24: {
      TapeBlock t;
      t.set_block_id(0x24);
      t.type = TapeBlockType::LoopStart;
      t.command = TapeCommand::LoopStart;
      t.control_value = word(data_, pos_);
      blocks_.push_back(std::move(t));
      pos_ += 2;
      zero_vars();
      break;
    }
    case 0x25: simple(0x25, TapeBlockType::LoopEnd, TapeCommand::LoopEnd, 0); break;
    case 0x26: block26(); break;
    case 0x27: simple(0x27, TapeBlockType::ReturnFromSequence, TapeCommand::ReturnFromSequence, 0); break;
    case 0x28: block28(); break;
    case 0x2A: simple(0x2A, TapeBlockType::StopTheTape48K, TapeCommand::StopTheTape48K, 4 + word(data_, pos_)); break;
    case 0x2B: {
      TapeBlock t;
      t.set_block_id(0x2B);
      t.type = TapeBlockType::SetSignalLevel;
      // The next block's first pulse edges away from this level.
      signal_ = byte(data_, pos_ + 4) != 0;
      blocks_.push_back(std::move(t));
      pos_ += 5;
      zero_vars();
      break;
    }
    case 0x30: {
      TapeBlock t;
      t.set_block_id(0x30);
      t.type = TapeBlockType::TextDescription;
      const int len = byte(data_, pos_++);
      t.add_info(TapeInfo::TextDescription, ascii(data_, pos_, static_cast<std::size_t>(len)));
      blocks_.push_back(std::move(t));
      pos_ += static_cast<std::size_t>(len);
      zero_vars();
      break;
    }
    case 0x31: {
      TapeBlock t;
      t.set_block_id(0x31);
      t.type = TapeBlockType::MessageBlock;
      ++pos_;  // display time
      const int len = byte(data_, pos_++);
      t.command = TapeCommand::ShowMessage;
      blocks_.push_back(std::move(t));
      pos_ += static_cast<std::size_t>(len);
      zero_vars();
      break;
    }
    case 0x32: block32(); break;
    case 0x33: {
      TapeBlock t;
      t.set_block_id(0x33);
      t.type = TapeBlockType::HardwareType;
      const int infos = byte(data_, pos_);
      pos_ += 1 + 3 * static_cast<std::size_t>(infos);
      blocks_.push_back(std::move(t));
      zero_vars();
      break;
    }
    case 0x35: {
      TapeBlock t;
      t.set_block_id(0x35);
      t.type = TapeBlockType::CustomInfo;
      t.add_info(TapeInfo::CustomInfo, ascii(data_, pos_, 0x10));
      pos_ += 0x10;
      const int signed_len = int32(data_, pos_);
      if (signed_len < 0) {
        throw TapeFormatError("a TZX custom-info block has a negative length");
      }
      const auto len = static_cast<std::size_t>(signed_len);
      pos_ += 4 + len;
      blocks_.push_back(std::move(t));
      zero_vars();
      break;
    }
    case 0x5A: simple(0x5A, TapeBlockType::Glue, TapeCommand::None, 9); break;
    case 0x4B: block4b(); break;
    // Deprecated blocks: skipped so the ones after can be read.
    case 0x16:
    case 0x17: {
      TapeBlock t;
      t.set_block_id(id);
      t.type = id == 0x16 ? TapeBlockType::C64RomData : TapeBlockType::C64TurboData;
      blocks_.push_back(std::move(t));
      pos_ += static_cast<std::size_t>(int32(data_, pos_));
      break;
    }
    case 0x34: {
      TapeBlock t;
      t.set_block_id(0x34);
      t.type = TapeBlockType::EmulationInfo;
      blocks_.push_back(std::move(t));
      pos_ += 8;
      break;
    }
    case 0x40: {
      TapeBlock t;
      t.set_block_id(0x40);
      t.type = TapeBlockType::Snapshot;
      ++pos_;
      const std::size_t len = byte(data_, pos_) | (byte(data_, pos_ + 1) << 8) | (byte(data_, pos_ + 2) << 16);
      pos_ += 3 + len;
      blocks_.push_back(std::move(t));
      break;
    }
    default: {
      // Unknown: every block from v1.10 on starts with its length, so it can be skipped.
      TapeBlock t;
      t.set_block_id(-2);
      t.type = TapeBlockType::Unsupported;
      pos_ += static_cast<std::size_t>(int32(data_, pos_) & 0xFFFFFF) + 4;
      blocks_.push_back(std::move(t));
      break;
    }
    }
  }

  // A block with no signal: just its ID, type, command and a body to skip.
  void simple(int id, TapeBlockType type, TapeCommand command, std::size_t body) {
    TapeBlock t;
    t.set_block_id(id);
    t.type = type;
    t.command = command;
    blocks_.push_back(std::move(t));
    pos_ += body;
    zero_vars();
  }

  void describe_timings() {
    t_.add_info(TapeInfo::PilotPulseLength, std::to_string(pilot_tone_length_) + " T-States");
    t_.add_info(TapeInfo::PilotPulseCount, std::to_string(pilot_count_) + " Pulses");
    t_.add_info(TapeInfo::FirstSyncLength, std::to_string(sync1_) + " T-States");
    t_.add_info(TapeInfo::SecondSyncLength, std::to_string(sync2_) + " T-States");
    t_.add_info(TapeInfo::ZeroBitLength, std::to_string(bit0_) + " T-States");
    t_.add_info(TapeInfo::OneBitLength, std::to_string(bit1_) + " T-States");
    t_.add_info(TapeInfo::DataLength, std::to_string(block_len_) + " Bytes");
    t_.add_info(TapeInfo::BitsInLastByte, std::to_string(bits_in_last_byte_) + " Bits");
    t_.add_info(TapeInfo::PauseAfterData, std::to_string(t_.pause_ms) + " ms / " + std::to_string(t_.pause_tstates) + "TStates");
  }

  // ID 10: standard speed data, as a .tap block.
  void block10() {
    t_ = {};
    t_.set_block_id(0x10);
    t_.type = TapeBlockType::StandardSpeedData;
    pause_len_ = word(data_, pos_);
    if (pause_len_ == 0) {
      pause_len_ = 1000;
    }
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(pause_len_);
    block_len_ = word(data_, pos_ + 2);
    pos_ += 4;
    t_.data = bytes(data_, pos_, static_cast<std::size_t>(block_len_));
    pilot_count_ = !t_.data.empty() && t_.data[0] < 128 ? 8063 : 3223;
    pilot_tone_length_ = 2168;
    sync1_ = 667;
    sync2_ = 735;
    bit0_ = 855;
    bit1_ = 1710;
    bits_in_last_byte_ = 8;
    describe_tap_block(t_, t_.data);
    describe_timings();
    decode_data();
    blocks_.push_back(std::move(t_));
    zero_vars();
  }

  // ID 11: turbo speed data, with its own timings.
  void block11() {
    t_ = {};
    t_.set_block_id(0x11);
    t_.type = TapeBlockType::TurboSpeedData;
    pilot_tone_length_ = word(data_, pos_);
    sync1_ = word(data_, pos_ + 2);
    sync2_ = word(data_, pos_ + 4);
    bit0_ = word(data_, pos_ + 6);
    bit1_ = word(data_, pos_ + 8);
    pilot_count_ = word(data_, pos_ + 10);
    bits_in_last_byte_ = byte(data_, pos_ + 12);
    pause_len_ = word(data_, pos_ + 13);
    block_len_ = 0xFFFFFF & int32(data_, pos_ + 0x0F);
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(pause_len_);
    pos_ += 0x12;
    t_.data = bytes(data_, pos_, static_cast<std::size_t>(block_len_));
    describe_tap_block(t_, t_.data);
    describe_timings();
    decode_data();
    blocks_.push_back(std::move(t_));
    zero_vars();
  }

  // ID 12: a pure tone.
  void block12() {
    t_ = {};
    t_.set_block_id(0x12);
    t_.type = TapeBlockType::PureTone;
    pilot_tone_length_ = word(data_, pos_);
    pilot_count_ = word(data_, pos_ + 2);
    t_.add_info(TapeInfo::PulseLength, std::to_string(pilot_tone_length_) + " T-States");
    t_.add_info(TapeInfo::PulseCount, std::to_string(pilot_count_));
    for (; pilot_count_ > 0; --pilot_count_) {
      toggle();
      t_.add_period(pilot_tone_length_, signal_);
    }
    blocks_.push_back(std::move(t_));
    pos_ += 4;
    zero_vars();
  }

  // ID 13: a sequence of pulses of individual lengths.
  void block13() {
    t_ = {};
    t_.set_block_id(0x13);
    t_.type = TapeBlockType::PulseSequence;
    pilot_count_ = byte(data_, pos_++);
    t_.add_info(TapeInfo::PulseCount, std::to_string(pilot_count_));
    for (; pilot_count_ > 0; --pilot_count_) {
      pilot_tone_length_ = word(data_, pos_);
      t_.add_info(TapeInfo::NeedsParsing,
                  "Pulse " + std::to_string(pilot_count_) + " Length\t" + std::to_string(pilot_tone_length_) + " T-States");
      toggle();
      t_.add_period(pilot_tone_length_, signal_);
      pos_ += 2;
    }
    blocks_.push_back(std::move(t_));
    zero_vars();
  }

  // ID 14: data with no pilot or sync.
  void block14() {
    t_ = {};
    t_.set_block_id(0x14);
    t_.type = TapeBlockType::PureData;
    pilot_tone_length_ = sync1_ = sync2_ = pilot_count_ = 0;
    bit0_ = word(data_, pos_);
    bit1_ = word(data_, pos_ + 2);
    bits_in_last_byte_ = byte(data_, pos_ + 4);
    pause_len_ = word(data_, pos_ + 5);
    block_len_ = 0xFFFFFF & int32(data_, pos_ + 0x07);
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(pause_len_);
    pos_ += 0x0A;
    t_.data = bytes(data_, pos_, static_cast<std::size_t>(block_len_));
    describe_timings();
    decode_data();
    blocks_.push_back(std::move(t_));
    zero_vars();
  }

  // ID 4B: Kansas City Standard data (TZX 1.21; the MSX's TSX files): a pilot of equal pulses, then each byte
  // framed by leading and trailing bits, each bit a number of pulses of its length (0 meaning 16).
  void block4b() {
    t_ = {};
    t_.set_block_id(0x4B);
    t_.type = TapeBlockType::TurboSpeedData;
    const int signed_length = int32(data_, pos_);
    if (signed_length < 0) {
      throw TapeFormatError("a TZX block 4B has a negative length");
    }
    const auto length = static_cast<std::size_t>(signed_length);
    const auto start = pos_ + 4;
    pause_len_ = word(data_, start);
    const int pilot = word(data_, start + 2);
    int pilots = word(data_, start + 4);
    const int zero = word(data_, start + 6);
    const int one = word(data_, start + 8);
    const int counts = byte(data_, start + 10);
    const int framing = byte(data_, start + 11);
    const int zero_pulses = (counts >> 4) == 0 ? 16 : counts >> 4;
    const int one_pulses = (counts & 15) == 0 ? 16 : counts & 15;
    const int leading = (framing >> 6) & 3, trailing = (framing >> 3) & 3;
    const bool leading_one = (framing & 0x20) != 0, trailing_one = (framing & 0x04) != 0;
    const bool msb_first = (framing & 0x01) != 0;
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(pause_len_);
    if (length < 12) {
      throw TapeFormatError("a TZX block 4B is too short");
    }
    t_.data = bytes(data_, start + 12, length - 12);
    t_.add_info(TapeInfo::PilotPulseLength, std::to_string(pilot) + " T-States");
    t_.add_info(TapeInfo::PilotPulseCount, std::to_string(pilots));
    t_.add_info(TapeInfo::ZeroBitLength, std::to_string(zero) + " T-States x " + std::to_string(zero_pulses));
    t_.add_info(TapeInfo::OneBitLength, std::to_string(one) + " T-States x " + std::to_string(one_pulses));
    t_.add_info(TapeInfo::DataLength, std::to_string(t_.data.size()) + " Bytes");
    for (; pilots > 0; --pilots) {
      toggle();
      t_.add_period(pilot, signal_);
    }
    const auto bit = [&](bool v) {
      const int n = v ? one_pulses : zero_pulses;
      for (int i = 0; i < n; ++i) {
        toggle();
        t_.add_period(v ? one : zero, signal_);
      }
    };
    for (const auto v : t_.data) {
      for (int i = 0; i < leading; ++i) bit(leading_one);
      for (int i = 0; i < 8; ++i) bit(((v >> (msb_first ? 7 - i : i)) & 1) != 0);
      for (int i = 0; i < trailing; ++i) bit(trailing_one);
    }
    do_pause();
    blocks_.push_back(std::move(t_));
    pos_ = start + length;
    zero_vars();
  }

  // ID 15: direct recording, one bit per sample.
  void block15() {
    t_ = {};
    t_.set_block_id(0x15);
    t_.type = TapeBlockType::DirectRecording;
    const int tstates_per_sample = word(data_, pos_);
    pause_len_ = word(data_, pos_ + 2);
    bits_in_last_byte_ = byte(data_, pos_ + 4);
    block_len_ = 0xFFFFFF & int32(data_, pos_ + 0x05);
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(pause_len_);
    t_.add_info(TapeInfo::TStatesPerSample, std::to_string(tstates_per_sample) + " TStates per sample");
    t_.add_info(TapeInfo::DataLength, std::to_string(block_len_) + " Bytes (one bit per sample");
    t_.add_info(TapeInfo::BitsInLastByte, std::to_string(bits_in_last_byte_) + " Bits (samples)");
    t_.add_info(TapeInfo::PauseAfterData, std::to_string(t_.pause_ms) + " ms / " + std::to_string(t_.pause_tstates) + "TStates");
    pos_ += 8;
    for (; block_len_ > 0; --block_len_) {
      int bits = block_len_ == 1 ? bits_in_last_byte_ : 8;
      int b = byte(data_, pos_++);
      for (; bits > 0; --bits) {
        signal_ = (b & 0x80) != 0;
        t_.add_period(tstates_per_sample, signal_);
        b <<= 1;
      }
    }
    do_pause();
    blocks_.push_back(std::move(t_));
    zero_vars();
  }

  // ID 18: a CSW (v2) recording.
  void block18() {
    t_ = {};
    t_.set_block_id(0x18);
    t_.type = TapeBlockType::CswRecording;
    block_len_ = int32(data_, pos_);
    if (block_len_ < 10) {
      throw TapeFormatError("a TZX CSW block has no data");
    }
    pos_ += 4;
    pause_len_ = word(data_, pos_);
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(pause_len_);
    pos_ += 2;
    const int sample_rate = byte(data_, pos_) | (byte(data_, pos_ + 1) << 8) | (byte(data_, pos_ + 2) << 16);
    pos_ += 3;
    const int compression = byte(data_, pos_++);
    const int pulses = int32(data_, pos_);
    if (pulses < 0) {
      throw TapeFormatError("a TZX CSW block has a negative pulse count");
    }
    if (static_cast<std::size_t>(pulses) > 200'000'000) {
      throw TapeFormatError("a TZX CSW block asks for too many pulses");
    }
    pos_ += 4;
    const auto data_len = static_cast<std::size_t>(block_len_ - 10);
    const auto src = bytes(data_, pos_, data_len);
    std::vector<std::uint8_t> dest(static_cast<std::size_t>(std::max(pulses, 0)) + 1);
    csw_v2_pulses(src, dest, compression, pulses);
    if (sample_rate <= 0) {
      throw TapeFormatError("the CSW block has no sample rate");
    }
    // Each pulse's samples in T-states at the tape clock, scaled before dividing: a whole-number ratio
    // (3,494,400 / 44,100 = 79, not 79.24) made every CSW block run 0.3% slow.
    constexpr std::int64_t kTapeClock = 69888 * 50;
    std::size_t p = 0;
    for (int decoded = 0; decoded < pulses && p < dest.size(); ++decoded) {
      int samples = dest[p++];
      if (samples == 0 && p + 4 <= dest.size()) {
        samples = int32(dest, p);
        p += 4;
      }
      toggle();
      t_.add_period(static_cast<int>(static_cast<std::int64_t>(samples) * kTapeClock / sample_rate), signal_);
    }
    toggle();
    t_.add_period((69888 * 50) / 10, signal_);  // closing period
    pos_ += data_len;
    do_pause();
    blocks_.push_back(std::move(t_));
    zero_vars();
  }

  // ID 19: generalized data - pilot/sync and data as symbol tables.
  void block19() {
    t_ = {};
    t_.set_block_id(0x19);
    t_.type = TapeBlockType::GeneralizedData;
    const int signed_len = int32(data_, pos_);
    if (signed_len < 0) {
      throw TapeFormatError("a TZX generalized block has a negative length");
    }
    const auto len = static_cast<std::size_t>(signed_len);
    pos_ += 4;
    if (pos_ > data_.size() || len > data_.size() - pos_) {
      throw TapeFormatError("a TZX generalized block runs past the end of the file");
    }
    const std::size_t block_end = pos_ + len;
    pause_len_ = word(data_, pos_);
    pos_ += 2;
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(pause_len_);
    const int totp = int32(data_, pos_);
    pos_ += 4;
    const int npp = byte(data_, pos_++);
    int asp = byte(data_, pos_++);
    if (asp == 0) {
      asp = 256;
    }
    const int totd = int32(data_, pos_);
    pos_ += 4;
    const int npd = byte(data_, pos_++);
    int asd = byte(data_, pos_++);
    if (asd == 0) {
      asd = 256;
    }
    if (totp > 0) {
      const auto defs = read_symdefs(asp, npp);
      for (int i = 0; i < totp; ++i) {
        const int symbol = byte(data_, pos_++);
        const int reps = word(data_, pos_);
        pos_ += 2;
        if (symbol >= asp) {
          continue;
        }
        for (int r = 0; r < reps; ++r) {
          emit_symbol(defs[static_cast<std::size_t>(symbol)]);
        }
      }
    }
    if (totd > 0) {
      const auto defs = read_symdefs(asd, npd);
      int nb = 0;
      for (int v = asd - 1; v > 0; v >>= 1) {
        ++nb;
      }
      nb = nb == 0 ? 1 : nb;
      const std::size_t stream = pos_;
      std::size_t bit_pos = 0;
      for (int s = 0; s < totd; ++s) {
        int symbol = 0;
        for (int b = 0; b < nb; ++b, ++bit_pos) {
          const std::size_t at = stream + (bit_pos >> 3);
          const int bit = at < data_.size() ? (data_[at] >> (7 - (bit_pos & 7))) & 1 : 0;
          symbol = (symbol << 1) | bit;
        }
        if (symbol < asd) {
          emit_symbol(defs[static_cast<std::size_t>(symbol)]);
        }
      }
    }
    do_pause();
    blocks_.push_back(std::move(t_));
    pos_ = block_end;  // the packed bitstream may stop short of the declared end
    zero_vars();
  }

  struct SymDef {
    int flags = 0;
    std::vector<int> pulses;
  };

  std::vector<SymDef> read_symdefs(int count, int max_pulses) {
    std::vector<SymDef> defs(static_cast<std::size_t>(count));
    for (auto& d : defs) {
      d.flags = byte(data_, pos_++);
      d.pulses.resize(static_cast<std::size_t>(max_pulses));
      for (auto& p : d.pulses) {
        p = word(data_, pos_);
        pos_ += 2;
      }
    }
    return defs;
  }

  void emit_symbol(const SymDef& def) {
    switch (def.flags & 0x03) {
    case 0: toggle(); break;          // opposite to the current level: an edge (the default)
    case 1: break;                    // same level: prolongs the previous pulse
    case 2: signal_ = false; break;   // force low
    case 3: signal_ = true; break;    // force high
    default: break;
    }
    for (std::size_t p = 0; p < def.pulses.size(); ++p) {
      const int len = def.pulses[p];
      if (len == 0) {
        break;  // a zero-length pulse ends the wave
      }
      if (p > 0) {
        toggle();
      }
      t_.add_period(len, signal_);
    }
  }

  // ID 20: a pause, or with zero length, "stop the tape".
  void block20() {
    t_ = {};
    t_.set_block_id(0x20);
    t_.type = TapeBlockType::PauseOrStop;
    pause_len_ = word(data_, pos_);
    t_.pause_ms = pause_len_;
    t_.pause_tstates = translate_pause(t_.pause_ms);
    if (pause_len_ == 0) {
      t_.command = TapeCommand::StopTheTape;
    }
    pos_ += 2;
    do_pause();
    blocks_.push_back(std::move(t_));
    zero_vars();
  }

  // ID 26: call sequence.
  void block26() {
    TapeBlock t;
    t.set_block_id(0x26);
    t.type = TapeBlockType::CallSequence;
    const int calls = word(data_, pos_);
    for (int c = 0; c < calls; ++c) {
      t.control_offsets.push_back(static_cast<std::int16_t>(word(data_, pos_ + 2 + static_cast<std::size_t>(c) * 2)));
    }
    t.command = TapeCommand::CallSequence;
    blocks_.push_back(std::move(t));
    pos_ += 2 + 2 * static_cast<std::size_t>(calls);
    zero_vars();
  }

  // ID 28: select block. Expansion takes the first choice; a menu is a front-end matter.
  void block28() {
    TapeBlock t;
    t.set_block_id(0x28);
    t.type = TapeBlockType::SelectBlock;
    const std::size_t size = 2 + word(data_, pos_);
    std::size_t sel = pos_ + 2;
    const int count = byte(data_, sel++);
    for (int s = 0; s < count; ++s) {
      t.control_offsets.push_back(static_cast<std::int16_t>(word(data_, sel)));
      sel += 2;
      sel += 1 + byte(data_, sel);
    }
    t.command = TapeCommand::SelectBlock;
    blocks_.push_back(std::move(t));
    pos_ += size;
    zero_vars();
  }

  // ID 32: archive info (title, publisher, author...).
  void block32() {
    TapeBlock t;
    t.set_block_id(0x32);
    t.type = TapeBlockType::ArchiveInfo;
    block_len_ = word(data_, pos_);
    pos_ += 2;
    const int strings = byte(data_, pos_++);
    for (int s = 0; s < strings; ++s) {
      ++pos_;  // text type
      const int len = byte(data_, pos_++);
      t.add_info(TapeInfo::ArchiveInfo, ascii(data_, pos_, static_cast<std::size_t>(len)));
      pos_ += static_cast<std::size_t>(len);
    }
    blocks_.push_back(std::move(t));
    zero_vars();
  }

  // Pilot, sync and data pulses for blocks 10, 11 and 14, then the pause.
  void decode_data() {
    for (; pilot_count_ > 0; --pilot_count_) {
      toggle();
      t_.add_period(pilot_tone_length_, signal_);
    }
    if (sync1_ > 0) {
      toggle();
      t_.add_period(sync1_, signal_);
    }
    if (sync2_ > 0) {
      toggle();
      t_.add_period(sync2_, signal_);
    }
    for (; block_len_ > 0; --block_len_) {
      int bits = block_len_ == 1 ? bits_in_last_byte_ : 8;
      int b = byte(data_, pos_);
      for (; bits > 0; --bits) {
        const int len = (b & 0x80) != 0 ? bit1_ : bit0_;
        // two pulses (a whole period) per bit
        toggle();
        t_.add_period(len, signal_);
        toggle();
        t_.add_period(len, signal_);
        b <<= 1;
      }
      ++pos_;
    }
    do_pause();
  }

  // A pause of zero is ignored entirely. Otherwise at least 1 ms at the opposite level finishes the
  // last edge, and the rest is low; a pause always ends low.
  void do_pause() {
    if (pause_len_ <= 0) {
      return;
    }
    const int one_ms = translate_pause(1);
    const int total = t_.pause_tstates;
    const int edge = total < one_ms ? total : one_ms;
    toggle();
    t_.add_period(edge, signal_);
    signal_ = false;
    if (total - edge > 0) {
      t_.add_period(total - edge, signal_);
    }
  }

  // Resolves jump / loop / call / return / select into the final linear play list.
  void expand_control_flow() {
    bool any = false;
    for (const auto& b : blocks_) {
      switch (b.command) {
      case TapeCommand::Jump:
      case TapeCommand::LoopStart:
      case TapeCommand::LoopEnd:
      case TapeCommand::CallSequence:
      case TapeCommand::ReturnFromSequence:
      case TapeCommand::SelectBlock: any = true; break;
      default: break;
      }
    }
    if (!any) {
      return;
    }
    struct Frame {
      int return_index;
      std::vector<int> offsets;
      int call_base;
      int next_call;
    };
    std::vector<TapeBlock> out;
    std::vector<Frame> calls;
    int loop_start = -1;
    int loop_remaining = 0;
    const int count = static_cast<int>(blocks_.size());
    int i = 0;
    for (int guard = 0; i >= 0 && i < count && guard < 500000; ++guard) {
      const auto& b = blocks_[static_cast<std::size_t>(i)];
      switch (b.command) {
      case TapeCommand::LoopStart:
        loop_start = i + 1;
        loop_remaining = b.control_value;
        ++i;
        break;
      case TapeCommand::LoopEnd:
        if (loop_remaining > 1 && loop_start >= 0) {
          --loop_remaining;
          i = loop_start;
        } else {
          ++i;
        }
        break;
      case TapeCommand::Jump:
        i += b.control_value == 0 ? 1 : b.control_value;  // 'jump 0' (forever) is taken as 'next'
        break;
      case TapeCommand::CallSequence:
        if (!b.control_offsets.empty()) {
          calls.push_back({i + 1, b.control_offsets, i, 0});
          i += b.control_offsets[0];
        } else {
          ++i;
        }
        break;
      case TapeCommand::ReturnFromSequence:
        if (!calls.empty()) {
          auto f = std::move(calls.back());
          calls.pop_back();
          const int next = f.next_call + 1;
          if (next < static_cast<int>(f.offsets.size())) {
            i = f.call_base + f.offsets[static_cast<std::size_t>(next)];
            calls.push_back({f.return_index, std::move(f.offsets), f.call_base, next});
          } else {
            i = f.return_index;
          }
        } else {
          ++i;
        }
        break;
      case TapeCommand::SelectBlock:
        i += !b.control_offsets.empty() ? b.control_offsets[0] : 1;
        break;
      default:
        out.push_back(b);
        ++i;
        break;
      }
    }
    blocks_ = std::move(out);
  }

  std::span<const std::uint8_t> data_;
  std::size_t pos_ = 0;
  std::vector<TapeBlock> blocks_;
  TapeBlock t_;
  int pilot_tone_length_ = 0, sync1_ = 0, sync2_ = 0, bit0_ = 0, bit1_ = 0, pilot_count_ = 0;
  int bits_in_last_byte_ = 0, pause_len_ = 0, block_len_ = 0;
  bool signal_ = false;  // the current level; carries over from block to block
};

} // namespace

bool is_tzx(std::span<const std::uint8_t> data) {
  static constexpr char kSig[] = "ZXTape!";
  if (data.size() < 10) {
    return false;
  }
  for (std::size_t i = 0; i < 7; ++i) {
    if (data[i] != static_cast<std::uint8_t>(kSig[i])) {
      return false;
    }
  }
  return data[7] == 0x1A;
}

std::vector<TapeBlock> read_tzx(std::span<const std::uint8_t> data) { return TzxReader(data).read(); }

} // namespace vitrine::devices
