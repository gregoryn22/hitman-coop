#include "TestFramework.h"
#include "coop/Downed.h"

using namespace coop;
using Act = Downed::Act;

TEST(Downed_GoesDownOnlyWithAPartnerUp) {
    Downed d;
    CHECK(d.Update(0.0, 1.0f, true, false) == Act::None);
    CHECK(d.Update(1.0, 0.5f, true, false) == Act::None);
    // Alone: the game's own rules.
    CHECK(d.Update(2.0, 0.1f, false, false) == Act::None);
    // The partner down already: this death ends the mission.
    CHECK(d.Update(3.0, 0.1f, true, true) == Act::None);
    // Dead in one hit (no health left): too late to keep him.
    CHECK(d.Update(4.0, 0.f, true, false) == Act::None);
    CHECK(!d.IsDown());
    CHECK(d.Update(5.0, 0.15f, true, false) == Act::GoDown);
    CHECK(d.IsDown());
    // Down: told once.
    CHECK(d.Update(6.0, 0.15f, true, false) == Act::None);
    CHECK(d.SecondsLeft(6.0) > 58.9 && d.SecondsLeft(6.0) < 59.1);
}

TEST(Downed_RevivedByThePartner) {
    Downed d;
    CHECK(d.Revive() == Act::None); // not down: nothing to revive
    CHECK(d.Update(0.0, 0.1f, true, false) == Act::GoDown);
    CHECK(d.Revive() == Act::Revived);
    CHECK(!d.IsDown());
    CHECK(d.Revive() == Act::None);
    // Up with low health still (the revive sets it, the game regains it): not down again at once
    // unless he's hit again, which is the mod's to see; here the health given is what decides.
    CHECK(d.Update(1.0, 0.5f, true, false) == Act::None);
}

TEST(Downed_BleedsOut) {
    DownedConfig c;
    c.bleedOut = 10.0;
    Downed d(c);
    CHECK(d.Update(0.0, 0.1f, true, false) == Act::GoDown);
    CHECK(d.Update(9.9, 0.1f, true, false) == Act::None);
    CHECK(d.Update(10.0, 0.1f, true, false) == Act::Respawn);
    CHECK(!d.IsDown());

    // Both down when the time is up: the game's rules again (the next hit ends the mission).
    CHECK(d.Update(20.0, 0.1f, true, false) == Act::GoDown);
    CHECK(d.Update(25.0, 0.1f, true, true) == Act::None);
    CHECK(d.Update(30.0, 0.1f, true, true) == Act::GiveUp);
}

TEST(Downed_PartnerLeaves) {
    Downed d;
    CHECK(d.Update(0.0, 0.1f, true, false) == Act::GoDown);
    CHECK(d.Update(1.0, 0.1f, false, false) == Act::GiveUp);
    CHECK(!d.IsDown());
    CHECK(d.Update(2.0, 0.1f, true, false) == Act::GoDown);
    d.Reset();
    CHECK(!d.IsDown());
}
