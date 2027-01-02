// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Which games want something other than two controllers, by the beginning of their program's SHA-1. What they want is
// said in MAME's software list for the NES (hash/nes.xml @ db241df3f0, CC0), but for the Family Trainer's and the Oeka
// Kids' games, which are added here. Chase H.Q. is left out: the paddle is only one way to play it.

#include "cores/nes/wanted_controllers.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::nes {
namespace {

struct Wanted {
  std::uint64_t program;
  Plugged plugged;
};
constexpr auto kWanted = std::to_array<Wanted>({
    {0x00D0C7A423B9C8C1ULL, Plugged::BandaiGun}, // 2 in 1 Uzi Lightgun
    {0x022D789897AA1D7EULL, Plugged::Zapper}, // The Adventures of Bayou Billy (USA)
    {0x04A4CFC82EBC91ABULL, Plugged::Four}, // Super Spike V'Ball (USA)
    {0x06412CD5E411F4A7ULL, Plugged::PowerPad}, // Short Order / Eggsplode! (USA)
    {0x06F424509451B306ULL, Plugged::PowerPad}, // Family Trainer 8 - Totsugeki! Fuuun Takeshi-Jou (Japan)
    {0x0708F250DC4093EDULL, Plugged::Four}, // Swords and Serpents (Europe)
    {0x0AB64AB0A5629F60ULL, Plugged::PowerPad}, // Family Trainer 1 - Athletic World (Japan, v1.1)
    {0x0AFD2242AEEA686FULL, Plugged::Zapper}, // Shooting Range (USA)
    {0x0B239FFEDBAF6EC9ULL, Plugged::Four}, // Chris Evert & Ivan Lendl in Top Players' Tennis (USA)
    {0x0E80F67E83DF532BULL, Plugged::Zapper}, // Baby Boomer (USA)
    {0x0F46F52D3995234EULL, Plugged::PowerPad}, // Super Mogura Tataki!! Pokkun Moguraa (Japan)
    {0x0FE764658B2C1DDCULL, Plugged::Zapper}, // Golden 190 in 1
    {0x11876755B50D6C48ULL, Plugged::Zapper}, // Hit Marmot (Asia)
    {0x14968EDAFA080A96ULL, Plugged::Four}, // Nintendo World Cup (Europe)
    {0x155CE05C29275104ULL, Plugged::Four}, // Gauntlet II (Europe)
    {0x1781381C95EADB77ULL, Plugged::Four}, // Super Mario Bros. / Tetris / Nintendo World Cup (Europe, rev. A)
    {0x17B1A56755B43634ULL, Plugged::Four}, // Nintendo World Cup (USA)
    {0x17F1A1EC74562911ULL, Plugged::Pachinko}, // Pachinko Daisakusen 2 (Japan)
    {0x18354250BBF03AA0ULL, Plugged::Four}, // Four Players' Tennis (Europe)
    {0x1AB5CBD2036640D2ULL, Plugged::Zapper}, // Barker Bill's Trick Shooting (USA)
    {0x1BC2F7E09A5C965DULL, Plugged::Zapper}, // Hogan's Alley (World)
    {0x1F706AE232FFB5F5ULL, Plugged::PowerPad}, // Super Team Games (USA)
    {0x1FE4206258287792ULL, Plugged::Four}, // Super Spike V'Ball / Nintendo World Cup (USA)
    {0x204C1BC2D59B410DULL, Plugged::Four}, // NES Play Action Football (USA)
    {0x20948C1618D0E117ULL, Plugged::Zapper}, // Baby Boomer (Korea)
    {0x20B5B83FAC09A42BULL, Plugged::Pachinko}, // Pachio-kun Jr. (Japan)
    {0x20CBA7316CB907D7ULL, Plugged::PunchingBag}, // Exciting Boxing (Japan)
    {0x283D37FE7AF138B4ULL, Plugged::Zapper}, // Freedom Force (USA, 19871229 prototype)
    {0x28EA520AD3D6BD7CULL, Plugged::Four}, // Kings of the Beach (USA)
    {0x29FB71F936A6A4FFULL, Plugged::Four}, // Spot (USA)
    {0x2D95C59CCD0B3FAEULL, Plugged::Tablet}, // Oeka Kids - Anpanman to Oekaki Shiyou!! (Japan)
    {0x2FA68BBA2D10CF6BULL, Plugged::Zapper}, // Gumshoe (Europe, USA)
    {0x32D71DD6C5A8D78AULL, Plugged::Tablet}, // Oeka Kids - Anpanman no Hiragana Daisuki (Japan)
    {0x337A456E3C868C3AULL, Plugged::Four}, // Super Mario Bros. / Tetris / Nintendo World Cup (Europe)
    {0x34088D87A91A96E2ULL, Plugged::Four}, // Magic Johnson's Fast Break (USA)
    {0x3655177213D0E24DULL, Plugged::PowerPad}, // World Class Track Meet (USA, rev. A)
    {0x390443F9B8A69FEEULL, Plugged::PartyTap}, // Project Q (Japan)
    {0x3AF98E71AE4DFA5AULL, Plugged::Zapper}, // Chiller (Australia)
    {0x3B26DCD54CF922A6ULL, Plugged::Four}, // R.C. Pro-Am II (Europe)
    {0x3CFB33AE21278B4FULL, Plugged::Zapper}, // Operation Wolf - Take no Prisoners (Europe)
    {0x3D3B8269573666EEULL, Plugged::PowerPad}, // Stadium Events (Europe)
    {0x4094905BBB6AABADULL, Plugged::Paddle}, // Arkanoid II (Japan)
    {0x41BF6BD000F2B6DAULL, Plugged::Zapper}, // Wild Gunman (Japan, USA)
    {0x43FE3B990272F5F2ULL, Plugged::Zapper}, // Super Gun 20 in 1
    {0x4B5AF9B5622E1CECULL, Plugged::PowerPad}, // Family Trainer 4 - Jogging Race (Japan)
    {0x4CB24E72FA59DB0CULL, Plugged::Paddle}, // Arkanoid (USA)
    {0x530FC70DA9962F8CULL, Plugged::Four}, // Roundball - 2-on-2 Challenge (USA)
    {0x56A81A3C8BF25115ULL, Plugged::HyperShot}, // Hyper Olympic (Japan)
    {0x5AB195BBBD35CDECULL, Plugged::BandaiGun}, // Space Shadow (Japan)
    {0x5C8A3081990E6A9EULL, Plugged::PowerPad}, // Family Trainer 1 - Athletic World (Japan)
    {0x5F04D72EB14A0014ULL, Plugged::Mahjong}, // Ide Yousuke Meijin no Jissen Mahjong II (Japan)
    {0x60B52E01CE369338ULL, Plugged::Four}, // NES Play Action Football (USA, prototype)
    {0x61AB2DAC2439D27CULL, Plugged::Four}, // Kunio-kun no Nekketsu Soccer League (Japan)
    {0x61DF677041A4899AULL, Plugged::Four}, // Ivan 'Ironman' Stewart's Super Off Road (USA)
    {0x63DB029E1E1FF337ULL, Plugged::Zapper}, // Super Mario Bros. / Duck Hunt (Europe)
    {0x686AD5223D0D0F91ULL, Plugged::PowerPad}, // Family Trainer 6 - Manhattan Police (Japan)
    {0x6BD003927954FE57ULL, Plugged::Zapper}, // Chiller (USA)
    {0x6FBCF9F3E7531825ULL, Plugged::Zapper}, // Operation Wolf - Take no Prisoners (USA, rev. 0A)
    {0x6FC7F82C18569972ULL, Plugged::Zapper}, // 5 in 1 1993 Copyright
    {0x748D702845DF0603ULL, Plugged::PartyTap}, // Gimmi a Break - Shijou Saikyou no Quiz Ou Ketteisen (Japan)
    {0x796122DB71ECF4CCULL, Plugged::PowerPad}, // Family Trainer 2 - Running Stadium (Japan)
    {0x7AF71B17ACD5D4C0ULL, Plugged::Mahjong}, // Ide Yousuke Meijin no Jissen Mahjong (Japan, rev. A)
    {0x7BB46BD1070F09DBULL, Plugged::Paddle}, // Arkanoid (Japan)
    {0x7E6B937B17346278ULL, Plugged::HyperShot}, // Hyper Sports (Japan, v1.1)
    {0x7E6C6FFB28DFDA74ULL, Plugged::Four}, // Harlem Globetrotters (USA)
    {0x82A65DABD598EFF1ULL, Plugged::Zapper}, // Super 4-in-1 Fantasy Gun
    {0x83D4D008139009FEULL, Plugged::Zapper}, // Wild Gunman (World, rev. A)
    {0x89D8A6170B065ED1ULL, Plugged::Zapper}, // Master Shooter (Asia)
    {0x8B62B3FC95957F52ULL, Plugged::Four}, // Spot (Japan)
    {0x9045EF6CFD67D2C3ULL, Plugged::Zapper}, // Operation Wolf (Japan)
    {0x91023417168E05EAULL, Plugged::HyperShot}, // Hyper Olympic (Japan, Genteiban!)
    {0x91BAE50BCD418E37ULL, Plugged::Zapper}, // Hogan's Alley (FMG pirate)
    {0x92F055653D33B8E3ULL, Plugged::BarcodeBattler}, // Barcode World (Japan)
    {0x92F2C4ED56C31619ULL, Plugged::Four}, // U.S. Championship V'Ball (Japan)
    {0x96ABF4B13C752DF7ULL, Plugged::Four}, // Roundball - 2-on-2 Challenge (Europe)
    {0x9DF474AC357D05FCULL, Plugged::Four}, // Swords and Serpents (USA)
    {0xA255461996F73B4EULL, Plugged::PowerPad}, // Family Trainer 10 - Rairai Kyonshiizu - Baby Kyonshii no Amida Daibouken (Japan, prototype)
    {0xA557D61664BC5B40ULL, Plugged::Zapper}, // Super Mario Bros. / Duck Hunt (USA)
    {0xA59D7DD528180F1FULL, Plugged::Zapper}, // The Adventures of Bayou Billy (Europe)
    {0xA606AFC7B3165DA7ULL, Plugged::PowerPad}, // Family Trainer 10 - Rairai Kyonshiizu - Baby Kyonshii no Amida Daibouken (Japan)
    {0xA67D3FB6E78305FDULL, Plugged::Four}, // M.U.L.E. (USA)
    {0xA7796BBFD442DE77ULL, Plugged::Zapper}, // Freedom Force (USA)
    {0xA7800F88AF4D5C8BULL, Plugged::PartyTap}, // Casino Derby (Japan)
    {0xA851B0F1B2DEFCF3ULL, Plugged::Zapper}, // The Lone Ranger (USA)
    {0xA8A5D1E7CC7D8A72ULL, Plugged::PowerPad}, // Family Trainer 5 - Meiro Daisakusen (Japan)
    {0xAD48815ABDF6AE67ULL, Plugged::Zapper}, // Super Mario Bros. / Duck Hunt / World Class Track Meet (USA)
    {0xB2420FAB662C48B8ULL, Plugged::Zapper}, // Mechanized Attack (USA)
    {0xB59AE4738EA22998ULL, Plugged::Four}, // Smash T.V. (USA)
    {0xB5A92FD2FCA16B63ULL, Plugged::Four}, // Super Jeopardy! (USA)
    {0xBA557C139794FC28ULL, Plugged::Zapper}, // Duck Hunt (FMG pirate)
    {0xBAF3A4E0423A86E5ULL, Plugged::Pachinko}, // Pachio-kun 4 (Japan)
    {0xBB40175966F18EFAULL, Plugged::Four}, // Wit's (Japan)
    {0xBD6709F785E9C8E9ULL, Plugged::Pachinko}, // Pachinko Daisakusen 1 (Japan)
    {0xBDB34F9F3F9EED78ULL, Plugged::Four}, // Super Spike V'Ball (Europe)
    {0xBEA73714080DFA27ULL, Plugged::Zapper}, // Super Russian Roulette
    {0xC0775916AE838057ULL, Plugged::Zapper}, // Mad City (Japan)
    {0xC3CD4AD3D5B4549AULL, Plugged::PowerPad}, // Athletic World (USA)
    {0xC65C801756977973ULL, Plugged::Zapper}, // Gotcha! The Sport! (USA)
    {0xC673378F44042213ULL, Plugged::Zapper}, // Super Mario Bros. / Duck Hunt / World Class Track Meet (USA, rev. A)
    {0xCF5143726CD014F3ULL, Plugged::PowerPad}, // Street Cop (USA)
    {0xD14D06E2CA925608ULL, Plugged::Four}, // Gauntlet II (USA)
    {0xD2BC2B64C32352DBULL, Plugged::Four}, // Nekketsu Koukou Dodgeball Bu - Soccer-hen (Japan)
    {0xD477320DC99B294BULL, Plugged::PartyTap}, // The Gorilla Man (Japan)
    {0xD4B5DFBF82236203ULL, Plugged::PowerPad}, // Stadium Events (USA)
    {0xDDEBE86096DAF3B6ULL, Plugged::PartyTap}, // Gimmi a Break - Shijou Saikyou no Quiz Ou Ketteisen 2 (Japan)
    {0xDE3BFA1E2CC21C4DULL, Plugged::Zapper}, // Lethal Weapon (China)
    {0xDEC198C52FEA50CFULL, Plugged::PowerPad}, // Athletic World (Europe)
    {0xDFE857A57F7678C4ULL, Plugged::Zapper}, // Duck Hunt (World)
    {0xE0BB71D086FCE883ULL, Plugged::Zapper}, // Barker Bill's Trick Shooting (Europe)
    {0xE28B68E7A8219EE1ULL, Plugged::Four}, // Smash T.V. (Europe)
    {0xE3704078FE0460A6ULL, Plugged::Four}, // A Nightmare on Elm Street (USA)
    {0xE5409C317403E2C5ULL, Plugged::Mahjong}, // Ide Yousuke Meijin no Jissen Mahjong (Japan)
    {0xE83443C990D36DD3ULL, Plugged::Four}, // Ivan 'Ironman' Stewart's Super Off Road (Europe)
    {0xE881A8DF5352CB21ULL, Plugged::Zapper}, // Crime Busters
    {0xE95B3A144D6E43F7ULL, Plugged::PowerPad}, // Family Trainer 9 - Totsugeki! Fuuun Takeshi-Jou 2 (Japan)
    {0xE960696C986EACAEULL, Plugged::HyperShot}, // Hyper Sports (Japan)
    {0xEA29A585E2991A6DULL, Plugged::PowerPad}, // World Class Track Meet (USA)
    {0xEB05D4CB13C3A334ULL, Plugged::Zapper}, // 3 in 1 Supergun (Taiwan)
    {0xEC5498889CF0543DULL, Plugged::Four}, // Greg Norman's Golf Power (USA)
    {0xED558CAAA857B5EAULL, Plugged::Zapper}, // To The Earth (Europe)
    {0xEDBFD05C39A62410ULL, Plugged::PowerPad}, // Dance Aerobics (USA)
    {0xF4BCD81E2EBA429EULL, Plugged::PowerPad}, // Family Trainer 7 - Daiundoukai (Japan)
    {0xF79A2F974259128CULL, Plugged::Zapper}, // 6 in 1 (MGC-023)
    {0xF91D4FB035C329F1ULL, Plugged::Zapper}, // Mad City (Japan, prototype)
    {0xFA189FC0F9277D57ULL, Plugged::Four}, // R.C. Pro-Am II (USA)
    {0xFE2D8964DCB660A4ULL, Plugged::Zapper}, // To The Earth (USA)
    {0xFE4D3F230D72E8A2ULL, Plugged::Zapper}, // Blood of Jurassic (GD-98)
});
static_assert(std::ranges::is_sorted(kWanted, {}, &Wanted::program));

} // namespace

std::optional<Plugged> wanted_controllers(std::uint64_t program) {
  const auto found = std::ranges::lower_bound(kWanted, program, {}, &Wanted::program);
  return found != kWanted.end() && found->program == program ? std::optional(found->plugged) : std::nullopt;
}

} // namespace vitrine::cores::nes
