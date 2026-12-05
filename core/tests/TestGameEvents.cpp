#include "TestFramework.h"
#include "coop/GameEvents.h"

using namespace coop;
using namespace coop::GameEvents;

// Shapes as the game sends them (3.280.0 traces), cut down to the fields read.
static const std::string c_Trespass = R"({"Timestamp":60.98,"Name":"Trespassing","Value":{"IsTrespassing":true,"RoomId":81}})";
static const std::string c_Arrest = R"({"Name":"AmbientChanged","Value":{"PreviousAmbientValue":5,"AmbientValue":7,"PreviousAmbient":"AlertedHigh","Ambient":"Arrest"}})";
static const std::string c_Challenge = R"({"Name":"ChallengeCompleted","_DONTSEND":true,"Value":{"ChallengeId":"3fb1","ChallengeName":"UI_CHALLENGES_GLOBAL_FRESH_DISGUISE_NAME"}})";

TEST(GameEvents_ReadFields) {
    std::string s;
    bool b = false;
    CHECK(Bool(c_Trespass, "IsTrespassing", b) && b);
    CHECK(String(c_Arrest, "Ambient", s) && s == "Arrest");
    CHECK(String(c_Arrest, "PreviousAmbient", s) && s == "AlertedHigh");
    CHECK(!String(c_Arrest, "AmbientValue", s)); // a number, not a string
    CHECK(!Bool(c_Arrest, "Missing", b));
    const std::string s_Escaped = "{\"A\":\"say \\\"hi\\\"\"}";
    CHECK(String(s_Escaped, "A", s) && s == "say \"hi\"");
    CHECK(!String(R"({"A":"never closed)", "A", s));
    const std::string s_Unicode = "{\"ActorName\":\"Andr\\u00e9 Beaul\\u00e9\"}";
    CHECK(String(s_Unicode, "ActorName", s) && PlainText(s) == "Andre Beaule");
    CHECK(PlainText("Andr\xC3\xA9 Beaul\xC3\xA9\x01!") == "Andre Beaule!");
    // Beyond U+07FF: three UTF-8 bytes (were dropped), and a lone surrogate half as U+FFFD.
    // (Backslashes escaped: MSVC turns \u in a raw string into the character itself.)
    CHECK(String("{\"A\":\"O\\u2019Brien\"}", "A", s) && s == "O\xE2\x80\x99" "Brien");
    CHECK(String("{\"A\":\"\\u7530\\u4E2D\"}", "A", s) && s == "\xE7\x94\xB0\xE4\xB8\xAD");
    CHECK(String("{\"A\":\"x\\ud83dy\"}", "A", s) && s == "x\xEF\xBF\xBD" "y");
}

TEST(GameEvents_AwarenessAndThreat) {
    CHECK(Awareness("Trespassing", c_Trespass) == "trespassing");
    CHECK(Awareness("Trespassing", R"({"Value":{"IsTrespassing":false}})").empty());
    CHECK(Awareness("AmbientChanged", c_Arrest) == "arrest");
    CHECK(ThreatOf("AmbientChanged", c_Arrest) == Threat_Arrest);
    CHECK(ThreatOf("AmbientChanged", R"({"Value":{"Ambient":"Ambient"}})") == Threat_Calm);
    CHECK(ThreatOf("AmbientChanged", R"({"Value":{"Ambient":"Weird"}})") == -1);
    CHECK(ThreatOf("Spotted", c_Arrest) == -1);
    CHECK(Awareness("Spotted", "{}") == "spotted");
    CHECK(Awareness("Kill", "{}").empty());
}

TEST(GameEvents_ChallengeTitles) {
    CHECK(ChallengeTitle("UI_CHALLENGES_GLOBAL_FRESH_DISGUISE_NAME") == "Fresh Disguise");
    CHECK(ChallengeTitle("UI_CHALLENGES_GLOBAL_NON_TARGET_KILL_NAME") == "Non Target Kill");
    CHECK(ChallengeTitle("UI_CHALLENGES_PARIS_SA_NAME") == "Paris SA");
    CHECK(ChallengeTitle("UI_CHALLENGES_GLOBAL_ON_THE_ROCKS_NAME") == "On The Rocks");
    CHECK(ChallengeTitle("") == "a challenge");
    CHECK(ChallengeTitle("___") == "a challenge");
}

TEST(GameEvents_TakedownsRoundTrip) {
    Takedown t;
    REQUIRE(ReadTakedown("Kill", R"({"Value":{"ActorName":"Viktor Novikov","IsTarget":true,"Accident":false,"IsHeadshot":true}})", t));
    CHECK(t.target && t.headshot && !t.accident && !t.knockout && t.name == "Viktor Novikov");
    CHECK(DescribeTakedown("Jordan", t) == "Jordan eliminated Viktor Novikov (target) with a headshot.");

    Takedown o;
    REQUIRE(DecodeTakedown(EncodeTakedown(t), o));
    CHECK(o.target && o.headshot && o.name == t.name);

    REQUIRE(ReadTakedown("Pacify", R"({"Value":{"ActorName":"John Doe","IsTarget":false}})", t));
    CHECK(DescribeTakedown("Sam", t) == "Sam knocked out someone.");
    REQUIRE(ReadTakedown("Kill", R"({"Value":{"IsTarget":true,"Accident":true}})", t));
    CHECK(DescribeTakedown("Sam", t) == "Sam eliminated a target, an accident.");

    CHECK(!ReadTakedown("Spotted", "{}", t));
    CHECK(!DecodeTakedown("no bar", o));
    CHECK(!DecodeTakedown("TQ|x", o));
    const std::string s_Noisy = std::string("|\x01\x02") + "Bob";
    CHECK(DecodeTakedown(s_Noisy, o) && o.name == "Bob" && !o.target);
}

TEST(GameEvents_TallyAndSilentAssassin) {
    Tally a, b;
    CHECK(SilentAssassinBroken(a.State(), b.State()).empty());

    CHECK(a.Add("Kill", R"({"Value":{"IsTarget":true}})"));
    CHECK(a.Add("Trespassing", c_Trespass));
    CHECK(!a.Add("Trespassing", c_Trespass)); // no change
    CHECK(a.Add("AmbientChanged", c_Arrest));
    CHECK(a.Add("ChallengeCompleted", c_Challenge));
    CHECK(a.State().stats.kills == 1 && a.State().stats.targets == 1 && a.State().stats.nonTargetKills == 0);
    CHECK((a.State().flags & PlayerFlag_Trespassing) && a.State().threat == Threat_Arrest && a.State().stats.challenges == 1);
    CHECK(SilentAssassinBroken(a.State(), b.State()).empty()); // a target kill keeps it

    // The same body found by three NPCs is one body.
    const std::string s_Found = R"({"Name":"BodyFound","Value":{"DeadBody":{"RepositoryId":"f750"}}})";
    CHECK(b.Add("BodyFound", s_Found));
    CHECK(!b.Add("BodyFound", s_Found));
    CHECK(b.State().stats.bodiesFound == 1);
    CHECK(SilentAssassinBroken(a.State(), b.State()) == "a body was found");

    // Caught on camera, then the footage erased.
    Tally c;
    c.Add("SecuritySystemRecorder", R"({"Value":{"event":"spotted"}})");
    CHECK(SilentAssassinBroken(c.State(), a.State()).find("camera") != std::string::npos);
    c.Add("SecuritySystemRecorder", R"({"Value":{"event":"erased"}})");
    CHECK(SilentAssassinBroken(c.State(), a.State()).empty());

    c.Add("Kill", R"({"Value":{"IsTarget":false}})");
    CHECK(SilentAssassinBroken(a.State(), c.State()) == "a non-target was killed");
    c.Reset();
    CHECK(c.State() == MsgPlayerState {});
}

TEST(GameEvents_ShotsRoundTrip) {
    const std::vector<ShotSignal> s_Signals = {
        { true, 0, 0x8a3f02c4u, 0, 0 },
        { false, 2, 0x1u, 2, 1 },
        { false, 6, 0xffffffffu, 3, 0x3f800000u },
    };
    const std::string s_Text = EncodeShot("2953E9AC-E25B-41AE-AFBF-4A47F86C4F54", s_Signals);
    CHECK(s_Text == "2953E9AC-E25B-41AE-AFBF-4A47F86C4F54|o:0:8a3f02c4,i:2:1:2:1,i:6:ffffffff:3:3f800000");

    std::string s_Weapon;
    std::vector<ShotSignal> s_Back;
    REQUIRE(DecodeShot(s_Text, s_Weapon, s_Back));
    CHECK(s_Weapon == "2953E9AC-E25B-41AE-AFBF-4A47F86C4F54");
    CHECK(s_Back == s_Signals);

    // No signals at all is still a shot (one the receiver can only log).
    CHECK(DecodeShot("abc|", s_Weapon, s_Back) && s_Weapon == "abc" && s_Back.empty());
}

TEST(GameEvents_ShotsRejectBadInput) {
    std::string w;
    std::vector<ShotSignal> s;
    CHECK(!DecodeShot("", w, s));                        // no weapon field
    CHECK(!DecodeShot("w|x:0:1", w, s));                 // neither o nor i
    CHECK(!DecodeShot("w|o:7:1", w, s));                 // no such part
    CHECK(!DecodeShot("w|o:10:1", w, s));                // part out of range, two digits
    CHECK(!DecodeShot("w|o:0:123456789", w, s));         // pin over 32 bits
    CHECK(!DecodeShot("w|o:0:zz", w, s));                // pin not hex
    CHECK(!DecodeShot("w|o:0:1:5:0", w, s));             // no such value kind
    CHECK(!DecodeShot("w|o:0:1:2", w, s));               // a kind without its value
    CHECK(!DecodeShot("w|o:0:1,", w, s) || s.size() == 1); // a trailing comma adds nothing
    CHECK(!DecodeShot(std::string(65, 'w') + "|o:0:1", w, s)); // weapon id too long

    std::string s_Many = "w|";
    for (int i = 0; i < 25; ++i)
        s_Many += std::string(i ? "," : "") + "o:0:1";
    CHECK(!DecodeShot(s_Many, w, s)); // more than kMaxShotSignals

    // Encode stops at kMaxShotSignals, so what it makes always decodes.
    std::vector<ShotSignal> s_Lots(40, ShotSignal { true, 1, 0xabcu, 0, 0 });
    REQUIRE(DecodeShot(EncodeShot("w", s_Lots), w, s));
    CHECK(s.size() == kMaxShotSignals);
}
