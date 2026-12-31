// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/lib/formats/kc_cas.cpp (the KCC/TAP/TP2/KCM/SSS record layouts and the
//   44.1 kHz waveform: 1200 Hz bit 1, 2400 Hz bit 0, 600 Hz separator, pilot and gaps)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//   A Vitrine tape format: the waveform is emitted as pulse periods in 3.5 MHz T-states (the shared
//   deck's unit), one deck block per 128-byte record, and the record's bytes are kept in the block.

#include "devices/storage/tape/formats/kc_cas/kc_cas_format.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::devices {

namespace {

constexpr int kSampleHz = 44100;
constexpr int kTapeHz = 3'500'000;
// The waveform CAOS itself records (decoded from a CSAVE of HC-BASIC on the KC 85/3): a 1 bit is a
// full cycle of 43 samples at 44.1 kHz, a 0 bit 23 samples, the separator 81 samples. (MAME's
// kc_cas.cpp uses 1200/2400/600 Hz, whose 2400 Hz half-cycles are too short for the ROM's polling
// loop: an edge can land while CAOS clears its edge counter and is lost.) Each half-cycle is
// 1706, 913 and 3214 T-states of the 3.5 MHz tape clock (KcCasFlavour).
constexpr int kSilenceSamples = kSampleHz;
constexpr int kFileGapSamples = kSampleHz / 10;
constexpr std::size_t kRecordSize = 128;
constexpr std::size_t kHeaderSize = 16;
constexpr std::uint8_t kLastBlockId = 0xFF;

enum class Format { Kcc, Tap, Tp2, Kcm, Sss };

std::string lower_extension(std::string_view name) {
  const auto dot = name.rfind('.');
  if (dot == std::string_view::npos) {
    return {};
  }
  std::string ext(name.substr(dot + 1));
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

bool starts_with(std::span<const std::uint8_t> data, std::size_t at, std::string_view text) {
  return data.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), data.begin() + static_cast<std::ptrdiff_t>(at));
}

Format detect(std::span<const std::uint8_t> data, std::string_view name) {
  const std::string ext = lower_extension(name);
  if (ext == "sss") {
    return Format::Sss;
  }
  if (ext == "kcc" || ext == "kcb") {
    return Format::Kcc;
  }
  if (ext == "tap" || ext == "853" || ext == "854" || ext == "855" || ext == "tp2" || ext == "kcm") {
    if (starts_with(data, 1, "KC-TAPE by AF")) {
      return Format::Tap;
    }
    if (starts_with(data, 0, "KC85")) {
      return Format::Tp2;
    }
    if (!data.empty() && data[0] == 0x01) {
      return Format::Kcm;
    }
    return Format::Tap;
  }
  if (starts_with(data, 1, "KC-TAPE by AF")) {
    return Format::Tap;
  }
  if (starts_with(data, 0, "KC85")) {
    return Format::Tp2;
  }
  if (!data.empty() && data[0] == 0x01) {
    return Format::Kcm;
  }
  return Format::Kcc;
}

// One continuous level in the machine's tape signal, in 3.5 MHz T-states.
class Wave {
public:
  explicit Wave(const KcCasFlavour& flavour) : flavour_(flavour) {}

  void samples(int count, bool level) {
    if (count <= 0) {
      return;
    }
    remainder_ += static_cast<std::int64_t>(count) * kTapeHz;
    const int period = static_cast<int>(remainder_ / kSampleHz);
    remainder_ %= kSampleHz;
    if (period <= 0) {
      return;
    }
    const std::uint8_t value = level ? 1 : 0;
    if (!levels_.empty() && levels_.back() == value) {
      periods_.back() += period;
    } else {
      periods_.push_back(period);
      levels_.push_back(value);
    }
  }

  // One high-low cycle at the given half-cycle length, in T-states.
  void cycle(int half_tstates) {
    periods_.push_back(half_tstates);
    levels_.push_back(1);
    periods_.push_back(half_tstates);
    levels_.push_back(0);
  }

  void bit(bool one) { cycle(one ? flavour_.bit1_half : flavour_.bit0_half); }
  void separator() { cycle(flavour_.separator_half); }

  void byte(std::uint8_t value) {
    for (int bit_index = 0; bit_index < 8; ++bit_index) {
      bit((value & (1 << bit_index)) != 0);
    }
    separator();
  }

  void emit(TapeBlock& block) {
    block.periods = std::move(periods_);
    block.levels = std::move(levels_);
    periods_.clear();
    levels_.clear();
  }

private:
  const KcCasFlavour& flavour_;
  std::vector<int> periods_;
  std::vector<std::uint8_t> levels_;
  std::int64_t remainder_ = 0;
};

struct Record {
  std::uint8_t id = 0;
  std::array<std::uint8_t, kRecordSize> data{};
  std::uint8_t checksum = 0;
};

// A file of BASIC's starts with its type three times: D3 a program, D4 an array, D5 a listing, D7 to D9 the same with
// SAVE protection.
bool is_basic(std::span<const std::uint8_t> image) {
  return image.size() > 3 && image[0] >= 0xD3 && image[0] <= 0xD9 && image[1] == image[0] && image[2] == image[0];
}

constexpr std::string_view kNoName = "PROGRAM";

bool is_plugin_com(std::span<const std::uint8_t> image) {
  return image.size() > kRecordSize && image[0] == 0xCD && image[1] == 0x20 && image[2] == 'B' && image[3] == ':' &&
         image[7] == 'E' && image[8] == ':' && image[12] == 'S' && image[13] == ':';
}

// The plug-in's file as a KCC: a header record like the one the machine writes, under the program's first command name.
std::vector<std::uint8_t> kcc_from_plugin_com(std::span<const std::uint8_t> image) {
  std::vector<std::uint8_t> kcc(image.begin(), image.end());
  std::fill(kcc.begin(), kcc.begin() + static_cast<std::ptrdiff_t>(kRecordSize), std::uint8_t{0});
  const auto body = image.subspan(kRecordSize);
  std::string name(kNoName);
  if (body.size() > 10 && body[0] == 0x7F && body[1] == 0x7F) {
    name.clear();
    for (std::size_t index = 2; index < 10 && body[index] > 0x20 && body[index] < 0x7F; ++index) {
      name += static_cast<char>(body[index]);
    }
  }
  std::copy(name.begin(), name.end(), kcc.begin());
  constexpr std::string_view kType = "COM";
  std::copy(kType.begin(), kType.end(), kcc.begin() + 8);
  kcc[16] = 3; // three addresses follow: begin, end, start
  for (std::size_t word = 0; word < 3; ++word) {
    kcc[17 + word * 2] = image[4 + word * 5];
    kcc[18 + word * 2] = image[5 + word * 5];
  }
  return kcc;
}

// Some converters left the name in a program's header record empty, and the Z 9001 can't ask for a file without one.
void name_header(Record& record) {
  constexpr std::string_view kType = "COM";
  const auto name = record.data.begin();
  if (record.id != 0 || !std::equal(kType.begin(), kType.end(), name + 8) ||
      std::any_of(name, name + 8, [](std::uint8_t byte) { return byte != 0; })) {
    return;
  }
  std::copy(kNoName.begin(), kNoName.end(), name);
  for (const char letter : kNoName) {
    record.checksum = static_cast<std::uint8_t>(record.checksum + letter);
  }
}

// Splits the image into 128-byte records the way MAME's kc_handle_cass does.
std::vector<Record> parse_records(std::span<const std::uint8_t> image, Format format, const KcCasFlavour& flavour) {
  if (image.empty()) {
    throw TapeFormatError("The KC 85 tape image is empty");
  }
  if (format == Format::Sss) {
    std::vector<std::uint8_t> with_header(11 + image.size(), 0x20);
    with_header[0] = with_header[1] = with_header[2] = 0xD3;
    with_header[3] = 'A';
    std::copy(image.begin(), image.end(), with_header.begin() + 11);
    return parse_records(with_header, Format::Kcc, flavour);
  }
  std::vector<Record> records;
  std::size_t pos = 0;
  int auto_id = flavour.programs_from_zero && !is_basic(image) ? 0 : 1;
  if (format == Format::Tap || format == Format::Tp2) {
    if (image.size() < kHeaderSize) {
      throw TapeFormatError("The KC 85 tape image has a truncated header");
    }
    pos = kHeaderSize;
  }
  if (format == Format::Tap || format == Format::Tp2 || format == Format::Kcm) {
    while (pos < image.size()) {
      Record record;
      record.id = image[pos++];
      std::uint8_t sum = 0;
      for (std::size_t i = 0; i < kRecordSize; ++i) {
        const std::uint8_t value = pos < image.size() ? image[pos++] : 0;
        record.data[i] = value;
        sum = static_cast<std::uint8_t>(sum + value);
      }
      if (format == Format::Tp2 || format == Format::Kcm) {
        record.checksum = pos < image.size() ? image[pos++] : sum;
      } else {
        record.checksum = sum;
      }
      records.push_back(record);
      // A TAP or TP2 file may hold several files: after a record with id 0xFF the next file starts
      // with its own 16-byte header, which begins with a C3 (JP) or 4B (LD C,..) opcode.
      if ((format == Format::Tap || format == Format::Tp2) && record.id == kLastBlockId && pos < image.size() &&
          (image[pos] == 0xC3 || image[pos] == 0x4B)) {
        pos += kHeaderSize;
      }
    }
    return records;
  }
  // Raw KCC records: ids count from the flavour's first number and the last record is marked 0xFF.
  while (pos < image.size()) {
    Record record;
    const bool last = pos + kRecordSize >= image.size();
    record.id = last ? kLastBlockId : static_cast<std::uint8_t>(auto_id);
    ++auto_id;
    std::uint8_t sum = 0;
    for (std::size_t i = 0; i < kRecordSize; ++i) {
      const std::uint8_t value = pos < image.size() ? image[pos++] : 0;
      record.data[i] = value;
      sum = static_cast<std::uint8_t>(sum + value);
    }
    record.checksum = sum;
    records.push_back(record);
  }
  return records;
}

} // namespace

bool is_kc_cas(std::span<const std::uint8_t> data, std::string_view name) {
  if (is_plugin_com(data)) {
    return true;
  }
  const std::string ext = lower_extension(name);
  if (ext == "kcc" || ext == "kcb" || ext == "sss" || ext == "tp2" || ext == "kcm") {
    return !data.empty();
  }
  if (ext == "tap" || ext == "853" || ext == "854" || ext == "855") {
    return starts_with(data, 1, "KC-TAPE by AF") || starts_with(data, 0, "KC85") || (!data.empty() && data[0] == 0x01);
  }
  return false;
}

std::vector<std::uint8_t> kc_cas_contents(std::span<const std::uint8_t> data, std::string_view name) {
  if (is_plugin_com(data)) {
    return kcc_from_plugin_com(data);
  }
  std::vector<std::uint8_t> contents;
  for (const Record& record : parse_records(data, detect(data, name), KcCasFlavour::kc85())) {
    contents.insert(contents.end(), record.data.begin(), record.data.end());
  }
  return contents;
}

std::vector<TapeBlock> read_kc_cas(std::span<const std::uint8_t> data, std::string_view name,
                                   const KcCasFlavour& flavour) {
  if (is_plugin_com(data)) {
    const auto kcc = kcc_from_plugin_com(data);
    return read_kc_cas(kcc, "program.kcc", flavour);
  }
  Format format = detect(data, name);
  std::vector<std::uint8_t> with_header;
  if (format == Format::Sss) {
    with_header.assign(11 + data.size(), 0x20);
    with_header[0] = with_header[1] = with_header[2] = 0xD3;
    with_header[3] = 'A';
    std::copy(data.begin(), data.end(), with_header.begin() + 11);
    data = with_header;
    format = Format::Kcc;
  }
  auto records = parse_records(data, format, flavour);
  if (records.empty()) {
    throw TapeFormatError("The KC 85 tape image holds no records");
  }
  if (flavour.programs_from_zero) {
    for (Record& record : records) {
      name_header(record);
    }
  }
  std::vector<TapeBlock> blocks;
  blocks.reserve(records.size());
  bool gap_before = false;
  for (std::size_t index = 0; index < records.size(); ++index) {
    const Record& record = records[index];
    const bool first = index == 0;
    const bool last = index + 1 == records.size();
    TapeBlock block;
    block.type = TapeBlockType::CasData;
    block.initial_level = false;
    block.data.assign(record.data.begin(), record.data.end());
    block.add_info(TapeInfo::BlockId, std::to_string(record.id));
    block.add_info(TapeInfo::DataBytes, "128 bytes");
    Wave wave(flavour);
    if (first) {
      wave.samples(kSilenceSamples, false);
    } else if (gap_before) {
      wave.samples(kFileGapSamples, false);
    }
    for (int i = 0; i < (first ? flavour.first_leader : flavour.leader); ++i) {
      wave.cycle(flavour.bit1_half);
    }
    wave.separator();
    wave.byte(record.id);
    for (const std::uint8_t value : record.data) {
      wave.byte(value);
    }
    wave.byte(record.checksum);
    if (last) {
      wave.separator();
      wave.samples(kSilenceSamples, false);
    }
    wave.emit(block);
    blocks.push_back(std::move(block));
    gap_before = (format == Format::Tap || format == Format::Tp2) && record.id == kLastBlockId && !last;
  }
  return blocks;
}

std::optional<std::vector<std::uint8_t>> write_kcc(std::span<const TapeBlock> blocks) {
  std::vector<std::uint8_t> result;
  for (const auto& block : blocks) {
    if (!block.recorded && block.type == TapeBlockType::CasData && block.data.size() == kRecordSize) {
      result.insert(result.end(), block.data.begin(), block.data.end());
      continue;
    }
    if (!block.recorded) {
      return std::nullopt;
    }

    const auto runs = tape_signal(std::vector<TapeBlock>{block});
    std::size_t separator = runs.size();
    for (std::size_t i = 0; i + 1 < runs.size(); ++i) {
      const std::int64_t pair = runs[i].tstates + runs[i + 1].tstates;
      if (runs[i].level != runs[i + 1].level && pair >= 5500 && pair <= 7200) {
        separator = i;
        break;
      }
    }
    if (separator == runs.size()) {
      return std::nullopt;
    }

    std::size_t at = separator + 2;
    std::vector<std::uint8_t> record;
    record.reserve(kRecordSize + 2);
    for (int byte_index = 0; byte_index < kRecordSize + 2; ++byte_index) {
      std::uint8_t value = 0;
      for (int bit = 0; bit < 8; ++bit) {
        if (at + 1 >= runs.size() || runs[at].level == runs[at + 1].level) {
          return std::nullopt;
        }
        const std::int64_t pair = runs[at].tstates + runs[at + 1].tstates;
        if (pair >= 2600 && pair <= 4000) {
          value |= static_cast<std::uint8_t>(1 << bit);
        } else if (pair < 1400 || pair > 2200) {
          return std::nullopt;
        }
        at += 2;
      }
      record.push_back(value);
      if (at + 1 < runs.size()) {
        const std::int64_t after = runs[at].tstates + runs[at + 1].tstates;
        if (after >= 5500 && after <= 7200) {
          at += 2;
        } else {
          return std::nullopt;
        }
      }
    }
    std::uint8_t sum = 0;
    for (std::size_t i = 1; i <= kRecordSize; ++i) {
      sum = static_cast<std::uint8_t>(sum + record[i]);
    }
    if (record.back() != sum) {
      return std::nullopt;
    }
    result.insert(result.end(), record.begin() + 1, record.begin() + 1 + static_cast<std::ptrdiff_t>(kRecordSize));
  }
  return result.empty() ? std::nullopt : std::optional<std::vector<std::uint8_t>>(std::move(result));
}

std::optional<std::vector<std::uint8_t>> write_kc_cas(std::span<const TapeBlock> blocks) { return write_kcc(blocks); }

} // namespace vitrine::devices
