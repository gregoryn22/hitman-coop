#include "ShotEcho.h"

#include "WorldScript.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <Glacier/ZEntity.h>
#include <Glacier/ZItem.h>
#include <Glacier/ZObject.h>

namespace {
    // The parts of the weapon being fired (their entities), while a shot is recorded. Read by the
    // pin hooks on any thread; written by the game thread around FireProjectiles.
    std::atomic<bool> g_Recording = false;
    std::array<std::atomic<const void*>, ShotEcho::Part_Count> g_Parts {};
    std::mutex g_Mutex;
    std::vector<ShotEcho::Signal> g_Signals;
    std::atomic<uint32_t> g_SkippedValues = 0;
    // Inside a recorded signal's original: what it sets off comes with it, so isn't recorded.
    thread_local int t_Nested = 0;

    ZEntityRef PartRef(ZHM5ItemWeapon* p_Weapon, uint8_t p_Part) {
        ZEntityRef s_Ref;

        if (!p_Weapon)
            return s_Ref;

        switch (p_Part) {
            case ShotEcho::Part_Weapon: p_Weapon->GetID(s_Ref); break;
            case ShotEcho::Part_SoundSetup: s_Ref = p_Weapon->m_SoundSetup.m_entityRef; break;
            case ShotEcho::Part_AudioSetup: s_Ref = p_Weapon->m_AudioSetup.m_entityRef; break;
            case ShotEcho::Part_MuzzleFlash: s_Ref = p_Weapon->m_MuzzleFlashEffect.m_entityRef; break;
            case ShotEcho::Part_MuzzleSmoke: s_Ref = p_Weapon->m_MuzzleSmokeEffect.m_entityRef; break;
            case ShotEcho::Part_MuzzleFlashGroup: s_Ref = p_Weapon->m_MuzzleFlashEffectGroup.m_entityRef; break;
            case ShotEcho::Part_MuzzleSmokeGroup: s_Ref = p_Weapon->m_MuzzleSmokeEffectGroup.m_entityRef; break;
            default: break;
        }

        return s_Ref;
    }

    // What the game signals on a firing weapon (3.300, seen in the shots game test): OnFireProjectiles,
    // OnFireProjectilesLocal and PlayerAllShots, all outputs of the weapon itself.
    // PlayerAllShots is the game's own "the player fired" (its stats and what its AI makes of the
    // player): the partner's shot isn't ours, so it isn't played. OnFireProjectilesLocal is the
    // shot as its shooter sees it; on the stand-in it is a shot someone else fired, which is what
    // OnFireProjectilesRemote is for.
    constexpr uint32_t kPlayerAllShots = 0x2b18e8d4;
    constexpr uint32_t kOnFireProjectilesLocal = 0xe072b47f;
    constexpr uint32_t kOnFireProjectilesRemote = 0x34b6dd69;
}

namespace ShotEcho {

void BeginRecording(ZHM5ItemWeapon* p_Weapon) {
    if (!p_Weapon)
        return;

    {
        std::lock_guard s_Lock(g_Mutex);
        g_Signals.clear();
    }

    for (uint8_t i = 0; i < Part_Count; ++i)
        g_Parts[i] = PartRef(p_Weapon, i).GetEntity();

    g_Recording = true;
}

std::vector<Signal> EndRecording() {
    g_Recording = false;

    for (auto& s_Part : g_Parts)
        s_Part = nullptr;

    std::lock_guard s_Lock(g_Mutex);
    return std::exchange(g_Signals, {});
}

bool OnPin(bool p_Output, const ZEntityRef& p_Entity, uint32_t p_Pin, const ZObjectRef& p_Data) {
    if (!g_Recording || t_Nested > 0)
        return false;

    const void* s_Entity = p_Entity.GetEntity();

    if (!s_Entity)
        return false;

    uint8_t s_Part = Part_Count;

    for (uint8_t i = 0; i < Part_Count; ++i) {
        if (g_Parts[i] == s_Entity) {
            s_Part = i;
            break;
        }
    }

    if (s_Part == Part_Count)
        return false;

    Signal s_Signal { p_Output, s_Part, p_Pin, 0, 0 };

    if (!p_Data.IsEmpty()) {
        const auto* s_Type = p_Data.GetTypeID() ? p_Data.GetTypeID()->GetTypeInfo() : nullptr;
        const WorldScript::ValueKind s_Kind = WorldScript::KindOf(s_Type ? s_Type->pszTypeName : nullptr);

        // A value of a kind that can't be sent: the shot goes without this pin (its other pins
        // still play). The nested scope is kept, so what it sets off isn't recorded instead.
        if (s_Kind == WorldScript::Value_None || s_Kind == WorldScript::Value_Other || !p_Data.GetData()) {
            ++g_SkippedValues;
            return true;
        }

        s_Signal.kind = s_Kind;

        if (s_Kind == WorldScript::Value_Bool)
            s_Signal.bits = *static_cast<const uint8_t*>(p_Data.GetData()) ? 1 : 0;
        else
            std::memcpy(&s_Signal.bits, p_Data.GetData(), sizeof(s_Signal.bits));
    }

    std::lock_guard s_Lock(g_Mutex);

    if (g_Signals.size() < coop::GameEvents::kMaxShotSignals)
        g_Signals.push_back(s_Signal);

    return true;
}

Nested::Nested() { ++t_Nested; }
Nested::~Nested() { --t_Nested; }

uint32_t TakeSkippedValues() {
    return g_SkippedValues.exchange(0);
}

int Replay(ZHM5ItemWeapon* p_Weapon, const std::vector<Signal>& p_Signals) {
    int s_Sent = 0;

    for (const Signal& s : p_Signals) {
        if (s.pin == kPlayerAllShots)
            continue;

        const ZEntityRef s_Ref = PartRef(p_Weapon, s.part);

        if (!s_Ref)
            continue;

        const uint32_t s_Pin = s.pin == kOnFireProjectilesLocal ? kOnFireProjectilesRemote : s.pin;

        ZObjectRef s_Data;
        float s_Float = 0.f;
        std::memcpy(&s_Float, &s.bits, sizeof(s_Float));

        switch (s.kind) {
            case WorldScript::Value_Int32: s_Data = ZVariant<int32>(static_cast<int32>(s.bits)); break;
            case WorldScript::Value_Bool: s_Data = ZVariant<bool>(s.bits != 0); break;
            case WorldScript::Value_Float: s_Data = ZVariant<float32>(s_Float); break;
            case WorldScript::Value_UInt32: s_Data = ZVariant<uint32>(s.bits); break;
            default: break;
        }

        if (s.output)
            s_Ref.SignalOutputPin(s_Pin, s_Data);
        else
            s_Ref.SignalInputPin(s_Pin, s_Data);

        ++s_Sent;
    }

    return s_Sent;
}

std::string Describe(const std::vector<Signal>& p_Signals) {
    std::string s_Out;
    char s_Field[48];

    for (const Signal& s : p_Signals) {
        if (s.kind)
            std::snprintf(s_Field, sizeof(s_Field), "%s%c:%u:%08x=%d:%x", s_Out.empty() ? "" : " ", s.output ? 'o' : 'i', s.part, s.pin, s.kind, s.bits);
        else
            std::snprintf(s_Field, sizeof(s_Field), "%s%c:%u:%08x", s_Out.empty() ? "" : " ", s.output ? 'o' : 'i', s.part, s.pin);

        s_Out += s_Field;
    }

    return s_Out.empty() ? "none" : s_Out;
}

} // namespace ShotEcho
