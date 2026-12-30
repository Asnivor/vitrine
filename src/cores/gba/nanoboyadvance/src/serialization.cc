// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The whole of the console's state. NanoBoyAdvance's own states leave out what the picture's units have half done, so
// that a machine that comes back from one may not go on as it would have.

#include "core.hh"

#include <nba/rom/backup/flash.hh>
#include <nba/rom/backup/sram.hh>
#include <nba/rom/gpio/rtc.hh>
#include <nba/rom/gpio/solar_sensor.hh>

#include <bitset>
#include <cstddef>
#include <span>
#include <type_traits>

namespace nba {
namespace {

template<typename... T>
void Fields(Archive& archive, const char* name, T&... field) {
  (archive.sync(name, field), ...);
}

// An array of any shape.
template<typename T>
void Array(Archive& archive, const char* name, T& array) {
  using Item = std::remove_all_extents_t<T>;
  archive.sync_array(name, std::span<Item>(reinterpret_cast<Item*>(&array), sizeof(T) / sizeof(Item)));
}

template<std::size_t N>
void Set(Archive& archive, const char* name, std::bitset<N>& set) {
  u32 bits = (u32)set.to_ulong();
  archive.sync(name, bits);
  set = bits;
}

void Event(Archive& archive, core::Scheduler& scheduler, core::Scheduler::Event*& event) {
  u64 uid = core::GetEventUID(event);
  archive.sync("event", uid);
  if(archive.is_reading()) {
    event = scheduler.GetEventByUID(uid);
  }
}

} // namespace

void EEPROM::Sync(Archive& archive) {
  archive.sync_array("memory", std::span(memory));
  Fields(archive, "eeprom", size, state, address, serial_buffer, transmitted_bits, detect_size);
}

void FLASH::Sync(Archive& archive) {
  archive.sync_array("memory", std::span(memory));
  Fields(archive, "flash", current_bank, phase, enable_chip_id, enable_erase, enable_write, enable_select);
}

void SRAM::Sync(Archive& archive) {
  archive.sync_array("memory", std::span(memory));
}

void GPIO::Sync(Archive& archive) {
  Fields(archive, "gpio", allow_reads, rd_mask, wr_mask, port_data);
  for(auto& device : devices) {
    device->Sync(archive);
  }
}

void RTC::Sync(Archive& archive) {
  Fields(archive, "rtc", port_directions, current_bit, current_byte, bytes, data, port.sck, port.sio, port.cs, state, interrupt);
  chip.sync_state(archive);
}

void SolarSensor::Sync(Archive& archive) {
  Fields(archive, "solar", port_directions, old_clk, counter);
}

void ROM::Sync(Archive& archive) {
  archive.sync("rom_address_latch", rom_address_latch);
  if(backup_sram) backup_sram->Sync(archive);
  if(backup_eeprom) backup_eeprom->Sync(archive);
  if(gpio) gpio->Sync(archive);
  if(tilt) tilt->Sync(archive);
}

namespace core {

void Scheduler::Sync(Archive& archive) {
  Fields(archive, "scheduler", heap_size, timestamp_now, next_uid);
  heap_size = std::clamp(heap_size, 0, kMaxEvents);
  for(int i = 0; i < heap_size; i++) { // in the heap's order, which decides between two of the same time
    auto& event = *heap[i];
    Fields(archive, "event", event.timestamp, event.key, event.uid, event.user_data, event.event_class);
  }
}

void IRQ::Sync(Archive& archive) {
  Fields(archive, "irq", pending_ime, pending_ie, pending_if, reg_ime, reg_ie, reg_if, irq_line, irq_available);
}

void DMA::Sync(Archive& archive) {
  for(auto& channel : channels) {
    Fields(archive, "channel", channel.enable, channel.repeat, channel.interrupt, channel.gamepak, channel.length,
           channel.dst_addr, channel.src_addr, channel.dst_cntl, channel.src_cntl, channel.time, channel.size,
           channel.latch.length, channel.latch.dst_addr, channel.latch.src_addr, channel.latch.bus, channel.is_fifo_dma);
    Event(archive, scheduler, channel.event);
  }
  Fields(archive, "dma", active_dma_id, should_reenter_transfer_loop, latch);
  Set(archive, "hblank_set", hblank_set);
  Set(archive, "vblank_set", vblank_set);
  Set(archive, "video_set", video_set);
  Set(archive, "runnable_set", runnable_set);
}

void Timer::Sync(Archive& archive) {
  for(auto& channel : channels) {
    Fields(archive, "timer", channel.reload, channel.counter, channel.pending.reload, channel.pending.control,
           channel.control.frequency, channel.control.cascade, channel.control.interrupt, channel.control.enable,
           channel.running, channel.shift, channel.mask, channel.samplerate, channel.timestamp_started);
    Event(archive, scheduler, channel.event_overflow);
  }
}

void KeyPad::Sync(Archive& archive) {
  Fields(archive, "keypad", input.value, input.polled, control.mask, control.interrupt, control.mode);
}

void BaseChannel::Sync(Archive& archive) {
  Fields(archive, "channel", enabled, step, length.enabled, length.length, envelope.active, envelope.direction,
         envelope.initial_volume, envelope.current_volume, envelope.divider, envelope.step, sweep.active, sweep.direction,
         sweep.current_freq, sweep.shadow_freq, sweep.divider, sweep.shift, sweep.step);
}

void QuadChannel::Sync(Archive& archive) {
  BaseChannel::Sync(archive);
  Fields(archive, "pulse", sample, phase, wave_duty, dac_enable);
  Event(archive, scheduler, event);
}

void WaveChannel::Sync(Archive& archive) {
  BaseChannel::Sync(archive);
  Fields(archive, "wave", sample, playing, force_volume, volume, frequency, dimension, wave_bank, phase);
  Array(archive, "wave_ram", wave_ram);
  Event(archive, scheduler, event);
}

void NoiseChannel::Sync(Archive& archive) {
  BaseChannel::Sync(archive);
  Fields(archive, "noise", lfsr, sample, frequency_shift, frequency_ratio, width, dac_enable, skip_count);
  Event(archive, scheduler, event);
}

void FIFO::Sync(Archive& archive) {
  Array(archive, "fifo", data);
  Fields(archive, "fifo", rd_ptr, wr_ptr, count);
}

void APU::Sync(Archive& archive) {
  for(auto& fifo : mmio.fifo) fifo.Sync(archive);
  mmio.psg1.Sync(archive);
  mmio.psg2.Sync(archive);
  mmio.psg3.Sync(archive);
  mmio.psg4.Sync(archive);
  auto& control = mmio.soundcnt;
  Fields(archive, "control", control.master_enable, control.psg.volume);
  Array(archive, "master", control.psg.master);
  Array(archive, "enable", control.psg.enable);
  for(auto& dma : control.dma) {
    Fields(archive, "dma", dma.volume, dma.enable[0], dma.enable[1], dma.timer_id);
  }
  Fields(archive, "bias", mmio.bias.level, mmio.bias.resolution);
  for(auto& pipe : fifo_pipe) Fields(archive, "pipe", pipe.word, pipe.size);
  Array(archive, "latch", latch);
  Array(archive, "output_level", output_level);
  archive.sync("frame_started", frame_started);
}

void PPU::Sync(Archive& archive) {
  Fields(archive, "registers", mmio.greenswap, mmio.vcount, mmio.eva, mmio.evb, mmio.evy);
  auto& control = mmio.dispcnt;
  Fields(archive, "dispcnt", control.hword, control.mode, control.cgb_mode, control.frame, control.hblank_oam_access,
         control.oam_mapping_1d, control.forced_blank);
  Array(archive, "enable", control.enable);
  Array(archive, "dispcnt_latch", mmio.dispcnt_latch);
  auto& status = mmio.dispstat;
  Fields(archive, "dispstat", status.vblank_flag, status.hblank_flag, status.vcount_flag, status.vblank_irq_enable,
         status.hblank_irq_enable, status.vcount_irq_enable, status.vcount_setting);
  for(auto& bgcnt : mmio.bgcnt) {
    Fields(archive, "bgcnt", bgcnt.priority, bgcnt.tile_block, bgcnt.unused, bgcnt.mosaic_enable, bgcnt.full_palette,
           bgcnt.map_block, bgcnt.wraparound, bgcnt.size);
  }
  Array(archive, "bghofs", mmio.bghofs);
  Array(archive, "bgvofs", mmio.bgvofs);
  for(int i = 0; i < 2; i++) {
    Fields(archive, "affine", mmio.bgpa[i], mmio.bgpb[i], mmio.bgpc[i], mmio.bgpd[i]);
    for(auto* point : {&mmio.bgx[i], &mmio.bgy[i]}) Fields(archive, "point", point->initial, point->_current, point->written);
    for(auto* range : {&mmio.winh[i], &mmio.winv[i]}) Fields(archive, "range", range->min, range->max);
  }
  Array(archive, "winin", mmio.winin.enable);
  Array(archive, "winout", mmio.winout.enable);
  Fields(archive, "mosaic", mmio.mosaic.bg.size_x, mmio.mosaic.bg.size_y, mmio.mosaic.bg._counter_y, mmio.mosaic.obj.size_x,
         mmio.mosaic.obj.size_y, mmio.mosaic.obj._counter_y);
  archive.sync("effect", mmio.bldcnt.sfx);
  Array(archive, "targets", mmio.bldcnt.targets);

  Array(archive, "pram", pram);
  Array(archive, "oam", oam);
  Array(archive, "vram", vram);
  Fields(archive, "ppu", vram_bg_latch, frame, dma3_video_transfer_running);

  Fields(archive, "bg", bg.timestamp_init, bg.timestamp_last_sync, bg.timestamp_vram_access, bg.cycle);
  for(auto& text : bg.text) {
    Fields(archive, "text", text.fetches, text.tile.address, text.tile.palette, text.tile.flip_x, text.piso.data,
           text.piso.remaining);
  }
  for(auto& affine : bg.affine) Fields(archive, "affine", affine.x, affine.y, affine.out_of_bounds, affine.tile_address);
  Array(archive, "bg_buffer", bg.buffer);

  auto& fetch = sprite.oam_fetch;
  Fields(archive, "sprite", sprite.timestamp_init, sprite.timestamp_last_sync, sprite.timestamp_vram_access,
         sprite.timestamp_oam_access, sprite.cycle, sprite.vcount, sprite.mosaic_y, fetch.index, fetch.step, fetch.wait,
         fetch.pending_wait, fetch.delay_wait, fetch.initial_local_x, fetch.initial_local_y, fetch.matrix_address,
         sprite.drawing, sprite.state_rd, sprite.state_wr, sprite.latch_cycle_limit);
  for(auto& drawer : sprite.drawer_state) {
    Fields(archive, "drawer", drawer.width, drawer.height, drawer.mode, drawer.mosaic, drawer.affine, drawer.draw_x,
           drawer.remaining_pixels, drawer.tile_number, drawer.priority, drawer.palette, drawer.flip_h, drawer.is_256,
           drawer.texture_x, drawer.texture_y);
    Array(archive, "matrix", drawer.matrix);
  }
  for(auto& line : sprite.buffer) {
    for(auto& pixel : line) archive.sync("pixel", pixel.data);
  }
  bool second = sprite.buffer_rd == sprite.buffer[1];
  archive.sync("second", second);
  sprite.buffer_rd = sprite.buffer[second ? 1 : 0];
  sprite.buffer_wr = sprite.buffer[second ? 0 : 1];

  Fields(archive, "window", window.timestamp_last_sync, window.cycle, window.v_flag[0], window.v_flag[1], window.h_flag[0],
         window.h_flag[1]);
  Array(archive, "window_buffer", window.buffer);

  Fields(archive, "merge", merge.timestamp_init, merge.timestamp_last_sync, merge.timestamp_pram_access, merge.cycle,
         merge.mosaic_x[0], merge.mosaic_x[1], merge.layers[0], merge.layers[1], merge.force_alpha_blend, merge.colors[0],
         merge.colors[1], merge.color_l, merge.forced_blank, merge.sprite_pixel_latch.data);
  Array(archive, "output", output);
}

void arm::ARM7TDMI::Sync(Archive& archive) {
  Array(archive, "registers", state.reg);
  Array(archive, "banks", state.bank);
  archive.sync("cpsr", state.cpsr.v);
  for(auto& spsr : state.spsr) archive.sync("spsr", spsr.v);
  const auto bank = GetRegisterBankByMode(state.cpsr.f.mode);
  p_spsr = bank != BANK_NONE ? &state.spsr[bank] : &state.cpsr;
  Fields(archive, "pipe", pipe.access, pipe.opcode[0], pipe.opcode[1], ldm_usermode_conflict, cpu_mode_is_invalid, irq_line,
         latch_irq_disable);
}

void Bus::Sync(Archive& archive) {
  archive.sync_array("wram", std::span(memory.wram));
  archive.sync_array("iram", std::span(memory.iram));
  archive.sync("bios_latch", memory.latch.bios);
  memory.rom.Sync(archive);

  auto& wait = hw.waitcnt;
  Fields(archive, "waitcnt", wait.sram, wait.ws0[0], wait.ws0[1], wait.ws1[0], wait.ws1[1], wait.ws2[0], wait.ws2[1], wait.phi,
         wait.prefetch, wait.cgb);
  Fields(archive, "bus", hw.prefetch_buffer_was_disabled, hw.haltcnt, hw.siocnt, hw.rcnt[0], hw.rcnt[1], hw.postflg);
  Fields(archive, "prefetch", prefetch.active, prefetch.head_address, prefetch.last_address, prefetch.count, prefetch.capacity,
         prefetch.opcode_width, prefetch.countdown, prefetch.duty, prefetch.thumb);
  Fields(archive, "access", last_access, parallel_internal_cpu_cycle_limit);
  UpdateWaitStateTable();
}

void Core::Sync(Archive& archive) {
  scheduler.Sync(archive); // before those that hold its events
  cpu.Sync(archive);
  bus.Sync(archive);
  irq.Sync(archive);
  dma.Sync(archive);
  timer.Sync(archive);
  keypad.Sync(archive);
  apu.Sync(archive);
  ppu.Sync(archive);
}

} // namespace core
} // namespace nba
