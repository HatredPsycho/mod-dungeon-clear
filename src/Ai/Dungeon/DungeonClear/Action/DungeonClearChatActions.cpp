/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DungeonClearChatActions.h"
#include "DcAddonDetect.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Settings/DcSettings.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerLed.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerLedEvents.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTextQuery.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

#include "Config.h"
#include "Creature.h"
#include "Group.h"
#include "LFGMgr.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "InstanceScript.h"
#include "Ai/Dungeon/DungeonClear/Action/DcActionShared.h"
#include "Ai/Dungeon/DungeonClear/Data/DcRareBosses.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonEventRegistry.h"
#include "Ai/Dungeon/DungeonClear/Data/RoomAggroRegistry.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonWingRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/ChunkedPathfinder.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerbotCompat.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRezRecovery.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRunWing.h"
#include "Ai/Dungeon/DungeonClear/Util/DungeonClearUtil.h"
#include "Ai/Dungeon/DungeonClear/Util/DungeonEventExecutor.h"
#include "Ai/Dungeon/DungeonClear/Util/DungeonPathFollower.h"
#include "Ai/Dungeon/DungeonClear/Util/DcLeaderElection.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRealRunTracker.h"
#include "Ai/Dungeon/DungeonClear/Util/DcSocialQuarantine.h"
#include "Ai/Dungeon/DungeonClear/Value/DungeonBossesValue.h"
#include "Ai/Dungeon/DungeonClear/Value/DungeonClearStateValues.h"
#include "Playerbots.h"

#include <unordered_map>
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"

namespace
{
    // True when no online member of bot's group reads as a tank, and bot is the
    // lowest-guid bot among them (so a party hears it once, not once per bot).
    bool NoTankInGroupAndFirstBot(Player* bot)
    {
        Group* const group = bot->GetGroup();
        if (!group)
            return !PlayerbotAI::IsTank(bot);
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* const m = ref->GetSource();
            if (!m)
                continue;
            if (PlayerbotAI::IsTank(m))
                return false;
            if (GET_PLAYERBOT_AI(m) && m->GetGUID() < bot->GetGUID())
                return false;
        }
        return true;
    }

    // Refuse a dc command with a reason the issuer can actually receive.
    //
    // TellError whispers the bot's MASTER, and PlayerbotAI::TellError drops the
    // message outright when that master is itself a bot
    // (`GET_PLAYERBOT_AI(master)` bails before the error map). That is exactly
    // the headless `.dc test` case — the party's master is the test driver, a
    // fake-session bot — so every refusal reason vanished silently and the
    // harness's "see the server log for the bot's error chat" pointed at a line
    // nothing ever wrote. Log the ones that could reach nobody; a refusal a
    // real player can read still goes to chat only, so normal play stays quiet.
    void DcRefuse(PlayerbotAI* botAI, Player* bot, std::string const& why)
    {
        botAI->TellError(DcStatusPublisher::ForPlayer(botAI->GetMaster(), why));

        Player* master = botAI->GetMaster();
        if (!master || GET_PLAYERBOT_AI(master))
            LOG_WARN("playerbots.dungeonclear", "DC command refused for {}: {}",
                     bot ? bot->GetName() : "<unknown>", why);
    }

    // DungeonClear.AllowedDifficulties: the dungeon difficulties a realm lets
    // players run a clear in ("normal", "heroic", "mythic", comma separated,
    // case and spaces ignored). Returns the refused difficulty's display name,
    // or "" when this map is allowed. Raids are not covered, and neither are
    // all-bot test parties (`.dc test`), which must measure every mode.
    std::string RefusedDifficulty(Player* bot)
    {
        Map* map = bot->GetMap();
        if (!map || !map->IsDungeon() || map->IsRaid())
            return "";
        bool human = false;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref && !human; ref = ref->next())
                if (Player* m = ref->GetSource(); m && !GET_PLAYERBOT_AI(m))
                    human = true;
        if (!human)
            return "";

        uint32 const difficulty = uint32(map->GetDifficulty());
        char const* key = difficulty == 0 ? "normal" : difficulty == 1 ? "heroic" : "mythic";
        char const* shown = difficulty == 0 ? "Normal" : difficulty == 1 ? "Heroic" : "Mythic";

        std::string allowed = DcSettings::GetServerString("AllowedDifficulties", "normal,heroic,mythic");
        std::transform(allowed.begin(), allowed.end(), allowed.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        std::istringstream list(allowed);
        for (std::string item; std::getline(list, item, ',');)
        {
            item.erase(std::remove_if(item.begin(), item.end(), [](unsigned char c) { return std::isspace(c); }),
                       item.end());
            if (item == key)
                return "";
        }
        return shown;
    }

    bool IsAuthorized(Player* bot, Event const& event)
    {
        Player* owner = const_cast<Event&>(event).getOwner();
        if (!owner)
            return false;
        // Reject true bots, but allow self-bot players (a real player whose
        // own PlayerbotAI has master == bot). Without this exception the
        // moment a player enables bot self mode they would be silently
        // locked out of every dc command.
        if (GET_PLAYERBOT_AI(owner))
            if (!DcPlayerbotCompat::IsSelfBot(owner))
                return false;
        if (!bot || !bot->GetGroup())
            return false;
        if (bot->GetGroup()->IsMember(owner->GetGUID()))
            return true;
        // GM allowance: the `.dc test` harness (and a GM debugging a run)
        // issues dc commands at a bot party it is deliberately NOT a member
        // of — the whole point of a test run is a pure-bot group.
        return owner->GetSession() &&
               owner->GetSession()->GetSecurity() >= SEC_GAMEMASTER;
    }

    bool AnyPartyMemberDead(Player* bot)
    {
        if (!bot)
            return false;
        if (bot->isDead())
            return true;
        Group* group = bot->GetGroup();
        if (!group)
            return false;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || member == bot)
                continue;
            if (!DcPartyState::SameInstance(member, bot))
                continue;
            if (member->isDead())
                return true;
        }
        return false;
    }

    std::string FirstDeadName(Player* bot)
    {
        if (!bot)
            return "Someone";
        if (bot->isDead())
            return bot->GetName();
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (!member || member == bot)
                    continue;
                if (!DcPartyState::SameInstance(member, bot))
                    continue;
                if (member->isDead())
                    return member->GetName();
            }
        }
        return "Someone";
    }

    // Forcefully halt the tank's in-flight DC navigation when DC is turned off,
    // paused, or retargeted. The Advance/DoorBlocked glide is an escort spline
    // (MoveSplinePath -> EscortMovementGenerator at MOTION_SLOT_ACTIVE), and
    // stopping it is harder than it looks:
    //   - MotionMaster::Clear() removes the generator, but
    //     EscortMovementGenerator::DoFinalize() only clears unit states — it
    //     never stops the launched movespline, so the server keeps gliding the
    //     bot to the spline's endpoint.
    //   - Unit::StopMoving() early-returns once movespline->Finalized(), so it is
    //     NOT a reliable way to cancel a spline that is mid-flight or between
    //     windows.
    // StopMovingOnCurrentPos() is the reliable primitive: it DisableSpline()s and
    // launches a zero-length spline at the current position, forcibly overriding
    // whatever was playing. Clear() first so the escort generator can't recalc /
    // relaunch, then the override stops the unit dead. Stock follow reclaims the
    // slot on the next tick.
    void HaltAllMovement(Player* bot)
    {
        if (!bot)
            return;
        if (MotionMaster* mm = bot->GetMotionMaster())
            mm->Clear();
        bot->StopMovingOnCurrentPos();
    }

    // Clears the in-flight advanced-pull maneuver (phase / dwell timer / camp /
    // abort target) WITHOUT touching the pull-mode toggle. Used wherever the run
    // is interrupted (pause, skip, resume, go) so any maneuver mid-flight ends and
    // the party is released (the reaper sees a non-holding phase next tick), while
    // the player's pull-mode preference for the rest of the run is preserved.
    void ResetPullTransient(AiObjectContext* context)
    {
        // One owned struct, one reset: the whole advanced-pull FSM — phase, dwell
        // timer, camp, breadcrumb trail, abort + tag latches, and the Dynamic
        // verdict (decision + per-pack latch + re-check throttle) — clears in
        // lockstep. This is what makes the "stale latch survives pause/skip/resume"
        // bug class structurally impossible: there is exactly one thing to reset,
        // so a field can never be forgotten at one of the 8 call sites. The tag
        // latch and breadcrumb trail used to be omitted here, which is why a stale
        // tag from the previous engagement could make the next pull skip its run-in.
        context->GetValue<DcPullContext&>(DcKey::PullContext)->Get().Reset();
    }

    // Applies an advanced-pull preference (0 Off / 1 On / 2 Dynamic) to the live
    // run state: stores the tri-state setting, keeps the behavioral bool in
    // lock-step (true only for On — Dynamic, like Off, starts disarmed and hands
    // the bool to the per-tick governor), arms/revokes the leader's pull-session
    // daze immunity, and seeds the party camp at the tank's feet when arming On
    // so the party has a hold point before the first real pull marks a camp.
    // Leaving the armed On state (Off / Dynamic) tears down any in-flight
    // maneuver. Shared by `dc on` (which applies whatever preference was pre-set
    // while disabled) and DcPullAction (live toggles during a run).
    void ApplyPullSetting(Player* bot, AiObjectContext* context, uint32 setting)
    {
        bool const active = (setting == 1u);
        context->GetValue<uint32>(DcKey::PullSetting)->Set(setting);
        context->GetValue<bool>(DcKey::PullMode)->Set(active);
        DcLeaderSignal::SetLeaderDazeImmunity(bot, active);
        if (active)
            context->GetValue<DcPullContext&>(DcKey::PullContext)->Get().camp =
                Position(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        else
            ResetPullTransient(context);
    }

    // Shared resume path. Rebuilds the transient navigation cache so Advance
    // restarts fresh from the bot's current position, then clears the pause
    // flags (paused / reason / the auto-paused door). Boss progress (selected
    // boss, skipped set, sticky boss) is deliberately left intact — that is the
    // whole point of resume vs. a fresh `dc on`. Used by both the manual
    // `dc pause` resume branch and the door auto-resume; the caller announces
    // afterward (the two phrase it differently).
    void ResetForResume(AiObjectContext* context)
    {
        // One reset clears the whole approach FSM in lockstep — the stuck/
        // recovery counters, the pursuit/dead-end latches, the loot-yield anchor,
        // the position sentinel + committed boss, and the long-path cache state
        // (so the first Advance tick rebuilds fresh from here). See DcApproachState.
        context->GetValue<DcApproachState&>(DcKey::ApproachState)->Get().Reset();
        context->GetValue<std::string&>(DcKey::StallReason)->Get().clear();
        context->GetValue<std::string&>(DcKey::LastSaidReason)->Get().clear();
        context->GetValue<ObjectGuid>(DcKey::FallbackTarget)->Set(ObjectGuid::Empty);
        context->GetValue<ObjectGuid>(DcKey::EngageTrashTarget)->Set(ObjectGuid::Empty);
        context->GetValue<uint32>(DcKey::CurrentHop)->Set(0u);
        context->GetValue<ChunkedPathfinder::Result&>(DcKey::LongPath)->Reset();
        context->GetValue<DungeonFollowerState&>(DcKey::FollowerState)->Get() = DungeonFollowerState{};

        // Named pause-cluster teardown: paused flag + reason + auto-paused door in
        // lockstep. Boss progress is deliberately untouched — resume, not fresh run.
        DcRun::Of(context).OnResume();
        ResetPullTransient(context);
    }
}

namespace
{
    // "lbrs, ubrs" — the wing tokens a player can name on `layout`.
    std::string WingTokens(DungeonWingLayout const& layout)
    {
        std::string out;
        for (DungeonWing const& w : layout.wings)
            if (!w.token.empty())
                out += (out.empty() ? "" : ", ") + w.token;
        return out;
    }

    DungeonWingLayout const* ExplicitWingLayout(Player* bot)
    {
        DungeonWingLayout const* layout = DungeonWingRegistry::Get(bot->GetMapId());
        return layout && layout->isolated && layout->select == WingSelect::Explicit ? layout
                                                                                    : nullptr;
    }

    // Pick the run wing for `dc on [wing]` on an Explicit-select map (Blackrock
    // Spire): a named wing latches Explicit; a bare `dc on` re-reads where the
    // party stands (dropping any older fallback) and latches that, keeping an
    // Explicit/LFG choice already made for this instance. `out` is the wing the
    // run will clear, nullptr off such maps. False (after refusing) only for a
    // name that is not a wing of this map.
    bool PickRunWing(PlayerbotAI* botAI, Player* bot, std::string const& param,
                     DungeonWing const*& out)
    {
        out = nullptr;
        DungeonWingLayout const* layout = ExplicitWingLayout(bot);
        if (!layout)
            return true;  // a stray argument on an ordinary map changes nothing
        if (!param.empty())
        {
            DungeonWing const* wing = DungeonWingRegistry::FindWing(*layout, param);
            if (!wing)
            {
                DcRefuse(botAI, bot, "'" + param + "' is not a wing of this dungeon — use one of: " +
                                         WingTokens(*layout) + ".");
                return false;
            }
            DcRunWing::Set(bot, *wing, DcRunWing::Source::Explicit);
            out = wing;
            return true;
        }
        // A dungeon-finder group takes the wing it was formed for (LFG 30 Prison,
        // 276 Upper City, 32/44 LBRS/UBRS...), as the queue-fill job already does:
        // a real RDF group used to fall back to the default wing, so an Upper City
        // queue cleared the Detention Block instead.
        if (Group* group = bot->GetGroup(); group && group->isLFGGroup())
            if (DungeonWing const* wing = DungeonWingRegistry::WingForLfgDungeon(
                    bot->GetMapId(), sLFGMgr->GetDungeon(group->GetGUID())))
                if (DcRunWing::Set(bot, *wing, DcRunWing::Source::Lfg))
                {
                    out = wing;
                    return true;
                }
        DcRunWing::ClearFallback(bot);
        out = DcRunWing::Resolve(bot);
        if (out)
            DcRunWing::Set(bot, *out, DcRunWing::Source::Fallback);
        return true;
    }
}

namespace
{
    // The end of a run its tank no longer leads, without a word to the players: another tank has it.
    void EndQuietly(Player* tank, AiObjectContext* context)
    {
        DcRun::Of(context).Reset();
        DcRun::Of(context).keptInstance = 0;
        ResetForResume(context);
        ApplyPullSetting(tank, context, 2u);
        DcStatusPublisher::UnmarkActiveTank(tank->GetGUID());
        if (!tank->IsInWorld())
            return;  // its speed is read again where it arrives (DcStrategyGate::EndRunLeftBehind)
        HaltAllMovement(tank);
        tank->UpdateSpeed(MOVE_RUN, /*forced*/ true);
    }

    // `dc on` for `starter`: the group's other runs on this map end (its first tank was dead, and rises later).
    void EndOtherRuns(Player* starter)
    {
        Group* const group = starter->GetGroup();
        if (!group)
            return;
        std::vector<Player*> members;
        std::vector<DcLeaderElection::Tank> tanks;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* const member = ref->GetSource();
                member && GET_PLAYERBOT_AI(member) && member->FindMap() == starter->FindMap())
            {
                members.push_back(member);
                tanks.push_back({member->GetGUID().GetRawValue(), DcRun::Of(GET_PLAYERBOT_AI(member)).enabled});
            }
        for (int const i : DcLeaderElection::RunsToEnd(tanks, starter->GetGUID().GetRawValue()))
        {
            PlayerbotAI* const ai = GET_PLAYERBOT_AI(members[i]);
            LOG_INFO("playerbots.dungeonclear", "[DC:{}] run ended: {} starts one", members[i]->GetName(),
                     starter->GetName());
            DcRunWing::Inherit(DcRun::Of(GET_PLAYERBOT_AI(starter)).runWing, DcRun::Of(ai).runWing,
                               starter->GetInstanceId());
            DcActionShared::EndRun(ai, group, starter, "another tank starts a run");
        }
    }
}

void DcActionShared::EndRun(PlayerbotAI* tankAI, Group* group, Player* there, std::string const& reason)
{
    DcRealRunTracker::End(tankAI, reason);
    EndQuietly(tankAI->GetBot(), tankAI->GetAiObjectContext());
    if (!there || !there->IsInWorld())
        return;
    DcSocialQuarantine::ReleaseAll(there);
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* const member = ref->GetSource();
            member && member->IsInWorld() && member->GetMap() == there->GetMap() && GET_PLAYERBOT_AI(member))
            member->UpdateSpeed(MOVE_RUN, /*forced*/ true);  // the escort's boost, as in DisableDungeonClear
}

bool DcOnAction::Execute(Event event)
{
    if (!IsAuthorized(bot, event))
    {
        DcRefuse(botAI, bot, "Not authorized to enable dungeon clear");
        return false;
    }
    // Party chat fans `dc on` out to every bot the master owns, so non-leader
    // bots land here too — non-tanks AND, in a raid, non-leader (off-)tanks.
    // They don't lead the clear, but they must follow the leader while it runs.
    // That follow-tank behavior lives in the "dungeon clear" strategy, applied
    // to every bot at login; re-assert it here as a safety net (e.g. a bot that
    // logged in before contexts registered), then stay quiet — only the leader
    // announces. The follower's follow-tank trigger self-activates off the
    // leader's enabled flag via DungeonClearPartyTankValue, so nothing else is
    // needed for them. Leadership (FindLeaderTank) resolves to exactly one tank
    // bot — lowest-GUID in a party, the Main Tank / best-geared tank in a raid —
    // so exactly one bot takes the path below even with several tanks present.
    if (!DcLeaderSignal::IsDungeonClearLeader(bot))
    {
        if (Player* const tank = DcPlayerLed::FlaggedHuman(bot) ? nullptr : DcLeaderSignal::DeadTankToName(bot))
        {
            std::string const why = DcLeaderSignal::AreAllBotsDead(bot)
                                        ? std::string(DcLeaderSignal::ALL_BOTS_DEAD)
                                        : "Your tank " + tank->GetName() + " is dead: raise them first.";
            DcRefuse(botAI, bot, why);
            // A refusal goes to the bot's own player: tell the one who asked too.
            Player* const asker = event.getOwner();
            if (asker && asker != botAI->GetMaster() && !GET_PLAYERBOT_AI(asker))
                bot->Whisper(DcStatusPublisher::ForPlayer(asker, why), LANG_UNIVERSAL, asker);
        }
        if (!bot->IsAlive())
            return false;
        if (!botAI->HasStrategy("dungeon clear", BOT_STATE_NON_COMBAT))
            botAI->ChangeStrategy("+dungeon clear", BOT_STATE_NON_COMBAT);
        if (!botAI->HasStrategy("dungeon clear combat", BOT_STATE_COMBAT))
            botAI->ChangeStrategy("+dungeon clear combat", BOT_STATE_COMBAT);
        // No tank in the party at all (the role is read from talents: a warrior
        // with none reads as dps): nobody will ever lead, so say so rather than
        // leave the run to time out with no reason anywhere. Only when it is the
        // reason: in a dungeon, no player holding Main Tank, and no member of the
        // group (bot or player, alive or dead, here or elsewhere) reads as a
        // tank; and one bot speaks, the lowest guid, at most every 30s (the test
        // harness re-issues `dc on` every tick).
        if (!DcLeaderSignal::FindLeaderTank(bot) && bot->GetMap() && bot->GetMap()->IsDungeon() &&
            !DcPlayerLed::FlaggedHuman(bot) && NoTankInGroupAndFirstBot(bot))
        {
            thread_local std::unordered_map<ObjectGuid, uint32> lastSaid;
            uint32 const now = getMSTime();
            auto [it, fresh] = lastSaid.try_emplace(bot->GetGUID(), now);
            if (fresh || getMSTimeDiff(it->second, now) >= 30000)
            {
                it->second = now;
                DcRefuse(botAI, bot, "No tank in the party: the role is read from talents and spec.");
            }
        }
        return true;
    }
    if (!bot->GetMap() || !bot->GetMap()->IsDungeon())
    {
        DcRefuse(botAI, bot, "Not in a dungeon.");
        return false;
    }
    // Main Tank and DC are exclusive: while a player of the group holds the Main
    // Tank flag that player leads, and a DC run would take the lead from them. The
    // addon already keeps the two buttons apart; this is the server-side half,
    // for the chat command and an older addon.
    if (Player* const mainTank = DcPlayerLed::FlaggedHuman(bot))
    {
        std::string const why = mainTank->GetName() +
                                " is Main Tank: DC follows their lead. Say \"tank main off\" first to let DC run the dungeon.";
        DcStatusPublisher::SendAddonOnly(botAI, "CHAT	" + why);  // DcRefuse tells the rest
        DcRefuse(botAI, bot, why);
        return false;
    }
    // Scripted private instances (Manastorm and the like) build their own
    // layout and objectives at runtime; the dungeon routes and boss rosters
    // do not describe them.
    if (bot->GetMap()->IsScriptedPrivateInstance())
    {
        DcRefuse(botAI, bot, "Not available in this instance.");
        return false;
    }
    if (std::string const refused = RefusedDifficulty(bot); !refused.empty())
    {
        std::string const why = "Dungeon clear is not enabled for " + refused + " dungeons on this realm.";
        DcStatusPublisher::SendAddonOnly(botAI, "CHAT	" + why);  // DcRefuse tells the rest
        DcRefuse(botAI, bot, why);
        return false;
    }

    // Wing choice first: on Blackrock Spire it decides which boss list the
    // emptiness check below (and the whole run) sees.
    DungeonWing const* runWing = nullptr;
    if (!PickRunWing(botAI, bot, event.getParam(), runWing))
        return false;

    auto const& bosses = AI_VALUE(std::vector<DungeonBossInfo>, DcKey::DungeonBosses);
    if (bosses.empty())
    {
        DcRefuse(botAI, bot, "No bosses found for this map.");
        return false;
    }

    // A corpse only refuses enabling when the post-combat rez flow can't
    // recover it (feature off, or no living rez class) — otherwise the run
    // starts and the recovery immediately holds it while the rez happens.
    if (AnyPartyMemberDead(bot) && !DcRezRecovery::CanRecover(bot))
    {
        DcRefuse(botAI, bot, FirstDeadName(bot) + " is dead — rez and try again.");
        return false;
    }

    // Activate the "dungeon clear" strategy on the non-combat engine. This
    // is what installs the advance/engage/stall trigger ladder that actually
    // drives movement and logging; without it, flipping "enabled" below does
    // nothing (the triggers aren't on any engine to fire). The stock
    // playerbots tree no longer adds it via AiFactory — it must be applied
    // here so both input paths (chat keyword and `.dc` command) work.
    if (!botAI->HasStrategy("dungeon clear", BOT_STATE_NON_COMBAT))
        botAI->ChangeStrategy("+dungeon clear", BOT_STATE_NON_COMBAT);
    if (!botAI->HasStrategy("dungeon clear combat", BOT_STATE_COMBAT))
        botAI->ChangeStrategy("+dungeon clear combat", BOT_STATE_COMBAT);

    // Reset transient state and enable.
    EndOtherRuns(bot);
    DcRun::Of(context).enabled = true;
    // Raid runs flip the non-interference contract (boss stand-down; see
    // DcRunState). Map::IsDungeon() was verified above, so this is the honest
    // map type, stamped once for the run session.
    DcRun::Of(context).raidRun = bot->GetMap()->IsRaid();
    DcRun::Of(context).runGroup = bot->GetGroup() ? bot->GetGroup()->GetGUID() : ObjectGuid::Empty;
    DcRun::Of(context).runInstance = bot->GetInstanceId();
    // Register this tank with the event-driven status pusher so the server
    // begins emitting STATUS packets on state transitions (replacing the
    // addon's old 2s poll). The matching UnmarkActiveTank lives in every
    // disable path: dc off, skip-to-empty, and DisableDungeonClear.
    DcStatusPublisher::MarkActiveTank(bot->GetGUID());
    // Named pause-cluster teardown so a fresh run can never start paused / with a
    // stale reason or auto-paused door. (enabled was just set true above.)
    DcRun::Of(context).OnResume();
    ResetPullTransient(context);
    // Start the run already in whatever advanced-pull mode was requested. The
    // preference lives in `dungeon clear pull setting` and survives the disabled
    // window, so `dc pull off/on/dynamic` issued BEFORE `dc on` takes effect the
    // moment the run begins (default Off for a bot that never set it). Applied
    // after ResetPullTransient so the On-mode camp seed isn't wiped.
    // Back in the instance where the party died: the pull mode and the skipped
    // bosses are still what the player wants.
    bool const again = DcRun::Of(context).keptInstance && DcRun::Of(context).keptInstance == bot->GetInstanceId();
    ApplyPullSetting(bot, context, again ? DcRun::Of(context).keptPullSetting
                                           : AI_VALUE(uint32, DcKey::PullSetting));
    if (again)
        DcRun::Of(context).fastPulls = DcRun::Of(context).keptFastPulls;
    DcRun::Of(context).keptInstance = 0;
    DcRun::Of(context).selectedBossEntry = 0u;
    if (!again)
    {
        context->GetValue<std::unordered_set<uint32>&>(DcKey::Skipped)->Get().clear();
        DcRun::Of(context).givenUp.clear();
    }
    context->GetValue<std::unordered_set<uint32>&>(DcKey::ClearedAnchors)->Get().clear();
    context->GetValue<std::unordered_set<uint32>&>(DcKey::SeenBosses)->Get().clear();
    context->GetValue<std::unordered_set<uint32>&>(DcKey::SeenDueEvents)->Get().clear();
    context->GetValue<std::map<ObjectGuid, uint32>&>(DcKey::LootSkip)->Get().clear();
    // Fresh approach FSM: clears every stuck/recovery counter, the pursuit/dead-
    // end latches, the loot-yield anchor, the position sentinel + committed boss,
    // and the long-path cache state in lockstep. The cache reset (expires/target)
    // forces a fresh long-path build on the first Advance tick so a stale path
    // from a previous `dc on`/`dc off` cycle can't be reused. See DcApproachState.
    context->GetValue<DcApproachState&>(DcKey::ApproachState)->Get().Reset();
    context->GetValue<std::string&>(DcKey::StallReason)->Get().clear();
    context->GetValue<std::string&>(DcKey::LastSaidReason)->Get().clear();
    context->GetValue<std::string&>(DcKey::Phase)->Get().clear();
    context->GetValue<ObjectGuid>(DcKey::FallbackTarget)->Set(ObjectGuid::Empty);
    context->GetValue<ObjectGuid>(DcKey::EngageTrashTarget)->Set(ObjectGuid::Empty);
    context->GetValue<uint32>(DcKey::CurrentHop)->Set(0u);
    context->GetValue<ChunkedPathfinder::Result&>(DcKey::LongPath)->Reset();
    // The breadcrumb trail is part of the pull context already cleared by
    // ResetPullTransient above.
    context->GetValue<DungeonFollowerState&>(DcKey::FollowerState)->Get() = DungeonFollowerState{};
    // Drop any active submerged swim leg so a stale 3D route can't resume on the
    // next run (the drive path also self-invalidates, but this is the clean
    // teardown alongside the rest of the run state).
    context->GetValue<DungeonClearSwimState&>(DcKey::SwimState)->Get().Reset();

    // The rare bosses the setting leaves out: skipped as `dc skip` would, so
    // `dc go <boss>` still goes for one.
    std::string leftOut;
    if (!again && DcSettings::GetBool(bot, "SkipRareBosses"))
        leftOut = DcRareBosses::LeaveOut(
            AI_VALUE(std::vector<DungeonBossInfo>, DcKey::DungeonBosses),
            context->GetValue<std::unordered_set<uint32>&>(DcKey::Skipped)->Get(),
            [this] { DcTargeting::ResetCompletionLatchesForNewInstance(bot, context); },
            DcRareBosses::IsRare);

    // Real-run log (runs.jsonl for the dashboard): the run starts here, after
    // the cleared-anchor set was emptied above. A no-op for `.dc test` / lab
    // parties and for a `dc on` on the run already followed.
    DcRealRunTracker::Begin(botAI);

    std::optional<DungeonBossInfo> next = AI_VALUE(std::optional<DungeonBossInfo>, DcKey::NextDungeonBoss);
    std::string const target = next.has_value() ? next->name : "the next boss";
    // Say which wing was picked: a bare `dc on` at the shared Blackrock Spire
    // portal means LBRS, and `dc on ubrs` is the way to the other half.
    std::string const wingNote = runWing ? " — " + runWing->name : "";
    DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tDungeon clear enabled" + wingNote +
                                                   ". Heading to " + target + ".");
    if (!leftOut.empty())
        DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tBosses left out: " + leftOut +
                                                       ". Say 'dc go <boss>' to go for one.");
    if (again)
    {
        std::unordered_set<uint32> const& skipped =
            context->GetValue<std::unordered_set<uint32>&>(DcKey::Skipped)->Get();
        std::string names;
        for (DungeonBossInfo const& info : AI_VALUE(std::vector<DungeonBossInfo>, DcKey::DungeonBosses))
            if (skipped.count(info.entry))
                names += (names.empty() ? "" : ", ") + info.name;
        if (!names.empty())
            DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tStill skipped: " + names +
                                                           ". Say 'dc go <boss>' to go back for one.");
    }

    // Trigger instant status addon message update
    DcActionShared::RefreshStatus(botAI);
    return true;
}

void DcActionShared::HandOverRun(PlayerbotAI* from, PlayerbotAI* to)
{
    Player* const oldTank = from->GetBot();
    Player* const newTank = to->GetBot();
    AiObjectContext* const was = from->GetAiObjectContext();
    AiObjectContext* const now = to->GetAiObjectContext();

    DcRun::Of(now) = DcRun::Of(was);
    for (char const* const key : {DcKey::Skipped, DcKey::ClearedAnchors, DcKey::SeenBosses, DcKey::SeenDueEvents})
        now->GetValue<std::unordered_set<uint32>&>(key)->Get() = was->GetValue<std::unordered_set<uint32>&>(key)->Get();
    for (char const* const key : {DcKey::EventProgress, DcKey::ConditionalEventProgress})
        now->GetValue<DungeonEventProgress&>(key)->Get() = was->GetValue<DungeonEventProgress&>(key)->Get();
    for (char const* const key : {DcKey::StickyBoss, DcKey::RunInstance})
        now->GetValue<uint32>(key)->Set(was->GetValue<uint32>(key)->Get());
    now->GetValue<std::map<ObjectGuid, uint32>&>(DcKey::LootSkip)->Get() =
        was->GetValue<std::map<ObjectGuid, uint32>&>(DcKey::LootSkip)->Get();
    DcRealRunTracker::HandOver(oldTank->GetGUID(), newTank->GetGUID());
    DcSettings::MoveRun(oldTank->GetGUID(), newTank->GetGUID());

    uint32 const pullSetting = was->GetValue<uint32>(DcKey::PullSetting)->Get();
    bool const paused = DcRun::Of(was).paused;
    std::string const pauseReason = DcRun::Of(was).pauseReason;
    ObjectGuid const pausedDoor = DcRun::Of(was).pausedDoor;
    bool const heldByPlayer = DcRun::Of(was).heldByPlayer;
    EndQuietly(oldTank, was);

    DcRun::Of(now).enabled = true;
    ResetForResume(now);
    ApplyPullSetting(newTank, now, pullSetting);
    DcRun::Of(now).paused = paused;
    DcRun::Of(now).pauseReason = pauseReason;
    DcRun::Of(now).pausedDoor = pausedDoor;
    DcRun::Of(now).heldByPlayer = heldByPlayer;
    now->GetValue<std::vector<DungeonBossInfo>>(DcKey::DungeonBosses)->Reset();
    now->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Reset();
    if (!to->HasStrategy("dungeon clear", BOT_STATE_NON_COMBAT))
        to->ChangeStrategy("+dungeon clear", BOT_STATE_NON_COMBAT);
    if (!to->HasStrategy("dungeon clear combat", BOT_STATE_COMBAT))
        to->ChangeStrategy("+dungeon clear combat", BOT_STATE_COMBAT);
    DcStatusPublisher::MarkActiveTank(newTank->GetGUID());

    LOG_INFO("playerbots.dungeonclear", "[DC:{}] takes the run over from {}", newTank->GetName(), oldTank->GetName());
    if (oldTank->GetGroup() != newTank->GetGroup())
        DcStatusPublisher::SendAddonMessage(to, "CHAT\t" + oldTank->GetName() + " has left: " + newTank->GetName() +
                                                    " leads the clear now.");
    else
        DcStatusPublisher::SendAddonMessage(to, "CHAT\t" + newTank->GetName() +
                                                    " is Main Tank and leads the clear now.");
    RefreshStatus(to);
}

namespace
{
    constexpr char const* PAUSED_OFFLINE = "paused while you were offline";
}

void DcActionShared::PauseOffline(PlayerbotAI* botAI)
{
    Player* const bot = botAI->GetBot();
    AiObjectContext* const context = botAI->GetAiObjectContext();
    DcRunState& run = DcRun::Of(context);
    // Stopped at a door, the run would go on by itself once it opens: that one is held too.
    if (!run.enabled || (run.paused && run.pausedDoor.IsEmpty()))
        return;

    run.paused = true;
    run.heldByPlayer = false;
    run.pausedDoor = ObjectGuid::Empty;
    run.pauseReason = PAUSED_OFFLINE;
    ResetPullTransient(context);
    if (!bot->IsInCombat())
        HaltAllMovement(bot);
    LOG_INFO("playerbots.dungeonclear", "[DC:{}] paused, no player is online", bot->GetName());
    RefreshStatus(botAI);
}

bool DcActionShared::PausedOffline(PlayerbotAI* botAI)
{
    DcRunState const& run = DcRun::Of(botAI);
    return run.enabled && run.paused && run.pauseReason == PAUSED_OFFLINE;
}

bool DcOffAction::Execute(Event event)
{
    if (!IsAuthorized(bot, event))
    {
        DcRefuse(botAI, bot, "Not authorized to disable dungeon clear");
        return false;
    }

    // Non-leader followers have nothing to disable: their follow-tank trigger
    // deactivates on its own the instant the leader clears its enabled flag
    // (DungeonClearPartyTankValue then returns null), so they revert to
    // following the player automatically. Leave the inert strategy installed
    // and stay quiet — they must NOT strip it, or they'd stop following the
    // leader on a subsequent `dc on`.
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;

    // The full run/pull teardown — enabled flag, pause state, pull setting→Dynamic,
    // pull-mode bool, daze-immunity revoke, selected boss, approach + pull FSM
    // resets, loot-skip/phase clears, long-path + follower-state resets, and the
    // addon status push — now lives in ONE place so the chat `dc off` path stays in
    // lockstep with the auto-disable paths (party death / all-cleared / map-exit),
    // which all route through DisableDungeonClear. This closes the drift where
    // those paths never revoked the leader's daze immunity. The same "CHAT\t<reason>"
    // addon line and `dc status` refresh are emitted inside it.
    DcActionShared::DisableDungeonClear(botAI, "Dungeon clear disabled.");

    // dc-off-only extras the shared teardown doesn't cover: clear the fallback
    // target, then hard-stop any in-flight advance/engage spline so the bot visibly
    // halts the instant the player says `dc off` (without this a queued spline runs
    // on to its endpoint and the bot looks like it ignored the command for several
    // seconds). See HaltAllMovement for why this can't gate on isMoving(). The
    // "dungeon clear" strategy stays installed but inert — it stays resident on
    // every bot via the login script regardless.
    context->GetValue<ObjectGuid>(DcKey::FallbackTarget)->Set(ObjectGuid::Empty);
    HaltAllMovement(bot);
    return true;
}

bool DcSkipAction::Execute(Event event)
{
    if (!IsAuthorized(bot, event))
    {
        DcRefuse(botAI, bot, "Not authorized to skip");
        return false;
    }
    // Only the leader owns the run state. Non-leaders reached via the party-chat
    // keyword fan-out stay quiet (the command/addon path already targets only
    // the leader). Without this they'd each error "not enabled".
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;
    if (!DcRun::Of(context).enabled)
    {
        DcRefuse(botAI, bot, "Dungeon clear is not enabled.");
        return false;
    }

    // The run paused itself at this boss: he is what the player leaves behind, even
    // when the event that should open him is still due. Leaving him lifts the pause.
    if (DcRunState& run = DcRun::Of(context); run.paused && run.impasseAt)
        if (std::optional<DungeonBossInfo> const stuck =
                AI_VALUE(std::optional<DungeonBossInfo>, DcKey::NextDungeonBoss);
            stuck && stuck->entry == run.impasseAt)
        {
            run.OnResume();
            // With him goes what opens him: a repeatable event would stay due with the
            // guard nobody can reach still standing, and hold the tank there.
            for (DungeonEvent const* ev :
                 DungeonEventRegistry::Opening(bot->GetMapId(), DcDifficulty::Of(bot->GetMap()), stuck->entry))
            {
                uint32 const latchKey = DungeonEventExecutor::ConditionalLatchKey(ev->id);
                AI_VALUE(std::unordered_set<uint32>&, DcKey::ClearedAnchors).insert(latchKey);
                AI_VALUE(std::unordered_set<uint32>&, DcKey::Skipped).insert(latchKey);
            }
            DcActionShared::SkipBoss(botAI, *stuck);
            return true;
        }

    // A due off-path CONDITIONAL event preempts the boss pull (trigger rel 31),
    // so a `dc skip` while one is active should retire THAT event — latch its
    // synthetic key cleared+skipped so it stops firing — rather than skipping the
    // boss behind it. Required events that the bot can't drive are unstuck here.
    if (Map* map = bot->GetMap())
    {
        if (DungeonEvent const* ev =
                DungeonEventExecutor::FindDueConditionalEvent(bot, context, map->GetId()))
        {
            uint32 const latchKey = DungeonEventExecutor::ConditionalLatchKey(ev->id);
            auto& cleared =
                context->GetValue<std::unordered_set<uint32>&>(DcKey::ClearedAnchors)->Get();
            cleared.insert(latchKey);
            context->GetValue<std::unordered_set<uint32>&>(DcKey::Skipped)->Get().insert(latchKey);
            context->GetValue<std::string&>(DcKey::StallReason)->Get().clear();
            context->GetValue<std::string&>(DcKey::LastSaidReason)->Get().clear();
            DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tSkipped event '" + ev->name + "'.");
            DcActionShared::RefreshStatus(botAI);
            return true;
        }
    }

    std::optional<DungeonBossInfo> current = AI_VALUE(std::optional<DungeonBossInfo>, DcKey::NextDungeonBoss);
    if (!current.has_value())
    {
        DcRefuse(botAI, bot, "No current boss to skip.");
        return false;
    }

    DcActionShared::SkipBoss(botAI, *current);
    return true;
}

bool DcStatusAction::Execute(Event event)
{
    // Only the leader reports — both the command/addon dispatch and the internal
    // refresh calls (from dc on/off/skip/go/pause) run on the leader, while the
    // party-chat keyword fans out to every bot. Without this gate a raid's
    // non-leader tanks would each emit a duplicate STATUS line to the addon.
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;

    bool const enabled = DcRun::Of(context).enabled;
    std::optional<DungeonBossInfo> next = AI_VALUE(std::optional<DungeonBossInfo>, DcKey::NextDungeonBoss);
    auto const& skipped = AI_VALUE(std::unordered_set<uint32>&, DcKey::Skipped);
    std::string const& stall = AI_VALUE(std::string&, DcKey::StallReason);

    std::string const param = event.getParam();
    bool const silent = (param == "addon" || param == "silent");

    if (!silent)
    {
        std::ostringstream msg;
        msg << "Dungeon clear: " << (enabled ? "on" : "off")
            << ". Next boss: " << (next.has_value() ? next->name : "none")
            << ". Skipped: " << skipped.size() << ".";
        if (!stall.empty())
            msg << " Stalled: " << stall;
        // "refresh" follows a line that already said what happened: only the panel
        // needs this one.
        if (param == "refresh")
            DcStatusPublisher::SendAddonOnly(botAI, "CHAT\t" + msg.str());
        else
            DcStatusPublisher::SendAddonMessage(botAI, "CHAT\t" + msg.str());
    }

    // The STATUS payload itself is built by the shared helper so the on-demand
    // path here and the event-driven change-detector (TickStatusPushes) emit
    // byte-identical strings and can never drift. PushStatus also refreshes the
    // detector's "last pushed" snapshot for this tank, so an explicit `dc
    // status` won't trigger a redundant push on the following tick.
    DcStatusPublisher::PushStatus(botAI);
    return true;
}

// `dc wing [wing]` — show or choose the run wing on a map whose wings are picked
// per run (Blackrock Spire: lbrs / ubrs). Choosing one mid-run retargets the
// clear at once; it is also what `dc on <wing>` does before enabling.
bool DcWingAction::Execute(Event event)
{
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;
    if (!IsAuthorized(bot, event))
    {
        DcRefuse(botAI, bot, "Not authorized to change the dungeon clear wing");
        return false;
    }
    DungeonWingLayout const* layout = bot->GetMap() ? ExplicitWingLayout(bot) : nullptr;
    if (!layout)
    {
        DcRefuse(botAI, bot, "This dungeon has no wing to choose.");
        return false;
    }

    std::string const param = event.getParam();
    if (!param.empty())
    {
        DungeonWing const* wing = DungeonWingRegistry::FindWing(*layout, param);
        if (!wing)
        {
            DcRefuse(botAI, bot, "'" + param + "' is not a wing of this dungeon — use one of: " +
                                     WingTokens(*layout) + ".");
            return false;
        }
        DcRunWing::Set(bot, *wing, DcRunWing::Source::Explicit);
    }

    DungeonWing const* current = DcRunWing::Resolve(bot);
    std::string msg = "Dungeon clear wing: " + (current ? current->name + " (" + current->token + ")"
                                                        : std::string("none")) +
                      ". Wings: " + WingTokens(*layout) + ".";
    DcStatusPublisher::SendAddonMessage(botAI, "CHAT\t" + msg);
    botAI->DoSpecificAction("dc status", Event("dc", "silent", const_cast<Event&>(event).getOwner()), true);
    return true;
}

bool DcBossesAction::Execute(Event event)
{
    // Only the leader answers the boss-list request — the addon tracks the
    // leader, and the chat-keyword fan-out would otherwise have every raid tank
    // reply with a duplicate list.
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;

    // Clear stale completion latches the first time the leader builds the list in a
    // new instance. This action answers the addon's boss-list request even while DC
    // is OFF — when NextDungeonBossValue (the other caller) isn't running — so it
    // must do the new-instance reset itself, or a re-entered dungeon shows a
    // completed objective/event as "Done" until the player toggles dc on.
    DcTargeting::ResetCompletionLatchesForNewInstance(bot, context);

    auto const& bosses = AI_VALUE(std::vector<DungeonBossInfo>, DcKey::DungeonBosses);

    std::string const param = event.getParam();
    bool const silent = (param == "addon" || param == "silent");

    DcStatusPublisher::SendAddonMessage(botAI, "BOSS_START");

    if (bosses.empty())
    {
        if (!silent)
            DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tNo bosses found for this map.");
        DcStatusPublisher::SendAddonMessage(botAI, "BOSS_END");
        return true;
    }

    auto const& skipped = AI_VALUE(std::unordered_set<uint32>&, DcKey::Skipped);
    auto const& cleared = AI_VALUE(std::unordered_set<uint32>&, DcKey::ClearedAnchors);
    auto& seen = AI_VALUE(std::unordered_set<uint32>&, DcKey::SeenBosses);

    // The completed-encounter mask is the authoritative "the group killed it"
    // signal: Map::UpdateEncounterState (driven from KillRewarder) flips bit
    // (1 << DungeonEncounter.dbc index), and BossSpawnIndex stores that exact
    // index in encounterIndex, so the bit lines up directly. This is the same
    // kill record NextDungeonBossValue uses to advance the clear — see the long
    // note there on why GetCompletedEncounterMask is correct and GetBossState is
    // not. Reading kill state from the mask (and not from corpse presence) is the
    // crux of the fix: a boss corpse despawns about a minute after death, so the
    // old "present-but-no-live-creature == dead" heuristic made every killed boss
    // silently flip from "dead" to "missing" the moment its body vanished.
    uint32 const completedMask = DcTargeting::CompletedEncounterMask(bot);

    // Resolve the room-aggro anchor boss (the first room-aggro boss in this
    // wing-filtered list) up front — a room-aggro pre-clear event has no boss
    // entry of its own, so it folds onto that boss's row. Computed here (before
    // the boss loop) because the boss rows below carry the folded annotation.
    bool haveRoomAggroBoss = false;
    uint32 roomAggroBossEntry = 0;
    uint32 roomAggroBossKey = 0;
    for (DungeonBossInfo const& info : bosses)
    {
        if (info.kind != DungeonAnchorKind::Boss)
            continue;
        if (!RoomAggroRegistry::Find(bot->GetMapId(), info.entry))
            continue;
        if (!haveRoomAggroBoss || BossOrderKey(info) < roomAggroBossKey)
        {
            roomAggroBossEntry = info.entry;
            roomAggroBossKey = BossOrderKey(info);
            haveRoomAggroBoss = true;
        }
    }

    // A conditional event that gates a specific boss (PanelBeforeBoss, or a
    // room-aggro pre-clear) is shown FOLDED into that boss's row as a small
    // sub-line — not as its own row with a "Go" button that can't resolve (the
    // event isn't a creature, so `dc go <latchKey>` used to fail with "boss
    // doesn't exist"). Build a per-boss-entry annotation here and remember which
    // events were folded so the standalone-event loop below skips them. Events
    // with no gated boss stay standalone (rendered read-only addon-side).
    std::map<uint32, std::string> eventAnnotation;  // boss/objective entry -> note
    std::unordered_set<uint32> foldedEventIds;
    // A faction-specific event (panelTeam set) is shown only to its own team —
    // the activation predicate already gates execution by team, so the other
    // faction would only ever see a row it can never act on.
    TeamId const myTeam = bot->GetTeamId();
    auto const hiddenForTeam = [myTeam](DungeonEvent const* ev)
    {
        return ev->panelTeam != TEAM_NEUTRAL && ev->panelTeam != myTeam;
    };
    // Difficulty-gated events are hidden from the other difficulty's panel.
    DcDiffKey const panelDifficulty = DcDifficulty::Of(bot->GetMap());

    for (DungeonEvent const* ev : DungeonEventRegistry::Conditional(bot->GetMapId(), panelDifficulty))
    {
        if (hiddenForTeam(ev))
            continue;
        uint32 gatedEntry = ev->panelGatesBossEntry;
        if (!gatedEntry && DungeonEventRegistry::IsRoomAggroPreClear(*ev) && haveRoomAggroBoss)
            gatedEntry = roomAggroBossEntry;
        if (!gatedEntry)
            continue;

        // The gated anchor must actually be in this (wing-filtered) list, else
        // the event belongs to another wing — leave it for the standalone loop,
        // which applies the same wing guard. Capture the gated boss's kill state
        // while we're here (needed for room-aggro pre-clears, below).
        bool present = false;
        bool gatedBossKilled = false;
        for (DungeonBossInfo const& info : bosses)
            if (info.entry == gatedEntry)
            {
                present = true;
                gatedBossKilled = DcTargeting::BossDone(bot->GetMap(), info.entry, info.encounterIndex,
                                                        info.sharedIndex, completedMask);
                break;
            }
        if (!present)
            continue;

        uint32 const lk = DungeonEventExecutor::ConditionalLatchKey(ev->id);
        // Pending is the common case while clearing — leave it unsuffixed so the
        // (already long) event name fits the panel sub-line without truncating;
        // only the terminal states get a tag.
        std::string note = ev->name;
        bool done = cleared.count(lk) != 0;
        bool wasSkipped = !done && skipped.count(lk) != 0;
        // A room-aggro PRE-CLEAR is intentionally never latched — it is repeatable
        // per boss (see DcEngageActions, "The event is never latched"), so its
        // ConditionalLatchKey never lands in `cleared` and the suffix above would
        // stay pending forever. Its completion is the room being cleared, which is
        // guaranteed once the gated boss is killed (the boss can't be pulled until
        // the room is down). Mirror the gated boss's terminal state so the folded
        // note still flips to (done)/(skipped) on the panel.
        if (DungeonEventRegistry::IsRoomAggroPreClear(*ev))
        {
            if (gatedBossKilled)
                done = true;
            else if (skipped.count(gatedEntry))
                wasSkipped = true;
        }
        // A repeatable event is never latched either (its condition is what ends
        // it); once the boss it opens the way to is dead, it is done.
        else if (ev->repeatable && gatedBossKilled)
            done = true;
        if (done)
            note += " (done)";
        else if (wasSkipped)
            note += " (skipped)";

        std::string& slot = eventAnnotation[gatedEntry];
        slot = slot.empty() ? note : slot + " | " + note;
        foldedEventIds.insert(ev->id);
    }

    // On a map whose wing is chosen per run (Blackrock Spire) the panel also lists
    // the OTHER wing's bosses, labelled with their wing, so a party that came in
    // for LBRS can see UBRS and `Go` there (DcGoAction switches the run wing).
    // They are display rows only: the run itself — next boss, all-cleared, the
    // terminal boss — still reads the wing-filtered `bosses`.
    std::vector<DungeonBossInfo> panelRows = bosses;
    if (ExplicitWingLayout(bot))
    {
        std::unordered_set<uint32> listed;
        for (DungeonBossInfo const& info : bosses)
            listed.insert(info.entry);
        for (DungeonBossInfo const& info : DungeonBossesValue::AllWings(bot))
            if (!listed.count(info.entry))
                panelRows.push_back(info);
    }

    for (DungeonBossInfo const& info : panelRows)
    {
        // Travel objectives (BossRosterRegistry) are not creatures and carry no
        // kill-bit — their completion is the cleared-anchor latch. Report them
        // as a labelled line so the panel shows the event waypoint and whether
        // the tank has reached it.
        if (info.kind == DungeonAnchorKind::Objective)
        {
            std::string const objStatus =
                cleared.count(info.entry) ? "dead"
                : skipped.count(info.entry) ? "skipped"
                                            : "alive";
            std::string const objName = "Objective: " + info.name;
            auto const annIt = eventAnnotation.find(info.entry);
            std::string const ann = annIt != eventAnnotation.end() ? annIt->second : "";

            // The panel sort key is BossOrderKey (the orderOverride when set,
            // else encounterIndex), so a reordered anchor lands in its clear-path
            // slot — e.g. Stratholme's Barthilas ahead of the ziggurats. Field 9
            // (wing) is empty for objectives; field 10 carries any folded event
            // note (e.g. the gong that gates this anchor).
            std::ostringstream objMsg;
            objMsg << "BOSS\t" << info.entry << "\t" << BossOrderKey(info) << "\t"
                   << objName << "\t" << objStatus << "\t"
                   << static_cast<int>(info.x) << "\t" << static_cast<int>(info.y) << "\t"
                   << static_cast<int>(info.z) << "\t\t" << ann;
            DcStatusPublisher::SendAddonMessage(botAI, objMsg.str());

            if (!silent)
            {
                std::ostringstream line;
                line << BossOrderKey(info) << ". " << objName << " @ ("
                     << static_cast<int>(info.x) << ", " << static_cast<int>(info.y) << ", "
                     << static_cast<int>(info.z) << ") [" << objStatus << "]";
                DcStatusPublisher::SendAddonMessage(botAI, "CHAT\t" + line.str());
            }
            continue;
        }

        bool const killed =
            DcTargeting::BossDone(bot->GetMap(), info.entry, info.encounterIndex, info.sharedIndex, completedMask);
        bool const liveOnMap = DcTargeting::FindLiveCreatureOnMap(bot, info.entry) != nullptr;
        // Only scan a second time for a corpse when there's no live instance.
        bool const corpseOnMap =
            !liveOnMap && DcTargeting::IsCreaturePresentOnMap(bot, info.entry);

        // Remember every boss we've actually seen alive this run so a later
        // disappearance reads as "missing" rather than an unreached boss whose
        // grid simply hasn't loaded yet.
        if (liveOnMap)
            seen.insert(info.entry);

        // alive   — in zone and the group has not killed it
        // dead    — the group has killed it (kill mask, or a corpse on the floor
        //           for the brief window before the mask flips)
        // missing — was seen alive earlier, is now gone, and was not killed
        // skipped — user/AI chose to pass it by (only while it's still alive)
        std::string statusStr;
        if (killed || corpseOnMap)
            statusStr = "dead";
        else if (skipped.count(info.entry))
            statusStr = "skipped";
        else if (liveOnMap)
            statusStr = "alive";
        else if (seen.count(info.entry))
            statusStr = "missing";
        else
            statusStr = "alive";  // exists in the instance, grid not yet loaded

        // Wing label for split maps (empty for single-wing dungeons). On a
        // whole-dungeon Maraudon run this is the only place the wing surfaces
        // — the boss list still holds every boss, it's just annotated by region.
        std::string const wing = DungeonWingRegistry::WingName(bot->GetMapId(), info.entry);
        auto const annIt = eventAnnotation.find(info.entry);
        std::string const ann = annIt != eventAnnotation.end() ? annIt->second : "";

        // Wing (field 9) and the folded-event note (field 10) are appended as
        // trailing fields; older addons that read only the leading fields ignore
        // them, so the protocol stays compatible. The event note is the sub-line
        // the panel renders under a boss whose gating event(s) fold into its row.
        std::ostringstream addonMsg;
        addonMsg << "BOSS\t"
                 << info.entry << "\t"
                 << BossOrderKey(info) << "\t"
                 << info.name << "\t"
                 << statusStr << "\t"
                 << static_cast<int>(info.x) << "\t"
                 << static_cast<int>(info.y) << "\t"
                 << static_cast<int>(info.z) << "\t"
                 << wing << "\t" << ann;

        DcStatusPublisher::SendAddonMessage(botAI, addonMsg.str());

        if (!silent)
        {
            std::ostringstream line;
            line << BossOrderKey(info) << ". " << info.name;
            if (!wing.empty())
                line << " [" << wing << "]";
            line << " @ (" << static_cast<int>(info.x) << ", "
                 << static_cast<int>(info.y) << ", "
                 << static_cast<int>(info.z) << ") [" << statusStr << "]";

            DcStatusPublisher::SendAddonMessage(botAI, "CHAT\t" + line.str());
        }
    }

    // A room-aggro PRE-CLEAR event (IsRoomAggroPreClear) must be DONE before its
    // boss is pulled, so it has to sort just BEFORE that boss in the panel — not
    // at the end like an off-path gate. The addon sorts purely by the index field
    // (and renders the ordinal position, never the raw index), so we give such an
    // event a fractional index of (lowest room-aggro boss index in this list)
    // - 0.5: it lands immediately ahead of the boss it gates and the panel
    // renumbers cleanly. Computed here from the wing-filtered boss list so a split
    // map only considers the bosses actually shown.
    bool haveRoomAggroIndex = false;
    uint32 roomAggroBossIndex = 0;
    for (DungeonBossInfo const& info : bosses)
    {
        if (info.kind != DungeonAnchorKind::Boss)
            continue;
        if (!RoomAggroRegistry::Find(bot->GetMapId(), info.entry))
            continue;
        if (!haveRoomAggroIndex || BossOrderKey(info) < roomAggroBossIndex)
        {
            roomAggroBossIndex = BossOrderKey(info);
            haveRoomAggroIndex = true;
        }
    }

    // Off-path CONDITIONAL events (DungeonEventRegistry) are not in the boss list
    // — surface them too so the player can see a pending gate (e.g. "free the
    // prisoner") and `dc skip` past it if a bot can't drive it. Listed as a BOSS
    // line with a synthetic entry (the latch key); status is the latch state.
    // Room-aggro pre-clears sort just before their boss (see above); every other
    // off-path event uses index 99 so it sorts last.
    for (DungeonEvent const* ev : DungeonEventRegistry::Conditional(bot->GetMapId(), panelDifficulty))
    {
        // Faction-specific events are hidden from the other team's panel.
        if (hiddenForTeam(ev))
            continue;

        // Events that gate a boss were folded into that boss's row in the pre-pass
        // above — don't also surface them as their own (Go-less) line.
        if (foldedEventIds.count(ev->id))
            continue;

        // A room-aggro pre-clear gates one specific boss and is meaningful only
        // in that boss's wing. On a split map (Scarlet Monastery) the boss list
        // above is wing-filtered, so haveRoomAggroIndex is true only when the
        // current wing actually holds a room-aggro boss. If it doesn't, this
        // event belongs to another wing — hide it, or "Clear the Cathedral"
        // would surface in the Armory, Library and Graveyard too.
        if (DungeonEventRegistry::IsRoomAggroPreClear(*ev) && !haveRoomAggroIndex)
            continue;

        // Wing scoping for split maps (Dire Maul): an event anchored to a specific
        // boss (panelGatesBossEntry / panelSortAfterBossEntry) belongs to that
        // boss's wing. The boss list above is wing-filtered, so if the anchor boss
        // isn't in it, this event is in another wing — hide it. This is the guard
        // the fold pre-pass promises when it declines an out-of-wing gated event;
        // without it the Gordok doors (anchored to North bosses) surfaced in the
        // Dire Maul East/West panels too.
        if (uint32 const wingBoss = ev->panelGatesBossEntry
                                        ? ev->panelGatesBossEntry
                                        : ev->panelSortAfterBossEntry)
        {
            bool inWing = false;
            for (DungeonBossInfo const& info : bosses)
                if (info.entry == wingBoss)
                {
                    inWing = true;
                    break;
                }
            if (!inWing)
                continue;
        }

        uint32 const latchKey = DungeonEventExecutor::ConditionalLatchKey(ev->id);
        std::string const evStatus =
            cleared.count(latchKey) ? "dead"
            : skipped.count(latchKey) ? "skipped"
                                      : "alive";
        std::string const evName = "Event: " + ev->name;

        // Default off-path position; room-aggro pre-clears slot in ahead of their
        // gated boss with a "<bossIndex>-0.5" fractional index (guarding the
        // unsigned underflow when the boss itself sits at index 0).
        std::string idxField = "99";
        if (DungeonEventRegistry::IsRoomAggroPreClear(*ev) && haveRoomAggroIndex)
            idxField = roomAggroBossIndex == 0
                           ? "-0.5"
                           : std::to_string(roomAggroBossIndex - 1) + ".5";
        else if (ev->panelGatesBossEntry)
        {
            // A prerequisite event (e.g. the gong before Tuten'kash) sorts just
            // ahead of the boss it gates, using the same fractional-index trick
            // as the room-aggro pre-clear so the panel renumbers cleanly.
            for (DungeonBossInfo const& info : bosses)
                if (info.entry == ev->panelGatesBossEntry)
                {
                    uint32 const k = BossOrderKey(info);
                    idxField = k == 0 ? "-0.5" : std::to_string(k - 1) + ".5";
                    break;
                }
        }
        else if (ev->panelSortAfterBossEntry)
        {
            // A follow-on gate (e.g. SFK's courtyard door after Rethilgore) sorts
            // just AFTER the named boss: "<bossKey>.5" lands between that boss and
            // the next one, so the panel renders the event as the very next row.
            for (DungeonBossInfo const& info : bosses)
                if (info.entry == ev->panelSortAfterBossEntry)
                {
                    idxField = std::to_string(BossOrderKey(info)) + ".5";
                    break;
                }
        }

        std::ostringstream evMsg;
        evMsg << "BOSS\t" << latchKey << "\t" << idxField << "\t" << evName << "\t"
              << evStatus << "\t0\t0\t0\t";
        DcStatusPublisher::SendAddonMessage(botAI, evMsg.str());

        if (!silent)
            DcStatusPublisher::SendAddonMessage(botAI, "CHAT\t" + evName + " [" + evStatus + "]");
    }

    DcStatusPublisher::SendAddonMessage(botAI, "BOSS_END");
    return true;
}

bool DcGoAction::Execute(Event event)
{
    if (!IsAuthorized(bot, event))
    {
        DcRefuse(botAI, bot, "Not authorized to run go command");
        return false;
    }
    // Leader owns the run; non-leaders reached via the chat-keyword fan-out
    // stay quiet (the command/addon path already targets only the leader).
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;
    std::string const param = event.getParam();
    // A bare "dc go" (or "dc go event") from the player leading in Main Tank
    // mode is his go for a held event, handled by DcGoPlayerLedAction on the
    // same chat trigger: no "Usage" refusal for it (the addon's Start event
    // button sends exactly that line).
    if ((param.empty() || param == "event") && DcPlayerLedEvents::CanOrderGo(event.getOwner()))
        return false;
    if (param.empty())
    {
        DcRefuse(botAI, bot, "Usage: .dc go <boss name or entry>");
        return false;
    }

    std::optional<uint32> const wantedEntry = DcTextQuery::Entry(param);
    std::string const query = DcTextQuery::Fold(param);

    // Entry match first, then the name or a part of it, in English or in any
    // language the client can be in. `severalNames` is set when it fits several.
    std::string severalNames;
    auto const findIn = [&](std::vector<DungeonBossInfo> const& list) -> DungeonBossInfo const*
    {
        severalNames.clear();
        if (wantedEntry)
            for (auto const& info : list)
                if (info.entry == *wantedEntry)
                    return &info;

        std::vector<std::vector<std::string>> names;
        names.reserve(list.size());
        for (auto const& info : list)
        {
            names.push_back({info.name});
            if (CreatureLocale const* locale = sObjectMgr->GetCreatureLocale(info.entry))
                names.back().insert(names.back().end(), locale->Name.begin(), locale->Name.end());
        }
        std::vector<std::size_t> const found = DcTextQuery::Matching(names, param);
        if (found.empty())
            return nullptr;
        if (found.size() > 1)
        {
            Player const* const asker = event.getOwner();
            LocaleConstant const language =
                asker && asker->GetSession() ? asker->GetSession()->GetSessionDbLocaleIndex() : LOCALE_enUS;
            for (std::size_t const i : found)
            {
                std::string name = list[i].name;
                if (CreatureLocale const* locale = sObjectMgr->GetCreatureLocale(list[i].entry))
                    ObjectMgr::GetLocaleString(locale->Name, language, name);
                severalNames += (severalNames.empty() ? "" : ", ") + name;
            }
            return nullptr;
        }
        return &list[found.front()];
    };

    std::vector<DungeonBossInfo> bosses = AI_VALUE(std::vector<DungeonBossInfo>, DcKey::DungeonBosses);
    DungeonBossInfo const* matched = findIn(bosses);
    auto const refuseSeveral = [&]() -> bool
    {
        if (severalNames.empty())
            return false;
        DcRefuse(botAI, bot, "Several bosses match: " + severalNames);
        return true;
    };
    if (refuseSeveral())
        return false;

    // ANOTHER WING'S BOSS (Blackrock Spire: the panel lists UBRS during an LBRS
    // run). Going there switches the run wing — an explicit choice, so it beats
    // the LFG/fallback latch — and starts the clear if it is not running (an LBRS
    // run that already ended at Wyrmthalak). From then on the run is a UBRS run:
    // its list, its next boss and its terminal boss (Drakkisath) are UBRS's.
    bool switchedWing = false;
    if (!matched && ExplicitWingLayout(bot))
    {
        std::vector<DungeonBossInfo> const all = DungeonBossesValue::AllWings(bot);
        DungeonBossInfo const* other = findIn(all);
        if (refuseSeveral())
            return false;
        if (other)
            if (DungeonWing const* wing = DungeonWingRegistry::WingOf(bot->GetMapId(), other->entry))
            {
                uint32 const entry = other->entry;
                if (!DcRunWing::Set(bot, *wing, DcRunWing::Source::Explicit))
                {
                    DcRefuse(botAI, bot, "Could not switch the run to " + wing->name + ".");
                    return false;
                }
                switchedWing = true;
                DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tSwitching the run to " + wing->name + ".");
                if (!DcRun::Of(context).enabled)
                    botAI->DoSpecificAction("dc on", Event("dc", "", const_cast<Event&>(event).getOwner()), true);
                bosses = AI_VALUE(std::vector<DungeonBossInfo>, DcKey::DungeonBosses);
                matched = nullptr;
                for (auto const& info : bosses)
                    if (info.entry == entry)
                    {
                        matched = &info;
                        break;
                    }
            }
    }

    if (!DcRun::Of(context).enabled)
    {
        DcRefuse(botAI, bot, "Dungeon clear is not enabled. Please enable it first.");
        return false;
    }

    // Still no match? It may be a conditional EVENT, which isn't in the boss
    // vector. The panel now folds boss-gating events into their boss row (so a
    // "Go" sends the boss entry, not the event), but a chat `.dc go <eventname>`
    // or an older addon can still arrive here with an event. Resolve it: if the
    // event gates a boss, redirect the drive there (passing it fires the event);
    // otherwise it's an off-path gate that triggers automatically — say so
    // plainly instead of the misleading "boss doesn't exist".
    if (!matched && !switchedWing)
    {
        DcDiffKey const goDifficulty = DcDifficulty::Of(bot->GetMap());
        for (DungeonEvent const* ev : DungeonEventRegistry::Conditional(bot->GetMapId(), goDifficulty))
        {
            bool const keyMatch =
                wantedEntry && *wantedEntry == DungeonEventExecutor::ConditionalLatchKey(ev->id);
            bool const nameMatch =
                !wantedEntry && DcTextQuery::Fold(ev->name).find(query) != std::string::npos;
            if (!keyMatch && !nameMatch)
                continue;

            if (ev->panelGatesBossEntry)
                for (auto const& info : bosses)
                    if (info.entry == ev->panelGatesBossEntry)
                    {
                        matched = &info;
                        break;
                    }

            if (!matched)
            {
                DcRefuse(botAI, bot, ev->name +
                                 " happens on the way — there's no separate spot to send the tank to.");
                return false;
            }
            break;
        }
    }

    if (!matched)
    {
        DcRefuse(botAI, bot, "Could not find boss matching: " + param);
        return false;
    }

    if (matched->kind == DungeonAnchorKind::Objective &&
        AI_VALUE(std::unordered_set<uint32>&, DcKey::ClearedAnchors).count(matched->entry))
    {
        DcRefuse(botAI, bot, "Objective " + matched->name + " is already done.");
        return false;
    }

    uint32 const completedMask = DcTargeting::CompletedEncounterMask(bot);
    if (DcTargeting::BossDone(bot->GetMap(), *matched, completedMask))
    {
        DcRefuse(botAI, bot, "Boss " + matched->name + " is already dead (encounter complete).");
        return false;
    }

    Map* map = bot->GetMap();
    bool alive = true;
    bool present = false;
    if (map)
    {
        for (auto const& kv : map->GetCreatureBySpawnIdStore())
        {
            Creature* c = kv.second;
            if (c && c->GetEntry() == matched->entry)
            {
                present = true;
                if (!c->IsAlive())
                    alive = false;
            }
        }
    }
    if (present && !alive)
    {
        DcRefuse(botAI, bot, "Boss " + matched->name + " is dead.");
        return false;
    }

    std::unordered_set<uint32>& skipped =
        context->GetValue<std::unordered_set<uint32>&>(DcKey::Skipped)->Get();
    skipped.erase(matched->entry);

    DcRun::Of(context).selectedBossEntry = matched->entry;

    // Explicitly targeting a boss is a "go now" intent — clear any pause so the
    // tank actually starts moving toward it instead of holding.
    DcRun::Of(context).OnResume();
    // Abort any in-flight pull on the old target before routing to the new one.
    ResetPullTransient(context);

    // Route to the new target with a clean approach FSM: counters, latches,
    // loot-yield anchor, position sentinel + committed boss, and the long-path
    // cache (forcing a rebuild for the new target) all reset in lockstep.
    context->GetValue<DcApproachState&>(DcKey::ApproachState)->Get().Reset();
    context->GetValue<uint32>(DcKey::CurrentHop)->Set(0u);
    context->GetValue<ChunkedPathfinder::Result&>(DcKey::LongPath)->Reset();
    context->GetValue<DungeonFollowerState&>(DcKey::FollowerState)->Get() = DungeonFollowerState{};

    context->GetValue<std::string&>(DcKey::StallReason)->Get().clear();
    context->GetValue<std::string&>(DcKey::LastSaidReason)->Get().clear();
    context->GetValue<ObjectGuid>(DcKey::FallbackTarget)->Set(ObjectGuid::Empty);
    context->GetValue<ObjectGuid>(DcKey::EngageTrashTarget)->Set(ObjectGuid::Empty);

    context->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Reset();

    // Kill any parked escort glide before building the route to the new target
    // (see HaltAllMovement) so the tank doesn't coast down the old path first.
    HaltAllMovement(bot);

    DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tTargeting boss: " + matched->name + ". Navigating...");

    DcActionShared::RefreshStatus(botAI);
    return true;
}

bool DcPauseAction::Execute(Event event)
{
    if (!IsAuthorized(bot, event))
    {
        DcRefuse(botAI, bot, "Not authorized to pause dungeon clear");
        return false;
    }

    // Followers have nothing to toggle: their follow-tank trigger reacts to the
    // leader's paused flag via DungeonClearPartyTankValue. Stay quiet.
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;

    if (!DcRun::Of(context).enabled)
    {
        DcRefuse(botAI, bot, "Dungeon clear is not enabled.");
        return false;
    }

    bool const paused = DcRun::Of(context).paused;

    // Explicit intent (`dc pause on` / `dc pause off`, or "pause" / "resume", sent
    // by the addon button): a bare `dc pause` is a stateless TOGGLE, which races the
    // auto-pause sites — a click aimed at "Pause" that lands just after the run
    // auto-paused (door, wait-at-boss) reads the flipped flag and RESUMES, and
    // vice versa. With an intent that already holds, do nothing but re-push
    // status so the addon's button label resyncs. Chat stays a plain toggle.
    DcAddonDetect::PauseWord const word = DcAddonDetect::ReadPauseWord(event.getParam());
    if (word == DcAddonDetect::PauseWord::Unknown)
    {
        DcRefuse(botAI, bot, "Say 'dc pause on' to hold, 'dc pause off' to go on, or 'dc pause' for either.");
        return false;
    }
    if (word == DcAddonDetect::PauseWord::Pause && paused && !DcRun::Of(context).pausedDoor.IsEmpty())
    {
        // The run stopped by itself at a door and would go on once it opens. Asked
        // to hold, it does. Not where they paused to open that door themselves: they
        // were told that it goes on by itself.
        DcRunState& run = DcRun::Of(context);
        if (!run.doorOffer.refused || run.doorOffer.door != run.pausedDoor.GetRawValue())
        {
            run.pausedDoor = ObjectGuid::Empty;
            run.pauseReason = "paused at your request";
        }
    }
    if ((word == DcAddonDetect::PauseWord::Pause && paused) || (word == DcAddonDetect::PauseWord::Resume && !paused))
    {
        // The run stopped by itself, at a boss it can't get past for example, where it
        // gives up when nobody answers. Asked to hold, it waits for the players.
        if (DcRunState& run = DcRun::Of(context);
            paused && !run.heldByPlayer && !botAI->GetRealPlayersInGroup().empty())
        {
            run.heldByPlayer = true;
            if (run.impasseAt)
                DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tDungeon clear paused.");
        }
        DcActionShared::RefreshStatus(botAI);
        return true;
    }

    if (!paused)
    {
        // Pause: hold in place. The driving ladder, the multiplier, and the
        // follow-tank party-tank lookup all gate on this flag, so the tank
        // stops navigating and followers peel off — exactly like dc off — but
        // all boss progress is preserved for resume.
        DcRun::Of(context).paused = true;
        DcRun::Of(context).heldByPlayer = !botAI->GetRealPlayersInGroup().empty();
        // Record why so the status panel can distinguish a manual pause from the
        // tank auto-pausing on a door it can't open. Read by BuildStatusPayload.
        DcRun::Of(context).pauseReason =
            "paused at your request";
        // A manual hold is never tied to a door — clear any stale auto-paused
        // door so opening some unrelated door can't auto-resume this pause.
        // Unless the pause answers the offer to open one: then the run goes on by
        // itself once the players have opened it. One that already stands open is
        // nothing to wait for.
        DcDoorOffer& offer = DcRun::Of(context).doorOffer;
        GameObject* const offered = offer.door ? bot->GetMap()->GetGameObject(ObjectGuid(offer.door)) : nullptr;
        bool const refusedDoor = DcEngageGeometry::IsDoorClosed(offered) && offer.Refuse(getMSTime());
        DcRun::Of(context).pausedDoor = refusedDoor ? ObjectGuid(offer.door) : ObjectGuid::Empty;
        if (refusedDoor)
            DcRun::Of(context).pauseReason = "a closed door is blocking the path";
        // Abort any in-flight pull so the party is released as we hold (the reaper
        // un-passives once the phase is no longer holding). Pull mode itself is
        // kept so resume re-enables the feature.
        ResetPullTransient(context);

        // Stop the in-flight advance glide so it doesn't coast to its endpoint.
        // Only out of combat: mid-fight the combat engine owns movement and we
        // want the current fight to finish before holding.
        if (bot && !bot->IsInCombat())
            HaltAllMovement(bot);

        DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tDungeon clear paused.");
        DcActionShared::RefreshStatus(botAI);
        return true;
    }

    // Resume on the same boss. Refuse if anyone is dead (mirrors dc on) so we
    // don't unpause straight into a wipe — unless the post-combat rez flow can
    // recover them, in which case resuming hands the corpse to the recovery.
    if (AnyPartyMemberDead(bot) && !DcRezRecovery::CanRecover(bot))
    {
        DcRefuse(botAI, bot, FirstDeadName(bot) + " is dead — rez and try again.");
        return false;
    }

    // Rebuild the transient navigation cache and clear the pause flags. Boss
    // progress is preserved (see ResetForResume).
    ResetForResume(context);
    // Asked to go on: a door the players had kept for themselves is offered again,
    // and said again however short the pause was.
    DcRun::Of(context).doorOffer = {};
    DcRun::Of(context).stallsSaid.clear();

    std::optional<DungeonBossInfo> next = AI_VALUE(std::optional<DungeonBossInfo>, DcKey::NextDungeonBoss);
    std::string const target = next.has_value() ? next->name : "the next boss";
    DcStatusPublisher::SendAddonMessage(botAI, "CHAT\tResumed. Heading to " + target + ".");
    DcActionShared::RefreshStatus(botAI);
    return true;
}

bool DcResumeOnDoorOpenedAction::Execute(Event event)
{
    // Leader-only: a follower has no paused flag of its own to clear — it mirrors
    // the leader via the multiplier / party-tank value.
    if (!DcLeaderSignal::IsDungeonClearLeader(bot))
        return false;
    if (!DcRun::Of(context).enabled || !DcRun::Of(context).paused)
        return false;

    // Don't unpause straight into a wipe (mirrors `dc on` / the manual resume).
    // The trigger keeps firing while the door stays open, so this retries on its
    // own once everyone is back up — or resumes at once when the post-combat rez
    // flow can recover the corpse (the resumed run immediately holds for it).
    if (AnyPartyMemberDead(bot) && !DcRezRecovery::CanRecover(bot))
        return false;

    ResetForResume(context);
    // That door is open: an answer about it must not outlive this pause.
    DcRun::Of(context).doorOffer = {};

    std::optional<DungeonBossInfo> next = AI_VALUE(std::optional<DungeonBossInfo>, DcKey::NextDungeonBoss);
    std::string const target = next.has_value() ? next->name : "the next boss";
    DcStatusPublisher::SendAddonMessage(
        botAI, "CHAT\tDoor opened \xe2\x80\x94 resuming. Heading to " + target + ".");
    DcActionShared::RefreshStatus(botAI);
    return true;
}

bool DcPullAction::Execute(Event event)
{
    if (!IsAuthorized(bot, event))
    {
        DcRefuse(botAI, bot, "Not authorized to toggle advanced pull");
        return false;
    }

    // Followers have nothing to toggle: pull behavior is driven entirely off the
    // leader's flag (DcLeaderSignal::GetLeaderPullInfo). Stay quiet.
    if (DcLeaderSignal::FindCommandTank(bot) != bot)
        return true;

    // Pull mode is settable BEFORE the run starts: when DC is off we just store
    // the preference (no live arming — there's no run to arm) and `dc on` applies
    // it the moment the run begins. When DC is on we apply it live.
    bool const enabled = DcRun::Of(context).enabled;

    // Tri-state preference: 0 Off, 1 On, 2 Dynamic (see DungeonClearPullSetting-
    // Value). The addon sends an explicit "off"/"on"/"dynamic"; a bare toggle
    // cycles Off -> On -> Dynamic -> Off for the chat keyword / .dc pull case.
    std::string const param = event.getParam();
    uint32 const current = AI_VALUE(uint32, DcKey::PullSetting);
    uint32 setting;
    // "fast", for a party that outgears the dungeon: Off, and hardly a wait for
    // the damage dealers' mana. Any other mode ends it, and so does the run.
    bool const fast = param == "fast";
    if (param == "off" || fast)
        setting = 0u;
    else if (param == "on")
        setting = 1u;
    else if (param == "dynamic" || param == "dyn")
        setting = 2u;
    else
        setting = (current + 1u) % 3u;  // bare toggle cycles the three states

    DcRun::Of(context).fastPulls = fast;
    char const* const label =
        fast ? "FAST" : setting == 1u ? "ON" : (setting == 2u ? "DYNAMIC" : "OFF");

    if (enabled)
    {
        // ApplyPullSetting keeps the behavioral bool in lock-step (On arms the
        // pull-to-camp maneuver and seeds a camp; Off/Dynamic disarm and tear
        // down any in-flight maneuver), and arms/revokes the tank's pull-session
        // daze immunity so the drag-back can't be Daze-slowed.
        ApplyPullSetting(bot, context, setting);
        DC_PULL_INFO("[DC:{}] advanced-pull mode {} by {}", bot->GetName(),
                     label, param.empty() ? "toggle" : param);
    }
    else
    {
        // Run not started — remember the preference only; `dc on` applies it.
        context->GetValue<uint32>(DcKey::PullSetting)->Set(setting);
        DcRun::Of(context).keptPullSetting = setting;
        DcRun::Of(context).keptFastPulls = fast;
        DC_PULL_INFO("[DC:{}] advanced-pull mode pre-set to {} by {} (applies on dc on)",
                     bot->GetName(), label, param.empty() ? "toggle" : param);
    }

    std::string chat = "CHAT\tAdvanced pull ";
    char const* const when = enabled ? "" : " (applies when dungeon clear starts)";
    if (fast)
        chat = std::string("CHAT\tFast pulls: straight into every pack") + when + ".";
    else if (setting == 1u)
        chat += std::string("enabled") + when + ".";
    else if (setting == 2u)
        chat += std::string("set to dynamic (auto-deciding Leeroy vs pull per pack)") + when + ".";
    else
        chat += std::string("disabled") + when + ".";
    DcStatusPublisher::SendAddonMessage(botAI, chat);
    DcActionShared::RefreshStatus(botAI);
    return true;
}

