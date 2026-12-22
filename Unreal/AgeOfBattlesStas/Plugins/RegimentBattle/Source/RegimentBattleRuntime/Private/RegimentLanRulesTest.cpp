#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentLanRules.h"
#include <array>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLanEndpointTest, "RegimentBattle.Lan.Endpoint",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLanEndpointTest::RunTest(const FString& Parameters)
{
    const auto Local = RegimentLan::ParseEndpoint("127.0.0.1");
    TestTrue(TEXT("A local IPv4 address is accepted"), Local.has_value());
    if (Local)
        TestEqual(TEXT("An omitted port defaults to 7777"), Local->Port, 7777);

    const auto Explicit = RegimentLan::ParseEndpoint("192.168.10.255:65535");
    TestTrue(TEXT("A LAN IPv4 address with an explicit port is accepted"), Explicit.has_value());
    if (Explicit)
        TestEqual(TEXT("The port can reach 65535"), Explicit->Port, 65535);
    TestTrue(TEXT("Port 1 is valid"), RegimentLan::ParseEndpoint("10.0.0.1:1").has_value());

    for (const char* Invalid : std::array{"", "localhost", "::1", "127.0.0", "127.0.0.1.2", "127..0.1",
        "256.0.0.1", "127.00.0.1", "0.0.0.0", "255.255.255.255", "127.0.0.1:", "127.0.0.1:0",
        "127.0.0.1:65536", "127.0.0.1:999999999999999999999", "127.0.0.1:7777?listen", "127.0.0.1 /Game"})
    {
        TestFalse(FString::Printf(TEXT("Rejects invalid endpoint '%hs'"), Invalid),
            RegimentLan::ParseEndpoint(Invalid).has_value());
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLanCapacityTest, "RegimentBattle.Lan.Capacity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLanCapacityTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Host can enter an empty room"), RegimentLan::CanAdmitPlayer(0));
    TestTrue(TEXT("One guest can join a host"), RegimentLan::CanAdmitPlayer(1));
    TestFalse(TEXT("A third player is rejected"), RegimentLan::CanAdmitPlayer(2));
    TestTrue(TEXT("The remaining host can accept another guest"), RegimentLan::CanAdmitPlayer(1));
    return true;
}
#endif
