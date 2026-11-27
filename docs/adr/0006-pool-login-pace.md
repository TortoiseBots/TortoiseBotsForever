---
id: developers-adr-0006
title: "ADR 0006: Pool logins at TB's pace, with no database waits on the world thread"
category: developers
summary: "The pool logs in up to 30 bots a second like TB, and its per-login bookkeeping is queued to the database worker."
tags: [adr, pool, performance]
relates_to:
  - developers-adr-index
---

# Pool logins at TB's pace, with no database waits on the world thread

The pool scheduler first allowed one login a second (20 a minute by default), so a 1000-bot pool took up to 50 minutes to
fill. It now logs in up to 30 bots a second (`TortoiseBots.Pool.LoginsPerMinute` default 1800), the pace TB uses, and fills
1000 bots in about a minute. That pace is only safe because a login does no synchronous database work on the world thread:
the login/logout stamps are queued to the database worker and the cached row is updated in memory (they used to commit and
read the whole pool table back, stalling the world 1.6-2.1 s whenever the database was busy). Keep new per-login or
per-tick bookkeeping off synchronous queries; `tools/test_forever_no_direct_queries.py` counts the direct calls.
