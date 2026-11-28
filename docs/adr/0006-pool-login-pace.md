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

## Context

The pool scheduler allowed one login a second (20 a minute by default), so a 1000-bot pool took up to 50 minutes to fill.
Each login and logout also wrote a stamp with a synchronous commit and read the whole pool table back on the world thread,
which stalled the world for 1.6-2.1 s whenever the database was busy.

## Decision

- The pool logs in up to 30 bots a second (`TortoiseBots.Pool.LoginsPerMinute` default 1800), the pace TB uses.
- Per-login bookkeeping does no synchronous database work on the world thread: the stamps are queued to the database worker and the cached row is updated in memory.

## Considered Options

- Keep the slow pace to spread login cost: rejected, the cost was the synchronous database work, not the logins.

## Consequences

- 1000 bots fill in about a minute after a restart.
- New per-login or per-tick bookkeeping must stay off synchronous queries; `tools/test_forever_no_direct_queries.py` counts the direct calls per file.
