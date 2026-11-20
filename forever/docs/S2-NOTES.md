# S2: pushback and failed casts (FOREVER-SMALL-SLICES-SPEC section 3, S2)

Branch `slice/s2` from `tbf/main` 495ffd943, core 25fc7ca. One worker-day. Nothing here is a new bot behaviour: the host hands the engine two
events the core already sends and the Turtle engine already reads.

## 1. What changed

| Event | Turtle | ForeverCore before | ForeverCore now |
|---|---|---|---|
| pushback (`SMSG_SPELL_DELAYED`) | the bot session's packet table copies it, `PlayerbotAIPackets.cpp:202-217` adds `delaytime` (<= 1000) to the engine's internal update | the session dropped everything except the two failure packets: the engine kept waiting the original bar | the session reads the core's typed packet, the engine's wait grows by the delay |
| cast failed at the end of the bar (`SMSG_CAST_FAILED`) | logged (`CAST_FAILED_ASYNC`), `SpellInterrupted` came only from `SMSG_SPELL_FAILURE` | logged; the engine waited on a bar whose spell had already failed | logged and `SpellInterrupted` (D4): the wait is cut to the rest of the GCD / react delay, the next tick plans at once |

### Files

| File | Change |
|---|---|
| `forever/src/TbBotSession.h` | `CastResult::Kind::SpellDelayed`; `CastResult::delayMs`; `CastResultCounts::delayed`; `InjectSpellDelay`; `CaptureSpellDelay`; the queue and `SendPacket` docs name the third packet |
| `forever/src/TbBotSession.cpp` | `SendPacket` routes `SMSG_SPELL_DELAYED` to the new reader; `CaptureSpellDelay` (`ObjectGuid Caster, uint32 ActualDelay`, own caster only, copies the packet first, `malformed` on a short one); `PushCastResult` counts `delayed`; `InjectSpellDelay` (typed `WorldPackets::Spells::SpellDelayed` through `Player::SendDirectMessage`, injected flag, same refusals as `InjectCastResult`) |
| `forever/src/host/TbSpellDelayPure.h` | `TortoiseBots::sd::PushbackExtraMs(int64_t)`: 1..1000 -> the delay, anything else -> 0 (the legacy `<= 1000` rule) |
| `forever/src/host/TbEngineBrain.cpp` | `DeliverCastResult`: `SpellDelayed` -> action log `SPELL_DELAYED delay=<n> extra=<n>` + `pai->NoteSpellDelayed(extra)`; the async `CastFailed` path ends with `pai->SpellInterrupted(spellId)`; `InjectSpellDelay` (engine wrapper + OFF stub); `.tb where`'s cast-result line prints `delayed` |
| `forever/src/host/TbEngineBrain.h` | `InjectSpellDelay` declaration; `Tick` doc |
| `forever/src/TbScripts.cpp` | `.tb pushback <bot> <ms>` row (appended last in `tbTable`) and `HandlePushback`; `.tb castlog` prints `kind=SpellDelayed delay=<n>`; `CastResultKindName` |
| `forever/src/host/TbPartyState.cpp` | state record `delayed=<n>` appended after the cast-result counters |
| `ai/playerbot/PlayerbotAI.h` | public `NoteSpellDelayed(uint32)`: the engine's wait grows (`IncreaseAIInternalUpdateDelay` is protected in `PlayerbotAIBase`); unused on Turtle, so no Turtle behaviour changes |
| `ai/playerbot/UnportedFeatures.h`, `forever/docs/UNPORTED.md` | the two rows ("incoming: cast failed trigger", "incoming: spell delay") reworded "host path (S2)"; both stay (the legacy cases still reference `IncomingSpellState`) |
| `forever/docs/TB-COMMANDS.md` | `.tb pushback` (section 2) and the `delayed` state key |
| `forever/SLICE-SD.txt` | W1's census/build list (this round changes no legacy source; its only file outside `forever/` is a header) |
| `forever/tools/test_spell_delay.cpp`, `test_sd_wiring.py` | see section 3 |

### Shared lines touched (other rounds work in the same files)

* `forever/src/TbBotSession.h` / `.cpp`: S2-only files; the additions are new lines and the `SendPacket` branch.
* `forever/src/host/TbEngineBrain.cpp`: S1 adds `DeliverChat`, S3 adds `NoteThrown`; S2 only edits inside `DeliverCastResult` (two blocks), adds one include, one `Describe` string and one function + stub.
* `forever/src/TbScripts.cpp`: one row appended after `free`, one handler after `HandleCastFail`, one helper in the anonymous namespace, two includes; no existing row changed.
* `forever/src/host/TbPartyState.cpp`: three appended lines after the cast-result counters in `StateRec`.
* `ai/playerbot/PlayerbotAI.h`: three added lines after `SpellInterrupted`.
* `ai/playerbot/UnportedFeatures.h`, `forever/docs/UNPORTED.md`: only the two rows of this round.
* `forever/docs/TB-COMMANDS.md`: two added rows.

No `slice_gen_context.py` key block: S2 registers no strategy, action, trigger or value, so `SD_KEYS` would be empty and adding it to the
`_join(...)` list would only create a merge point. The generator's `--check` stays "up to date".

## 2. Why it is safe

* The packet is copied and read by the core's own `operator>>` in the order `SpellDelayed::Write` writes it; a short packet is a
  `ByteBufferException` and only increments `malformed`. A broadcast of another caster's pushback is dropped before it reaches the queue
  (the packet goes to the whole set; `Spell::Delayed` sends it with `SendMessageToSet(..., true)`).
* Only the bot's own in-flight cast bar is affected: `NoteSpellDelayed` adds to the engine's countdown (`PlayerbotAIBase::UpdateAI`), it
  never touches the core's `Spell`. A stale or injected delay costs at most 1 s of engine wait, exactly the legacy rule.
* `SpellInterrupted` acts only when the failed spell is the engine's "last spell cast" and clears it; a second failure of the same cast is a
  no-op. No "cast failed" trigger is fed and nothing is whispered (D4).
* The fallback (no integer the engine trusts) does LESS: no delay is added.

## 3. Tests

* `forever/tools/test_spell_delay.cpp` (standalone): `pushback_500_extends_wait_500` first; 1 and 1000 kept; 0, 1001, -1 and both int64 ends
  add nothing.
* `forever/tools/test_sd_wiring.py`: reads the session reader (opcode in `SendPacket`, caster compare, read order, queue kind, `delayed`
  counter), the injector (typed packet through `SendDirectMessage`), the engine delivery (`PushbackExtraMs`, `SPELL_DELAYED`,
  `NoteSpellDelayed`, `SpellInterrupted` on the async failure), the command row and the state key, and the doc. `--mutate` resumes one
  mutation that must fail (the caster test).

Gate lines (build VM, slot 8):
(to be filled)

## 4. Live acceptance (forever-run2)
(to be filled)

## 5. Uncertainties
(to be filled)
