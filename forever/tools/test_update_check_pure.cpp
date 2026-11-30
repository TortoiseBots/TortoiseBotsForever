// Standalone test of the startup update check's release parser (forever/src/host/TbUpdateCheckPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_update_check_pure.cpp -o /tmp/test_update_check_pure && /tmp/test_update_check_pure
#include "host/TbUpdateCheckPure.h"

#include <cstdlib>
#include <iostream>
#include <string>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using TortoiseBots::updatecheck::ParseReleaseTag;
using TortoiseBots::updatecheck::ParseSemver;

int main()
{
    // A GitHub "releases/latest" body carries the tag under "tag_name"; the "v" is the display prefix, not the version.
    // case: release tag reading
    {
        CHECK(ParseReleaseTag(R"({"url":"x","tag_name":"v1.22.0","name":"1.22.0"})") == "1.22.0");
        CHECK(ParseReleaseTag(R"({"tag_name":"1.22.0"})") == "1.22.0");
        CHECK(ParseReleaseTag(R"({ "tag_name" : "V2.4.1" })") == "2.4.1");
        CHECK(ParseReleaseTag(R"({"tag_name":"0.0.0"})") == "0.0.0");
    }
    std::cout << "  [PASS] the release tag is read and its v prefix dropped\n";

    // No tag (404 body, rate limit, an offline curl's empty reply) and a non-semver tag read as no release at all:
    // the addon then shows no update hint.
    // case: no release is empty
    {
        CHECK(ParseReleaseTag("").empty());
        CHECK(ParseReleaseTag("{}").empty());
        CHECK(ParseReleaseTag(R"({"message":"API rate limit exceeded"})").empty());
        CHECK(ParseReleaseTag(R"({"tag_name":null})").empty());
        CHECK(ParseReleaseTag(R"({"tag_name":"dev"})").empty());
        CHECK(ParseReleaseTag(R"({"tag_name":"v1.2"})").empty());
        CHECK(ParseReleaseTag(R"({"tag_name":"1.2.3-beta"})").empty());
        CHECK(ParseReleaseTag(R"({"tag_name":"1.2.3.4"})").empty());
        CHECK(ParseReleaseTag(R"({"tag_name":""})").empty());
        CHECK(ParseReleaseTag(R"({"tag_name":"10000000.0.0"})").empty());
    }
    std::cout << "  [PASS] a missing or malformed tag reads as no release\n";

    // The semver rule itself: three dot-separated numbers, nothing else.
    // case: semver parts
    {
        unsigned parts[3] = { 0, 0, 0 };
        CHECK(ParseSemver("1.22.0", parts));
        CHECK(parts[0] == 1 && parts[1] == 22 && parts[2] == 0);
        CHECK(ParseSemver("v009.010.011", parts));
        CHECK(parts[0] == 9 && parts[1] == 10 && parts[2] == 11);
        CHECK(!ParseSemver("", parts));
        CHECK(!ParseSemver("1", parts));
        CHECK(!ParseSemver("1.2", parts));
        CHECK(!ParseSemver("1..2", parts));
        CHECK(!ParseSemver("1.2.", parts));
        CHECK(!ParseSemver("a.2.3", parts));
        CHECK(!ParseSemver("1.2.3 ", parts));
        CHECK(!ParseSemver("v", parts));
    }
    std::cout << "  [PASS] semver needs three dot-separated numbers\n";

    std::cout << "RESULT: PASS (test_update_check_pure)\n";
    return 0;
}
