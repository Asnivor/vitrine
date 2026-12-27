// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/vdu_buffered.h, buffers.h, multi_buffer_stream.h and compression.h

#include "cores/agon/vdp.h"

#include <algorithm>
#include <utility>

namespace vitrine::agon {

namespace {

enum Command : std::uint8_t {
  Write = 0x00,
  Call = 0x01,
  Clear = 0x02,
  Create = 0x03,
  SetOutput = 0x04,
  Adjust = 0x05,
  CallIf = 0x06,
  Jump = 0x07,
  JumpIf = 0x08,
  JumpAt = 0x09,
  JumpAtIf = 0x0A,
  CallAt = 0x0B,
  CallAtIf = 0x0C,
  Copy = 0x0D,
  Join = 0x0E,
  Split = 0x0F,
  SplitInto = 0x10,
  SplitFrom = 0x11,
  SplitBy = 0x12,
  SplitByInto = 0x13,
  SplitByFrom = 0x14,
  SpreadInto = 0x15,
  SpreadFrom = 0x16,
  ReverseBlocks = 0x17,
  Reverse = 0x18,
  CopyShared = 0x19,
  CopyJoined = 0x1A,
  Affine2 = 0x20,
  Affine3 = 0x21,
  MatrixOperation = 0x22,
  TransformBitmap = 0x28,
  TransformData = 0x29,
  ReadVariable = 0x30,
  Compress = 0x40,
  Decompress = 0x41,
  ExpandBitmap = 0x48,
  AddCallback = 0x50,
  RemoveCallback = 0x51,
};

// The next buffer that pieces go to. When counting up the one number goes up by one each time, and after 65534 all of
// the rest go there.
void next_target(std::vector<std::uint16_t>& targets, std::size_t& index, bool& count_up) {
  if (count_up) {
    if (targets[index] >= 65534) {
      count_up = false;
    } else {
      ++targets[index];
    }
    return;
  }
  index = (index + 1) % targets.size();
}

// The packed form: ten bits for each code, of which two say how many of the last 256 literal bytes to repeat.
class Packer {
public:
  explicit Packer(std::vector<std::uint8_t>& output) : output_(&output) {}

  void add(std::uint8_t value) {
    text_.push_back(value);
    if (text_.size() < 16) {
      return;
    }
    for (const auto& [size, code] : {std::pair{16, 3}, std::pair{8, 2}, std::pair{4, 1}}) {
      if (const int start = find(static_cast<std::size_t>(size)); start >= 0) {
        put(code, static_cast<std::uint8_t>(start));
        text_.erase(text_.begin(), text_.begin() + size);
        return;
      }
    }
    const std::uint8_t first = text_.front();
    put(0, first);
    text_.erase(text_.begin());
    window_[write_] = first;
    write_ = (write_ + 1) & 255;
    filled_ = std::min<std::size_t>(filled_ + 1, window_.size());
  }

  void finish() {
    for (const std::uint8_t value : text_) {
      put(0, value);
    }
    if (bits_ != 0) {
      output_->push_back(static_cast<std::uint8_t>(byte_ << (8 - bits_)));
    }
  }

private:
  [[nodiscard]] int find(std::size_t size) const {
    for (std::size_t start = 0; start + size <= filled_; ++start) {
      if (std::equal(text_.begin(), text_.begin() + static_cast<std::ptrdiff_t>(size),
                     window_.begin() + static_cast<std::ptrdiff_t>(start))) {
        return static_cast<int>(start);
      }
    }
    return -1;
  }
  void put(int code, std::uint8_t value) {
    const unsigned word = static_cast<unsigned>(code) << 8 | value;
    for (int bit = 9; bit >= 0; --bit) {
      byte_ = static_cast<std::uint8_t>(byte_ << 1 | ((word >> bit) & 1));
      if (++bits_ == 8) {
        output_->push_back(byte_);
        byte_ = 0;
        bits_ = 0;
      }
    }
  }

  std::vector<std::uint8_t>* output_;
  std::vector<std::uint8_t> text_;
  std::array<std::uint8_t, 256> window_{};
  std::size_t write_ = 0;
  std::size_t filled_ = 0;
  std::uint8_t byte_ = 0;
  int bits_ = 0;
};

} // namespace

void Vdp::buffer_command() {
  const int number = read16();
  const int what = read();
  if (what < 0) {
    return;
  }
  const auto id = static_cast<std::uint16_t>(number);
  const Offset start{0, id == kNone ? 0xFFFFFFFF : 0}; // a jump to 65535 leaves the program
  const auto places = [this] { return read_offset(true); };
  switch (what) {
  case Write: {
    const int length = read16();
    if (length < 0) {
      return;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    if (!read_bytes(bytes.data(), bytes.size()) || id == kNone) {
      return;
    }
    if (BlockPtr block = new_block(0)) {
      if (new_block(bytes.size()) == nullptr) {
        return;
      }
      block->bytes = std::move(bytes);
      buffers_[id].push_back(std::move(block));
    }
    break;
  }
  case Call:
    call(id, {});
    break;
  case Clear:
    clear_buffer(id);
    break;
  case Create:
    if (const int size = read16(); size >= 0) {
      create_buffer(id, static_cast<std::size_t>(size));
    }
    break;
  case SetOutput:
    set_output(id);
    break;
  case Adjust:
    adjust(id);
    break;
  case CallIf:
    if (condition()) {
      call(id, {});
    }
    break;
  case Jump:
    jump(id, start);
    break;
  case JumpIf:
    if (condition()) {
      jump(id, start);
    }
    break;
  case JumpAt:
    if (const Offset at = places(); at.byte != kNowhere) {
      jump(id, at);
    }
    break;
  case JumpAtIf:
    if (const Offset at = places(); at.byte != kNowhere && condition()) {
      jump(id, at);
    }
    break;
  case CallAt:
    if (const Offset at = places(); at.byte != kNowhere) {
      call(id, at);
    }
    break;
  case CallAtIf:
    if (const Offset at = places(); at.byte != kNowhere && condition()) {
      call(id, at);
    }
    break;
  case Copy:
  case CopyShared:
    if (const auto sources = read_ids(); !sources.empty()) {
      copy(id, sources, what == CopyShared);
    }
    break;
  case Join:
    if (Buffer* const blocks = buffer(id); blocks != nullptr && blocks->size() != 1) {
      if (BlockPtr block = join(*blocks)) {
        remove_users(id);
        blocks->assign(1, std::move(block));
      }
    }
    break;
  case Split:
    if (const int length = read16(); length >= 0) {
      split_into(id, static_cast<std::size_t>(length), {id}, false);
    }
    break;
  case SplitInto: {
    const int length = read16();
    if (length < 0) {
      return;
    }
    if (auto targets = read_ids(); !targets.empty()) {
      split_into(id, static_cast<std::size_t>(length), std::move(targets), false);
    }
    break;
  }
  case SplitFrom: {
    const int length = read16();
    const int target = read16();
    if (length >= 0 && target >= 0 && target != kNone) {
      split_into(id, static_cast<std::size_t>(length), {static_cast<std::uint16_t>(target)}, true);
    }
    break;
  }
  case SplitBy: {
    const int width = read16();
    const int chunks = read16();
    if (width >= 0 && chunks >= 0) {
      split_by(id, static_cast<std::size_t>(width), static_cast<std::size_t>(chunks), {id}, false);
    }
    break;
  }
  case SplitByInto: {
    const int width = read16();
    if (width < 0) {
      return;
    }
    if (auto targets = read_ids(); !targets.empty()) {
      const std::size_t chunks = targets.size();
      split_by(id, static_cast<std::size_t>(width), chunks, std::move(targets), false);
    }
    break;
  }
  case SplitByFrom: {
    const int width = read16();
    const int chunks = read16();
    const int target = read16();
    if (width >= 0 && chunks >= 0 && target >= 0 && target != kNone) {
      split_by(id, static_cast<std::size_t>(width), static_cast<std::size_t>(chunks),
               {static_cast<std::uint16_t>(target)}, true);
    }
    break;
  }
  case SpreadInto:
    if (auto targets = read_ids(); !targets.empty()) {
      spread(id, std::move(targets), false);
    }
    break;
  case SpreadFrom:
    if (const int target = read16(); target >= 0 && target != kNone) {
      spread(id, {static_cast<std::uint16_t>(target)}, true);
    }
    break;
  case ReverseBlocks:
    if (Buffer* const blocks = buffer(id)) {
      std::ranges::reverse(*blocks);
    }
    break;
  case Reverse:
    reverse(id);
    break;
  case CopyJoined:
    if (const auto sources = read_ids(); !sources.empty()) {
      copy_joined(id, sources);
    }
    break;
  case Affine2:
  case Affine3:
    if (has_variable(variable::kAffineTransforms)) {
      affine_transform(id, what == Affine3);
    }
    break;
  case MatrixOperation:
    if (has_variable(variable::kAffineTransforms)) {
      matrix_command(id);
    }
    break;
  case TransformBitmap:
    if (has_variable(variable::kAffineTransforms)) {
      transform_bitmap(id);
    }
    break;
  case TransformData:
    if (has_variable(variable::kAffineTransforms)) {
      transform_data(id);
    }
    break;
  case ReadVariable:
    read_variable(id);
    break;
  case Compress:
    if (const int source = read16(); source >= 0) {
      compress(id, static_cast<std::uint16_t>(source));
    }
    break;
  case Decompress:
    if (const int source = read16(); source >= 0) {
      decompress(id, static_cast<std::uint16_t>(source));
    }
    break;
  case ExpandBitmap:
    expand_bitmap(id);
    break;
  case AddCallback:
    if (const int type = read16(); type >= 0) {
      callbacks_[static_cast<std::uint16_t>(type)].insert(id);
    }
    break;
  case RemoveCallback:
    if (const int type = read16(); type >= 0) {
      remove_callback(id, static_cast<std::uint16_t>(type));
    }
    break;
  default:
    break;
  }
}

Buffer* Vdp::buffer(std::uint16_t id) {
  const auto found = buffers_.find(id);
  return found == buffers_.end() ? nullptr : &found->second;
}

int Vdp::resolve(int id) const {
  if (id != kNone) {
    return id;
  }
  return programs_.empty() ? -1 : programs_.back().id;
}

// Two bytes, or in the longer form three, where the top bit says that the number of a block follows.
Vdp::Offset Vdp::read_offset(bool advanced) {
  const int first = advanced ? read24() : read16();
  if (first < 0) {
    return {kNowhere, 0};
  }
  Offset offset{static_cast<std::uint32_t>(first), 0};
  if (advanced && (first & 0x800000) != 0) {
    const int block = read16();
    if (block < 0) {
      return {kNowhere, 0};
    }
    offset = {static_cast<std::uint32_t>(first) & 0x7FFFFF, static_cast<std::uint32_t>(block)};
  }
  return offset;
}

std::vector<std::uint16_t> Vdp::read_ids() {
  std::vector<std::uint16_t> ids;
  while (true) {
    const int id = read16();
    if (id < 0) {
      return {};
    }
    if (id == kNone) {
      return ids;
    }
    ids.push_back(static_cast<std::uint16_t>(id));
  }
}

// What a block still has from an offset on, which moves on to the block where so many bytes lie together.
std::span<std::uint8_t> Vdp::bytes_at(const Buffer& buffer, Offset& offset, std::size_t count) {
  while (offset.block < buffer.size()) {
    auto& bytes = buffer[offset.block]->bytes;
    if (offset.byte + count <= bytes.size()) {
      return std::span(bytes).subspan(offset.byte);
    }
    offset.byte -= static_cast<std::uint32_t>(std::min<std::size_t>(offset.byte, bytes.size()));
    ++offset.block;
  }
  return {};
}

bool Vdp::copy_bytes(std::uint16_t id, Offset& offset, std::uint8_t* target, std::size_t count) {
  const Buffer* const blocks = buffer(id);
  if (blocks == nullptr) {
    return false;
  }
  const auto bytes = bytes_at(*blocks, offset, count);
  if (bytes.empty()) {
    return false;
  }
  std::copy_n(bytes.begin(), count, target);
  return true;
}

Vdp::Offset Vdp::seek(const Buffer& blocks, Offset at) {
  for (; at.block < blocks.size(); ++at.block) {
    const auto size = static_cast<std::uint32_t>(blocks[at.block]->bytes.size());
    if (at.byte < size) {
      return at;
    }
    at.byte -= size;
  }
  return {0, static_cast<std::uint32_t>(blocks.size())};
}

std::size_t Vdp::count_memory() const {
  std::vector<const Block*> seen;
  for (const auto& [id, blocks] : buffers_) {
    for (const BlockPtr& block : blocks) {
      seen.push_back(block.get());
    }
  }
  std::ranges::sort(seen);
  const auto twice = std::ranges::unique(seen);
  seen.erase(twice.begin(), twice.end());
  std::size_t used = 0;
  for (const Block* block : seen) {
    used += block->bytes.size();
  }
  return used;
}

// Nothing when there is no memory left for it
BlockPtr Vdp::new_block(std::size_t size) {
  if (memory_used_ + size > kMemory) {
    memory_used_ = count_memory();
    if (memory_used_ + size > kMemory) {
      return nullptr;
    }
  }
  memory_used_ += size;
  auto block = std::make_shared<Block>();
  block->bytes.resize(size);
  return block;
}

// All of a buffer in one block: the block itself when there is only one
BlockPtr Vdp::join(const Buffer& buffer) {
  if (buffer.size() == 1) {
    return buffer.front();
  }
  std::size_t length = 0;
  for (const BlockPtr& block : buffer) {
    length += block->bytes.size();
  }
  BlockPtr joined = new_block(length);
  if (joined != nullptr) {
    auto to = joined->bytes.begin();
    for (const BlockPtr& block : buffer) {
      to = std::ranges::copy(block->bytes, to).out;
    }
  }
  return joined;
}

Buffer Vdp::split(const Block& block, std::size_t length) {
  Buffer pieces;
  for (std::size_t at = 0; length != 0 && at < block.bytes.size(); at += length) {
    const std::size_t size = std::min(length, block.bytes.size() - at);
    BlockPtr piece = new_block(size);
    if (piece == nullptr) {
      return {};
    }
    std::copy_n(block.bytes.begin() + static_cast<std::ptrdiff_t>(at), size, piece->bytes.begin());
    pieces.push_back(std::move(piece));
  }
  return pieces;
}

BlockPtr Vdp::create_buffer(std::uint16_t id, std::size_t size) {
  if (id == kNone || buffers_.contains(id)) {
    return nullptr;
  }
  BlockPtr block = new_block(size);
  if (block != nullptr) {
    block->writable = true;
    buffers_[id].push_back(block);
  }
  return block;
}

void Vdp::set_buffer(std::uint16_t id, BlockPtr block) {
  clear_buffer(id);
  buffers_[id].push_back(std::move(block));
}

void Vdp::clear_buffer(std::uint16_t id) {
  if (id == kNone) {
    buffers_.clear();
    matrices_.clear();
    pointers_.clear();
    reset_bitmaps();
    context().bitmap = kFirstBitmap;
    std::ranges::fill(context().characters, kNone);
    reset_fonts();
    audio.clear_samples();
    return;
  }
  if (!buffers_.contains(id)) {
    return;
  }
  remove_users(id);
  buffers_.erase(id);
  matrices_.erase(id);
}

// What is made of a buffer goes when the buffer changes.
void Vdp::remove_users(std::uint16_t id) {
  unmap_characters(id);
  clear_bitmap(id);
  clear_font(id);
  audio.clear_sample(id);
  forget_pointer(id);
}

void Vdp::call(std::uint16_t id, Offset at) {
  const int number = resolve(id);
  if (number < 0) {
    return;
  }
  id = static_cast<std::uint16_t>(number);
  if (!programs_.empty()) {
    if (!available()) { // the last command of a program doesn't come back to it
      jump(id, at);
      return;
    }
    if (programs_.back().id == id && programs_.size() < kDeepest) {
      Program again = programs_.back();
      again.at = seek(again.blocks, at);
      again.output = output_to_;
      again.original = output_original_;
      programs_.push_back(std::move(again));
      return;
    }
  }
  const Buffer* const blocks = buffer(id);
  if (blocks == nullptr) {
    remove_callback(id, kNone);
    return;
  }
  if (programs_.size() < kDeepest) {
    programs_.push_back({id, *blocks, seek(*blocks, at), output_to_, output_original_});
    output_original_ = output_to_;
  }
}

void Vdp::jump(std::uint16_t id, Offset at) {
  if (programs_.empty()) {
    call(id, at);
    return;
  }
  Program& program = programs_.back();
  if (id == kNone || id == program.id) {
    program.at = seek(program.blocks, at);
    return;
  }
  const Buffer* const blocks = buffer(id);
  if (blocks == nullptr) {
    remove_callback(id, kNone);
    return;
  }
  program.id = id;
  program.blocks = *blocks;
  program.at = seek(program.blocks, at);
}

void Vdp::finish_program() {
  output_to_ = std::move(programs_.back().output);
  output_original_ = std::move(programs_.back().original);
  programs_.pop_back();
}

// Where the packets go: 65535 is nowhere, 0 where they went when the program began.
void Vdp::set_output(std::uint16_t id) {
  if (id == kNone) {
    output_to_ = {false, nullptr};
  } else if (id == 0) {
    output_to_ = output_original_;
  } else if (const Buffer* const blocks = buffer(id);
             blocks != nullptr && !blocks->empty() && blocks->front()->writable) {
    output_to_ = {false, blocks->front()};
  }
}

void Vdp::adjust(std::uint16_t id) {
  enum Operation : std::uint8_t { Not, Negate, Set, Add, AddCarry, And, Or, Xor };
  const int options = read();
  const bool advanced = (options & 0x10) != 0;
  const bool from_buffer = (options & 0x20) != 0;
  const bool many_targets = (options & 0x40) != 0;
  const bool many_operands = (options & 0x80) != 0;
  const int operation = options & 0x0F;
  const bool has_operand = operation > Negate;

  Offset at = read_offset(advanced);
  int count = 1;
  if (many_targets || many_operands) {
    count = advanced ? read24() : read16();
  }
  Buffer* operands = nullptr;
  Offset operand_at;
  if (from_buffer && has_operand) {
    const int source = resolve(read16());
    operand_at = read_offset(advanced);
    if (source < 0) {
      return;
    }
    operands = buffer(static_cast<std::uint16_t>(source));
    if (operands == nullptr) {
      return;
    }
  }
  const int target = resolve(id);
  Buffer* const blocks = target < 0 ? nullptr : buffer(static_cast<std::uint16_t>(target));
  if (blocks == nullptr || options < 0 || count < 0 || at.byte == kNowhere || operand_at.byte == kNowhere) {
    return;
  }

  // The operands that come in the command itself
  std::vector<std::uint8_t> given;
  if (has_operand && !from_buffer) {
    const std::size_t wanted = many_operands ? static_cast<std::size_t>(count) : 1;
    if (programs_.empty()) {
      given.resize(wanted);
      if (!read_bytes(given.data(), wanted)) {
        return;
      }
    } else {
      while (given.size() < wanted) {
        const int value = read();
        if (value < 0) {
          break;
        }
        given.push_back(static_cast<std::uint8_t>(value));
      }
    }
  }
  std::size_t next = 0;
  const auto operand = [&]() -> int {
    if (operands != nullptr) {
      const auto bytes = bytes_at(*operands, operand_at);
      if (bytes.empty()) {
        return -1;
      }
      ++operand_at.byte;
      return bytes.front();
    }
    return next < given.size() ? given[next++] : -1;
  };
  bool carry = false;
  const auto apply = [&](std::uint8_t value, int with) -> std::uint8_t {
    switch (operation) {
    case Not:
      return static_cast<std::uint8_t>(~value);
    case Negate:
      return static_cast<std::uint8_t>(-value);
    case Set:
      return static_cast<std::uint8_t>(with);
    case Add:
      return static_cast<std::uint8_t>(value + with);
    case AddCarry: {
      const int sum = value + with + (carry ? 1 : 0);
      carry = sum > 0xFF;
      return static_cast<std::uint8_t>(sum);
    }
    case And:
      return static_cast<std::uint8_t>(value & with);
    case Or:
      return static_cast<std::uint8_t>(value | with);
    case Xor:
      return static_cast<std::uint8_t>(value ^ with);
    default:
      return value;
    }
  };

  int with = 0;
  const bool each = has_operand && many_operands;
  if (has_operand && !each) {
    with = operand();
    if (with < 0) {
      return;
    }
  }
  spend(static_cast<std::uint32_t>(count) / 2);
  if (!many_targets) {
    const auto bytes = bytes_at(*blocks, at);
    if (bytes.empty()) {
      return;
    }
    std::uint8_t value = bytes.front();
    if (!each) {
      value = apply(value, with);
    } else {
      for (int i = 0; i < count; ++i) {
        with = operand();
        if (with < 0) {
          return;
        }
        value = apply(value, with);
      }
    }
    bytes.front() = value;
    ++at.byte;
  } else {
    for (int i = 0; i < count; ++i) {
      const auto bytes = bytes_at(*blocks, at);
      if (bytes.empty()) {
        return;
      }
      if (each) {
        with = operand();
        if (with < 0) {
          return;
        }
      }
      bytes.front() = apply(bytes.front(), with);
      ++at.byte;
    }
  }
  if (operation == AddCarry) {
    if (const auto bytes = bytes_at(*blocks, at); !bytes.empty()) {
      bytes.front() = carry ? 1 : 0;
    }
  }
}

// Version 2.16.0 itself compares the bytes of a buffer with the bits above them set, so that none equals a byte in
// the command. Programs are written for the versions where they can, and so is this.
bool Vdp::condition() {
  enum Operation : std::uint8_t { Exists, Missing, Equal, Different, Less, Greater, LessEqual, GreaterEqual, And, Or };
  const int options = read();
  if (options < 0) {
    return false;
  }
  const bool advanced = (options & 0x10) != 0;
  const bool from_buffer = (options & 0x20) != 0;
  const bool of_variable = (options & 0x40) != 0;
  const std::size_t size = (options & 0x80) != 0 ? 2 : 1;
  const int operation = options & 0x0F;
  const bool has_operand = operation > Missing;

  const int source = of_variable ? read16() : resolve(read16());
  Offset at;
  if (!of_variable) {
    at = read_offset(advanced);
  }
  int operand_id = 0;
  Offset operand_at;
  if (from_buffer && has_operand) {
    operand_id = resolve(read16());
    operand_at = read_offset(advanced);
  }
  int with = 0;
  if (has_operand && !from_buffer) {
    with = size == 2 ? read16() : read();
  }
  if (source < 0 || operand_id < 0 || at.byte == kNowhere || operand_at.byte == kNowhere) {
    return false;
  }
  const auto value_at = [&](int id, Offset offset) {
    std::array<std::uint8_t, 2> bytes{};
    return copy_bytes(static_cast<std::uint16_t>(id), offset, bytes.data(), size) ? bytes[0] | bytes[1] << 8 : -1;
  };
  if (from_buffer && has_operand) {
    with = value_at(operand_id, operand_at);
  }
  int value = -1;
  if (of_variable) {
    const auto number = static_cast<std::uint16_t>(source);
    if (has_variable(number)) {
      value = size == 2 ? variable(number) : variable(number) & 0xFF;
    }
    if (!has_operand) {
      return (value >= 0) == (operation == Exists);
    }
  } else {
    value = value_at(source, at);
  }
  if (value < 0 || with < 0) {
    return false;
  }
  switch (operation) {
  case Exists:
    return value != 0;
  case Missing:
    return value == 0;
  case Equal:
    return value == with;
  case Different:
    return value != with;
  case Less:
    return value < with;
  case Greater:
    return value > with;
  case LessEqual:
    return value <= with;
  case GreaterEqual:
    return value >= with;
  case And:
    return value != 0 && with != 0;
  case Or:
    return value != 0 || with != 0;
  default:
    return false;
  }
}

void Vdp::split_into(std::uint16_t id, std::size_t length, std::vector<std::uint16_t> targets, bool count_up) {
  const Buffer* const blocks = buffer(id);
  const BlockPtr whole = blocks == nullptr ? nullptr : join(*blocks);
  if (whole == nullptr) {
    return;
  }
  if (!count_up) {
    for (const std::uint16_t target : targets) {
      clear_buffer(target);
    }
  }
  std::size_t index = 0;
  for (BlockPtr& piece : split(*whole, length)) {
    if (count_up) {
      clear_buffer(targets[index]);
    }
    buffers_[targets[index]].push_back(std::move(piece));
    next_target(targets, index, count_up);
  }
}

// Into columns: the pieces are dealt round so many piles, and each pile joined.
void Vdp::split_by(std::uint16_t id, std::size_t width, std::size_t chunks, std::vector<std::uint16_t> targets,
                   bool count_up) {
  const Buffer* const blocks = buffer(id);
  const BlockPtr whole = blocks == nullptr ? nullptr : join(*blocks);
  if (whole == nullptr || chunks == 0) {
    return;
  }
  if (!count_up) {
    for (const std::uint16_t target : targets) {
      clear_buffer(target);
    }
  }
  std::vector<Buffer> piles(chunks);
  std::size_t pile = 0;
  Buffer pieces = split(*whole, width);
  if (pieces.empty()) {
    return;
  }
  for (BlockPtr& piece : pieces) {
    piles[pile].push_back(std::move(piece));
    pile = (pile + 1) % chunks;
  }
  std::size_t index = 0;
  for (const Buffer& one : piles) {
    if (count_up) {
      clear_buffer(targets[index]);
    }
    BlockPtr block = join(one);
    if (block == nullptr) {
      return;
    }
    buffers_[targets[index]].push_back(std::move(block));
    next_target(targets, index, count_up);
  }
}

void Vdp::spread(std::uint16_t id, std::vector<std::uint16_t> targets, bool count_up) {
  Buffer* const blocks = buffer(id);
  if (blocks == nullptr) {
    return;
  }
  Buffer pieces;
  pieces.swap(*blocks);
  if (!count_up) {
    for (const std::uint16_t target : targets) {
      clear_buffer(target);
    }
  }
  std::size_t index = 0;
  for (const BlockPtr& piece : pieces) {
    if (count_up) {
      clear_buffer(targets[index]);
    }
    buffers_[targets[index]].push_back(piece);
    next_target(targets, index, count_up);
  }
  if (Buffer& left = buffers_[id]; left.empty()) {
    left = std::move(pieces);
  }
}

void Vdp::reverse(std::uint16_t id) {
  const int options = read();
  Buffer* const blocks = buffer(id);
  if (options < 0 || blocks == nullptr) {
    return;
  }
  int value_size = 1;
  int chunk_size = 0;
  if ((options & 3) == 3) {
    value_size = read16();
  } else if ((options & 3) != 0) {
    value_size = (options & 3) * 2;
  }
  if ((options & 4) != 0) {
    chunk_size = read16();
  }
  if (value_size <= 0 || chunk_size < 0) {
    return;
  }
  const auto value = static_cast<std::size_t>(value_size);
  const auto chunk = static_cast<std::size_t>(chunk_size);
  for (const BlockPtr& block : *blocks) {
    if (block->bytes.size() % value != 0 || (chunk != 0 && block->bytes.size() % chunk != 0)) {
      return;
    }
  }
  for (const BlockPtr& block : *blocks) {
    const std::size_t part = chunk == 0 ? block->bytes.size() : chunk;
    spend(static_cast<std::uint32_t>(block->bytes.size() / 2));
    for (std::size_t start = 0; part >= value && start < block->bytes.size(); start += part) {
      const auto begin = block->bytes.begin() + static_cast<std::ptrdiff_t>(start);
      for (std::size_t low = 0, high = part - value; low < high; low += value, high -= value) {
        std::swap_ranges(begin + static_cast<std::ptrdiff_t>(low), begin + static_cast<std::ptrdiff_t>(low + value),
                         begin + static_cast<std::ptrdiff_t>(high));
        if (high < value) {
          break;
        }
      }
    }
  }
  if ((options & 8) != 0) {
    std::ranges::reverse(*blocks);
  }
}

void Vdp::copy(std::uint16_t id, const std::vector<std::uint16_t>& sources, bool share) {
  if (id == kNone) {
    return;
  }
  if (share) {
    clear_buffer(id);
  }
  Buffer copied;
  for (const std::uint16_t source : sources) {
    const Buffer* const blocks = share && source == id ? nullptr : buffer(source);
    if (blocks == nullptr) {
      continue;
    }
    for (const BlockPtr& block : *blocks) {
      if (share) {
        copied.push_back(block);
        continue;
      }
      BlockPtr made = new_block(block->bytes.size());
      if (made == nullptr) {
        return;
      }
      spend(static_cast<std::uint32_t>(block->bytes.size() / 4));
      made->bytes = block->bytes;
      copied.push_back(std::move(made));
    }
  }
  if (!share) {
    remove_users(id);
  }
  buffers_[id] = std::move(copied);
}

// Into one block, and into the one that is there when it has the size: what is made of the buffer then stays.
void Vdp::copy_joined(std::uint16_t id, const std::vector<std::uint16_t>& sources) {
  if (id == kNone) {
    return;
  }
  Buffer from;
  std::size_t length = 0;
  for (const std::uint16_t source : sources) {
    const Buffer* const blocks = source == id ? nullptr : buffer(source);
    if (blocks == nullptr) {
      continue;
    }
    for (const BlockPtr& block : *blocks) {
      from.push_back(block);
      length += block->bytes.size();
    }
  }
  Buffer& target = buffers_[id];
  if (target.size() != 1 || target.front()->bytes.size() != length) {
    remove_users(id);
    target.clear();
    BlockPtr made = new_block(length);
    if (made == nullptr) {
      return;
    }
    target.push_back(std::move(made));
  }
  spend(static_cast<std::uint32_t>(length / 4));
  std::size_t at = 0;
  for (const BlockPtr& block : from) {
    // By index, as a block can be both
    for (std::size_t i = 0; i < block->bytes.size(); ++i) {
      target.front()->bytes[at++] = block->bytes[i];
    }
  }
}

void Vdp::read_variable(std::uint16_t id) {
  const int options = read();
  if (options < 0) {
    return;
  }
  const bool wide = (options & 0x80) != 0;
  Offset at = read_offset((options & 0x10) != 0);
  const int number = read16();
  int value = -1;
  if ((options & 0x40) != 0) {
    value = wide ? read16() : read();
    if (value < 0) {
      return;
    }
  }
  if (number < 0 || at.byte == kNowhere) {
    return;
  }
  const Buffer* const blocks = buffer(id);
  if (blocks == nullptr) {
    return;
  }
  const auto target = bytes_at(*blocks, at, wide ? 2 : 1);
  if (target.empty()) {
    return;
  }
  if (has_variable(static_cast<std::uint16_t>(number))) {
    value = variable(static_cast<std::uint16_t>(number));
    if ((options & 1) != 0) {
      value = value << 8 | value >> 8;
    }
  }
  if (value >= 0) {
    target[0] = static_cast<std::uint8_t>(value);
    if (wide) {
      target[1] = static_cast<std::uint8_t>(value >> 8);
    }
  }
}

void Vdp::compress(std::uint16_t id, std::uint16_t source) {
  const Buffer* const blocks = buffer(source);
  if (blocks == nullptr) {
    return;
  }
  std::vector<std::uint8_t> packed{'C', 'm', 'p', 'T', 0, 0, 0, 0};
  Packer packer(packed);
  std::size_t size = 0;
  for (const BlockPtr& block : *blocks) {
    size += block->bytes.size();
    for (const std::uint8_t value : block->bytes) {
      packer.add(value);
    }
  }
  packer.finish();
  for (std::size_t i = 0; i < 4; ++i) {
    packed[4 + i] = static_cast<std::uint8_t>(size >> (8 * i));
  }
  spend(static_cast<std::uint32_t>(size * 200)); // it looks through the whole window for every byte
  if (BlockPtr block = new_block(packed.size())) {
    block->bytes = std::move(packed);
    set_buffer(id, std::move(block));
  }
}

void Vdp::decompress(std::uint16_t id, std::uint16_t source) {
  const Buffer* const blocks = buffer(source);
  if (blocks == nullptr || blocks->empty() || blocks->front()->bytes.size() < 8) {
    return;
  }
  const auto& head = blocks->front()->bytes;
  constexpr std::array<std::uint8_t, 4> kMark{'C', 'm', 'p', 'T'};
  if (!std::equal(kMark.begin(), kMark.end(), head.begin())) {
    return;
  }
  const std::size_t size = head[4] | static_cast<std::size_t>(head[5]) << 8 | static_cast<std::size_t>(head[6]) << 16 |
                           static_cast<std::size_t>(head[7]) << 24;
  BlockPtr made = new_block(size);
  if (made == nullptr) {
    return;
  }
  std::array<std::uint8_t, 256> window{};
  std::uint8_t write_at = 0;
  std::size_t written = 0;
  const auto put = [&](std::uint8_t value) {
    if (written < size) {
      made->bytes[written++] = value;
    }
  };
  unsigned code = 0;
  int bits = 0;
  std::size_t skip = 8;
  for (const BlockPtr& block : *blocks) {
    for (std::size_t i = skip; i < block->bytes.size(); ++i) {
      for (int bit = 7; bit >= 0; --bit) {
        code = code << 1 | ((block->bytes[i] >> bit) & 1U);
        if (++bits < 10) {
          continue;
        }
        auto value = static_cast<std::uint8_t>(code);
        const unsigned kind = (code >> 8) & 3;
        code = 0;
        bits = 0;
        if (kind == 0) {
          window[write_at++] = value;
          put(value);
        } else {
          for (int n = 2 << kind; n > 0; --n) {
            put(window[value++]);
          }
        }
      }
    }
    skip = 0;
  }
  spend(static_cast<std::uint32_t>(size * 4));
  set_buffer(id, std::move(made));
}

// A picture of fewer than eight bits for each pixel into one of whole bytes, by a table of what each stands for
void Vdp::expand_bitmap(std::uint16_t id) {
  const int options = read();
  const int source = read16();
  const Buffer* const blocks = source < 0 ? nullptr : buffer(static_cast<std::uint16_t>(source));
  if (options < 0 || blocks == nullptr) {
    return;
  }
  const int depth = (options & 7) == 0 ? 8 : options & 7;
  const bool aligned = (options & 8) != 0;
  int width = 0;
  if (aligned) {
    width = read16();
    if (width <= 0 || width >= 0x8000) {
      return;
    }
  }
  std::vector<std::uint8_t> values(std::size_t{1} << depth);
  if ((options & 0x10) != 0) {
    const int map = read16();
    const Buffer* const from = map < 0 ? nullptr : buffer(static_cast<std::uint16_t>(map));
    if (from == nullptr || from->size() != 1 || from->front()->bytes.size() < values.size()) {
      return;
    }
    std::copy_n(from->front()->bytes.begin(), values.size(), values.begin());
  } else if (!read_bytes(values.data(), values.size())) {
    return;
  }
  std::size_t size = 0;
  for (const BlockPtr& block : *blocks) {
    size += block->bytes.size();
  }
  const std::size_t row = static_cast<std::size_t>(depth * width + 8 - depth) / 8;
  if (aligned && row == 0) {
    return;
  }
  BlockPtr made =
      new_block(aligned ? size / row * static_cast<std::size_t>(width) : size * 8 / static_cast<std::size_t>(depth));
  if (made == nullptr) {
    return;
  }
  spend(static_cast<std::uint32_t>(made->bytes.size() * 2));
  std::size_t at = 0;
  int column = 0;
  int bits = 0;
  std::uint8_t pixel = 0;
  for (const BlockPtr& block : *blocks) {
    for (const std::uint8_t value : block->bytes) {
      for (int bit = 7; bit >= 0; --bit) {
        pixel = static_cast<std::uint8_t>(pixel << 1 | ((value >> bit) & 1));
        if (++bits < depth) {
          continue;
        }
        if (at < made->bytes.size()) {
          made->bytes[at++] = values[pixel];
        }
        bits = 0;
        pixel = 0;
        if (aligned && ++column == width) { // the rest of the byte is only there to fill it
          column = 0;
          break;
        }
      }
    }
  }
  set_buffer(id, std::move(made));
}

void Vdp::remove_callback(std::uint16_t id, std::uint16_t type) {
  if (type == kNone) {
    for (auto& [kind, ids] : callbacks_) {
      if (id == kNone) {
        ids.clear();
      } else {
        ids.erase(id);
      }
    }
  } else if (id == kNone) {
    callbacks_.erase(type);
  } else if (const auto found = callbacks_.find(type); found != callbacks_.end()) {
    found->second.erase(id);
  }
}

// They run at once, as anything else would find the machine half way through what called them. One that doesn't end
// goes on as an ordinary program.
void Vdp::run_callbacks(std::uint16_t type) {
  constexpr int kDeepestCallback = 4;
  constexpr int kMostCommands = 20000;
  const auto found = callbacks_.find(type);
  if (found == callbacks_.end() || in_callbacks_ >= kDeepestCallback) {
    return;
  }
  ++in_callbacks_;
  const std::set<std::uint16_t> ids = found->second;
  for (const std::uint16_t id : ids) {
    const std::size_t depth = programs_.size();
    call(id, {});
    for (int n = 0; n < kMostCommands && programs_.size() > depth && !wait_sync_; ++n) {
      run_program();
    }
  }
  --in_callbacks_;
}

} // namespace vitrine::agon
