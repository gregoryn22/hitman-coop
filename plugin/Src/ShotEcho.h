#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "coop/GameEvents.h"

class ZHM5ItemWeapon;
class ZEntityRef;
class ZObjectRef;

// The partner's gunshots, heard and seen here.
//
// When our 47 fires, the game signals pins on the weapon and on the entities it is made of (its
// sound setups, its muzzle flash and smoke): that is what plays the shot's sound and shows its
// flash. Those signals are recorded while the shot is fired (only the top-level ones: a pin the
// weapon's template wires to another fires inside it, and comes again with it), told to the
// partner (a Coop_Shot event, coop::GameEvents::EncodeShot), and signalled again there on the same
// parts of the weapon the stand-in holds. No projectile is fired in the partner's game: what the
// shot hit is our game's to say.
namespace ShotEcho {

using Signal = coop::GameEvents::ShotSignal;

// Which part of the weapon a pin went to (Signal::part).
enum Part : uint8_t {
    Part_Weapon = 0,
    Part_SoundSetup,      // m_SoundSetup (ZHM5WeaponSoundSetupEntity)
    Part_AudioSetup,      // m_AudioSetup (ZWeaponSoundSetupEntity)
    Part_MuzzleFlash,     // m_MuzzleFlashEffect
    Part_MuzzleSmoke,     // m_MuzzleSmokeEffect
    Part_MuzzleFlashGroup,
    Part_MuzzleSmokeGroup,
    Part_Count,
};
static_assert(Part_Count == coop::GameEvents::kShotParts);

// Around the game's FireProjectiles for our own 47's weapon (game thread).
void BeginRecording(ZHM5ItemWeapon* p_Weapon);
std::vector<Signal> EndRecording();

// From the pin hooks, on any thread. True when the signal belongs to the shot being recorded:
// the caller then runs the original inside a Nested scope, so what it sets off (pins the
// weapon's template wires to it) isn't recorded as well.
bool OnPin(bool p_Output, const ZEntityRef& p_Entity, uint32_t p_Pin, const ZObjectRef& p_Data);
struct Nested {
    Nested();
    ~Nested();
    Nested(const Nested&) = delete;
    Nested& operator=(const Nested&) = delete;
};

// Pins on the weapon's parts with a value of a kind that can't be sent (since the last call):
// left out of the shots, logged so the next build can learn them.
uint32_t TakeSkippedValues();

// Signals them on the same parts of p_Weapon. Returns how many went out.
int Replay(ZHM5ItemWeapon* p_Weapon, const std::vector<Signal>& p_Signals);

// "o:1:8a3f02c4 i:2:1c=2:1" for the log.
std::string Describe(const std::vector<Signal>& p_Signals);

} // namespace ShotEcho
