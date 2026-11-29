#pragma once
// The bot AI's death bookkeeping: the killer it records is what the death handling reads (the deaths-by-cause panel,
// deaths.csv, the lethal-killer rule), and the last attacker it keeps is the fallback for a death the core reports with
// no killer. The unit script runs for every player, so the engine lookup stays in the slice build that has the AI.
//
// Unit* is enough for the caller: the checks and the AI call live in the .cpp.

class Unit;

namespace tbhost
{
namespace botai
{

// The last non-self unit that damaged the victim.
void NoteDamager(Unit* victim, Unit* attacker);
// The killing blow, recorded before the death is handled.
void NoteKiller(Unit* victim, Unit* killer);

} // namespace botai
} // namespace tbhost
