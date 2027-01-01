// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/handheld_bezels.h"

#include <algorithm>
#include <string_view>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace vitrine::frontend {
namespace {

// The shapes of the cases. Nintendo's are called after their series.
enum class Case : std::uint8_t {
  Silver,     // and Gold: the first ones, three buttons below the screen
  Wide,       // Wide Screen, and Elektronika's after it
  NewWide,    // a coloured front with a white frame round the screen
  Crystal,    // Crystal Screen: long and flat, with a screen to look through
  MicroVs,    // Micro Vs. System: an oval, with a pad on a lead for each player
  Folding,    // Multi Screen, one above the other
  Book,       // Multi Screen, side by side
  Panorama,   // and Table Top's smaller sister: a mirror under a hood
  SuperColor, // upright, in brushed metal
  Tronica,
  Konami,      // upright, wider at the foot
  Tiger,       // the white one of most of their games
  TigerSquare, // the later one with guards on its corners
};

// What is under a thumb.
enum class Side : std::uint8_t { None, One, Two, Pad /* four round ones */, Cross, Bars, Tall, Flat };

struct Look {
  const char* id;
  const char* title;
  Case shape;
  std::uint32_t rim;  // the case's edge, or all of its plastic
  std::uint32_t face; // the front plate
  std::uint32_t ring; // round the screen, or the panels beside it
  std::uint32_t ink;  // the title
  std::uint32_t button;
  std::uint32_t disc; // under the buttons
  Side left;
  Side right;
  float hinge = 0; // of two screens: where the hinge is in the picture, across or down
};
constexpr Look kLooks[] = {
    {"ball", "BALL", Case::Silver, 0x7A2028, 0xC3C5C6, 0x7A2028, 0x1B1B1D, 0xC8202E, 0x7A2028, Side::One, Side::One},
    {"flagman", "FLAGMAN", Case::Silver, 0xB5482A, 0xC3C5C6, 0xB5482A, 0x1B1B1D, 0xC8202E, 0xB5482A, Side::Two,
     Side::Two},
    {"vermin", "VERMIN", Case::Silver, 0x8C6A2E, 0xC3C5C6, 0x8C6A2E, 0x1B1B1D, 0xC8202E, 0x8C6A2E, Side::One,
     Side::One},
    {"fires", "FIRE", Case::Silver, 0x4A4A3E, 0xC3C5C6, 0x4A4A3E, 0x1B1B1D, 0xC8202E, 0x4A4A3E, Side::One, Side::One},
    {"judge", "JUDGE", Case::Silver, 0x3A2440, 0xC3C5C6, 0x3A2440, 0x1B1B1D, 0xC8202E, 0x3A2440, Side::Two, Side::Two},
    {"manholeg", "MANHOLE", Case::Silver, 0x6B3A22, 0xC9B98F, 0x6B3A22, 0x1B1B1D, 0xC8202E, 0x6B3A22, Side::Two,
     Side::Two},
    {"helmet", "HELMET", Case::Silver, 0x7A4A52, 0xC9B98F, 0x7A4A52, 0x1B1B1D, 0xC8202E, 0x7A4A52, Side::One,
     Side::One},
    {"lion", "LION", Case::Silver, 0x8A2A2C, 0xC9B98F, 0x8A2A2C, 0x1B1B1D, 0xC8202E, 0x8A2A2C, Side::Two, Side::Two},
    {"pchute", "PARACHUTE", Case::Wide, 0x7A4A2A, 0xC9B98F, 0x8C3A24, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::One,
     Side::One},
    {"octopus", "OCTOPUS", Case::Wide, 0x7A4A2A, 0xC9B98F, 0x8C3A24, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::One,
     Side::One},
    {"chef", "CHEF", Case::Wide, 0x7A4A2A, 0xC9B98F, 0x8C3A24, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::One, Side::One},
    {"fire", "FIRE", Case::Wide, 0x7A4A2A, 0xC9B98F, 0x8C3A24, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::One, Side::One},
    {"popeye", "POPEYE", Case::Wide, 0x22252C, 0xC9B98F, 0x22252C, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::One, Side::One},
    {"mmouse", "MICKEY MOUSE", Case::Wide, 0xB5222B, 0xC9B98F, 0xB5222B, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::Two,
     Side::Two},
    {"egg", "EGG", Case::Wide, 0xB5222B, 0xC9B98F, 0xB5222B, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::Two, Side::Two},
    {"tbridge", "TURTLE BRIDGE", Case::Wide, 0xC7A86A, 0x1E1E20, 0xC7A86A, 0xD8C48C, 0xC8202E, 0xC3C5C6, Side::One,
     Side::One},
    {"fireatk", "FIRE ATTACK", Case::Wide, 0xE5762A, 0x1E1E20, 0xE5762A, 0xE9B36A, 0xC8202E, 0xC3C5C6, Side::Two,
     Side::Two},
    {"stennis", "SNOOPY TENNIS", Case::Wide, 0x8E7BB0, 0xD9D6CE, 0x8E7BB0, 0x1B1B1D, 0xC8202E, 0xC3C5C6, Side::One,
     Side::Two},
    {"dkjr", "DONKEY KONG JR.", Case::NewWide, 0xE8E8E6, 0x2E9FB5, 0xDCDCD8, 0x1B1B1D, 0xC8202E, 0xE8E8E6, Side::Pad,
     Side::One},
    {"mariocm", "MARIO'S CEMENT FACTORY", Case::NewWide, 0xC9A45A, 0x7A2A1E, 0xC9B98F, 0x1B1B1D, 0xC8202E, 0xE8E8E6,
     Side::Cross, Side::One},
    {"manhole", "MANHOLE", Case::NewWide, 0xE8E8E6, 0x1F3C9C, 0xC3C5C6, 0x1B1B1D, 0xC8202E, 0xE8E8E6, Side::Two,
     Side::Two},
    {"tfish", "TROPICAL FISH", Case::NewWide, 0xE8E8E6, 0xB5561E, 0xC3C5C6, 0x1B1B1D, 0xC8202E, 0xE8E8E6, Side::One,
     Side::One},
    {"smbn", "SUPER MARIO BROS.", Case::NewWide, 0xC9A45A, 0x5E8FB8, 0xC9B98F, 0xC8202E, 0xC8202E, 0xE8E8E6, Side::Pad,
     Side::One},
    {"climbern", "CLIMBER", Case::NewWide, 0xE8E8E6, 0xD2583E, 0xE4E4E0, 0x2F6FC0, 0xC8202E, 0xE8E8E6, Side::Pad,
     Side::One},
    {"bfightn", "BALLOON FIGHT", Case::NewWide, 0xE8E8E6, 0x34B98A, 0xE4E4E0, 0xC8202E, 0xC8202E, 0xE8E8E6, Side::Pad,
     Side::One},
    {"mariotj", "MARIO THE JUGGLER", Case::NewWide, 0xE8E8E6, 0xEDB021, 0xE4E4E0, 0x2F7FC0, 0xC8202E, 0xE8E8E6,
     Side::One, Side::One},
    {"smb", "SUPER MARIO BROS.", Case::Crystal, 0xB9C4C8, 0x33607E, 0xE6E6E2, 0x1B1B1D, 0x6E7274, 0x4A4D50, Side::Pad,
     Side::One},
    {"climber", "CLIMBER", Case::Crystal, 0xB9C4C8, 0xC23A42, 0xE6E6E2, 0x1B1B1D, 0x6E7274, 0x4A4D50, Side::Pad,
     Side::One},
    {"bfight", "BALLOON FIGHT", Case::Crystal, 0xB9C4C8, 0x23714C, 0xE6E6E2, 0x1B1B1D, 0x6E7274, 0x4A4D50, Side::Pad,
     Side::One},
    {"boxing", "PUNCH-OUT!!", Case::MicroVs, 0xE6E4DC, 0xBE2026, 0x1B1B1D, 0xFFFFFF, 0xC3C5C6, 0xC3C5C6, Side::None,
     Side::None},
    {"dkong3", "DONKEY KONG 3", Case::MicroVs, 0xE6E4DC, 0x1F7A48, 0x1B1B1D, 0xFFFFFF, 0xC3C5C6, 0xC3C5C6, Side::None,
     Side::None},
    {"dkhockey", "DONKEY KONG HOCKEY", Case::MicroVs, 0xE6E4DC, 0x2B55B8, 0x1B1B1D, 0xFFFFFF, 0xC3C5C6, 0xC3C5C6,
     Side::None, Side::None},
    {"opanic", "OIL PANIC", Case::Folding, 0xD9D6CE, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0x1B1B1D, 0xC3C5C6, Side::One,
     Side::One, 0.5115f},
    {"dkong", "DONKEY KONG", Case::Folding, 0xE0691E, 0xE8752A, 0xB9AF98, 0x1B1B1D, 0x1B1B1D, 0xB9AF98, Side::Cross,
     Side::One, 0.5000f},
    {"mickdon", "MICKEY & DONALD", Case::Folding, 0xB5222B, 0xE4E4E0, 0xB5A587, 0x1B1B1D, 0xC8202E, 0xB5A587,
     Side::Tall, Side::Flat, 0.5085f},
    {"ghouse", "GREEN HOUSE", Case::Folding, 0x1F8A66, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0x1F8A66, 0xE4E4E0, Side::Cross,
     Side::One, 0.5054f},
    {"dkong2", "DONKEY KONG II", Case::Folding, 0x5A3320, 0xE4E4E0, 0x5A3320, 0x1B1B1D, 0x1B1B1D, 0x5A3320, Side::Cross,
     Side::One, 0.5010f},
    {"pinball", "PINBALL", Case::Folding, 0xB08A3E, 0xD8C9A0, 0x1E1E20, 0x1B1B1D, 0xC8202E, 0x1E1E20, Side::One,
     Side::One, 0.4970f},
    {"bjack", "BLACKJACK", Case::Folding, 0x7A1F2C, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0xC8202E, 0xE4E4E0, Side::Two,
     Side::Two, 0.4985f},
    {"squish", "SQUISH", Case::Folding, 0x3FAFB5, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0xC8202E, 0xE4E4E0, Side::Tall,
     Side::Flat, 0.4995f},
    {"bsweep", "BOMB SWEEPER", Case::Folding, 0x2FAE74, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0xC8202E, 0xE4E4E0, Side::Cross,
     Side::None, 0.5100f},
    {"sbuster", "SAFEBUSTER", Case::Folding, 0xB5222B, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0xC8202E, 0xE4E4E0, Side::One,
     Side::One, 0.4960f},
    {"gcliff", "GOLD CLIFF", Case::Folding, 0x1F62A8, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0xC8202E, 0xE4E4E0, Side::Cross,
     Side::One, 0.5035f},
    {"zelda", "ZELDA", Case::Folding, 0x1F8A66, 0xE4E4E0, 0xE4E4E0, 0x1B1B1D, 0xC8202E, 0xE4E4E0, Side::Cross,
     Side::One, 0.5096f},
    {"mario", "MARIO BROS.", Case::Book, 0x7A2048, 0xE4E4E0, 0x7A2048, 0x1B1B1D, 0xE0482E, 0xE4E4E0, Side::Tall,
     Side::Tall, 0.4997f},
    {"rshower", "RAIN SHOWER", Case::Book, 0x2A3038, 0xD8C9A0, 0x22405C, 0x1B1B1D, 0xC8202E, 0xD8C9A0, Side::Cross,
     Side::One, 0.4976f},
    {"lboat", "LIFEBOAT", Case::Book, 0xE0701E, 0xE4E4E0, 0xE0701E, 0x1B1B1D, 0x1B1B1D, 0xE0701E, Side::One, Side::One,
     0.5069f},
    {"snoopyp", "SNOOPY", Case::Panorama, 0xE09A1E, 0xDDDDD8, 0x1C1E20, 0xF2F2F2, 0xC8202E, 0xB8B8B4, Side::Flat,
     Side::One},
    {"popeyep", "POPEYE", Case::Panorama, 0x2FAE3A, 0xDDDDD8, 0x1C1E20, 0xF2F2F2, 0xC8202E, 0xB8B8B4, Side::Flat,
     Side::One},
    {"dkjrp", "DONKEY KONG JR.", Case::Panorama, 0xD9D4C4, 0xDDDDD8, 0x1C1E20, 0xF2F2F2, 0xC8202E, 0xB8B8B4,
     Side::Cross, Side::One},
    {"mbaway", "MARIO'S BOMBS AWAY", Case::Panorama, 0xB8202A, 0xDDDDD8, 0x1C1E20, 0xF2F2F2, 0xC8202E, 0xB8B8B4,
     Side::Flat, Side::One},
    {"mmousep", "MICKEY MOUSE", Case::Panorama, 0x8F7FD0, 0xDDDDD8, 0x1C1E20, 0xF2F2F2, 0xC8202E, 0xB8B8B4, Side::One,
     Side::One},
    {"dkcirc", "DONKEY KONG CIRCUS", Case::Panorama, 0x8F7FD0, 0xDDDDD8, 0x1C1E20, 0xF2F2F2, 0xC8202E, 0xB8B8B4,
     Side::One, Side::One},
    {"ssparky", "SPITBALL SPARKY", Case::SuperColor, 0x8E9496, 0xB9BEC0, 0xA4AAAC, 0x4A4E50, 0x5A1C1E, 0x6E7274,
     Side::Flat, Side::One},
    {"cgrab", "CRAB GRAB", Case::SuperColor, 0x8E9496, 0xB9BEC0, 0xA4AAAC, 0x4A4E50, 0x5A1C1E, 0x6E7274, Side::Flat,
     Side::Tall},
    {"taynyoke", "ТАЙНЫ ОКЕАНА", Case::Wide, 0xC4BFB2, 0xC6C5C0, 0xB8B2A2, 0x1B1B1D, 0xD8402E, 0xC4BFB2, Side::One,
     Side::One},
    {"vespovar", "ВЕСЁЛЫЙ ПОВАР", Case::Wide, 0xC4BFB2, 0xC6C5C0, 0xB8B2A2, 0x1B1B1D, 0xD8402E, 0xC4BFB2, Side::One,
     Side::One},
    {"nupogodi", "НУ, ПОГОДИ!", Case::Wide, 0x2F9A72, 0xC6C5C0, 0x2F9A72, 0xC23A3A, 0x2F6A50, 0x2F9A72, Side::Two,
     Side::Two},
    {"ehockey", "ХОККЕЙ", Case::Wide, 0x3A3A42, 0xC6C5C0, 0x8E9294, 0xC23A3A, 0x1B1B1D, 0x3A3A42, Side::Two, Side::Two},
    {"okhota", "ОХОТА", Case::Wide, 0x2FA878, 0xC6C5C0, 0x2FA878, 0xC23A3A, 0x2FA878, 0x2FA878, Side::Two, Side::Two},
    {"biathlon", "БИАТЛОН", Case::Wide, 0x2A3A66, 0xC6C5C0, 0xB5222B, 0x2A3A8C, 0xC8202E, 0x2A3A66, Side::Two,
     Side::Two},
    {"vfutbol", "ВЕСЁЛЫЕ ФУТБОЛИСТЫ", Case::Wide, 0xB9B49E, 0xC6C5C0, 0xB9B49E, 0xC2305A, 0xC8202E, 0xB9B49E, Side::Two,
     Side::Two},
    {"krybolov", "КОТ-РЫБОЛОВ", Case::Wide, 0xB9B49E, 0xC6C5C0, 0xB9B49E, 0x2F62A8, 0xC8202E, 0xB9B49E, Side::Two,
     Side::Two},
    {"kvakazad", "КВАКА-ЗАДАВАКА", Case::Wide, 0xB9B49E, 0xC6C5C0, 0xB9B49E, 0xC23A3A, 0xE5762A, 0xB9B49E, Side::Two,
     Side::Two},
    {"atakaast", "АТАКА АСТЕРОИДОВ", Case::Wide, 0xD9B978, 0xC6C5C0, 0xD9B978, 0xC23A3A, 0xE5803A, 0xD9B978, Side::Two,
     Side::Two},
    {"auslalom", "АВТОСЛАЛОМ", Case::Wide, 0xB9B49E, 0xC6C5C0, 0xB9B49E, 0xC8202E, 0xC8202E, 0xB9B49E, Side::Two,
     Side::Two},
    {"vesarif", "ВЕСЁЛАЯ АРИФМЕТИКА", Case::Wide, 0xC4BFB2, 0xC6C5C0, 0xB8B2A2, 0xC23A3A, 0xC8202E, 0xC4BFB2, Side::Two,
     Side::Two},
    {"trthuball", "THUNDER BALL", Case::Tronica, 0x4A3014, 0xE6D6B2, 0x4A3014, 0x1B1B1D, 0xE8402A, 0x4A3014, Side::One,
     Side::One},
    {"trsgkeep", "SUPER GOAL KEEPER", Case::Tronica, 0x4C7A22, 0xE6D6B2, 0x4C7A22, 0x1B1B1D, 0xE8402A, 0x4C7A22,
     Side::Two, Side::Two},
    {"trspacmis", "SPACE MISSION", Case::Tronica, 0x86C22A, 0xE6D6B2, 0x86C22A, 0x1B1B1D, 0xE8402A, 0x86C22A, Side::One,
     Side::One},
    {"trspider", "SPIDER", Case::Tronica, 0x2A7A2A, 0xE6D6B2, 0x2A7A2A, 0x1B1B1D, 0xE8402A, 0x2A7A2A, Side::One,
     Side::One},
    {"trspacadv", "SPACE ADVENTURE", Case::Tronica, 0x5C8CE0, 0xE6D6B2, 0x5C8CE0, 0x1B1B1D, 0xE8402A, 0x5C8CE0,
     Side::Two, Side::One},
    {"trdivadv", "DIVER'S ADVENTURE", Case::Tronica, 0x1F8FD0, 0xE6D6B2, 0x1F8FD0, 0x1B1B1D, 0xE8402A, 0x1F8FD0,
     Side::One, Side::Two},
    {"kdribble", "DOUBLE DRIBBLE", Case::Konami, 0xF2D400, 0x6A3A2A, 0x6A3A2A, 0xF2F2F2, 0xF2D400, 0xB8B8B8, Side::One,
     Side::One},
    {"kcontra", "CONTRA", Case::Konami, 0x1FA01F, 0x20201C, 0x20201C, 0xF2F2F2, 0x1FA01F, 0xB8B8B8, Side::One,
     Side::One},
    {"ktopgun", "TOP GUN", Case::Konami, 0xBDBEBC, 0x4A4E86, 0x4A4E86, 0xF2F2F2, 0xBDBEBC, 0xB8B8B8, Side::One,
     Side::One},
    {"kgradius", "GRADIUS", Case::Konami, 0xBDBEBC, 0x16202E, 0x16202E, 0xF2F2F2, 0xBDBEBC, 0xB8B8B8, Side::One,
     Side::One},
    {"ktmnt", "TURTLES", Case::Konami, 0x1FA01F, 0x1F4FA8, 0x1F4FA8, 0xF2F2F2, 0x1FA01F, 0xB8B8B8, Side::One,
     Side::One},
    {"kskatedie", "SKATE OR DIE", Case::Konami, 0xF2D400, 0x2A2A26, 0x2A2A26, 0xF2F2F2, 0xF2D400, 0xB8B8B8, Side::One,
     Side::One},
    {"kbilly", "BAYOU BILLY", Case::Konami, 0x1FA01F, 0xB5882A, 0xB5882A, 0xF2F2F2, 0x1FA01F, 0xB8B8B8, Side::One,
     Side::One},
    {"kbottom9", "BOTTOM OF THE NINTH", Case::Konami, 0xF2D400, 0x7FA83A, 0x7FA83A, 0xF2F2F2, 0xF2D400, 0xB8B8B8,
     Side::One, Side::One},
    {"kloneran", "THE LONE RANGER", Case::Konami, 0xA8A9A9, 0x22305E, 0x22305E, 0xF2F2F2, 0xA8A9A9, 0xB8B8B8, Side::One,
     Side::One},
    {"knascar", "NASCAR", Case::Konami, 0xD0202E, 0xA83A38, 0xA83A38, 0xF2F2F2, 0xD0202E, 0xB8B8B8, Side::One,
     Side::One},
    {"kchqflag", "CHEQUERED FLAG", Case::Konami, 0xD0202E, 0x3A4A72, 0x3A4A72, 0xF2F2F2, 0xD0202E, 0xB8B8B8, Side::One,
     Side::One},
    {"kblades", "BLADES OF STEEL", Case::Konami, 0xD0202E, 0x4A72B5, 0x4A72B5, 0xF2F2F2, 0xD0202E, 0xB8B8B8, Side::One,
     Side::One},
    {"knfl", "NFL FOOTBALL", Case::Konami, 0xA8A9A9, 0x26262A, 0x26262A, 0xF2F2F2, 0xA8A9A9, 0xB8B8B8, Side::One,
     Side::One},
    {"ktmnt3", "TURTLES 3", Case::Konami, 0x0E4A1A, 0x5A3A22, 0x5A3A22, 0xF2F2F2, 0x0E4A1A, 0xB8B8B8, Side::One,
     Side::One},
    {"ktmntbb", "TURTLES BASKETBALL", Case::Konami, 0x0E4A12, 0xC9A272, 0xC9A272, 0xF2F2F2, 0x0E4A12, 0xB8B8B8,
     Side::One, Side::One},
    {"kbucky", "BUCKY O'HARE", Case::Konami, 0x1FA0CC, 0x1E2C6A, 0x1E2C6A, 0xF2F2F2, 0x1FA0CC, 0xB8B8B8, Side::One,
     Side::One},
    {"kgarfld", "GARFIELD", Case::Konami, 0xF7A60E, 0x2A4FB8, 0x2A4FB8, 0xF2F2F2, 0xF7A60E, 0xB8B8B8, Side::One,
     Side::One},
    {"tgaunt", "GAUNTLET", Case::Tiger, 0xE9EBEC, 0x7A2A1E, 0x7A2A1E, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tddragon", "DOUBLE DRAGON", Case::Tiger, 0xE9EBEC, 0xA8342A, 0xA8342A, 0xF2F2F2, 0xE8D21E, 0x4A2A7A, Side::Cross,
     Side::Bars},
    {"tsimquest", "SIMON'S QUEST", Case::Tiger, 0xE9EBEC, 0x3A3A6A, 0x3A3A6A, 0xF2F2F2, 0xE8D21E, 0x8A9A2A, Side::Cross,
     Side::Bars},
    {"tkarnov", "KARNOV", Case::Tiger, 0xE9EBEC, 0xB5622A, 0xB5622A, 0xF2F2F2, 0xF07A3A, 0x2F7FD0, Side::Cross,
     Side::Bars},
    {"tvindictr", "VINDICATORS", Case::Tiger, 0xE9EBEC, 0x1A4A7A, 0x1A4A7A, 0xF2F2F2, 0xE04A3A, 0x8A8A8E, Side::Cross,
     Side::Bars},
    {"tgaiden", "NINJA GAIDEN", Case::Tiger, 0xE9EBEC, 0x3A6A9A, 0x3A6A9A, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tddragon2", "DOUBLE DRAGON II", Case::Tiger, 0xE9EBEC, 0x6A3A7A, 0x6A3A7A, 0xF2F2F2, 0xE8D21E, 0xC8202E,
     Side::Cross, Side::Bars},
    {"tbatman", "BATMAN", Case::Tiger, 0xE9EBEC, 0x1C1E2A, 0x1C1E2A, 0xF2F2F2, 0xE8D21E, 0x17181A, Side::Cross,
     Side::Bars},
    {"tsharr2", "SPACE HARRIER II", Case::Tiger, 0xE9EBEC, 0x7A9AA8, 0x7A9AA8, 0xF2F2F2, 0x6AC8E8, 0x1F4A7A,
     Side::Cross, Side::One},
    {"tstrider", "STRIDER", Case::Tiger, 0xE9EBEC, 0x4A5A6A, 0x4A5A6A, 0xF2F2F2, 0x3A62C8, 0xE8923A, Side::Cross,
     Side::Bars},
    {"tgoldnaxe", "GOLDEN AXE", Case::Tiger, 0xE9EBEC, 0x2A2A4A, 0x2A2A4A, 0xF2F2F2, 0xE8D21E, 0xE0507A, Side::Cross,
     Side::Bars},
    {"trobocop2", "ROBOCOP 2", Case::Tiger, 0xE9EBEC, 0x2A4A72, 0x2A4A72, 0xF2F2F2, 0xC8202E, 0x1F4AA0, Side::Cross,
     Side::Bars},
    {"taltbeast", "ALTERED BEAST", Case::Tiger, 0xE9EBEC, 0x3A6A9A, 0x3A6A9A, 0xF2F2F2, 0x3A62C8, 0xE8923A, Side::Cross,
     Side::Bars},
    {"tmegaman3", "MEGA MAN 3", Case::Tiger, 0xE9EBEC, 0x5A5A9A, 0x5A5A9A, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tsf2010", "STREET FIGHTER 2010", Case::Tiger, 0xE9EBEC, 0x7A3A6A, 0x7A3A6A, 0xF2F2F2, 0xF07A3A, 0x2F7FD0,
     Side::Cross, Side::Bars},
    {"tswampt", "SWAMP THING", Case::Tiger, 0xE9EBEC, 0x1F5A2A, 0x1F5A2A, 0xF2F2F2, 0xE8D21E, 0x1F8A4A, Side::Cross,
     Side::Bars},
    {"tspidman", "SPIDER-MAN", Case::Tiger, 0xE9EBEC, 0x3A2A4A, 0x3A2A4A, 0xF2F2F2, 0xE04A5A, 0x5A2A7A, Side::Cross,
     Side::Bars},
    {"txmen", "X-MEN", Case::Tiger, 0xE9EBEC, 0x3A8A9A, 0x3A8A9A, 0xF2F2F2, 0xE8D21E, 0x1F3A7A, Side::Cross,
     Side::Bars},
    {"tddragon3", "DOUBLE DRAGON 3", Case::Tiger, 0xE9EBEC, 0x5A4A7A, 0x5A4A7A, 0xF2F2F2, 0xE8D21E, 0x4A2A7A,
     Side::Cross, Side::Bars},
    {"tflash", "THE FLASH", Case::Tiger, 0xE9EBEC, 0xD8D8D4, 0xD8D8D4, 0x1B1B1D, 0xE8D21E, 0xE0305A, Side::Cross,
     Side::One},
    {"trobhood", "ROBIN HOOD", Case::Tiger, 0xE9EBEC, 0x1F7A6A, 0x1F7A6A, 0xF2F2F2, 0xE04A4A, 0x6AB84A, Side::Cross,
     Side::Bars},
    {"tpitfight", "PIT-FIGHTER", Case::Tiger, 0xE9EBEC, 0x4A6A5A, 0x4A6A5A, 0xF2F2F2, 0xC8202E, 0x17181A, Side::Cross,
     Side::Bars},
    {"trockteer", "THE ROCKETEER", Case::Tiger, 0xE9EBEC, 0x1A7A72, 0x1A7A72, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tmchammer", "MC HAMMER", Case::Tiger, 0xE9EBEC, 0x6A6AA0, 0x6A6AA0, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tbtoads", "BATTLETOADS", Case::Tiger, 0xE9EBEC, 0x2A2A3A, 0x2A2A3A, 0xF2F2F2, 0xE8D21E, 0x4A2A7A, Side::Cross,
     Side::Bars},
    {"thook", "HOOK", Case::Tiger, 0xE9EBEC, 0x2A6AA8, 0x2A6AA8, 0xF2F2F2, 0xE04A3A, 0x2F7FD0, Side::Cross, Side::Bars},
    {"tbttf", "BACK TO THE FUTURE", Case::Tiger, 0xE9EBEC, 0x5AA8D8, 0x5AA8D8, 0xF2F2F2, 0xC8202E, 0x1F4AA0,
     Side::Cross, Side::Bars},
    {"taddams", "THE ADDAMS FAMILY", Case::Tiger, 0xE9EBEC, 0x8A8AB8, 0x8A8AB8, 0xF2F2F2, 0xE8D21E, 0x2A2A6A,
     Side::Cross, Side::Bars},
    {"thalone", "HOME ALONE", Case::Tiger, 0xE9EBEC, 0x1F3A5A, 0x1F3A5A, 0xF2F2F2, 0xE8D21E, 0x1E2A6A, Side::Cross,
     Side::Bars},
    {"tgaiden3", "NINJA GAIDEN III", Case::Tiger, 0xE9EBEC, 0xB56A3A, 0xB56A3A, 0xF2F2F2, 0xE8D21E, 0xC8202E,
     Side::Cross, Side::Bars},
    {"txmenpx", "X-MEN: PROJECT X", Case::Tiger, 0xE9EBEC, 0x6A4AA8, 0x6A4AA8, 0xF2F2F2, 0x3A82E0, 0xC8202E,
     Side::Cross, Side::Bars},
    {"thalone2", "HOME ALONE 2", Case::Tiger, 0xE9EBEC, 0x2A3A52, 0x2A3A52, 0xF2F2F2, 0x7AD0F0, 0x2F7FD0, Side::Cross,
     Side::Bars},
    {"tsonic", "SONIC THE HEDGEHOG", Case::Tiger, 0xE9EBEC, 0xD8B88A, 0xD8B88A, 0x1B1B1D, 0xE8D21E, 0x1F3A8A,
     Side::Cross, Side::One},
    {"trobocop3", "ROBOCOP 3", Case::Tiger, 0xE9EBEC, 0x8A3A2A, 0x8A3A2A, 0xF2F2F2, 0xE8D21E, 0x1F4AA0, Side::Cross,
     Side::Bars},
    {"tdummies", "CRASH DUMMIES", Case::Tiger, 0xE9EBEC, 0xC8401E, 0xC8401E, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tsfight2", "STREET FIGHTER II", Case::Tiger, 0xE9EBEC, 0x2A5A8A, 0x2A5A8A, 0xF2F2F2, 0xE8D21E, 0xC8202E,
     Side::Cross, Side::Bars},
    {"twworld", "WAYNE'S WORLD", Case::Tiger, 0xE9EBEC, 0xE060B0, 0xE060B0, 0xF2F2F2, 0xE8D21E, 0xE0407A, Side::Cross,
     Side::Bars},
    {"tjpark", "JURASSIC PARK", Case::Tiger, 0x17181A, 0x4A4A2A, 0x4A4A2A, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tsonic2", "SONIC THE HEDGEHOG 2", Case::Tiger, 0xE9EBEC, 0x4AA0D0, 0x4AA0D0, 0xF2F2F2, 0xE8D21E, 0x1F3A8A,
     Side::Cross, Side::One},
    {"tsddragon", "SUPER DOUBLE DRAGON", Case::Tiger, 0xE9EBEC, 0x4A3A8A, 0x4A3A8A, 0xF2F2F2, 0xE0305A, 0x5A2A7A,
     Side::Cross, Side::Bars},
    {"tdennis", "DENNIS THE MENACE", Case::Tiger, 0xE9EBEC, 0x5AA8C8, 0x5AA8C8, 0xF2F2F2, 0xE8D21E, 0xC8202E,
     Side::Cross, Side::Bars},
    {"ttransf2", "TRANSFORMERS", Case::Tiger, 0x17181A, 0x5A3A2A, 0x5A3A2A, 0xF2F2F2, 0xE04A5A, 0x5A3A8A, Side::Cross,
     Side::Bars},
    {"topaliens", "OPERATION: ALIENS", Case::Tiger, 0xE9EBEC, 0x6A2A22, 0x6A2A22, 0xF2F2F2, 0xE8D21E, 0xC8202E,
     Side::Cross, Side::Bars},
    {"tmkombat", "MORTAL KOMBAT", Case::Tiger, 0x17181A, 0x5A1E1A, 0x5A1E1A, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tshadow", "THE SHADOW", Case::Tiger, 0xE9EBEC, 0x2A2A3A, 0x2A2A3A, 0xF2F2F2, 0x5AE08A, 0x3A72C8, Side::Cross,
     Side::Bars},
    {"tskelwarr", "SKELETON WARRIORS", Case::Tiger, 0xE9EBEC, 0x5A4A8A, 0x5A4A8A, 0xF2F2F2, 0xC8202E, 0x17181A,
     Side::Cross, Side::Bars},
    {"tbatfor", "BATMAN FOREVER", Case::Tiger, 0x17181A, 0x1A5A4A, 0x1A5A4A, 0xF2F2F2, 0xA8A8E8, 0x7A7AC8, Side::Cross,
     Side::Bars},
    {"tjdredd", "JUDGE DREDD", Case::Tiger, 0x17181A, 0x3A3A2A, 0x3A3A2A, 0xF2F2F2, 0xE8D21E, 0xC8202E, Side::Cross,
     Side::Bars},
    {"tapollo13", "APOLLO 13", Case::Tiger, 0xE9EBEC, 0x1A2230, 0x1A2230, 0xF2F2F2, 0xC8202E, 0x1F3A8A, Side::Cross,
     Side::Bars},
    {"tgoldeye", "GOLDENEYE", Case::Tiger, 0x17181A, 0x7A2A1A, 0x7A2A1A, 0xF2F2F2, 0xE0B81E, 0xD8305A, Side::Cross,
     Side::Bars},
    {"tkazaam", "KAZAAM", Case::Tiger, 0xE9EBEC, 0x5A4A6A, 0x5A4A6A, 0xF2F2F2, 0x9A3AC8, 0xB8E01E, Side::Cross,
     Side::Bars},
    {"tsjam", "SPACE JAM", Case::Tiger, 0xE9EBEC, 0x8A2A4A, 0x8A2A4A, 0xF2F2F2, 0xE8D21E, 0x1F8A4A, Side::Cross,
     Side::Bars},
    {"tinday", "INDEPENDENCE DAY", Case::Tiger, 0x17181A, 0x1F5A5A, 0x1F5A5A, 0xF2F2F2, 0xE0302A, 0x1F2A9A, Side::Cross,
     Side::Bars},
    {"tbatmana", "BATMAN", Case::TigerSquare, 0x2F8FE0, 0x6A5AC0, 0x5A2A8A, 0xF2F2F2, 0xE8D21E, 0x8A6AE0, Side::Bars,
     Side::One},
    {"tmigmax", "MIGHTY MAX", Case::TigerSquare, 0x2A6AB0, 0xC8702A, 0xF0C83A, 0xF2F2F2, 0xF0B81E, 0xF07A1E, Side::Bars,
     Side::Bars},
    {"tgargnf", "GARGOYLES", Case::TigerSquare, 0x2A2A7A, 0x4A4A5A, 0xF0C83A, 0xF2F2F2, 0xE8402A, 0x17181A, Side::Bars,
     Side::Bars},
    {"tsuperman", "SUPERMAN", Case::TigerSquare, 0x1F6AA8, 0x3A7AB8, 0xF0D85A, 0xF2F2F2, 0xD8202A, 0xF0C81E, Side::Bars,
     Side::Bars},
};

constexpr std::uint32_t kGrey = 0xB4B6B8;
constexpr std::uint32_t kDark = 0x141516;

// Draws on a case of the given proportions (its width by its height), so that what is round comes out round.
class Front {
public:
  Front(const Look& look, float across) : look_(look), across_(across) {}

  void shape(BezelShape::Kind kind, float x0, float y0, float x1, float y1, std::uint32_t colour = 0) {
    shapes.push_back({x0, y0, x1, y1, kind, colour});
  }
  void plate(float x0, float y0, float x1, float y1, std::uint32_t colour) {
    shape(BezelShape::Plate, x0, y0, x1, y1, colour);
  }
  // A shape round a middle, its size in heights of the case.
  void at(BezelShape::Kind kind, float x, float y, float width, float height, std::uint32_t colour) {
    const float half = width / across_ / 2;
    shape(kind, x - half, y - height / 2, x + half, y + height / 2, colour);
  }
  void round(float x, float y, float size) {
    at(BezelShape::RoundButton, x, y, size * 1.28f, size * 1.28f, look_.disc);
    at(BezelShape::RoundButton, x, y, size, size, look_.button);
  }
  // The small buttons: game A, game B, time.
  void pills(float x, float y, float dx, float dy, float width, std::uint32_t colour = kGrey) {
    for (int i = 0; i < 3; ++i) {
      const auto n = static_cast<float>(i);
      at(BezelShape::Pill, x + n * dx, y + n * dy, width, width * 0.55f, colour);
    }
  }
  // What one thumb has, round (x, y); `size` is a button's.
  void controls(Side side, float x, float y, float size) {
    switch (side) {
    case Side::None:
      break;
    case Side::One:
      round(x, y, size);
      break;
    case Side::Two:
      round(x, y - size * 0.72f, size * 0.95f);
      round(x, y + size * 0.72f, size * 0.95f);
      break;
    case Side::Pad: {
      const float step = size * 0.78f;
      for (const auto& [dx, dy] : {std::pair{0.0f, -step}, {0.0f, step}, {-step, 0.0f}, {step, 0.0f}}) {
        at(BezelShape::RoundButton, x + dx / across_, y + dy, size * 0.78f, size * 0.78f, look_.button);
      }
      break;
    }
    case Side::Cross:
      at(BezelShape::Plate, x, y, size * 0.5f, size * 1.5f, look_.button);
      at(BezelShape::Plate, x, y, size * 1.5f, size * 0.5f, look_.button);
      break;
    case Side::Bars:
      at(BezelShape::Pill, x, y - size * 0.34f, size * 1.15f, size * 0.38f, look_.button);
      at(BezelShape::Pill, x, y + size * 0.34f, size * 1.15f, size * 0.38f, look_.button);
      break;
    case Side::Tall:
      at(BezelShape::Plate, x, y, size * 0.6f, size * 1.5f, look_.button);
      break;
    case Side::Flat:
      at(BezelShape::Plate, x, y, size * 1.5f, size * 0.6f, look_.button);
      break;
    }
  }
  void title(float x, float y, float size, BezelLabel::Style style = BezelLabel::MonitorLogo) {
    // (The narrow capitals have no Russian ones.)
    const bool latin = std::ranges::none_of(std::string_view(look_.title), [](char c) { return (c & 0x80) != 0; });
    labels.push_back(
        {look_.title, x, y, latin ? size : size * 0.72f, look_.ink, latin ? style : BezelLabel::Plate, true});
  }

  // Our name, where the maker's or the series' is on the real one.
  void maker(float x, float y, float size, std::uint32_t colour) {
    labels.push_back({"VITRINE", x, y, size, colour, BezelLabel::TvLogo, true});
  }

  std::vector<BezelShape> shapes;
  std::vector<BezelLabel> labels;

private:
  const Look& look_;
  float across_;
};

struct Made {
  BezelModel model;
  Front front;
};

[[nodiscard]] Made make(const Look& k) {
  // The case: its proportions, where the picture is on it, and its corners
  struct Body {
    float across, x0, y0, x1, y1, radius;
  };
  static constexpr Body kBodies[] = {
      {1.485f, 0.279f, 0.232f, 0.721f, 0.668f, 0.02f}, // Silver
      {1.683f, 0.257f, 0.235f, 0.743f, 0.768f, 0.02f}, // Wide
      {1.653f, 0.264f, 0.246f, 0.740f, 0.760f, 0.02f}, // NewWide
      {2.341f, 0.275f, 0.172f, 0.725f, 0.822f, 0.03f}, // Crystal
      {1.828f, 0.190f, 0.218f, 0.810f, 0.546f, 0.47f}, // MicroVs
      {1.035f, 0.270f, 0.172f, 0.735f, 0.807f, 0.02f}, // Folding
      {1.440f, 0.090f, 0.170f, 0.910f, 0.560f, 0.02f}, // Book
      {0.703f, 0.245f, 0.305f, 0.755f, 0.497f, 0.02f}, // Panorama
      {0.476f, 0.205f, 0.210f, 0.795f, 0.695f, 0.01f}, // SuperColor
      {1.525f, 0.245f, 0.166f, 0.765f, 0.730f, 0.06f}, // Tronica
      {0.609f, 0.270f, 0.118f, 0.730f, 0.320f, 0.10f}, // Konami
      {1.185f, 0.305f, 0.220f, 0.700f, 0.562f, 0.13f}, // Tiger
      {1.221f, 0.305f, 0.283f, 0.705f, 0.637f, 0.16f}, // TigerSquare
  };
  const Body& b = kBodies[static_cast<std::size_t>(k.shape)];
  const float w = b.x1 - b.x0;
  const float h = b.y1 - b.y0;
  Front f(k, b.across);
  // A frame round the picture, this much wider than it
  const auto frame = [&](float x, float y, std::uint32_t colour) {
    f.plate(b.x0 - x, b.y0 - y, b.x1 + x, b.y1 + y, colour);
  };
  switch (k.shape) {
  case Case::Silver:
    f.plate(0.030f, 0.045f, 0.970f, 0.955f, k.face);
    f.shape(BezelShape::Raised, 0.205f, 0.080f, 0.795f, 0.815f, k.face);
    frame(0.017f, 0.027f, k.ring);
    f.controls(k.left, 0.130f, k.left == Side::Two ? 0.755f : 0.715f, 0.120f);
    f.controls(k.right, 0.870f, k.right == Side::Two ? 0.755f : 0.715f, 0.120f);
    f.pills(0.515f, 0.865f, 0.107f, 0, 0.115f, k.rim);
    f.pills(0.515f, 0.865f, 0.107f, 0, 0.085f);
    // Long ones are smaller, to stay between the panel and the plate's edge.
    f.title(0.880f, 0.150f, std::min(0.034f, 0.170f / static_cast<float>(std::string_view(k.title).size())),
            BezelLabel::Plate);
    f.maker(0.118f, 0.150f, 0.026f, k.ink);
    break;
  case Case::Wide:
    f.plate(0.022f, 0.055f, 0.978f, 0.945f, k.face);
    f.shape(BezelShape::Raised, 0.200f, 0.095f, 0.800f, 0.890f, k.face);
    frame(0.014f, 0.024f, k.ring);
    f.controls(k.left, 0.120f, k.left == Side::Two ? 0.755f : 0.700f, 0.115f);
    f.controls(k.right, 0.880f, k.right == Side::Two ? 0.755f : 0.700f, 0.115f);
    f.pills(0.865f, 0.150f, 0, 0.112f, 0.092f, k.rim);
    f.pills(0.865f, 0.150f, 0, 0.112f, 0.072f);
    f.title(0.500f, 0.165f, 0.036f);
    f.maker(0.111f, 0.160f, 0.028f, k.ink);
    break;
  case Case::NewWide:
    f.plate(0.013f, 0.045f, 0.987f, 0.955f, k.face);
    f.shape(BezelShape::Raised, 0.205f, 0.105f, 0.795f, 0.875f, k.ring);
    frame(0.008f, 0.013f, kDark);
    f.controls(k.left, 0.115f, k.left == Side::Two ? 0.755f : 0.725f, 0.120f);
    f.controls(k.right, 0.882f, k.right == Side::Two ? 0.755f : 0.725f, 0.120f);
    f.pills(0.865f, 0.135f, 0, 0.115f, 0.092f, 0xF2F2F0);
    f.pills(0.865f, 0.135f, 0, 0.115f, 0.072f);
    f.title(0.500f, 0.175f, 0.036f);
    f.maker(0.500f, 0.822f, 0.030f, 0x6A6C6E);
    break;
  case Case::Crystal:
    f.plate(0.008f, 0.035f, 0.992f, 0.965f, k.face);
    f.plate(0.252f, 0.075f, 0.748f, 0.905f, k.ring);
    frame(0.007f, 0.016f, kDark);
    f.controls(k.left, 0.140f, 0.665f, 0.125f);
    f.controls(k.right, 0.862f, 0.710f, 0.125f);
    for (const float x : {0.112f, 0.168f}) {
      f.at(BezelShape::Socket, x, 0.210f, 0.085f, 0.085f, 0);
      f.at(BezelShape::RoundButton, x, 0.350f, 0.085f, 0.085f, 0x8A8E90);
    }
    f.title(0.500f, 0.118f, 0.036f);
    f.maker(0.500f, 0.868f, 0.032f, kDark);
    break;
  case Case::MicroVs:
    f.plate(0.022f, 0.190f, 0.978f, 0.745f, k.face);
    f.shape(BezelShape::Raised, 0.152f, 0.075f, 0.848f, 0.645f, k.rim);
    frame(0.006f, 0.014f, kDark);
    f.plate(0.022f, 0.728f, 0.978f, 0.745f, kDark);
    f.shape(BezelShape::Raised, 0.375f, 0.625f, 0.625f, 0.850f, k.rim);
    f.pills(0.885f, 0.300f, 0, 0.090f, 0.085f);
    f.title(0.255f, 0.690f, 0.034f);
    f.maker(0.500f, 0.745f, 0.030f, kDark);
    break;
  case Case::Folding: {
    f.plate(0.020f, 0.022f, 0.980f, 0.478f, k.face);
    f.plate(0.020f, 0.505f, 0.980f, 0.975f, k.face);
    f.plate(0.030f, 0.520f, 0.215f, 0.960f, k.ring);
    f.plate(0.790f, 0.520f, 0.970f, 0.960f, k.ring);
    frame(0.008f, 0.010f, kDark);
    f.plate(b.x0 - 0.008f, b.y0 + h * (k.hinge - kBezelHinge / 2), b.x1 + 0.008f,
            b.y0 + h * (k.hinge + kBezelHinge / 2), k.rim);
    for (const float x : {0.235f, 0.765f}) { // the screws
      f.at(BezelShape::Socket, x, 0.090f, 0.026f, 0.026f, 0);
    }
    f.controls(k.left, 0.123f, 0.820f, 0.085f);
    f.controls(k.right, 0.880f, 0.820f, 0.085f);
    f.pills(0.880f, 0.560f, 0, 0.055f, 0.055f, kDark);
    f.at(BezelShape::Pill, 0.5f, 0.092f, 0.300f, 0.062f, 0xD2CEC2);
    f.title(0.500f, 0.092f, 0.024f);
    f.maker(0.500f, 0.905f, 0.022f, k.ink);
    break;
  }
  case Case::Book:
    f.plate(0.014f, 0.022f, 0.490f, 0.978f, k.face);
    f.plate(0.510f, 0.022f, 0.986f, 0.978f, k.face);
    f.plate(0.024f, 0.680f, 0.484f, 0.960f, k.ring);
    f.plate(0.516f, 0.680f, 0.976f, 0.960f, k.ring);
    frame(0.006f, 0.010f, kDark);
    f.plate(b.x0 + w * (k.hinge - kBezelHingeBeside / 2), b.y0 - 0.010f, b.x0 + w * (k.hinge + kBezelHingeBeside / 2),
            b.y1 + 0.010f, k.rim);
    f.controls(k.left, 0.110f, 0.820f, 0.120f);
    f.controls(k.right, 0.895f, 0.820f, 0.120f);
    f.pills(0.590f, 0.755f, 0.055f, 0, 0.055f, kDark);
    f.labels.push_back({k.title, 0.330f, 0.890f, 0.044f, 0xF2F2F0, BezelLabel::MonitorLogo, true});
    f.maker(0.740f, 0.890f, 0.036f, 0xF2F2F0);
    break;
  case Case::Panorama:
    f.plate(0.030f, 0.100f, 0.970f, 0.540f, kDark);
    f.plate(0.190f, 0.190f, 0.810f, 0.515f, k.ring);
    f.shape(BezelShape::Raised, 0.370f, 0.006f, 0.630f, 0.060f, k.rim);
    f.plate(0.060f, 0.535f, 0.940f, 0.990f, k.rim);
    f.plate(0.120f, 0.595f, 0.880f, 0.980f, k.face);
    f.plate(0.140f, 0.625f, 0.860f, 0.790f, kDark);
    f.controls(k.left, 0.250f, 0.710f, 0.082f);
    f.controls(k.right, 0.740f, 0.710f, 0.082f);
    f.plate(0.480f, 0.820f, 0.850f, 0.910f, k.rim);
    f.pills(0.570f, 0.865f, 0.095f, 0, 0.040f);
    f.title(0.495f, 0.768f, 0.013f);
    f.maker(0.500f, 0.611f, 0.011f, kDark);
    break;
  case Case::SuperColor:
    f.plate(0.020f, 0.008f, 0.980f, 0.112f, k.rim);
    f.plate(0.030f, 0.130f, 0.970f, 0.990f, k.face);
    f.shape(BezelShape::Raised, 0.160f, 0.188f, 0.840f, 0.718f, k.ring);
    frame(0.010f, 0.005f, kDark);
    f.shape(BezelShape::Groove, 0.030f, 0.727f, 0.970f, 0.730f);
    f.at(BezelShape::Plate, 0.240f, 0.810f, 0.140f, 0.095f, k.disc);
    f.controls(k.left, 0.240f, 0.810f, 0.070f);
    if (k.right == Side::Tall) {
      f.at(BezelShape::Plate, 0.795f, 0.810f, 0.090f, 0.140f, k.disc);
    }
    f.controls(k.right, 0.795f, 0.810f, 0.070f);
    f.pills(0.460f, 0.937f, 0.130f, 0, 0.048f);
    f.title(0.500f, 0.160f, 0.017f);
    f.maker(0.500f, 0.060f, 0.016f, k.ink);
    break;
  case Case::Tronica:
    f.plate(0.030f, 0.050f, 0.970f, 0.950f, k.face);
    f.shape(BezelShape::Raised, 0.190f, 0.070f, 0.810f, 0.800f, k.face);
    frame(0.014f, 0.022f, k.ring);
    f.controls(k.left, 0.118f, k.left == Side::Two ? 0.640f : 0.755f, 0.120f);
    f.controls(k.right, 0.882f, k.right == Side::Two ? 0.640f : 0.755f, 0.120f);
    f.pills(0.500f, 0.877f, 0.100f, 0, 0.115f, k.rim);
    f.pills(0.500f, 0.877f, 0.100f, 0, 0.088f, 0x26282A);
    f.title(0.500f, 0.112f, 0.030f);
    f.maker(0.110f, 0.150f, 0.022f, k.ink);
    break;
  case Case::Konami:
    f.shape(BezelShape::Taper, 0.120f, 0.0f, 0.880f, 1.0f);
    frame(0.008f, 0.005f, kDark);
    f.shape(BezelShape::Panel, 0.180f, 0.325f, 0.820f, 0.920f);
    f.plate(0.200f, 0.332f, 0.800f, 0.912f, k.face);
    f.at(BezelShape::Pill, 0.500f, 0.373f, 0.300f, 0.024f, k.rim);
    f.pills(0.370f, 0.373f, 0.110f, 0, 0.032f);
    f.at(BezelShape::Socket, 0.700f, 0.373f, 0.014f, 0.014f, 0);
    for (const float x : {0.325f, 0.675f}) {
      f.at(BezelShape::RoundButton, x, 0.495f, 0.142f, 0.142f, kDark);
      f.at(BezelShape::RoundButton, x, 0.495f, 0.132f, 0.132f, k.button);
    }
    f.title(0.500f, 0.800f, 0.030f);
    f.maker(0.500f, 0.640f, 0.022f, k.ink);
    break;
  case Case::Tiger:
    f.shape(BezelShape::Cut, 0.0f, 0.0f, 0.027f, 0.480f);
    f.shape(BezelShape::Cut, 0.973f, 0.0f, 1.0f, 0.480f);
    f.shape(BezelShape::Crest, 0.075f, 0.050f, 0.925f, 0.740f, k.face);
    f.at(BezelShape::RoundButton, 0.160f, 0.768f, 0.260f, 0.260f, k.disc);
    f.at(BezelShape::RoundButton, 0.838f, 0.768f, 0.260f, 0.260f, k.disc);
    f.controls(k.left, 0.160f, 0.768f, 0.130f);
    f.controls(k.right, 0.838f, 0.768f, k.right == Side::Bars ? 0.140f : 0.160f);
    f.shape(BezelShape::Raised, 0.300f, 0.765f, 0.700f, 0.945f, k.rim);
    for (const float y : {0.800f, 0.835f, 0.870f, 0.905f}) {
      f.shape(BezelShape::Groove, 0.370f, y, 0.630f, y + 0.008f);
    }
    for (const float x : {0.362f, 0.435f, 0.508f, 0.581f}) {
      f.at(BezelShape::Pill, x, 0.690f, 0.060f, 0.032f, kGrey);
    }
    f.title(0.500f, 0.140f, 0.058f);
    f.maker(0.395f, 0.620f, 0.022f, k.ink);
    break;
  case Case::TigerSquare:
    for (const float x : {0.0f, 0.860f}) {
      f.plate(x, 0.0f, x + 0.140f, 0.190f, k.ring);
      f.plate(x, 0.810f, x + 0.140f, 1.0f, k.ring);
    }
    f.plate(0.035f, 0.035f, 0.965f, 0.965f, k.rim);
    f.plate(0.060f, 0.075f, 0.940f, 0.825f, k.face);
    f.at(BezelShape::RoundButton, 0.170f, 0.795f, 0.290f, 0.290f, k.disc);
    f.at(BezelShape::RoundButton, 0.840f, 0.795f, 0.290f, 0.290f, k.disc);
    f.controls(k.left, 0.170f, 0.795f, 0.170f);
    f.controls(k.right, 0.840f, 0.795f, k.right == Side::Bars ? 0.170f : 0.200f);
    f.shape(BezelShape::Raised, 0.300f, 0.850f, 0.705f, 0.955f, k.rim);
    for (const float x : {0.350f, 0.430f, 0.510f, 0.590f}) {
      f.at(BezelShape::RoundButton, x, 0.735f, 0.055f, 0.055f, k.button);
    }
    f.title(0.500f, 0.170f, 0.080f);
    f.maker(0.395f, 0.676f, 0.022f, k.ink);
    break;
  }
  // (Its surround is a hair of the front: an LCD lies flat behind it, and throws no light on a wall.)
  BezelModel m{k.id,
               k.title,
               b.x0 / w,
               (1 - b.x1) / w,
               b.y0 / h,
               (1 - b.y1) / h,
               b.x0 - 0.004f,
               b.y0 - 0.004f,
               b.y1 + 0.004f,
               b.radius,
               0.0f,
               k.rim,
               k.ring,
               {},
               {},
               0.0f,
               {BezelTube::Lcd},
               1 - b.x1 - 0.004f};
  m.hinge = k.hinge;
  m.side_by_side = k.shape == Case::Book;
  return {m, std::move(f)};
}

[[nodiscard]] const std::vector<BezelModel>& all() {
  static const std::vector<Made> kMade = [] {
    std::vector<Made> made;
    made.reserve(std::size(kLooks));
    std::ranges::transform(kLooks, std::back_inserter(made), make);
    return made;
  }();
  static const std::vector<BezelModel> kModels = [] {
    std::vector<BezelModel> models;
    for (const Made& made : kMade) {
      models.push_back(made.model);
      models.back().shapes = made.front.shapes;
      models.back().labels = made.front.labels;
    }
    return models;
  }();
  return kModels;
}

} // namespace

std::span<const BezelModel> handheld_bezels() { return all(); }

const BezelModel* handheld_bezel(std::string_view game) {
  const auto& models = all();
  const auto found = std::ranges::find_if(models, [&](const BezelModel& model) { return game == model.id; });
  return found != models.end() ? &*found : nullptr;
}

} // namespace vitrine::frontend
