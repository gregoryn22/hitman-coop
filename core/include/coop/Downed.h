#pragma once

#include <algorithm>

// Downed and revived: in a mission together, the hit that would have killed our 47 puts him down
// instead (the game is kept from ending the mission), while the partner is still up. The partner
// revives him by standing next to him for a few seconds; nobody does in time, and he gets up beside
// the partner. Only once both are down does a death end the mission, as it always did.
//
// What the game does about it (its health, its invincibility, the input) is the mod's; this is the
// when, kept apart so it can be tested.
namespace coop {

struct DownedConfig {
    float downAt = 0.25f;    // health (a fraction of the most) at or below which our 47 goes down
    double bleedOut = 60.0;  // down this long without a revive: up again, beside the partner
    float getUpWith = 0.5f;  // health (a fraction) after a revive or a bleed-out
};

class Downed {
public:
    enum class Act {
        None,
        GoDown,   // our 47 is down now: keep him alive, take his control away
        Revived,  // the partner revived him: give his control back, health getUpWith
        Respawn,  // bled out: as Revived, beside the partner
        GiveUp,   // bled out with the partner down too, or the partner left: back to the game's own rules
    };

    explicit Downed(DownedConfig p_Config = {}) : m_Config(p_Config) {}

    DownedConfig& Config() { return m_Config; }

    // Every frame, in a mission. p_Health: our 47's, a fraction of his most. p_Together: the
    // partner is in the mission with us (going down needs someone to come for him). p_PartnerDown:
    // they say they're down.
    Act Update(double p_Now, float p_Health, bool p_Together, bool p_PartnerDown) {
        if (!m_Down) {
            // A partner down already: this one is the death that ends it, as without the mod.
            if (p_Together && !p_PartnerDown && p_Health > 0.f && p_Health <= m_Config.downAt) {
                m_Down = true;
                m_Since = p_Now;
                return Act::GoDown;
            }

            return Act::None;
        }

        if (!p_Together) {
            m_Down = false;
            return Act::GiveUp;
        }

        if (p_Now - m_Since >= m_Config.bleedOut) {
            m_Down = false;
            return p_PartnerDown ? Act::GiveUp : Act::Respawn;
        }

        return Act::None;
    }

    // The partner revived us.
    Act Revive() {
        if (!m_Down)
            return Act::None;

        m_Down = false;
        return Act::Revived;
    }

    // A new mission, or the same one again.
    void Reset() { m_Down = false; }

    bool IsDown() const { return m_Down; }
    double SecondsLeft(double p_Now) const { return m_Down ? std::max(0.0, m_Config.bleedOut - (p_Now - m_Since)) : 0.0; }

private:
    DownedConfig m_Config;
    bool m_Down = false;
    double m_Since = 0.0;
};

} // namespace coop
