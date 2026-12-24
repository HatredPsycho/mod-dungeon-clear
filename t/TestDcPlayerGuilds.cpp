#include "Util/DcPlayerGuilds.h"

#include "gtest/gtest.h"

#include <cstdint>
#include <unordered_set>

using DcPlayerGuilds::Cache;

namespace
{
    // guild_member as the realm has it.
    struct Realm
    {
        std::unordered_set<std::uint32_t> withPlayer;
        int reads = 0;
        auto Loader()
        {
            return [this]
            {
                ++reads;
                return withPlayer;
            };
        }
    };
}

TEST(DcPlayerGuildsTest, ABotGuildAPlayerJoinedIsKept)
{
    Realm realm;
    Cache cache;
    EXPECT_FALSE(cache.Has(7, 1000, realm.Loader()));
    realm.withPlayer.insert(7);
    EXPECT_TRUE(cache.Has(7, 1000 + Cache::TTL_MS, realm.Loader()));
    EXPECT_FALSE(cache.Has(8, 1000 + Cache::TTL_MS, realm.Loader()));
}

TEST(DcPlayerGuildsTest, AWholePoolScanReadsTheListOnce)
{
    Realm realm;
    realm.withPlayer = {3};
    Cache cache;
    for (std::uint32_t guild = 1; guild < 500; ++guild)
        EXPECT_EQ(cache.Has(guild, 0, realm.Loader()), guild == 3);
    EXPECT_EQ(realm.reads, 1);
}

TEST(DcPlayerGuildsTest, NoGuildIsNobodysAndReadsNothing)
{
    Realm realm;
    realm.withPlayer = {0};
    Cache cache;
    EXPECT_FALSE(cache.Has(0, 5000, realm.Loader()));
    EXPECT_EQ(realm.reads, 0);
}

// getMSTime wraps after 49 days.
TEST(DcPlayerGuildsTest, TheListIsReadAgainAcrossTheClockWrap)
{
    Realm realm;
    Cache cache;
    EXPECT_FALSE(cache.Has(7, 0xFFFFFFF0u, realm.Loader()));
    realm.withPlayer.insert(7);
    EXPECT_FALSE(cache.Has(7, 0x10u, realm.Loader()));
    EXPECT_TRUE(cache.Has(7, Cache::TTL_MS, realm.Loader()));
}
