/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Util/DcBotProvisioning.h"

#include "Bag.h"
#include "Item.h"
#include "Log.h"
#include "Player.h"

#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotFactory.h"
#include "Playerbots.h"
#include "Util/DcPlayerbotsConfig.h"
#include "Util/DcPlayerGuilds.h"
#include "CoaSpecialization.h"

namespace DcBotProvisioning
{
    char const* ClassToken(std::uint8_t classId)
    {
        switch (classId)
        {
            case 1:  return "warrior";
            case 2:  return "paladin";
            case 3:  return "hunter";
            case 4:  return "rogue";
            case 5:  return "priest";
            case 6:  return "deathknight";
            case 7:  return "shaman";
            case 8:  return "mage";
            case 9:  return "warlock";
            case 11: return "druid";
        }
        if (char const* coa = CoaClassName(classId))
            return coa;
        return "unknown";
    }

    // Premade-spec template index for the wanted spec name — exact match
    // first, then substring fallback ("prot" catches a renamed "prot pve").
    // -1 when the class has no matching template.
    int ResolveSpecNo(std::uint8_t classId, char const* exact, char const* fallback,
                      std::string* pickedName)
    {
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < MAX_SPECNO; ++i)
            {
                std::string const& name = DC_PB_CONFIG(PremadeSpecName, premadeSpecName)[classId][i];
                if (name.empty())
                    break;
                bool const hit = pass == 0 ? name == exact
                                           : name.find(fallback) != std::string::npos;
                if (hit)
                {
                    if (pickedName)
                        *pickedName = name;
                    return i;
                }
            }
        return -1;
    }

    // Destroy every equipped item so the factory re-gears from an empty sheet.
    // PlayerbotFactory::ClearAllItems is private to the factory, and its public
    // ClearEverything() drags in a level/talent/skill reset we do not want here,
    // so do the one thing that matters — the equipped set — directly.
    void StripEquipment(Player* bot)
    {
        for (std::uint8_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                bot->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
    }

    void Regear(Player* bot, std::uint32_t quality)
    {
        // Upgrade in place: no strip, and no second_chance (which destroys the
        // worn piece before searching). On a class the search finds nothing for
        // at this quality (several CoA classes at level 60 in epic), the old
        // piece stays; a still-empty slot is filled one quality lower.
        if (DcPlayerGuilds::Keeps(bot))
        {
            LOG_WARN("playerbots.dungeonclear", "[DC] {} is in a guild with a player in it: not regeared, it keeps its gear",
                     bot->GetName());
            return;
        }
        PlayerbotFactory factory(bot, bot->GetLevel(), quality, /*gearScoreLimit*/ 0);
        factory.InitEquipment(false, false);
        if (quality > ITEM_QUALITY_RARE)
        {
            PlayerbotFactory lower(bot, bot->GetLevel(), ITEM_QUALITY_RARE, /*gearScoreLimit*/ 0);
            lower.InitEquipment(true, false);
        }
        if (bot->GetLevel() >= DC_PB_CONFIG(MinEnchantingBotLevel, minEnchantingBotLevel))
            factory.ApplyEnchantAndGemsNew();
        factory.InitAmmo();
    }

    std::string GearTrace(Player* bot)
    {
        if (!bot)
            return "no bot";
        std::uint32_t worn = 0;
        std::uint32_t ilvlSum = 0;
        for (std::uint8_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
                continue;
            if (Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            {
                ++worn;
                ilvlSum += item->GetTemplate()->ItemLevel;
            }
        }
        Item const* mainHand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
        std::uint32_t inBags = 0;
        std::string bagEntries;
        auto noteBagItem = [&inBags, &bagEntries](Item const* item)
        {
            if (!item || (item->GetTemplate()->Class != ITEM_CLASS_ARMOR &&
                          item->GetTemplate()->Class != ITEM_CLASS_WEAPON))
                return;
            if (++inBags <= 8)
                bagEntries += (bagEntries.empty() ? "" : " ") + std::to_string(item->GetEntry());
        };
        for (std::uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            noteBagItem(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
        for (std::uint8_t bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
            if (Bag const* pack = bot->GetBagByPos(bag))
                for (std::uint32_t i = 0; i < pack->GetBagSize(); ++i)
                    noteBagItem(pack->GetItemByPos(static_cast<std::uint8_t>(i)));
        // Weapon skills the bot holds (value > 0), by skill line id.
        static constexpr std::uint16_t kWeaponSkills[] = {
            SKILL_AXES,     SKILL_2H_AXES,  SKILL_SWORDS,       SKILL_2H_SWORDS, SKILL_MACES,
            SKILL_2H_MACES, SKILL_DAGGERS,  SKILL_STAVES,       SKILL_POLEARMS,  SKILL_FIST_WEAPONS,
            SKILL_BOWS,     SKILL_GUNS,     SKILL_CROSSBOWS,    SKILL_WANDS,     SKILL_THROWN};
        std::string weaponSkills;
        for (std::uint16_t const skill : kWeaponSkills)
            if (bot->GetSkillValue(skill))
                weaponSkills += (weaponSkills.empty() ? "" : " ") + std::to_string(skill);
        char const* role = PlayerbotAI::IsTank(bot) ? "tank" : PlayerbotAI::IsHeal(bot) ? "heal" : "dps";
        bool const selfFound = PlayerbotFactory::SelfFoundAt(bot->GetLevel()) || PlayerbotFactory::IsSelfFoundBot(bot);
        return "level " + std::to_string(bot->GetLevel()) + ", " + std::to_string(worn) + " worn (mean ilvl " +
               std::to_string(worn ? ilvlSum / worn : 0) + "), main hand " +
               std::to_string(mainHand ? mainHand->GetEntry() : 0) + ", skills cloth/leather/mail/plate/shield " +
               std::to_string(bot->GetSkillValue(SKILL_CLOTH)) + "/" + std::to_string(bot->GetSkillValue(SKILL_LEATHER)) +
               "/" + std::to_string(bot->GetSkillValue(SKILL_MAIL)) + "/" +
               std::to_string(bot->GetSkillValue(SKILL_PLATE_MAIL)) + "/" +
               std::to_string(bot->GetSkillValue(SKILL_SHIELD)) + ", " + role + ", self-found " +
               (selfFound ? "yes" : "no") + ", weapon skills [" + weaponSkills + "], " + std::to_string(inBags) +
               " gear in bags [" + bagEntries + "]";
    }

    void Roll(Player* bot, std::uint32_t level, std::uint32_t quality,
              std::uint32_t gearScoreLimit, int specNo, std::string const* trace)
    {
        auto step = [bot, trace](char const* what)
        {
            if (trace)
                LOG_INFO("playerbots.dungeonclear.queuefill", "QUEUEFILL {} gear {} after {}: {}", *trace,
                         bot->GetName(), what, GearTrace(bot));
        };
        step("claim");
        // Whoever called: the bots of a guild with a player in it are not touched.
        if (DcPlayerGuilds::Keeps(bot))
        {
            LOG_WARN("playerbots.dungeonclear", "[DC] {} is in a guild with a player in it: not rolled, it keeps its gear",
                     bot->GetName());
            return;
        }
        // Full roll at the target level first (Randomize includes GiveLevel and
        // re-picks talents), then force the role spec and re-gear for it — the
        // same sequence the `talents spec` chat command uses.
        PlayerbotFactory factory(bot, level, quality, gearScoreLimit);

        // Strip the equipped set first. Randomize() only wipes items when
        // Playerbots.EquipAndSpecPersistence is off (it defaults on), and
        // InitEquipment leaves a slot alone when no candidate passes the filters — so
        // a pool bot geared by an earlier run under a looser ceiling would keep those
        // pieces and the new limit would look ignored. Every test bot starts bare and
        // is geared from scratch, which is the `autogear`-on-a-stripped-bot behaviour
        // a run needs to be reproducible.
        //
        // Not on a bot the factory treats as self-found (AiPlayerbot.CoaSelfFound
        // up to CoaSelfFoundMaxLevel, or one of CoaSelfFoundBotsPercent): its
        // InitEquipment makes no gear then, so a strip would leave the bot bare
        // but for whatever it later pulls out of its bags. It keeps what it wears.
        bool const factoryGears = !PlayerbotFactory::SelfFoundAt(level) &&
                                  !PlayerbotFactory::SelfFoundAt(bot->GetLevel()) &&
                                  !PlayerbotFactory::IsSelfFoundBot(bot);
        if (factoryGears)
        {
            StripEquipment(bot);
            step("strip");
        }
        else
            step("no strip: the factory will not gear this self-found bot, it keeps its gear");
        factory.Randomize(false);
        step("randomize");
        if (specNo >= 0)
        {
            PlayerbotFactory::InitTalentsBySpecNo(bot, specNo, true);
            factory.InitEquipment(false, true);
            factory.InitGlyphs(false);

            // Gear first, enchants/gems second — the order the `autogear` then
            // `maintenance` chat commands run in. Randomize() already ends with an
            // ApplyEnchantAndGemsNew() pass, but the spec re-gear above swaps those
            // enchanted/gemmed items out for freshly rolled bare ones, so without
            // this second pass every spec-forced bot (i.e. every tank and healer in
            // a test run) fights with no enchants and empty sockets. Cheap relative
            // to Randomize, and it only touches what is currently equipped.
            if (bot->GetLevel() >= DC_PB_CONFIG(MinEnchantingBotLevel, minEnchantingBotLevel))
                factory.ApplyEnchantAndGemsNew();
        }
        if (bot->getClass() == CLASS_HUNTER)
            factory.InitPet();

        // AMMO LAST, FOR EVERY CLASS — for the same reason the enchant pass above runs
        // last, and it was the same oversight one line further down.
        //
        // Randomize() ends with its own InitAmmo(), which loads ammo for the ranged
        // weapon IT rolled. The spec re-gear then replaces that weapon, and a gun and a
        // bow do not take the same projectile — so a bot whose random roll gave it a bow
        // and whose prot re-gear gave it a gun ends up holding a rifle loaded with
        // arrows. Re-running InitAmmo() only for hunters left every other class stranded
        // on whatever the pre-re-gear weapon needed.
        //
        // Not a cosmetic mismatch. PLAYER_AMMO_ID is set, so every "do I have ammo" test
        // passes, and the failure only surfaces where it counts: the server rejects the
        // Shoot cast itself, silently, and the bot has no ranged opener at all. A warrior
        // has no class opener either (Heroic Throw is level 71), so the tank has nothing
        // — which for a scripted pull means standing on the stand spot for the whole leg
        // budget and then walking into the room. Live: Erinerice and Moge, both prot
        // warriors, both holding Rifle of the Stoic Guardian with Timeless Arrows loaded,
        // failed the Selin stage that way in tr-20260803-154419-13 and -17 while every
        // druid and paladin tank in the same plan pulled normally on a class opener.
        //
        // InitAmmo() self-gates to hunter/rogue/warrior and re-derives the projectile
        // class from the CURRENTLY equipped weapon, so calling it unconditionally is both
        // safe and the whole fix.
        factory.InitAmmo();

        if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
            botAI->ResetStrategies();
        if (specNo >= 0)
            step("spec");
    }
}
