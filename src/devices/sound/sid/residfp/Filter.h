// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Derived from: libresidfp src/Filter.h @ c179138 (github.com/libsidplayfp/libresidfp)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

/*
 * This file is part of libsidplayfp, a SID player engine.
 *
 * Copyright 2011-2026 Leandro Nini <drfiemost@users.sourceforge.net>
 * Copyright 2007-2010 Antti Lankila
 * Copyright 2004 Dag Lem <resid@nimrod.no>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#ifndef FILTER_H
#define FILTER_H

#include "devices/sound/sid/residfp/FilterModelConfig.h"
#include "devices/sound/sid/residfp/Integrator.h"
#include "devices/sound/sid/residfp/Voice.h"

#include "devices/sound/sid/residfp/siddefs-fp.h"

namespace vitrine::devices::reSIDfp
{

/**
 * SID filter base class
 */
class Filter
{
    friend class State;

private:
    uint16_t* mixer;
    uint16_t* summer;
    uint16_t* resonance;
    uint16_t* volume;

    const FilterModelConfig& m_fmc;

    /// Current filter/voice mixer setting.
    uint16_t* currentMixer = nullptr;

    /// Filter input summer setting.
    uint16_t* currentSummer = nullptr;

    /// Filter resonance value.
    uint16_t* currentResonance = nullptr;

    /// Current volume amplifier setting.
    uint16_t* currentVolume = nullptr;

    /// Filter highpass state.
    int32_t Vhp = 0;

    /// Filter bandpass state.
    int32_t Vbp = 0;

    /// Filter lowpass state.
    int32_t Vlp = 0;

    /// Filter external input.
    float extin = 0;

    /// Filter cutoff frequency.
    uint16_t fc = 0;

    /// Routing to filter or outside filter
    //@{
    bool filt1 = false;
    bool filt2 = false;
    bool filt3 = false;
    bool filtE = false;
    //@}

    /// Switch voice 3 off.
    bool voice3off = false;

    /// Highpass, bandpass, and lowpass filter modes.
    //@{
    bool hp = false;
    bool bp = false;
    bool lp = false;
    //@}

private:
    /// Current volume.
    uint8_t vol = 0;

    /// Filter enabled.
    bool enabled = true;

    /// Vitrine: the last voices in, their envelopes and what came out, and whether the filter was at rest with them, so
    /// that the same again gives the same. It is found anew after a state is loaded.
    //@{
    float lastWav[3] = {};
    uint32_t lastEnv = 0;
    uint16_t lastOut = 0;
    bool settled = false;
    //@}

    /// Selects which inputs to route through filter.
    uint8_t filt = 0;

protected:
    /**
     * Update filter cutoff frequency.
     */
    virtual void updateCenterFrequency() = 0;

    /**
     * Update filter resonance.
     *
     * @param res the new resonance value
     */
    void updateResonance(uint8_t res) { currentResonance = resonance + (res * (1<<16)); }

    /**
     * Mixing configuration modified (offsets change)
     */
    void updateMixing();

    /**
     * Get the filter cutoff register value
     */
    inline unsigned int getFC() const { return static_cast<unsigned int>(fc); }

    virtual void restartIntegrators() = 0;

    inline const FilterModelConfig& getConfig() const { return m_fmc; }


public:
    explicit Filter(const FilterModelConfig& fmc);

    virtual ~Filter() = default;

    /**
     * SID clocking - 1 cycle
     *
     * Vitrine: with the kind of filter known, so that nothing in it is a virtual call.
     *
     * @param self this filter, as what it is
     * @param voice the three voices in
     * @param env1 voice 1's envelope
     * @param env2 voice 2's envelope
     * @param env3 voice 3's envelope
     * @return filtered output, unsigned 16 bit
     */
    template<class Kind>
    uint16_t clock(const Kind& self, Voice* voice, uint8_t env1, uint8_t env2, uint8_t env3);

    /**
     * Enable filter.
     *
     * @param enable
     */
    void enable(bool enable);

    /**
     * SID reset.
     */
    void reset();

    /**
     * Write Frequency Cutoff Low register.
     *
     * @param fc_lo Frequency Cutoff Low-Byte
     */
    void writeFC_LO(uint8_t fc_lo);

    /**
     * Write Frequency Cutoff High register.
     *
     * @param fc_hi Frequency Cutoff High-Byte
     */
    void writeFC_HI(uint8_t fc_hi);

    /**
     * Write Resonance/Filter register.
     *
     * @param res_filt Resonance/Filter
     */
    void writeRES_FILT(uint8_t res_filt);

    /**
     * Write filter Mode/Volume register.
     *
     * @param mode_vol Filter Mode/Volume
     */
    void writeMODE_VOL(uint8_t mode_vol);

    /**
     * Apply a signal to EXT-IN
     *
     * @param input a signed 16 bit sample
     */
    void input(int16_t input) { extin = input/65535.f; settled = false; }

    /// Vitrine: something but the voices has changed.
    void disturb() { settled = false; }

    void restart() { settled = false; restartIntegrators(); Vhp = 0; Vlp = 0; Vbp = 0; }
};

} // namespace vitrine::devices::reSIDfp

#if RESIDFP_INLINING || defined(FILTER_CPP)

namespace vitrine::devices::reSIDfp
{

template<class Kind>
RESIDFP_INLINE uint16_t Filter::clock(const Kind& self, Voice* voice, uint8_t env1, uint8_t env2, uint8_t env3)
{
    // Waveform outputs
    const float wav1 = voice[0].output(env1);
    const float wav2 = voice[1].output(env2);
    const float wav3 = voice[2].output(env3);

    const uint32_t env = env1 | static_cast<uint32_t>(env2) << 8 | static_cast<uint32_t>(env3) << 16;
    const bool same = wav1 == lastWav[0] && wav2 == lastWav[1] && wav3 == lastWav[2] && env == lastEnv;
    if (same && settled)
        return lastOut;
    lastWav[0] = wav1;
    lastWav[1] = wav2;
    lastWav[2] = wav3;
    lastEnv = env;
    const int32_t hpBefore = Vhp, bpBefore = Vbp, lpBefore = Vlp;
    const int32_t hpCharge = self.hpIntegrator.charge(), bpCharge = self.bpIntegrator.charge();

    // Voltage summer for filter input
    int32_t Vsum = 0;
    Vsum += filt1 ? self.getNormalizedVoice(wav1, env1) : 0;
    Vsum += filt2 ? self.getNormalizedVoice(wav2, env2) : 0;
    Vsum += filt3 ? self.getNormalizedVoice(wav3, env3) : 0;
    Vsum += filtE ? self.getNormalizedVoice(extin, 0) : 0;
    Vsum += Vlp;
    Vsum += currentResonance[Vbp];

    // Filter
    Vhp = currentSummer[Vsum];
    Vbp = self.hpIntegrator.solve(Vhp);
    Vlp = self.bpIntegrator.solve(Vbp);

    int32_t Vfilt = 0;
    if (lp) Vfilt += Vlp;
    if (bp) Vfilt += Vbp;
    if (hp) Vfilt += Vhp;

    // Voltage summer for mixer input
    int32_t Vmix = 0;
    Vmix += filt1 ? 0 : self.getNormalizedMixerVoice(wav1, env1);
    Vmix += filt2 ? 0 : self.getNormalizedMixerVoice(wav2, env2);
    // Voice 3 is silenced by voice3off if it is not routed through the filter
    Vmix += (filt3 || voice3off) ? 0 : self.getNormalizedMixerVoice(wav3, env3);
    Vmix += filtE ? 0 : self.getNormalizedMixerVoice(extin, 0);
    Vmix += Vfilt;

    settled = same && Vhp == hpBefore && Vbp == bpBefore && Vlp == lpBefore &&
              self.hpIntegrator.charge() == hpCharge && self.bpIntegrator.charge() == bpCharge;
    lastOut = currentVolume[currentMixer[Vmix]];
    return lastOut;
}

} // namespace vitrine::devices::reSIDfp

#endif

#endif
