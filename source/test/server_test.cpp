#include "StarUniverseServer.hpp"
#include "StarRoot.hpp"
#include "StarConfiguration.hpp"
#include "StarCommandProcessor.hpp"

#include "gtest/gtest.h"

using namespace Star;

TEST(ServerTest, Run) {
  UniverseServer server(Root::singleton().toStoragePath("universe"));
  server.start();
  server.stop();
  server.join();
}

TEST(ServerTest, OfflineIpBans) {
  auto config = Root::singleton().configuration();
  auto original = config->get("bannedIPs");
  config->set("bannedIPs", JsonArray{});
  {
    UniverseServer server(Root::singleton().toStoragePath("universe"));
    EXPECT_FALSE(server.banIp("localhost", "invalid", {}));
    EXPECT_FALSE(server.banIp("192.0.2.1", "invalid", 0));
    EXPECT_TRUE(server.banIp("192.0.2.1", "permanent", {}));
    ASSERT_EQ(config->get("bannedIPs").toArray().size(), 1u);
    EXPECT_EQ(config->get("bannedIPs").get(0).getString("reason"), "permanent");
    EXPECT_TRUE(server.unbanIp("192.0.2.1"));
    EXPECT_FALSE(server.unbanIp("192.0.2.1"));
    EXPECT_TRUE(server.banIp("2001:db8::1", "temporary", 60));
    EXPECT_TRUE(config->get("bannedIPs").toArray().empty());
    EXPECT_TRUE(server.unbanIp("2001:db8::1"));
    EXPECT_TRUE(server.banIp("::ffff:192.0.2.1", "mapped", {}));
    EXPECT_TRUE(server.unbanIp("192.0.2.1"));

    EXPECT_EQ(server.adminCommand("banip 192.0.2.5 \"bad behavior\"").get<String>(),
        "Successfully banned IP 192.0.2.5. Reason: bad behavior");
    EXPECT_EQ(config->get("bannedIPs").get(0).getString("reason"), "bad behavior");
    EXPECT_TRUE(server.unbanIp("192.0.2.5"));
    EXPECT_TRUE(server.adminCommand("banip 192.0.2.5 reason 0").get<String>().beginsWith("Invalid ban duration"));
    CommandProcessor commands(&server);
    EXPECT_TRUE(commands.userCommand(42, "banip", "192.0.2.5").get<String>().beginsWith("Insufficient privileges"));
    EXPECT_TRUE(config->get("bannedIPs").toArray().empty());
  }
  config->set("bannedIPs", original);
}
