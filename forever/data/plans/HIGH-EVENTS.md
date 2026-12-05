# High dungeon event drafts

The five `2026_12_03_90` through `94` plan migrations replace the affected plans atomically within each plan's transaction. Earlier migrations remain unchanged. This is event-data correction, not a claim that the routes have passed a fresh-instance or navigation test.

Regenerate all five with:

```
python3 forever/tools/regenerate_high_plans.py
python3 -W ignore::ResourceWarning forever/tools/test_high_plan_events.py
```

The dedicated tests use the existing Python row/spawn/reference checks and byte-for-byte regeneration. They also read the loader radius limit and host object identity lookup constant, reject the six former misplaced proofs and the illegal radius, and check the resumed-clear DSL contract. They do not invoke a compiler or execute the C++ state machine. The full `test_plan_rows_forever.py` entry point also compiles C++ loader/start tests; do not use it when the build lock is held.

`high_plan_events.py` corrects the plan after static spawn matching, through a hook in `plan_rows_forever.write`. It only acts on Scholomance, Stratholme live/undead, and Dire Maul East/West. Its comment marker prevents double application to an already-corrected export. Static source inputs are fixed in `regenerate_high_plans.py`; the original agent repository does not need to be edited to reproduce these module-local corrections.

- Gandling is a required final boss after the six chamber bosses. Timmy is required immediately after the exact guardsman trigger pack. Ramstein is required after abominations. These summoned bosses have no fabricated static unit rows, and their entries are in the shared exporter's event allowlist.
- Ziggurat acolytes and the Nerub interior detour follow boss death and door-open proof. All three crystals must finish before the slaughterhouse approach.
- After Ramstein, the hold waits for inner door 175796, which opens with the delayed Black Guard spawn. An empty unit scan cannot satisfy this first hold. The proof is anchored at the door itself (the host searches only within 5 yards of the row point). A normal pull followed by `wait_clear` clears released waves before Baron, including a resumed run whose waves are already dead or despawned. The 90-yard clear area covers the pinned wave spawn/move/home points while excluding Baron.
- East uses transformed Ironbark 14241, first gossip option, and door 176907 proof after Zevrim. It does not skip dead/unreachable Ironbark.
- West corrects pylon identity/location using pinned object spawns, adds missing registered 11480/11483 units, and retains all five object-active holds, anchored at their object coordinates rather than creature stands. All required pylon members are represented once before their corresponding hold.
- Required event bosses/prerequisites use the existing no-skip boss flag. No ownership, movement, timeout or combat guard is weakened. No healer behavior changes.

Provenance: module base `0b6ab7e902da8cf942ab9c8169c97cc1f0d0c3bc`, pinned core `909a69a07dc19bec30bbe5729f566aee2a34fe3f`, `src/server/scripts/Custom/Classic/instances/{scholomance,stratholme,dire_maul}` and the core's `2026_11_21_18_world_forever_dire_maul_old_ironbark.sql`. Static creature/object coordinates come from the committed `spawns-map289/329/429.tsv` inventories. No external donor code is copied.

Before runtime acceptance: validate every floor/link/liquid transition, the new acquisition points and pylon approaches, transformed/ported NPC behavior, delayed-wave timing, both-team door/key readiness and the final replayed creature templates. Gandling's portal isolation and the finite Scholomance corpse resurrection remain existing combat behavior to verify, not new AI implemented here. No core or host seam changes are included. North remains a kill route, untouched by these corrections.

The [event boss stand follow-up](../../docs/event-boss-stands.md) records the plain
Timmy/Ramstein coverage and the explicitly retained Gandling room-teleport gap.
