// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SID's running state for Vitrine's savestates: the fields libresidfp's State::saveState copies (its
// list), synced field by field, with the noise generator and the resampler's ring buffers. After a load the
// derived pointers are rebuilt as State::restoreState rebuilds them.

#include "devices/sound/sid/residfp/State.h"

#include "devices/sound/sid/residfp/Filter6581.h"
#include "devices/sound/sid/residfp/Filter8580.h"
#include "devices/sound/sid/residfp/SID.h"
#include "devices/sound/sid/residfp/resample/TwoPassSincResampler.h"

#include <bit>
#include <span>

namespace vitrine::devices::reSIDfp {

void State::sync_state(SID& s, emu::StateArchive& ar) {
  ar.section("SID", 1, [&] {
    ar.sync("busValue", s.busValue);
    ar.sync("busValueTtl", s.busValueTtl);
    ar.sync("nextVoiceSync", s.nextVoiceSync);
    ar.sync("paddleX", s.paddleX);
    ar.sync("paddleY", s.paddleY);
    ar.sync("noise", s.m_noise.m_wnoise);
    ar.sync("noiseHp", s.m_noise.m_hpnoise);

    for (int i = 0; i < 3; ++i) {
      WaveformGenerator* const w = s.voice[i].wave();
      ar.sync("pw", w->pw);
      ar.sync("shift_register", w->shift_register);
      ar.sync("shift_latch", w->shift_latch);
      ar.sync("ring_msb_mask", w->ring_msb_mask);
      ar.sync("no_noise", w->no_noise);
      ar.sync("noise_output", w->noise_output);
      ar.sync("no_noise_or_noise_output", w->no_noise_or_noise_output);
      ar.sync("no_pulse", w->no_pulse);
      ar.sync("pulse_output", w->pulse_output);
      ar.sync("waveform_output", w->waveform_output);
      ar.sync("accumulator", w->accumulator);
      ar.sync("freq", w->freq);
      ar.sync("tri_saw_pipeline", w->tri_saw_pipeline);
      ar.sync("osc3", w->osc3);
      ar.sync("shift_pipeline", w->shift_pipeline);
      ar.sync("shift_register_reset", w->shift_register_reset);
      ar.sync("floating_output_ttl", w->floating_output_ttl);
      ar.sync("waveform", w->waveform);
      ar.sync("test", w->test);
      ar.sync("sync", w->sync);
      ar.sync("test_or_reset", w->test_or_reset);
      ar.sync("msb_rising", w->msb_rising);
      ar.sync("msb_pulldown", w->msb_pulldown);
      if (ar.is_reading()) {
        w->setWave();
        w->setPulldown();
      }

      EnvelopeGenerator* const e = s.voice[i].envelope();
      ar.sync("lfsr", e->lfsr);
      ar.sync("rate", e->rate);
      ar.sync("exponential_counter", e->exponential_counter);
      ar.sync("exponential_counter_period", e->exponential_counter_period);
      ar.sync("new_exponential_counter_period", e->new_exponential_counter_period);
      ar.sync("state_pipeline", e->state_pipeline);
      ar.sync("envelope_pipeline", e->envelope_pipeline);
      ar.sync("exponential_pipeline", e->exponential_pipeline);
      ar.sync("state", e->state);
      ar.sync("next_state", e->next_state);
      ar.sync("counter_enabled", e->counter_enabled);
      ar.sync("gate", e->gate);
      ar.sync("resetLfsr", e->resetLfsr);
      ar.sync("envelope_counter", e->envelope_counter);
      ar.sync("attack", e->attack);
      ar.sync("decay", e->decay);
      ar.sync("sustain", e->sustain);
      ar.sync("release", e->release);
      ar.sync("env3", e->env3);
    }

    // both filters (one is in use; the other keeps its registers, as libresidfp's state does)
    for (int i = 0; i < 2; ++i) {
      Filter* const f = i == 0 ? static_cast<Filter*>(s.filter6581) : static_cast<Filter*>(s.filter8580);
      ar.sync("Vhp", f->Vhp);
      ar.sync("Vbp", f->Vbp);
      ar.sync("Vlp", f->Vlp);
      auto extin = std::bit_cast<std::uint32_t>(f->extin);
      ar.sync("extin", extin);
      f->extin = std::bit_cast<float>(extin);
      ar.sync("fc", f->fc);
      ar.sync("filt1", f->filt1);
      ar.sync("filt2", f->filt2);
      ar.sync("filt3", f->filt3);
      ar.sync("filtE", f->filtE);
      ar.sync("voice3off", f->voice3off);
      ar.sync("hp", f->hp);
      ar.sync("bp", f->bp);
      ar.sync("lp", f->lp);
      ar.sync("vol", f->vol);
      ar.sync("enabled", f->enabled);
      ar.sync("filt", f->filt);
      if (ar.is_reading()) {
        f->updateResonance((f->filt >> 4) & 0x0f);
        f->updateMixing();
      }
    }
    for (Integrator6581* in : {&s.filter6581->hpIntegrator, &s.filter6581->bpIntegrator}) {
      ar.sync("vx", in->vx);
      ar.sync("vc", in->vc);
      ar.sync("nVddt_Vw_2", in->nVddt_Vw_2);
    }
    for (Integrator8580* in : {&s.filter8580->hpIntegrator, &s.filter8580->bpIntegrator}) {
      ar.sync("vx", in->vx);
      ar.sync("vc", in->vc);
      ar.sync("nVgt", in->nVgt);
      ar.sync("n_dac", in->n_dac);
    }

    ar.sync("exVlp", s.externalFilter.Vlp);
    ar.sync("exVhp", s.externalFilter.Vhp);

    // the resampler: Vitrine always resamples (two-pass sinc)
    auto* const tp = static_cast<TwoPassSincResampler*>(s.resampler.get());
    for (SincResampler* sr : {tp->s1.get(), tp->s2.get()}) {
      ar.sync("sampleIndex", sr->sampleIndex);
      ar.sync("sampleOffset", sr->sampleOffset);
      ar.sync("outputValue", sr->outputValue);
      ar.sync_array("sample", std::span(sr->sample));
    }
  });
}

} // namespace vitrine::devices::reSIDfp
