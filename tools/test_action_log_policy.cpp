// Standalone regression test for the per-bot action log policy: which bots
// get a file (AiPlayerbot.ActionLogScope), where the files go
// (<LogsDir>/bots), when a file is full, and when a blocked folder is retried.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_action_log_policy.cpp -o /tmp/test_action_log_policy
//   /tmp/test_action_log_policy

#include "../ai/playerbot/ActionLogPolicy.h"

#include <cstdio>
#include <string>

using namespace ai::botdiag;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++g_failed; } } while (0)

int main()
{
    // Scope word: case and blanks do not matter, anything unknown is the default.
    {
        bool ok = false;
        CHECK(ParseActionLogScope("all", &ok) == ActionLogScope::All && ok);
        CHECK(ParseActionLogScope("  Commanded ", &ok) == ActionLogScope::Commanded && ok);
        CHECK(ParseActionLogScope("NONE", &ok) == ActionLogScope::None && ok);
        CHECK(ParseActionLogScope("group", &ok) == ActionLogScope::Commanded && !ok);
        CHECK(ParseActionLogScope("", &ok) == ActionLogScope::Commanded && !ok);
        CHECK(ParseActionLogScope("1") == ActionLogScope::Commanded);
        CHECK(std::string(ActionLogScopeName(ActionLogScope::None)) == "none");
    }

    // Scope decisions.
    {
        // all: every bot, even a pool bot nobody commands.
        CHECK(ActionLogScopeAllows(ActionLogScope::All, false, false, false));
        CHECK(ActionLogScopeAllows(ActionLogScope::All, true, true, true));
        // none: nobody, whatever the bot is.
        CHECK(!ActionLogScopeAllows(ActionLogScope::None, true, true, true));
        CHECK(!ActionLogScopeAllows(ActionLogScope::None, false, false, false));
        // commanded: a pool bot is out; any one of the three reasons is in.
        CHECK(!ActionLogScopeAllows(ActionLogScope::Commanded, false, false, false));
        CHECK(ActionLogScopeAllows(ActionLogScope::Commanded, true, false, false));
        CHECK(ActionLogScopeAllows(ActionLogScope::Commanded, false, true, false));
        CHECK(ActionLogScopeAllows(ActionLogScope::Commanded, false, false, true));
        CHECK(ActionLogScopeAllows(ActionLogScope::Commanded, true, true, true));
        // The shipped default is the word the parser falls back to.
        CHECK(ParseActionLogScope("commanded") == ActionLogScope::Commanded);
        CHECK(kActionLogScopeRecheckMs > 0 && kActionLogScopeRecheckMs <= 60000);
    }

    // File cap: the byte that does not fit rotates; 0 is no cap.
    {
        CHECK(!ActionLogFileFull(0, 100, 100));
        CHECK(!ActionLogFileFull(100 * kActionLogMB - 10, 10, 100));
        CHECK(ActionLogFileFull(100 * kActionLogMB - 10, 11, 100));
        CHECK(ActionLogFileFull(100 * kActionLogMB, 1, 100));
        CHECK(!ActionLogFileFull(500 * kActionLogMB, 1000, 0));
    }

    // Where the files go: <LogsDir>/bots when the server sets LogsDir, and no
    // folder at all when it does not (the legacy working-directory layout).
    {
        CHECK(ActionLogDir("") == "");
        CHECK(ActionLogDir("logs") == "logs/bots");
        CHECK(ActionLogDir("logs/") == "logs/bots");       // LogsDir may end in a separator
        CHECK(ActionLogDir("/srv/wow/logs") == "/srv/wow/logs/bots");
        CHECK(ActionLogDir("/srv/wow/logs/") == "/srv/wow/logs/bots");
        CHECK(ActionLogDir("/") == "/bots");               // the filesystem root
        CHECK(ActionLogDir("C:\\wow\\logs") == "C:\\wow\\logs/bots");
        CHECK(ActionLogDir("C:\\wow\\logs\\") == "C:\\wow\\logs\\bots");   // keeps the separator it was given
        CHECK(ActionLogDir("C:\\") == "C:\\bots");
        CHECK(ActionLogDir("two words") == "two words/bots");
    }

    // A blocked destination: the open path brakes for a while before touching
    // the filesystem again, so a broken folder costs one line, not one line
    // and a mkdir+fopen per event.
    {
        CHECK(kActionLogOpenRetryMs >= 60000 && kActionLogOpenRetryMs <= 3600000);
        CHECK(ActionLogOpenRetryDue(0, 0));                 // never backed off
        CHECK(!ActionLogOpenRetryDue(1000, 2000));          // still cooling down
        CHECK(ActionLogOpenRetryDue(2000, 2000));           // the retry moment itself
        CHECK(ActionLogOpenRetryDue(2001, 2000));           // the delay has passed
        CHECK(ActionLogOpenRetryDue(5, 1));                 // a stale brake never blocks
        CHECK(ActionLogOpenRetryDue(kActionLogOpenRetryMs, 0));
    }

    if (g_failed)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("test_action_log_policy: all checks passed\n");
    return 0;
}
