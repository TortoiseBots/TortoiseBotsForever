// Standalone regression test for the per-bot action log policy: which bots
// get a file (AiPlayerbot.ActionLogScope), where the files go
// (<LogsDir>/bots), when a file is full, which old files the startup cleanup
// deletes, and when a blocked folder is retried.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_action_log_policy.cpp -o /tmp/test_action_log_policy
//   /tmp/test_action_log_policy

#include "../ai/playerbot/ActionLogPolicy.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace ai::botdiag;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++g_failed; } } while (0)

static ActionLogFile F(char const* name, uint64_t mb, int64_t mtime)
{
    ActionLogFile f;
    f.name = name;
    f.bytes = mb * kActionLogMB;
    f.mtime = mtime;
    return f;
}

static bool Has(std::vector<size_t> const& v, size_t i)
{
    for (size_t x : v) if (x == i) return true;
    return false;
}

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

    // Cleanup only ever touches the files this log wrote: a regular file with
    // the generated name, directly inside the folder.
    {
        CHECK(IsActionLogFileName("Thrall_acc12_20261017-031500.log"));
        CHECK(IsActionLogFileName("Thrall_acc12_20261017-031500-3.log"));   // same-second rotation
        CHECK(IsActionLogFileName("A_b_acc7_20261017-031500.log"));         // underscore in the name
        CHECK(!IsActionLogFileName("server.log"));
        CHECK(!IsActionLogFileName("Thrall_acc12_20261017.log"));
        CHECK(!IsActionLogFileName("Thrall_acc12_20261017-031500.log.gz"));
        CHECK(!IsActionLogFileName("Thrall_acc12_20261017-031500.log.bak"));
        CHECK(!IsActionLogFileName("_acc12_20261017-031500.log"));          // no bot name
        CHECK(!IsActionLogFileName("x.txt"));
        CHECK(!IsActionLogFileName("../evil.log"));
        CHECK(!IsActionLogFileName("../Thrall_acc12_20261017-031500.log"));
        CHECK(!IsActionLogFileName("sub/Thrall_acc12_20261017-031500.log"));
        CHECK(!IsActionLogFileName("sub\\Thrall_acc12_20261017-031500.log"));
        CHECK(!IsActionLogFileName("Thrall_acc12_20261017-031500x.log"));   // time is exactly 6 digits
        CHECK(!IsActionLogFileName("Thrall_acc_20261017-031500.log"));      // no account digits
        CHECK(!IsActionLogFileName(""));

        CHECK(ActionLogEntryDeletable("Thrall_acc12_20261017-031500.log", true, false));
        CHECK(!ActionLogEntryDeletable("Thrall_acc12_20261017-031500.log", true, true));    // symlink
        CHECK(!ActionLogEntryDeletable("Thrall_acc12_20261017-031500.log", false, false));  // subdirectory
        CHECK(!ActionLogEntryDeletable("server.log", true, false));
    }

    // Retention: oldest first, the age limit, and the hard per-start cap.
    {
        int64_t const now = 1000000000;
        int64_t const day = 86400;

        // Nothing over the age limit: nothing deleted.
        {
            std::vector<ActionLogFile> files = { F("a.log", 10, now - day), F("b.log", 10, now - 2 * day) };
            CHECK(PickActionLogDeletions(files, now, 3).empty());
        }

        // Only files last written before the cutoff go; exactly N days old stays.
        {
            std::vector<ActionLogFile> files = {
                F("old.log", 1, now - 4 * day),
                F("edge.log", 1, now - 3 * day),
                F("new.log", 1, now - 1 * day),
            };
            auto p = PickActionLogDeletions(files, now, 3);
            CHECK(p.size() == 1 && p[0] == 0);
        }

        // Oldest first, whatever the order the folder listed them in.
        {
            std::vector<ActionLogFile> files = {
                F("newest.log", 1, now - 4 * day),
                F("oldest.log", 1, now - 9 * day),
                F("middle.log", 1, now - 6 * day),
            };
            auto p = PickActionLogDeletions(files, now, 3);
            CHECK(p.size() == 3 && p[0] == 1 && p[1] == 2 && p[2] == 0);
        }

        // The cap keeps one start bounded; the oldest go, the rest wait for a
        // later start.
        {
            std::vector<ActionLogFile> files;
            for (int i = 0; i < 731; ++i)
                files.push_back(F("bot.log", 20, now - (i + 10) * day));
            auto p = PickActionLogDeletions(files, now, 3, 500);
            CHECK(p.size() == 500);
            CHECK(Has(p, 730) && Has(p, 231));     // the 500 oldest
            CHECK(!Has(p, 230) && !Has(p, 0));     // the rest stay
            auto all = PickActionLogDeletions(files, now, 3);
            CHECK(all.size() == kActionLogRetentionMaxDeletes);
            CHECK(kActionLogRetentionMaxDeletes > 0);
        }

        // Same time: name order decides, so the pick is stable.
        {
            std::vector<ActionLogFile> files = { F("b.log", 1, now - 5 * day), F("a.log", 1, now - 5 * day) };
            auto p = PickActionLogDeletions(files, now, 3);
            CHECK(p.size() == 2 && p[0] == 1 && p[1] == 0);
        }

        // 0 days switches the cleanup off; a 0 cap deletes nothing.
        {
            std::vector<ActionLogFile> files = { F("ancient.log", 1, now - 100 * day) };
            CHECK(PickActionLogDeletions(files, now, 0).empty());
            CHECK(PickActionLogDeletions(files, now, 3, 0).empty());
        }
    }

    if (g_failed)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("test_action_log_policy: all checks passed\n");
    return 0;
}
