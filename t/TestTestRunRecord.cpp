/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include <cstdlib>
#include <string>

#include "Ai/Dungeon/DungeonClear/DcRunState.h"
#include "TestRun/DcTestRunRecord.h"

using DcTestRunRecord::CompEntry;
using DcTestRunRecord::DeathEntry;
using DcTestRunRecord::EscapeJson;
using DcTestRunRecord::Record;
using DcTestRunRecord::StatusEntry;
using DcTestRunRecord::ToJsonl;

namespace
{
    Record SampleRecord()
    {
        Record r;
        r.runId = "tr-test-1";
        r.planId = "tp-test-1";
        r.dungeon = "deadmines";
        r.dungeonName = "The Deadmines";
        r.mapId = 36;
        r.instanceId = 174;
        r.level = 18;
        r.comp.push_back({"Botname", "warrior", "prot pve", "tank", 1234, 18});
        r.startedAtMs = 1000;
        r.endedAtMs = 813000;
        r.durationS = 812;
        r.result = "success";
        r.disableReason = "All bosses cleared!";
        r.bossesTotal = 6;
        r.bossesKilled = 6;
        r.bossTimeline.push_back({142, 644, "Rhahk'Zor", "mask"});
        r.statusTimeline.push_back({3, "moving", "En route"});
        r.pauses.push_back({222, "a closed door is blocking the path"});
        return r;
    }

    // Count occurrences of a substring.
    std::size_t Count(std::string const& hay, std::string const& needle)
    {
        std::size_t n = 0;
        for (std::size_t at = hay.find(needle); at != std::string::npos;
             at = hay.find(needle, at + needle.size()))
            ++n;
        return n;
    }
}

// ---- escaping --------------------------------------------------------------------

TEST(DcTestRunRecordTest, EscapesQuotesBackslashesAndControlChars)
{
    EXPECT_EQ(EscapeJson("plain"), "plain");
    EXPECT_EQ(EscapeJson("say \"hi\""), "say \\\"hi\\\"");
    EXPECT_EQ(EscapeJson("a\\b"), "a\\\\b");
    EXPECT_EQ(EscapeJson("line\nbreak"), "line\\nbreak");
    // Split literal: a plain "\x01b" would greedily parse as hex 0x1B.
    EXPECT_EQ(EscapeJson(std::string("nul\x01" "byte")), "nul\\u0001byte");
}

// ---- serializer shape ------------------------------------------------------------

TEST(DcTestRunRecordTest, SerializesKnownFields)
{
    std::string const line = ToJsonl(SampleRecord());
    EXPECT_EQ(line.front(), '{');
    EXPECT_EQ(line.back(), '}');
    EXPECT_NE(line.find("\"runId\":\"tr-test-1\""), std::string::npos);
    EXPECT_NE(line.find("\"planId\":\"tp-test-1\""), std::string::npos);
    EXPECT_NE(line.find("\"dungeon\":\"deadmines\""), std::string::npos);
    EXPECT_NE(line.find("\"mapId\":36"), std::string::npos);
    EXPECT_NE(line.find("\"result\":\"success\""), std::string::npos);
    EXPECT_NE(line.find("\"disableReason\":\"All bosses cleared!\""), std::string::npos);
    EXPECT_NE(line.find("\"name\":\"Rhahk'Zor\""), std::string::npos);
    EXPECT_NE(line.find("\"bossesKilled\":6"), std::string::npos);
    EXPECT_NE(line.find("\"heroic\":false"), std::string::npos);
    // One line — the sink is JSONL.
    EXPECT_EQ(line.find('\n'), std::string::npos);
}

// ---- wipe post-mortem ------------------------------------------------------------

TEST(DcTestRunRecordTest, WipeOnABossSerializesTheBoss)
{
    Record r = SampleRecord();
    r.result = "wipe";
    r.failReason = "party wiped on Ghaz'an (last standing: Botname)";
    r.wipeOnBoss = true;
    r.wipeOpponentEntry = 18105;
    r.wipeOpponent = "Ghaz'an";

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"wipeOnBoss\":true"), std::string::npos);
    EXPECT_NE(line.find("\"wipeOpponentEntry\":18105"), std::string::npos);
    EXPECT_NE(line.find("\"wipeOpponent\":\"Ghaz'an\""), std::string::npos);
}

TEST(DcTestRunRecordTest, WipeToTrashKeepsTheBossFlagFalse)
{
    Record r = SampleRecord();
    r.result = "wipe";
    r.wipeOnBoss = false;
    r.wipeOpponentEntry = 17826;
    r.wipeOpponent = "Bog Giant";

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"wipeOnBoss\":false"), std::string::npos);
    EXPECT_NE(line.find("\"wipeOpponent\":\"Bog Giant\""), std::string::npos);
}

TEST(DcTestRunRecordTest, WipeFieldsAreAlwaysPresentAndDefaultEmpty)
{
    // The dashboard reads them unconditionally; a run nobody died in must still
    // carry the keys, empty.
    std::string const line = ToJsonl(SampleRecord());
    EXPECT_NE(line.find("\"wipeOnBoss\":false"), std::string::npos);
    EXPECT_NE(line.find("\"wipeOpponentEntry\":0"), std::string::npos);
    EXPECT_NE(line.find("\"wipeOpponent\":\"\""), std::string::npos);
}

// ---- death log + roster ----------------------------------------------------------

TEST(DcTestRunRecordTest, DeathsSerializeWhoDiedAndToWhat)
{
    Record r = SampleRecord();
    r.result = "disabled";
    r.failReason = "run disabled: Bero died and no one left alive can resurrect "
                   "\xe2\x80\x94 killed by Anzu";
    r.deaths.push_back({410, "Bero", "Anzu", 23035, true});
    r.deaths.push_back({413, "Olanne", "Anzu", 23035, true});

    std::string const line = ToJsonl(r);
    // role / manaPct / healerManaPct / healerAlive / hpPct / harm / hits follow
    // onBoss; left at their defaults here ("", -1 = unknown, no harm, no hits).
    EXPECT_NE(line.find("\"deaths\":[{\"t\":410,\"name\":\"Bero\",\"opponent\":\"Anzu\","
                        "\"opponentEntry\":23035,\"onBoss\":true,\"role\":\"\",\"manaPct\":-1,"
                        "\"healerManaPct\":-1,\"healerAlive\":false,\"hpPct\":-1,\"harm\":[],\"hits\":[]},"
                        "{\"t\":413,\"name\":\"Olanne\",\"opponent\":\"Anzu\","
                        "\"opponentEntry\":23035,\"onBoss\":true,\"role\":\"\",\"manaPct\":-1,"
                        "\"healerManaPct\":-1,\"healerAlive\":false,\"hpPct\":-1,\"harm\":[],\"hits\":[]}]"),
              std::string::npos);
    EXPECT_EQ(Count(line, "\"name\":\"Olanne\""), 1u);
}

TEST(DcTestRunRecordTest, DeathOutOfCombatCarriesNoOpponent)
{
    // A fall, a hazard — nothing was on the party, and the record must say so
    // rather than borrow the last boss the party fought.
    Record r = SampleRecord();
    r.deaths.push_back({88, "Tzaihran", "", 0, false});

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"opponent\":\"\",\"opponentEntry\":0,\"onBoss\":false"),
              std::string::npos);
}

TEST(DcTestRunRecordTest, DeathsAndRosterKeysArePresentWhenEmpty)
{
    std::string const line = ToJsonl(SampleRecord());
    EXPECT_NE(line.find("\"bossRoster\":[]"), std::string::npos);
    EXPECT_NE(line.find("\"deaths\":[]"), std::string::npos);
}

TEST(DcTestRunRecordTest, BossRosterSerializesInProgressionOrder)
{
    Record r = SampleRecord();
    r.bossRoster = {"Rhahk'Zor", "Sneed", "Gilnid", "Mr. Smite", "Cookie",
                    "Edwin VanCleef"};

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"bossRoster\":[\"Rhahk'Zor\",\"Sneed\",\"Gilnid\","
                        "\"Mr. Smite\",\"Cookie\",\"Edwin VanCleef\"]"),
              std::string::npos);
}

TEST(DcTestRunRecordTest, SchemaIsTwenty)
{
    // 12: added combatHolders[].trigger, and with it a change of meaning in the
    // sibling `legitimate` field — a trigger creature now sinks the verdict.
    // 13: added the scenario block (scenario/scenarioOf/focus/successBy/
    // tailPending/extras).
    // 14: added difficulty (the raw group difficulty; CoA raid modes on raids).
    // 15: added gear worn before/after (gearIlvlBefore/After, itemLevelAfter,
    // itemsChanged).
    // 16: added offTank (mobs on a healer or a dps while the tank stands).
    // 17: added dispels (per dispellable debuff the party carried).
    // 18: added dispels[].expiredWhy (expiries by the carrier's dispel reach).
    // 19: added deaths[].hpPct and deaths[].harm (the victim's last sample).
    // 20: added deaths[].hits (the last creature hits, the killing blow last).
    EXPECT_NE(ToJsonl(SampleRecord()).find("\"schema\":20"), std::string::npos);
    EXPECT_NE(ToJsonl(SampleRecord()).find("\"size\":"), std::string::npos);
    EXPECT_NE(ToJsonl(SampleRecord()).find("\"difficulty\":"), std::string::npos);
}

// A full-dungeon run still carries the scenario block, empty — readers key on
// the schema, never on a field's presence.
TEST(DcTestRunRecordTest, PlainRunHasAnEmptyScenarioBlock)
{
    std::string const line = ToJsonl(SampleRecord());
    EXPECT_NE(line.find("\"scenario\":\"\",\"scenarioOf\":\"\",\"focus\":[],"
                        "\"successPredicate\":\"\",\"successBy\":\"\","
                        "\"tailPending\":false,\"extras\":{}"),
              std::string::npos)
        << line;
}

TEST(DcTestRunRecordTest, ScenarioBlockAndExtrasSerialize)
{
    Record r = SampleRecord();
    r.dungeon = "kara-chess";
    r.scenario = "kara-chess";
    r.scenarioOf = "kara";
    r.focus = {22520};
    r.successPredicate = "instanceData(9)==3";
    r.successBy = "grace";
    r.tailPending = true;
    r.extras.push_back({"attempts", "2", true});
    r.extras.push_back({"material", "12v9", false});
    r.extras.push_back({"looted", "yes \"maybe\"", false});
    // A producer that flagged garbage as numeric degrades to a string.
    r.extras.push_back({"bogus", "12abc", true});

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"scenario\":\"kara-chess\",\"scenarioOf\":\"kara\","
                        "\"focus\":[22520],\"successPredicate\":\"instanceData(9)==3\","
                        "\"successBy\":\"grace\",\"tailPending\":true,"
                        "\"extras\":{\"attempts\":2,\"material\":\"12v9\","
                        "\"looted\":\"yes \\\"maybe\\\"\",\"bogus\":\"12abc\"}"),
              std::string::npos)
        << line;
}

TEST(DcTestRunRecordTest, JsonNumberGrammar)
{
    using DcTestRunRecord::IsJsonNumber;
    for (char const* ok : {"0", "12", "-3", "1.5", "-0.25", "1e9", "2.5E-3"})
        EXPECT_TRUE(IsJsonNumber(ok)) << ok;
    for (char const* bad : {"", "-", "01", "1.", ".5", "1e", "nan", "inf", "12abc", "+1"})
        EXPECT_FALSE(IsJsonNumber(bad)) << bad;
}

// The gear ceiling a run was rolled to. Two runs of the same dungeon are only
// comparable at the same ceiling, so it rides out on every record — 0 ilvl
// meaning uncapped, exactly as the playerbots conf encodes it.
TEST(DcTestRunRecordTest, GearCeilingSerializes)
{
    Record r = SampleRecord();
    r.gearIlvl = 141;
    r.gearQuality = 4;

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"gearIlvl\":141"), std::string::npos);
    EXPECT_NE(line.find("\"gearQuality\":4"), std::string::npos);

    r.gearIlvl = 0;
    EXPECT_NE(ToJsonl(r).find("\"gearIlvl\":0"), std::string::npos);
}

// What the party wore going in and coming out (schema 15): the self-found
// parties gear up from their own loot, and this pair is how that shows.
TEST(DcTestRunRecordTest, GearWornBeforeAfterSerializes)
{
    Record r = SampleRecord();
    r.gearIlvlBefore = 12.5f;
    r.gearIlvlAfter = 15.25f;
    r.wipeRetries = 1;
    CompEntry c;
    c.name = "Tank";
    c.itemLevel = 12.f;
    c.itemLevelAfter = 16.f;
    c.itemsChanged = 3;
    r.comp.push_back(c);

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"gearIlvlBefore\":12.5"), std::string::npos);
    EXPECT_NE(line.find("\"gearIlvlAfter\":15.25"), std::string::npos);
    EXPECT_NE(line.find("\"itemLevelAfter\":16"), std::string::npos);
    EXPECT_NE(line.find("\"itemsChanged\":3"), std::string::npos);
    EXPECT_NE(line.find("\"wipeRetries\":1"), std::string::npos);
}

// ---- roster runs (hand-picked real characters) ------------------------------

// A pool run must keep saying roster:false — the dashboard and the plan summary
// both read this to tell "the harness drew this party" from "a human picked it",
// and a run whose comp was randomly rolled must never claim the latter.
TEST(DcTestRunRecordTest, PoolRunsAreNotRosterRuns)
{
    std::string const json = ToJsonl(SampleRecord());
    EXPECT_NE(json.find("\"roster\":false"), std::string::npos);
}

TEST(DcTestRunRecordTest, RosterRunSerializesMarkedAgainstDetectedRole)
{
    Record r = SampleRecord();
    r.roster = true;
    r.compSeed = 0;  // a roster IS the comp; nothing to replay from a seed
    r.comp.clear();

    CompEntry tank;
    tank.name = "Olanne";
    tank.className = "warrior";
    tank.spec = "arms";
    tank.role = "tank";        // what the human marked
    tank.detectedRole = "dps"; // what the talents say
    tank.roleMismatch = true;
    tank.guid = 1234;
    tank.level = 70;
    tank.fromMap = 1;
    tank.fromX = -1.5f;
    tank.fromY = 2.5f;
    tank.fromZ = 3.5f;
    tank.fromO = 1.f;
    r.comp.push_back(tank);

    std::string const json = ToJsonl(r);
    EXPECT_NE(json.find("\"roster\":true"), std::string::npos);
    EXPECT_NE(json.find("\"role\":\"tank\""), std::string::npos);
    EXPECT_NE(json.find("\"detectedRole\":\"dps\""), std::string::npos);
    EXPECT_NE(json.find("\"roleMismatch\":true"), std::string::npos);
    // Origin position is what makes a manual recall possible after the run.
    EXPECT_NE(json.find("\"from\":{\"map\":1"), std::string::npos);
}

// ---- pull log --------------------------------------------------------------------

TEST(DcTestRunRecordTest, PullsSerializePredictedAgainstObserved)
{
    Record r = SampleRecord();
    // A well-called Leeroy, then the pull that ate the run: three predicted,
    // eight turned up.
    r.pulls.push_back({120, 17690, 2, 6, 15, 2, 2, false, false});
    r.pulls.push_back({164, 17691, 3, 9, 15, 8, 8, true, true});

    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"pulls\":[{\"t\":120,\"entry\":17690,\"predicted\":2,"
                        "\"predictedThirds\":6,\"ceilingThirds\":15,\"observed\":2,"
                        "\"observedElites\":2,\"advanced\":false,\"wipedHere\":false},"
                        "{\"t\":164,\"entry\":17691,\"predicted\":3,"
                        "\"predictedThirds\":9,\"ceilingThirds\":15,\"observed\":8,"
                        "\"observedElites\":8,\"advanced\":true,\"wipedHere\":true}]"),
              std::string::npos);
}

TEST(DcTestRunRecordTest, PullKeysArePresentWhenEmpty)
{
    // Off/On pull modes write no entries; the keys must still be there so a
    // consumer never has to distinguish "absent" from "none".
    std::string const line = ToJsonl(SampleRecord());
    EXPECT_NE(line.find("\"pulls\":[]"), std::string::npos);
    EXPECT_NE(line.find("\"pullsElided\":0"), std::string::npos);
}

TEST(DcTestRunRecordTest, HeroicSerializesTrue)
{
    Record r = SampleRecord();
    r.heroic = true;
    EXPECT_NE(ToJsonl(r).find("\"heroic\":true"), std::string::npos);
}

TEST(DcTestRunRecordTest, FreeTextReasonsAreEscapedInPlace)
{
    Record r = SampleRecord();
    r.failReason = "boss said \"no\"\nand left";
    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"failReason\":\"boss said \\\"no\\\"\\nand left\""),
              std::string::npos);
    EXPECT_EQ(line.find('\n'), std::string::npos);
}

// ---- status-timeline cap ---------------------------------------------------------

TEST(DcTestRunRecordTest, ShortStatusTimelineIsKeptWhole)
{
    Record r = SampleRecord();
    r.statusTimeline.clear();
    for (std::uint32_t i = 0; i < 100; ++i)
        r.statusTimeline.push_back({i, "moving", ""});
    std::string const line = ToJsonl(r);
    EXPECT_EQ(Count(line, "\"state\":\"moving\""), 100u);
    EXPECT_EQ(line.find("elided"), std::string::npos);
}

TEST(DcTestRunRecordTest, LongStatusTimelineKeepsHeadAndTail)
{
    Record r = SampleRecord();
    r.statusTimeline.clear();
    for (std::uint32_t i = 0; i < 500; ++i)
        r.statusTimeline.push_back({i, "moving", ""});
    std::string const line = ToJsonl(r);
    // 50 head + 150 tail survive; the elision marker declares the rest.
    EXPECT_EQ(Count(line, "\"state\":\"moving\""),
              DcTestRunRecord::kStatusHead + DcTestRunRecord::kStatusTail);
    EXPECT_NE(line.find("300 transitions elided"), std::string::npos);
    // Tail is the LAST entries: t=499 present, a mid value dropped.
    EXPECT_NE(line.find("{\"t\":499,"), std::string::npos);
    EXPECT_EQ(line.find("{\"t\":200,"), std::string::npos);
}

// ---- capture path ----------------------------------------------------------------

TEST(DcTestRunRecordTest, DefaultCapturePath)
{
    // The env override is exercised operationally; here just pin the default.
    if (!std::getenv("DC_TESTRUNS_FILE"))
        EXPECT_EQ(DcTestRunRecord::CapturePath(), "dc_testruns.jsonl");
}

// ---- the event -> harness telemetry seam on DcRunState (schema 13) ---------------

TEST(DcRunStateTelemetryTest, ExtrasOverwriteInPlaceAndFormatNumbers)
{
    DcRunState rs;
    rs.SetTestExtraNum("attempts", 1);
    rs.SetTestExtra("material", "16v16");
    rs.SetTestExtraNum("gameTimeS", 93.5);
    rs.SetTestExtraNum("attempts", 2);   // overwrite keeps the slot
    rs.AddTestExtra("losses");           // absent counter starts at 0
    rs.AddTestExtra("losses");

    ASSERT_EQ(rs.testExtras.size(), 4u);
    EXPECT_EQ(rs.testExtras[0].key, "attempts");
    EXPECT_EQ(rs.testExtras[0].value, "2");
    EXPECT_TRUE(rs.testExtras[0].numeric);
    EXPECT_EQ(rs.testExtras[1].value, "16v16");
    EXPECT_FALSE(rs.testExtras[1].numeric);
    EXPECT_EQ(rs.testExtras[2].value, "93.5");
    EXPECT_EQ(rs.testExtras[3].key, "losses");
    EXPECT_EQ(rs.testExtras[3].value, "2");
}

TEST(DcRunStateTelemetryTest, TelemetrySurvivesResetUntilExplicitlyCleared)
{
    // The run's own success path (DisableDungeonClear) Resets the struct in
    // the same tick the event finished; the harness samples at 1 Hz and must
    // still see the final values.
    DcRunState rs;
    rs.enabled = true;
    rs.BumpEventProgress();
    rs.BumpEventProgress();
    rs.SetTestExtra("looted", "true");
    rs.Reset();
    EXPECT_FALSE(rs.enabled);
    EXPECT_EQ(rs.eventProgressSeq, 2u);
    ASSERT_EQ(rs.testExtras.size(), 1u);
    EXPECT_EQ(rs.testExtras[0].key, "looted");

    rs.ClearTestTelemetry();
    EXPECT_EQ(rs.eventProgressSeq, 0u);
    EXPECT_TRUE(rs.testExtras.empty());
}

// Core issue #11173: the off-tank counts reach the line as whole seconds.
TEST(DcTestRunRecordTest, OffTankCountsAreWritten)
{
    auto rec = SampleRecord();
    rec.offTank.healerSwitches = 7;
    rec.offTank.dpsSwitches = 3;
    rec.offTank.healerMobMs = 12500;
    rec.offTank.dpsMobMs = 999;
    EXPECT_NE(ToJsonl(rec).find("\"offTank\":{\"healer\":7,\"dps\":3,\"healerMobS\":12,\"dpsMobS\":0}"),
              std::string::npos);
}

// The dispel table is written most-seen first, carried time in whole seconds.
TEST(DcTestRunRecordTest, DispelsAreWrittenMostSeenFirst)
{
    auto rec = SampleRecord();
    rec.dispels[24099] = {4, "Poison Bolt Volley", 3, 2, 1, 14500};
    rec.dispels[24300] = {2, "Curse of Blood", 9, 1, 8, 61000, {0, 1, 5, 2, 0}};
    std::string const line = ToJsonl(rec);
    std::size_t const curse = line.find("{\"spell\":24300,\"name\":\"Curse of Blood\",\"dispel\":2,\"seen\":9,"
                                        "\"early\":1,\"expired\":8,\"carriedS\":61,\"expiredWhy\":{\"unknown\":0,"
                                        "\"noDispeller\":1,\"dispellerHeld\":5,\"outOfReach\":2,\"inReach\":0}}");
    std::size_t const poison = line.find("{\"spell\":24099,\"name\":\"Poison Bolt Volley\",\"dispel\":4,\"seen\":3,"
                                         "\"early\":2,\"expired\":1,\"carriedS\":14,");
    ASSERT_NE(curse, std::string::npos);
    ASSERT_NE(poison, std::string::npos);
    EXPECT_LT(curse, poison);
}

// A death carries what was on the victim at its last living sample.
TEST(DcTestRunRecordTest, ADeathCarriesTheHarmOnTheVictim)
{
    auto r = SampleRecord();
    DeathEntry d;
    d.t = 729;
    d.name = "Miklekish";
    d.hpPct = 41;
    d.harm = {{23861, "Poison Cloud"}, {2118026, "Virulent Poison"}};
    r.deaths.push_back(d);
    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"hpPct\":41,\"harm\":[{\"spell\":23861,\"name\":\"Poison Cloud\"},"
                        "{\"spell\":2118026,\"name\":\"Virulent Poison\"}],\"hits\":[]}"),
              std::string::npos);
}

// Targorr's impact maps back to his marker; nothing else is a marker blow.
TEST(DcTestRunRecordTest, MarkerForImpactKnowsTargorrsLeap)
{
    EXPECT_EQ(DcTestRunRecord::MarkerForImpact(2102737), 2102735u);
    EXPECT_EQ(DcTestRunRecord::MarkerForImpact(0), 0u);
    EXPECT_EQ(DcTestRunRecord::MarkerForImpact(2102735), 0u);
}

// The most recent episode of the right marker inside the 5 s window wins.
TEST(DcTestRunRecordTest, PickMarkerEpisodeTakesTheLatestInWindow)
{
    using DcTestRunRecord::PickMarkerEpisode;
    std::vector<std::pair<std::uint32_t, std::int32_t>> const eps = {
        {2102735, 9000},  // the previous leap: too old
        {2102735, 3400},  // this leap
        {1111, 100},      // another marker
        {2102735, -200},  // appeared after the blow
    };
    EXPECT_EQ(PickMarkerEpisode(eps, 2102735), 1);
    EXPECT_EQ(PickMarkerEpisode(eps, 0), -1);
    EXPECT_EQ(PickMarkerEpisode({{2102735, 5001}}, 2102735), -1);
    EXPECT_EQ(PickMarkerEpisode({{2102735, 5000}, {2102735, 0}}, 2102735), 1);
}

// The episode serializes under "marker"; a missing later sample is null.
TEST(DcTestRunRecordTest, ADeathCarriesItsMarkerEpisode)
{
    auto r = SampleRecord();
    DeathEntry d;
    d.t = 300;
    d.name = "Olanne";
    d.marker.has = true;
    d.marker.markerSpell = 2102735;
    d.marker.markerMsBefore = 3300;
    d.marker.markerX = 10;
    d.marker.markerY = 20;
    d.marker.atAppear = {true, 11, 20, 1, 0};
    d.marker.hasAura = true;
    d.marker.casting = 585;
    d.marker.castingName = "Smite";
    d.marker.at1s = {true, 13, 20, 3, 1040};
    d.marker.lastAction = "dc follow";
    d.marker.actions = {{"smite", 900}, {"dc follow", 120}};
    r.deaths.push_back(d);
    std::string const line = ToJsonl(r);
    EXPECT_NE(line.find("\"hits\":[],\"marker\":{\"markerSpell\":2102735,\"markerMsBefore\":3300,"
                        "\"markerPos\":[10,20],\"atAppear\":{\"pos\":[11,20],\"dist\":1,\"hasAura\":true,"
                        "\"casting\":585,\"castingName\":\"Smite\"},\"at1s\":{\"pos\":[13,20],\"dist\":3,"
                        "\"ms\":1040},\"at2s\":null,\"lastAction\":\"dc follow\",\"actions\":[{\"a\":\"smite\","
                        "\"msBefore\":900},{\"a\":\"dc follow\",\"msBefore\":120}]}}"),
              std::string::npos);
}
