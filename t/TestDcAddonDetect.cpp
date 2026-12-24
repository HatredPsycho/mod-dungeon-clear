#include "DcAddonDetect.h"

#include "gtest/gtest.h"

using namespace DcAddonDetect;

TEST(DcAddonDetect, KnowsSquidBotsLiteByItsPrefixes)
{
    EXPECT_TRUE(IsSquidBotsLite("SQBW\tCAPS?"));
    EXPECT_TRUE(IsSquidBotsLite("SQBA\tWHO?"));
    EXPECT_FALSE(IsSquidBotsLite("DC\tCMD\tstatus"));
    EXPECT_FALSE(IsSquidBotsLite("SQBW"));
    EXPECT_FALSE(IsSquidBotsLite("SQBX\tWHO?"));
    EXPECT_FALSE(IsSquidBotsLite(""));
}

TEST(DcAddonDetect, KnowsAPanelByItsSilentQuestions)
{
    EXPECT_TRUE(IsAddonAnswer("silent"));
    EXPECT_TRUE(IsAddonAnswer("addon"));
    EXPECT_FALSE(IsAddonAnswer(""));
    EXPECT_FALSE(IsAddonAnswer("dynamic"));
}
