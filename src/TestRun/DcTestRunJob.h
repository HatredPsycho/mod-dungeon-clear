/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCTESTRUNJOB_H
#define _PLAYERBOT_DCTESTRUNJOB_H

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ObjectGuid.h"
#include "TestRun/DcTestDungeonRegistry.h"
#include "TestRun/DcTestGearTiers.h"
#include "TestRun/DcTestAreaTriggers.h"
#include "TestRun/DcTestComp.h"
#include "TestRun/DcTestRunLiveJson.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRunSteps.h"
#include "TestRun/DcTestRunRecord.h"
#include "TestRun/DcTestRunVerdict.h"
#include "TestRun/DcWipeContext.h"

class ActionExecutionListener;
class AiObjectContext;
class DcLabRecorder;
class Engine;
class Player;
class PlayerbotAI;
struct DungeonBossInfo;

// One member's last executed playerbots actions during a test run (schema 20).
// The engine listener (bot update thread) appends, the job reads; shared so an
// engine that deletes its listener on logout never leaves either side dangling.
struct DcTestRunActionTape
{
    static constexpr std::size_t kKeep = DcTestRunRecord::DeathEntry::MarkerEpisode::kActionLog;
    std::mutex mu;
    std::deque<std::pair<std::string, std::uint32_t>> recent;  // name, getMSTime()
    std::uint32_t seq = 0;
};

// One `.dc test` run in flight: a single 5-bot party driven through the full
// state machine and watched to a verdict. Extracted verbatim from the old
// singleton DcTestRunManager so any number of runs can execute at once — the
// manager (DcTestRunManager) is now just a registry of these jobs.
//
//   SpawningBots -> Provisioning -> Grouping -> Teleporting
//        -> Starting -> Monitoring -> TearingDown -> (JSONL record) -> Done()
//
// Success/failure is decided by the pure kernel in DcTestRunVerdict.h fed from
// two observers plus per-tick reads of the leader's run state. The observers
// may fire from map-update threads, so the fields they write sit behind this
// job's own _obsMutex (per-job, so N runs' observers never contend). All
// cross-tick bookkeeping is GUIDs + POD (never a stored Player*); the manager
// resolves the map thread's observer callback to the right job by tank guid.
class DcTestRunJob
{
public:
    // Pull Lab seam (src/Lab, pull-lab plan §4.1). A job created with a driver
    // runs the ordinary setup — spawn, provision, group, teleport the party into
    // a fresh instance — and then hands the party to the driver instead of
    // starting a dungeon clear: no `dc on`, no boss roster, no watchdog, and no
    // dc_testruns.jsonl record (the Lab writes its own). Every teardown
    // guarantee (revive, send home, log out, unbind) is unchanged.
    struct LabParty
    {
        ObjectGuid gm;
        std::vector<ObjectGuid> members;   // slot order; [0] is the DC tank
        std::vector<char const*> roles;    // "tank" | "heal" | "dps", per slot
        uint32 mapId = 0;
        uint32 instanceId = 0;
        std::string runId;                 // the hosting tr- id
    };

    class LabDriver
    {
    public:
        virtual ~LabDriver() = default;
        // Every world tick while the job is in its Lab stage. Return false once
        // the driver has nothing more to run: the job then tears down.
        virtual bool Tick(LabParty const& party, uint32 diff) = 0;
        // The job is tearing down (driver finished, abort, GM logout): release
        // anything armed — traces, overrides, spawned actors.
        virtual void OnTeardown(LabParty const& party, std::string const& reason) = 0;
        // Keep re-installing the GM as every bot's master (the react-delay fast
        // path)? A driver running a masterless profile turns this off.
        virtual bool KeepGmMaster() const { return true; }
        virtual std::string Status() const = 0;
    };

    // Lab factory: a party of exactly `comp`, handed to `driver` once it has
    // arrived in its instance. Same pool rules as Create.
    static std::unique_ptr<DcTestRunJob> CreateLab(Player* gm, DcTestDungeonRegistry::Row const& row,
                                                   uint32 level, uint32 seed, bool heroic,
                                                   DcTestGearTiers::Spec const& gear,
                                                   std::vector<DcTestComp::Slot> const& comp,
                                                   std::shared_ptr<LabDriver> driver,
                                                   std::unordered_set<ObjectGuid> const& reservedGuids,
                                                   std::string* err);

    // The roster a row/level may draw from (death knights only on WotLK 55+).
    static DcTestComp::Roster RosterFor(DcTestDungeonRegistry::Row const& row, uint32 level);

    // Factory: today's Start body after registry/GM validation. Rolls a random
    // comp from `seed` (DcTestComp::BuildComp), then picks one offline
    // addclass-pool character per slot (skipping reservedGuids, the guids
    // already claimed by other live runs; substituting an alternative class of
    // the same role when the drawn class has no free pool char), starts their
    // async logins, logs TESTRUN START and enters SpawningBots. Returns nullptr
    // + err only when a whole role can't be filled from the pool. The seed is
    // stored in the record so the comp can be replayed.
    //
    // `gear` is the run's own gear ceiling (DcTestGearTiers::Spec); a default
    // Spec means "whatever Playerbots.AutoGearScoreLimit / AutoGearQualityLimit
    // say", which is what every run did before the option existed. It is
    // resolved against the conf ONCE here, so a mid-run `.reload config` cannot
    // change what a run was geared to.
    // `size` = party size (raid-support Plan D): 0 keeps the classic 5-man
    // comp; 2-40 draws a sized comp with role quotas (DcTestComp::RoleQuota),
    // grouped as a RAID past 5 members.
    static std::unique_ptr<DcTestRunJob> Create(Player* gm, DcTestDungeonRegistry::Row const& row,
                                                 uint32 levelOverride, uint32 seed, uint32 size,
                                                 bool heroic,
                                                 DcTestGearTiers::Spec const& gear,
                                                 std::unordered_set<ObjectGuid> const& reservedGuids,
                                                 std::string const& planId, std::string* err,
                                                 uint8 coaDifficulty = 0);

    // One hand-picked party slot: a real player character and the role the human
    // marked it for. Resolved (name -> guid, faction/liveness checked) by
    // DcTestRunManager::StartRoster before it gets here.
    struct RosterEntry
    {
        ObjectGuid guid;
        std::string name;   // as typed, for log/refusal messages
        char const* role;   // "tank" | "heal" | "dps"
        int wcrSpec = -1;   // party= "Name:N": `wcr spec N` before the run
    };

    // Factory for a roster run: the five slots are given, not drawn. Differs
    // from Create in three ways, all because these are somebody's real
    // characters rather than disposable pool bots:
    //
    //   * login goes through the MASTERLESS playerbots path
    //     (sRandomPlayerbotMgr.AddPlayerBot(guid, 0)) — AddPlayerBot's ownership
    //     gate only clears for same-account / same-guild / addclass-pool / linked
    //     characters, none of which a hand-picked party satisfies, and the
    //     masterless branch (isRndbot) skips the gate outright. The GM is still
    //     installed as playerbots master at Grouping, so the HasRealPlayerMaster
    //     fast path is unaffected;
    //   * provisioning does NOT roll the factory — no Randomize, no spec force,
    //     no re-gear, no glyphs, no pet reroll. The characters fight as they are;
    //   * `level` comes from the characters, so there is no level argument.
    //
    // No seed: a roster IS the comp. Returns nullptr + err only if the roster is
    // not exactly the expected party size (the manager has already validated the
    // characters themselves).
    static std::unique_ptr<DcTestRunJob> CreateFromRoster(Player* gm,
                                                          DcTestDungeonRegistry::Row const& row,
                                                          bool heroic,
                                                          std::vector<RosterEntry> const& roster,
                                                          std::string const& planId,
                                                          std::string* err,
                                                          uint8 coaDifficulty = 0,
                                                          bool regear = false);

    // Drive from the world thread. The one heavyweight PlayerbotFactory::
    // Randomize roll a run performs claims DcProvisionBudget, the realm-wide
    // one-roll-per-world-tick ration, so at most one factory roll runs per tick
    // across every run AND every other provisioning subsystem.
    void Tick(uint32 diff);

    ~DcTestRunJob();

    bool Done() const { return _done; }

    // `.dc test start ... trace=1`: arm a Pull Lab trace (src/Lab) when the run
    // reaches Monitoring, and score it with the ten oracles at teardown. Call
    // before Monitoring; a no-op afterwards.
    void EnableTrace() { _traceRequested = true; }

    // Self-found parties (DcSelfFoundPlanner): DC overrides for this run only,
    // set on the leader with the WaitAtBoss one when the run starts (cautious
    // pulls, full rests), and how many full wipes the run may come back from
    // (members revived at the entrance, `dc on` again). Call before Monitoring.
    void SetRunOptions(std::vector<std::pair<std::string, double>> overrides, uint32 wipeRetries)
    {
        _runOverrides = std::move(overrides);
        _wipeRetriesLeft = wipeRetries;
        _reviveLoneDeaths = true;
    }
    bool IsMonitoring() const { return _stage.load() == Stage::Monitoring; }
    bool IsLab() const { return _lab != nullptr; }
    bool InLabStage() const { return _stage.load() == Stage::Lab; }

    // Stop while Monitoring: async verdict path (the monitor tick picks up the
    // abort flag and runs Finish).
    void RequestAbort(std::string const& reason);
    // Stop during setup: synchronous FailSetup -> Teardown.
    void AbortSetup(std::string const& reason);

    // Observer forwards from the manager (already matched by tank guid; the
    // manager holds its registry lock across these calls).
    void OnRunDisabled(std::string const& reason);
    void OnStatusPayload(std::string const& payload);

    ObjectGuid TankGuid() const { return _tankGuid; }
    ObjectGuid GmGuid() const { return _gmGuid; }
    std::string const& RunId() const { return _record.runId; }
    std::string const& PlanId() const { return _record.planId; }
    std::string const& DungeonToken() const { return _dungeonToken; }

    // The finished record, for the manager's erase pass to distill a plan
    // child's outcome. Only meaningful once Done() — the record is fully
    // populated (and the observers gated off) by Teardown.
    DcTestRunRecord::Record const& RecordData() const { return _record; }

    // One-line status for `.dc test status` and the start message.
    std::string StatusLine() const;

    // Snapshot for the live-status file (takes _obsMutex).
    DcTestRunLive::RunSnapshot Snapshot() const;

    // The 5 slot guids, for the manager's cross-run reservation set.
    std::vector<ObjectGuid> BotGuids() const;

private:
    enum class Stage : uint8_t
    {
        SpawningBots,
        Provisioning,
        Grouping,
        Teleporting,
        Starting,
        Monitoring,
        Lab,
        TearingDown
    };

    struct Slot
    {
        uint8_t classId = 0;
        char const* specName = "";
        char const* fallbackSpec = "";
        char const* role = "";
        ObjectGuid guid;
        bool provisioned = false;
        // Roster runs only: the name as the human typed it, so a slot can be
        // named in a refusal before its character has ever been resolved to a
        // Player (the pool path reads the name off the resolved bot instead).
        std::string rosterName;
        int wcrSpec = -1;  // see RosterEntry
        // The character's guild as of BEFORE the run logged it in, so an
        // unwanted join can be detected and undone. See UndoUnwantedGuild.
        uint32 guildBefore = 0;
    };

    // Boss-roster snapshot taken at Starting so mask deltas can be named
    // without touching live values from the monitor loop.
    struct BossRef
    {
        uint32 entry = 0;
        uint32 encounterIndex = 0;
        std::string name;
        bool isBoss = true;
        bool sharedIndex = false;  // several bosses are credited under that number
    };

    DcTestRunJob() = default;

    // Create's body after the comp is chosen (shared with CreateLab).
    static std::unique_ptr<DcTestRunJob> CreateWithComp(Player* gm, DcTestDungeonRegistry::Row const& row,
                                                        uint32 level, uint32 seed, bool heroic,
                                                        DcTestGearTiers::Spec const& gear,
                                                        std::vector<DcTestComp::Slot> const& comp,
                                                        std::unordered_set<ObjectGuid> const& reservedGuids,
                                                        std::string const& planId, std::string* err,
                                                        uint8 coaDifficulty = 0);

    // Lab stage: hand the party to the driver each tick.
    void TickLab(uint32 diff);
    LabParty MakeLabParty() const;
    std::shared_ptr<LabDriver> _lab;

    // Shared prologue of both factories: identity, watchdog limits, record
    // header. Everything that does not depend on how the party was chosen.
    void InitIdentity(Player* gm, DcTestDungeonRegistry::Row const& row, uint32 level,
                      bool heroic, uint32 seed, std::string const& planId);

    void EnterStage(Stage s);
    static char const* StageName(Stage s);

    void TickSpawning();
    void TickProvisioning();
    // Roster variant: read the characters out into the record and leave them
    // otherwise untouched. No factory roll, so no per-tick budget.
    void TickProvisioningRoster();
    // Undo the guild stock playerbots silently joins a guildless bot to at login
    // (RandomPlayerbotMgr::OnBotLoginInternal -> PlayerbotFactory::InitGuild).
    // That path has no random-bot gate, so it fires for a hand-picked real
    // character too — which must come out of a run in the guild it went in with.
    void UndoUnwantedGuild(Player* bot, Slot const& slot) const;
    // Unbind every member from this map so the run always gets a FRESH instance.
    // Both difficulties, because a normal-difficulty bind is just as capable of
    // dragging the party into a half-cleared save — and a stale bind poisons the
    // GetCompletedEncounterMask baseline the verdict counts bosses from, which
    // corrupts the test result rather than merely inconveniencing a character.
    void UnbindFromMap() const;
    // Refuse before teleporting when a member's account has burned its
    // AccountInstancesPerHour budget. Without this the core silently refuses the
    // transfer and the run dies as "party did not arrive at the dungeon
    // entrance" — a false diagnosis, and the worst kind in a regression harness.
    // Returns false and calls FailSetup naming the character.
    bool CheckInstanceBudget();
    void TickGrouping();
    void TickTeleporting();
    void TickStarting();
    void TickMonitoring(uint32 dt);
    // Adds the steps of `bosses` the run does not know yet, and refreshes the total.
    void LearnRoster(Player* tank, std::vector<DungeonBossInfo> const& bosses);
    // How many steps of the list are done, read the way the next target is.
    void CountSteps(Player* tank, AiObjectContext* ctx, uint32 mask);
    // SCENARIO runs: put every roster entry outside the row's focus into the
    // tank's DcKey::Skipped — the same set a hand-typed `dc skip` builds.
    // Idempotent and cheap, so it is re-asserted every monitor tick: DC wipes
    // Skipped on a run-instance change (DcTargeting::
    // ResetCompletionLatchesForNewInstance), and a fill that lapsed would send
    // the raid off to clear the whole map. No-op on a full-dungeon run.
    void ApplyScenarioSkips(Player* tank, AiObjectContext* ctx);
    // Copy the event-published extras (DcRunState::testExtras on the tank) into
    // the record. Called every monitor tick and once more at Finish, so a
    // leader that vanishes at the end still leaves the last values it wrote.
    void CaptureExtras(Player* tank);
    void TrackDeaths(Player* tank);
    void TrackEngagement(Player* tank);
    void TrackOffTankAggro(Player* tank, uint32 dt);
    void TrackDispels(Player* tank, uint32 dt);
    static std::array<float, 5> DispelRanges(Player* member);
    void TrackPulls(Player* tank);
    void ClosePull(bool wipedHere = false);
    // Ground-marker episodes (schema 20): every tick while monitoring,
    // a marker of DcTestRunJob.cpp's kMarkerSpells newly owned by a creature on
    // the party is T0; each living member's spot, aura and cast are filed, then
    // its spot 1 s and 2 s later. TrackDeaths hangs the matching one on a death.
    void TrackMarkers(Player* tank);
    void FillMarkerEpisode(Player* member, DcTestRunRecord::DeathEntry& death, std::uint32_t blowMs);
    // The executed-action tape per member (one listener per playerbots engine),
    // armed with monitoring and taken off at teardown.
    void ArmActionTaps();
    void DisarmActionTaps();
    DcTestRun::Engagement DeathBlame() const;
    static bool AnyMemberDead(Player* tank);

    void FailSetup(std::string const& why);
    // A full wipe (or a disable on corpses) with SetRunOptions retries left:
    // revive the party at the entrance and resume. True = the verdict waits.
    bool TryWipeRetry(DcTestRun::Observation const& obs);
    void Finish(DcTestRun::Verdict verdict, std::string const& failReason);
    void Teardown();
    // Item level and changed slots of every member still in the world (schema 15).
    void CaptureGearAfter();
    // Put the party back the way the run found it: alive, and out of the
    // instance. Resurrects every dead member and sends the party to its bind
    // point (where its own hearthstone would land it). Must run BEFORE
    // LogoutBots — it is the logout that would otherwise save a wiped party as
    // five ghosts at the instance graveyard.
    void ReviveAndSendHome();
    void LogoutBots(Player* gm);

    // Re-install the GM as every member's playerbots master, every monitor tick.
    //
    // Grouping installs it once, which was believed to be enough. It is not: live
    // logs (tr-20260727-185517-*) show the LEADER TANK running the whole clear on
    // the no-real-player-master path while its own followers stayed on the fast
    // one. The arithmetic is unambiguous, because PlayerbotAIBase::YieldThread
    // stamps a deterministic per-bot offset (guid % 201) on top of
    // GetReactDelay():
    //
    //   follower Cairion (guid 350, offset 149): ticks 250ms apart
    //       -> GetReactDelay() == 100  == reactDelay          (real master)
    //   tank Tiodo (guid 541, offset 139): ticks 640ms apart in combat,
    //   1100-3100ms apart out of combat
    //       -> GetReactDelay() == 500  == reactDelay * 5      (no real master, combat)
    //       -> GetReactDelay() == 1000-3000 == reactDelay * urand(10,30)
    //                                                          (no real master, idle)
    //
    // So the tank was THINKING ONCE EVERY ONE TO THREE SECONDS for the entire
    // out-of-combat pull sequence — the commit walk, the Forming dwell, the tag,
    // the creep. Every phase transition cost a second or more of standing still,
    // which is the whole "pauses way too long outside aggro range, then takes a
    // couple of steps, then turns" report. No amount of tuning inside the pull
    // FSM can fix a control loop sampled at 0.3-1 Hz.
    //
    // WHAT CLEARS IT (confirmed from the repair diagnostic, tr-20260727-192611-*:
    // every run named its own _slots[0] prot tank, 3-5s into monitoring, master
    // "cleared"): stock's ResetAiAction, which is wired to SMSG_GROUP_LIST and
    // ends with
    //
    //     if (Player* master = botAI->GetMaster())
    //         if (bot->GetGroup() && (!master->GetGroup() ||
    //                                 master->GetGroup() != bot->GetGroup()))
    //             botAI->SetMaster(nullptr);
    //
    // i.e. "a master who is not in my group is not my master". The whole S1062
    // design is a GM master who is deliberately NOT a party member, so that rule
    // is aimed squarely at us. It hits the LEADER ONLY because the action first
    // bails unless the packet reports zero other members, and the only member ever
    // alone in the group is the tank — Group::Create(tank) sends it a solo
    // GROUP_LIST before the other four are added. The bot processes that queued
    // packet a tick or two after Grouping has already installed the master, so the
    // install is overwritten from behind.
    //
    // Once lost it is ABSORBING: FindNewMaster only accepts a real player or a
    // self-mastered leader, and an all-bot party has neither, so nothing ever
    // restores it and the leader runs the entire clear on the slow path.
    //
    // Re-asserting is the fix rather than a workaround: the trigger is stock
    // behaviour we do not edit (module-side rule), it is level-triggered, and
    // SetMaster is a plain setter — a handful of pointer writes per second per
    // run. The first repair per run is still logged so a NEW clearing path would
    // announce itself (a non-tank name, or a repair long after setup) instead of
    // silently costing 10-30x think latency again.
    void ReassertMaster();

    Player* FindGm() const;
    Player* FindTank() const;

    // Pull Lab trace (trace=1): armed at Monitoring entry, closed and scored
    // first thing in Teardown while the party is still standing in the dungeon.
    void ArmTrace(Player* tank, AiObjectContext* ctx);
    void FinishTrace();
    bool _traceRequested = false;
    std::unique_ptr<DcLabRecorder> _trace;

    // --- run identity (set in Create) --------------------------------------
    std::atomic<Stage> _stage{Stage::SpawningBots};
    bool _done = false;             // world-thread only; manager erases on true
    std::string _dungeonToken;
    uint32 _mapId = 0;
    float _x = 0.f, _y = 0.f, _z = 0.f, _o = 0.f;
    uint32 _level = 0;
    bool _heroic = false;  // run at DUNGEON_DIFFICULTY_HEROIC
    // CoA keeps Heroic (1) and Mythic (2) modes on classic dungeons, which the
    // registry's heroicLevel does not know about; 0 leaves the module's choice.
    // On a raid map it is the raid difficulty (0 Normal, 1 Heroic, 2 Mythic,
    // 3 Ascended — CoA's flex-sized classic raid modes).
    uint8 _coaDifficulty = 0;
    bool _regear = false;  // roster run: regear each member in epics before the run

    // Is the run's map a RAID map (drives raid grouping, raid difficulty,
    // bind hygiene and the budget check's difficulty read)? Derived once from
    // the map store at InitIdentity.
    bool _isRaidMap = false;
    bool IsRaidMap() const { return _isRaidMap; }

    // Setup-stage timeout scaled to the party size (see the bases in the .cpp).
    uint32 Scaled(uint32 baseMs) const
    {
        return baseMs + 3000u * static_cast<uint32>(_slots.size());
    }
    // Gear ceiling this run's bots are rolled to, already resolved against the
    // playerbots conf (ilvl 0 = no cap, quality 0 = factory default). Frozen at
    // Create so the run is reproducible from its own record. Unused on roster
    // runs — real characters are never re-geared.
    DcTestGearTiers::Resolved _gear;
    // Hand-picked real player characters (`party=`) rather than pool bots. Gates
    // every path that would mutate what a character IS, and switches the login
    // to the masterless holder. See CreateFromRoster.
    bool _realChars = false;
    ObjectGuid _gmGuid;
    ObjectGuid _tankGuid;
    std::vector<Slot> _slots;
    DcTestRunRecord::Record _record;
    DcTestRun::Limits _limits;

    // --- scenario (Karazhan chess plan, T1; all inert on a full-dungeon row) --
    // Copied off the registry row at InitIdentity so the job never holds a
    // pointer into the catalogue.
    bool _isScenario = false;
    std::vector<uint32> _focus;             // roster entries the run is scoped to
    DcTestDungeonRegistry::SuccessPredicate _success;
    uint32 _successGraceMs = 0;
    // The predicate's latch + grace clock (pure — DcTestRunVerdict.h).
    DcTestRun::ScenarioGrace _grace;

    // --- run wing (Blackrock Spire/Depths: a map whose wing is chosen per run) -
    // The row's wing token when its map picks wings explicitly ("lbrs", "brd-uc"),
    // "" otherwise. Latched on the tank before the roster is read, so the roster,
    // bossesTotal and the run all see only that wing. `_wingMask` is the wing's
    // DungeonEncounter bits (0 = count every bit): it scopes the kill count and
    // the stale-instance guard, so an LBRS run never counts UBRS kills.
    std::string _runWing;
    uint32 _wingMask = 0;

    // --- stage bookkeeping --------------------------------------------------
    uint32 _stageMs = 0;      // time in current stage (stage timeouts)
    uint32 _totalMs = 0;      // time since Create (timeline t offsets)
    uint32 _monitorMs = 0;    // time in Monitoring (kernel elapsed)
    uint32 _monitorAccumMs = 0;
    std::size_t _provisionIdx = 0;
    bool _groupFormed = false;
    // Teleporting goes in two waves — leader first, then the rest — so the
    // party cannot be split across instance copies. See TickTeleporting.
    bool _teleportIssued = false;      // wave 1 (the leader) has been sent
    bool _followersTeleported = false; // wave 2 (everybody else) has been sent
    uint32 _lastTeleportMs = 0;        // stage time of the last transfer issued
    std::unordered_map<uint32, uint32> _combatMs;  // member guid low -> ms in combat while monitored
    // Equipped item entries per member (raw guid) when the run took it; the
    // teardown counts the slots that changed (record schema 15).
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> _equipBefore;
    std::unordered_map<uint32, int32> _lastManaPct; // member guid low -> last living mana %
    uint32 _tankAwayMs = 0;            // time the tank has spent off the run's map
    static constexpr uint32 TANK_AWAY_LIMIT_MS = 15 * 1000;
    static constexpr uint32 TELEPORT_RETRY_MS = 10 * 1000;
    void PrepareForTeleport(Player* bot) const;
    uint32 _destInstanceId = 0;        // the copy the leader landed in; 0 until it does
    uint8 _startBounces = 0;           // Starting -> Teleporting returns (a member left the copy)
    bool _spawnRetried = false;        // roster login re-issued once after a slow first window
    bool _dcOnIssued = false;
    // One-shot so ReassertMaster's diagnostic names the first repair per run
    // instead of once a second forever.
    bool _masterRepairLogged = false;

    // --- monitoring state ----------------------------------------------------
    // Stands in for the game clients this party does not have, so scripted
    // areatriggers still fire during a headless run. Armed on entry to
    // Monitoring, ticked unthrottled from Tick(). See DcTestAreaTriggers.h for
    // why the harness has to do this at all.
    DcTestAreaTriggers _areaTriggers;
    std::vector<BossRef> _roster;
    DcRunSteps _steps;  // bossesKilled / bossesTotal
    uint32 _lastMask = 0;
    std::unordered_set<uint32> _sharedDone;  // bosses already counted among those that share their number
    std::size_t _lastAnchors = 0;
    // The no-progress clock (pure — DcTestRunVerdict.h), which folds in the
    // leader's DcRunState::eventProgressSeq so a long scripted event's own
    // headway counts. _sinceProgressMs mirrors its value for the readers that
    // predate it (the freeze dump, the live snapshot).
    DcTestRun::ProgressClock _progressClock;
    uint32 _sinceProgressMs = 0;

    // One-shot live freeze dump, fired partway INTO the no-progress window
    // rather than at teardown. Teardown is too late for the question it answers:
    // by then the fight is over, and a holder that leashed home, despawned or
    // evaded in the intervening minutes is a different unit (or no unit) from
    // the one that actually wedged the run. This samples while the party is
    // still standing in the freeze. Re-armed whenever the run makes progress, so
    // a run that stalls twice reports both.
    bool _frozenDumpLogged = false;

    // Closing-distance progress: the nearest the party has ever been to the
    // CURRENT target, and which target that was. Re-armed on target change, so
    // each anchor gets its own approach measured from scratch.
    uint32 _bestDistEntry = 0;
    float _bestDist = -1.f;

    // Last tick's combat picture. Progress is a CHANGE in these, never a value:
    // "in combat" held true is the signature of the phantom-combat ghost-flag
    // deadlock, so treating combat itself as progress would make that bug
    // undetectable by construction. A real fight moves the victim's health
    // every sample; a wedged one moves nothing.
    bool _lastInCombat = false;
    ObjectGuid _lastVictim;
    uint32 _lastVictimHpPct = 0;

    uint32 _pausedForMs = 0;
    uint32 _stalledForMs = 0;
    uint32 _wipedForMs = 0;
    uint32 _noHealerForMs = 0;      // Observation::noHealerForMs
    uint32 _noHealerBosses = 0;     // bossesKilled when it last ran; a kill resets it
    // SetRunOptions (self-found parties).
    std::vector<std::pair<std::string, double>> _runOverrides;
    uint32 _wipeRetriesLeft = 0;
    // Self-found runs: a death no survivor can resurrect is revived beside a
    // survivor instead of ending the run; free unless it follows another within
    // LONE_REVIVE_FREE_MS (then it costs a wipe retry).
    bool _reviveLoneDeaths = false;
    uint32 _lastLoneReviveMs = 0;  // _monitorMs of the last one (0 = none)
    static constexpr uint32 LONE_REVIVE_FREE_MS = 5 * 60 * 1000;
    bool _wipeRetryDcOn = false;  // `dc on` again once the revived leader is in
    // Who was still standing the tick before the wipe latched — the last dead
    // member's name is the one worth naming in the fail reason.
    std::string _lastAliveMember;

    // What the party is fighting, latched so a wipe can be attributed to it.
    // TrackEngagement gathers the sample off live players; the fold rule
    // (including "a wipe never clears the latch") is DcTestRun::UpdateEngagement.
    DcTestRun::Engagement _engaged;

    // Alive/dead as of the previous monitor sample, per member, so TrackDeaths
    // fires on the alive->dead EDGE (and again after a rez, which is the point:
    // "died three times to the same pack" is the diagnosis). A guid absent from
    // the map is being seeded, never reported — the first sample must not file
    // a death for someone who was already down when monitoring opened.
    std::unordered_map<ObjectGuid, bool> _aliveLast;
    // Which member each mob was on at the previous sample (raw guids), for the
    // #11173 off-tank counts — DcTestRun::FoldOffTankAggro.
    std::unordered_map<std::uint64_t, std::uint64_t> _offTankLast;
    // Dispellable debuffs on each member at the previous sample (member, spell,
    // caster -> ms left) — DcTestRun::FoldDispelWatch.
    std::map<DcTestRun::DebuffKey, DcTestRun::DebuffLast> _dispelLast;
    // Per member, the longest friendly range of a known spell removing each
    // dispel type (index = SpellInfo::Dispel, 0 = cannot), read once per run.
    std::map<std::uint64_t, std::array<float, 5>> _dispelRangeYd;
    // Per member, its health and the harmful creature auras on it at the last
    // sample it was alive; TrackDeaths stamps them on the death (schema 19).
    struct HarmSample
    {
        int32_t hpPct = -1;
        std::vector<std::pair<std::uint32_t, std::string>> harm;
    };
    std::map<std::uint64_t, HarmSample> _harmLast;
    // Marker episodes per member (raw guid), newest last, kMarkerEpisodes kept.
    struct MarkerEpisodeSample
    {
        std::uint32_t markerSpell = 0;
        std::uint32_t t0 = 0;            // getMSTime() the marker was first seen
        float markerX = 0.0f, markerY = 0.0f;
        DcTestRunRecord::DeathEntry::MarkerPoint atAppear, at1s, at2s;
        bool hasAura = false;
        std::uint32_t casting = 0;
        std::string castingName;
    };
    static constexpr std::size_t kMarkerEpisodes = 4;
    std::map<std::uint64_t, std::deque<MarkerEpisodeSample>> _markerEpisodes;
    // Markers already filed (DynamicObject raw guid -> T0), pruned after 10 s.
    std::map<std::uint64_t, std::uint32_t> _markerSeen;
    // Executed playerbots actions, per member (DcTestRunActionTape).
    struct ActionTap
    {
        std::uint64_t guid = 0;
        PlayerbotAI* ai = nullptr;
        Engine* engine = nullptr;
        ActionExecutionListener* listener = nullptr;
    };
    std::vector<ActionTap> _actionTaps;
    std::map<std::uint64_t, std::shared_ptr<DcTestRunActionTape>> _actionTapes;
    // The tape as of the member's last living tick (seq, copy): the dead
    // engine keeps executing (release spirit...) after the killing blow.
    std::map<std::uint64_t, std::pair<std::uint32_t, std::deque<std::pair<std::string, std::uint32_t>>>>
        _actionsAlive;
    // The engagement latched at the most recent death. The live latch clears the
    // moment the survivors drop combat, so a run that ends on a failed rez has
    // nothing left to blame; this keeps the killer alive for the post-mortem.
    DcTestRun::Engagement _lastDeathEngaged;

    // Pull observation in flight. `_pullSeq` mirrors the leader's
    // DcPullContext::decisionSeq: a change is the edge that closes the previous
    // pull's record and opens the next, which is why the counter (and not the
    // target GUID) is what the governor exposes — a re-pull of the same pack
    // after a fizzle is a new pull and must not be folded into the old one.
    std::uint32_t _pullSeq = 0;
    bool _pullOpen = false;
    DcTestRunRecord::PullEntry _pullEntry;

    bool _wasPaused = false;

    // --- observer-written (any thread) --------------------------------------
    mutable std::mutex _obsMutex;
    bool _abortRequested = false;
    std::string _abortReason;
    bool _disableFired = false;
    bool _disableAllCleared = false;
    std::string _disableReason;
    std::string _lastStatusState;
};

#endif  // _PLAYERBOT_DCTESTRUNJOB_H
