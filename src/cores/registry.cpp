// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amis2000/amis2000.h"
#include "cores/atari2600/atari2600.h"
#include "cores/atari5200/atari5200.h"
#include "cores/coleco/coleco.h"
#include "cores/vectrex/vectrex.h"
#include "cores/myvision/myvision.h"
#include "cores/pv1000/pv1000.h"
#include "cores/scv/scv.h"
#include "cores/ctvboy/ctvboy.h"
#include "cores/gamepock/gamepock.h"
#include "cores/bbcbc/bbcbc.h"
#include "cores/sms/sms.h"
#include "cores/atari7800/atari7800.h"
#include "cores/videoart/videoart.h"
#include "cores/socrates/socrates.h"
#include "cores/nes/nes.h"
#include "cores/mb8841/mb8841.h"
#include "cores/mm5799/mm5799.h"
#include "cores/mn1400/mn1400.h"
#include "cores/registry.h"

#include "cores/a5105/a5105.h"
#include "cores/abc1600/abc1600.h"
#include "cores/abc80/abc80.h"
#include "cores/abc800/abc800.h"
#include "cores/acornsys/acornsys.h"
#include "cores/adam/adam.h"
#include "cores/advision/advision.h"
#include "cores/agat/agat.h"
#include "cores/agon/agon.h"
#include "cores/alphatronic/alphatronic.h"
#include "cores/altair/altair.h"
#include "cores/altair680/altair680.h"
#include "cores/amiga/amiga_core.h"
#include "cores/ampro/ampro.h"
#include "cores/amstradcpc/amstrad_cpc.h"
#include "cores/apf/apf.h"
#include "cores/apple1/apple1.h"
#include "cores/apple2/apple2.h"
#include "cores/apple2gs/apple2gs.h"
#include "cores/apple3/apple3.h"
#include "cores/applix/applix.h"
#include "cores/apricot/apricot.h"
#include "cores/aquarius/aquarius.h"
#include "cores/aquariusplus/aquariusplus.h"
#include "cores/arcadia/arcadia.h"
#include "cores/archimedes/archimedes.h"
#include "cores/astrocade/astrocade.h"
#include "cores/atari030/atari030.h"
#include "cores/atari800/atari800.h"
#include "cores/atarist/atarist.h"
#include "cores/atom/atom.h"
#include "cores/attache/attache.h"
#include "cores/b6000/b6000.h"
#include "cores/basicmaster/basicmaster.h"
#include "cores/bbcmicro/bbc_micro.h"
#include "cores/bit90/bit90.h"
#include "cores/bk/bk.h"
#include "cores/bml3/bml3.h"
#include "cores/boards/aim65.h"
#include "cores/boards/et3400.h"
#include "cores/boards/instructor50.h"
#include "cores/boards/kim1.h"
#include "cores/boards/lc80.h"
#include "cores/boards/mk14.h"
#include "cores/boards/mpf1.h"
#include "cores/boards/mpf1p.h"
#include "cores/boards/pmi80.h"
#include "cores/boards/sym1.h"
#include "cores/boards/tec1.h"
#include "cores/bondwell/bondwell.h"
#include "cores/c128/c128.h"
#include "cores/c16/c16.h"
#include "cores/c64/c64.h"
#include "cores/c65/c65.h"
#include "cores/cbm2/cbm2.h"
#include "cores/cc40/cc40.h"
#include "cores/cgenie/cgenie.h"
#include "cores/champion2711/champion2711.h"
#include "cores/channelf/channelf.h"
#include "cores/compis/compis.h"
#include "cores/compucolor/compucolor.h"
#include "cores/comx35/comx35.h"
#include "cores/concept/concept.h"
#include "cores/cop400/cop400.h"
#include "cores/cortex/cortex.h"
#include "cores/cromemco/cromemco.h"
#include "cores/crvision/crvision.h"
#include "cores/dai/dai.h"
#include "cores/dim68k/dim68k.h"
#include "cores/dmv/dmv.h"
#include "cores/dragon/dragon.h"
#include "cores/dragonbeta/dragonbeta.h"
#include "cores/dream6800/dream6800.h"
#include "cores/dvk/dvk.h"
#include "cores/einstein/einstein.h"
#include "cores/electron/electron.h"
#include "cores/elf2/elf2.h"
#include "cores/enterprise/enterprise.h"
#include "cores/excalibur64/excalibur64.h"
#include "cores/exl100/exl100.h"
#include "cores/falcon030/falcon030.h"
#include "cores/fm11/fm11.h"
#include "cores/fm7/fm7.h"
#include "cores/fmtowns/fmtowns.h"
#include "cores/fp1100/fp1100.h"
#include "cores/galaksija/galaksija.h"
#include "cores/gamemachine/gamemachine.h"
#include "cores/geneve/geneve.h"
#include "cores/gigatron/gigatron.h"
#include "cores/heathkit/heathkit.h"
#include "cores/hector/hector.h"
#include "cores/homelab/homelab.h"
#include "cores/horizon/horizon.h"
#include "cores/hp85/hp85.h"
#include "cores/husky/husky.h"
#include "cores/hx20/hx20.h"
#include "cores/ibmpc/ibmpc.h"
#include "cores/idpartner/idpartner.h"
#include "cores/intellivision/intellivision.h"
#include "cores/iq151/iq151.h"
#include "cores/jr100/jr100.h"
#include "cores/jr200/jr200.h"
#include "cores/jukebox/jukebox.h"
#include "cores/juku/juku.h"
#include "cores/jupace/jupace.h"
#include "cores/kaypro/kaypro.h"
#include "cores/kc85/kc85.h"
#include "cores/kc87/kc87.h"
#include "cores/korvet/korvet.h"
#include "cores/laser500/laser500.h"
#include "cores/lcdgames/lcdgames.h"
#include "cores/lisa/lisa.h"
#include "cores/lviv/lviv.h"
#include "cores/lynx/lynx.h"
#include "cores/m100/m100.h"
#include "cores/m20/m20.h"
#include "cores/m5/m5.h"
#include "cores/mac/mac.h"
#include "cores/mbc55x/mbc55x.h"
#include "cores/mc10/mc10.h"
#include "cores/mc1000/mc1000.h"
#include "cores/mega65/mega65.h"
#include "cores/microbee/microbee.h"
#include "cores/microtan/microtan.h"
#include "cores/k28/k28.h"
#include "cores/microvision/microvision.h"
#include "cores/selectagame/selectagame.h"
#include "cores/mindset/mindset.h"
#include "cores/mm57100/mm57100.h"
#include "cores/mpf2/mpf2.h"
#include "cores/mps7600/mps7600.h"
#include "cores/msx/msx.h"
#include "cores/mtx/mtx.h"
#include "cores/multi8/multi8.h"
#include "cores/mz/mz.h"
#include "cores/mz2500/mz2500.h"
#include "cores/mz80b/mz80b.h"
#include "cores/nabu/nabu.h"
#include "cores/nascom/nascom.h"
#include "cores/nc100/nc100.h"
#include "cores/neo6502/neo6502.h"
#include "cores/newbrain/newbrain.h"
#include "cores/nimbus/nimbus.h"
#include "cores/octopus/octopus.h"
#include "cores/odyssey2/odyssey2.h"
#include "cores/ondra/ondra.h"
#include "cores/orao/orao.h"
#include "cores/oric/oric.h"
#include "cores/orion128/orion128.h"
#include "cores/osborne/osborne.h"
#include "cores/osi/osi.h"
#include "cores/p2000t/p2000t.h"
#include "cores/pasopia/pasopia.h"
#include "cores/pc1500/pc1500.h"
#include "cores/pc6001/pc6001.h"
#include "cores/pc88/pc88.h"
#include "cores/pc88va/pc88va.h"
#include "cores/pc98/pc98.h"
#include "cores/pcw/pcw.h"
#include "cores/pcw16/pcw16.h"
#include "cores/pecom/pecom.h"
#include "cores/pegasus/pegasus.h"
#include "cores/pet/pet.h"
#include "cores/phc25/phc25.h"
#include "cores/pic165x/pic165x.h"
#include "cores/pk8000/pk8000.h"
#include "cores/pmd85/pmd85.h"
#include "cores/poisk/poisk.h"
#include "cores/poly1/poly1.h"
#include "cores/poly88/poly88.h"
#include "cores/primo/primo.h"
#include "cores/psion2/psion2.h"
#include "cores/psion3/psion3.h"
#include "cores/pv2000/pv2000.h"
#include "cores/px4/px4.h"
#include "cores/px8/px8.h"
#include "cores/pyldin/pyldin.h"
#include "cores/ql/ql.h"
#include "cores/qx10/qx10.h"
#include "cores/radio86rk/radio86rk.h"
#include "cores/rainbow/rainbow.h"
#include "cores/rc702/rc702.h"
#include "cores/riscpc/riscpc.h"
#include "cores/rm380z/rm380z.h"
#include "cores/rm480z/rm480z.h"
#include "cores/rx78/rx78.h"
#include "cores/sage2/sage2.h"
#include "cores/samcoupe/sam_coupe.h"
#include "cores/sc3000/sc3000.h"
#include "cores/segaai/segaai.h"
#include "cores/smc777/smc777.h"
#include "cores/sol20/sol20.h"
#include "cores/sorcerer/sorcerer.h"
#include "cores/spc1000/spc1000.h"
#include "cores/specialist/specialist.h"
#include "cores/specnext/specnext.h"
#include "cores/sprinter/sprinter.h"
#include "cores/studio2/studio2.h"
#include "cores/super80/super80.h"
#include "cores/svi/svi.h"
#include "cores/sv8000/sv8000.h"
#include "cores/swtpc/swtpc.h"
#include "cores/tandy2000/tandy2000.h"
#include "cores/telmac/telmac.h"
#include "cores/testcore/testcore.h"
#include "cores/thomson/thomson.h"
#include "cores/ti74/ti74.h"
#include "cores/ti99/ti99.h"
#include "cores/ti992/ti992.h"
#include "cores/ti998/ti998.h"
#include "cores/tiki100/tiki100.h"
#include "cores/tmc600/tmc600.h"
#include "cores/tms1000/tms1000.h"
#include "cores/triton/triton.h"
#include "cores/trs80/trs80.h"
#include "cores/trs80m2/trs80m2.h"
#include "cores/tsconf/tsconf.h"
#include "cores/tutor/tutor.h"
#include "cores/tvc/tvc.h"
#include "cores/tvgc/tvgc.h"
#include "cores/ucom4/ucom4.h"
#include "cores/uknc/uknc.h"
#include "cores/ut88/ut88.h"
#include "cores/uzebox/uzebox.h"
#include "cores/v1050/v1050.h"
#include "cores/vc4000/vc4000.h"
#include "cores/vector06/vector06.h"
#include "cores/vfdgames/vfdgames.h"
#include "cores/vg5000/vg5000.h"
#include "cores/vic20/vic20.h"
#include "cores/victor9000/victor9000.h"
#include "cores/videobrain/videobrain.h"
#include "cores/vip/vip.h"
#include "cores/vtech/vtech.h"
#include "cores/x07/x07.h"
#include "cores/x1/x1.h"
#include "cores/x16/x16.h"
#include "cores/x68000/x68000.h"
#include "cores/xerox820/xerox820.h"
#include "cores/yes/yes.h"
#include "cores/z100/z100.h"
#include "cores/z1013/z1013.h"
#include "cores/z88/z88.h"
#include "cores/zorba/zorba.h"
#include "cores/zx80/zx80.h"
#include "cores/zx81/zx81.h"
#include "cores/zxspectrum/zx_spectrum.h"

#include <array>

namespace vitrine::cores {

// An explicit list rather than self-registration via static initialisers: static libraries
// silently drop object files nothing references, which would make cores vanish from the build.
std::span<const emu::CoreFactory* const> all_cores() {
  // (sized by its entries: a hand-kept count went wrong in a merge and left a null at the end)
  static const auto kCores = std::to_array<const emu::CoreFactory*>({
      &zxspectrum_factory(), &samcoupe_factory(),    &amstradcpc_factory(),   &bbcmicro_factory(),
      &c64_factory(),        &atari800_factory(),    &mtx_factory(),          &einstein_factory(),
      &oric_factory(),       &dragon_factory(),      &dragonbeta_factory(),   &c16_factory(),
      &vic20_factory(),      &electron_factory(),    &msx_factory(),          &m5_factory(),
      &zx80_factory(),       &zx81_factory(),        &apple2_factory(),       &pet_factory(),
      &c128_factory(),       &atom_factory(),        &enterprise_factory(),   &pcw_factory(),
      &svi_factory(),        &sorcerer_factory(),    &trs80_factory(),        &cgenie_factory(),
      &ti99_factory(),       &jupace_factory(),      &vtech_factory(),        &mz_factory(),
      &mc10_factory(),       &lynx_factory(),        &aquarius_factory(),     &thomson_factory(),
      &vg5000_factory(),     &p2000t_factory(),      &galaksija_factory(),    &super80_factory(),
      &microbee_factory(),   &sc3000_factory(),      &radio86rk_factory(),    &pv2000_factory(),
      &nascom_factory(),     &exl100_factory(),      &cbm2_factory(),         &crvision_factory(),
      &x1_factory(),         &mz80b_factory(),       &pc88_factory(),         &adam_factory(),
      &fm7_factory(),        &tvc_factory(),         &mz2500_factory(),       &kc85_factory(),
      &fm11_factory(),       &amiga_factory(),       &pc6001_factory(),       &microtan_factory(),
      &osi_factory(),        &hector_factory(),      &archimedes_factory(),   &atarist_factory(),
      &x68000_factory(),     &ql_factory(),          &mac_factory(),          &apple2gs_factory(),
      &z1013_factory(),      &specialist_factory(),  &lviv_factory(),         &primo_factory(),
      &orion128_factory(),   &pc98_factory(),        &pc88va_factory(),       &fmtowns_factory(),
      &ibmpc_factory(),      &bk_factory(),          &newbrain_factory(),     &korvet_factory(),
      &agat_factory(),       &uknc_factory(),        &vector06_factory(),     &pmd85_factory(),
      &pasopia_factory(),    &kc87_factory(),        &z88_factory(),          &nc100_factory(),
      &px8_factory(),        &px4_factory(),         &x07_factory(),          &dvk_factory(),
      &m100_factory(),       &tutor_factory(),       &osborne_factory(),      &kaypro_factory(),
      &qx10_factory(),       &dai_factory(),         &pegasus_factory(),      &ut88_factory(),
      &applix_factory(),     &triton_factory(),      &cortex_factory(),       &poly1_factory(),
      &tiki100_factory(),    &alphatronic_factory(), &nabu_factory(),         &rm380z_factory(),
      &rm480z_factory(),     &pk8000_factory(),      &specnext_factory(),     &spc1000_factory(),
      &mc1000_factory(),     &bit90_factory(),       &aquariusplus_factory(), &poisk_factory(),
      &mbc55x_factory(),     &rainbow_factory(),     &dream6800_factory(),    &swtpc_factory(),
      &altair680_factory(),  &laser500_factory(),    &excalibur64_factory(),  &hx20_factory(),
      &segaai_factory(),     &nimbus_factory(),      &mindset_factory(),      &compis_factory(),
      &yes_factory(),        &jr100_factory(),       &jr200_factory(),        &basicmaster_factory(),
      &bml3_factory(),       &vip_factory(),         &elf2_factory(),         &telmac_factory(),
      &comx35_factory(),     &pecom_factory(),       &tmc600_factory(),       &phc25_factory(),
      &rx78_factory(),       &smc777_factory(),      &fp1100_factory(),       &multi8_factory(),
      &iq151_factory(),      &ondra_factory(),       &juku_factory(),         &a5105_factory(),
      &apple1_factory(),     &apple3_factory(),      &lisa_factory(),         &m20_factory(),
      &sprinter_factory(),   &trs80m2_factory(),     &x16_factory(),          &xerox820_factory(),
      &neo6502_factory(),    &agon_factory(),       &zorba_factory(),       &bondwell_factory(),     &attache_factory(),
      &v1050_factory(),      &rc702_factory(),       &idpartner_factory(),    &ampro_factory(),
      &pcw16_factory(),      &octopus_factory(),     &tsconf_factory(),       &husky_factory(),
      &psion2_factory(),     &psion3_factory(),      &apricot_factory(),      &victor9000_factory(),
      &z100_factory(),       &c65_factory(),         &mega65_factory(),       &atari030_factory(),
      &falcon030_factory(),  &kim1_factory(),        &sym1_factory(),         &aim65_factory(),
      &mk14_factory(),       &tec1_factory(),        &pmi80_factory(),        &et3400_factory(),
      &pyldin_factory(),     &horizon_factory(),     &poly88_factory(),       &cromemco_factory(),
      &gigatron_factory(),   &cc40_factory(),        &ti74_factory(),         &pc1500_factory(),
      &hp85_factory(),       &dmv_factory(),         &tandy2000_factory(),    &lc80_factory(),
      &mpf1_factory(),       &mpf1p_factory(),       &instructor50_factory(), &riscpc_factory(),
      &acornsys_factory(),   &sol20_factory(),       &heathkit_factory(),     &altair_factory(),
      &homelab_factory(),    &mpf2_factory(),        &orao_factory(),         &geneve_factory(),
      &ti998_factory(),      &ti992_factory(),       &abc80_factory(),        &abc800_factory(),
      &astrocade_factory(),  &apf_factory(),         &compucolor_factory(),   &videobrain_factory(),
      &sage2_factory(),      &concept_factory(),     &dim68k_factory(),       &uzebox_factory(),
      &mps7600_factory(),    &mm57100_factory(),
      &tms1000_factory(),    &b6000_factory(), &ucom4_factory(),        &cop400_factory(), &pic165x_factory(), &mm5799_factory(), &mn1400_factory(), &amis2000_factory(), &mb8841_factory(),
      &channelf_factory(),
      &studio2_factory(),    &gamemachine_factory(), &sv8000_factory(),
      &atari2600_factory(),  &vc4000_factory(), &tvgc_factory(), &odyssey2_factory(), &champion2711_factory(),
      &intellivision_factory(), &gamewatch_factory(), &lcdgames_factory(), &vfdgames_factory(),
      &microvision_factory(), &k28_factory(), &selectagame_factory(), &advision_factory(), &arcadia_factory(), &coleco_factory(),
      &atari5200_factory(), &vectrex_factory(), &myvision_factory(), &pv1000_factory(), &scv_factory(), &ctvboy_factory(), &gamepock_factory(), &bbcbc_factory(), &sms_factory(), &atari7800_factory(), &videoart_factory(), &socrates_factory(), &nes_factory(),
      &abc1600_factory(),    &jukebox_factory(),     &testcore_factory(),
  });
  return kCores;
}

const emu::CoreFactory* find_core(std::string_view id) {
  if (id == "aymusic") {
    id = "jukebox"; // the jukebox's old name, in configs, recent media and movies
  }
  for (const auto* factory : all_cores()) {
    if (factory->info().id == id) {
      return factory;
    }
  }
  return nullptr;
}

} // namespace vitrine::cores
