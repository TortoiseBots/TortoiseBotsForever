// Standalone check of package F6 (the run leader's facts glue, forever/src/host/run/TbRunFactsPure.h): no game types, no server.
//   cd <worktree> && python3 forever/tools/facts_rfc_rows.py ragefire_chasm /tmp/rfc_rows.tsv
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_facts.cpp -o /tmp/test_run_facts
//   /tmp/test_run_facts /tmp/rfc_rows.tsv forever/docs/RUN-S6-F-FIELDS.tsv [--table]
//
// It runs the REAL Turtle decision header (DungeonRun::Tick) over the exported Ragefire Chasm plan (9 legs, 84 steps) with a SCRIPTED world that implements
// the StepWorld interface and fills the plain observation structs the way the ForeverCore reader does; every `Facts` of every tick is built by the
// glue's pure half (ApplyConfig, RollUpParty, ReadLeadFacts, ReadFightFacts, ReadStepFacts). It then checks:
//   * each scenario (happy, rest, death, wipe, pack, hop, critter) walks the plan to its end (state Done, step 84 of 84) or, for wipe, through the revive;
//   * every field the coverage table (forever/docs/RUN-S6-F-FIELDS.tsv) calls skipped, never or notknown is still its `Facts()` default after every tick of
//     every scenario (an unfilled field stays the safe default: the proof of "the 86 stay unfilled");
//   * the fields the table calls filled / config / forced and that the scenarios changed from the default are listed (the rest are core-only reads the
//     scripted world cannot exercise, or equal their default in these scenarios).
// It prints the per-tick cost of the glue's own work (microseconds, no Tick) and exits non-zero on any failure.
#include "forever/src/host/run/TbRunFactsPure.h"
#include "runtime/DecisionCaptureFields.gen.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <type_traits>

using namespace TortoiseBots;
using namespace TortoiseBots::DungeonRun;
namespace fx = TortoiseBots::run::facts;

namespace
{
// ---- field comparison against Facts() (the X-macro list of the decision capture, declaration order) ----
template <class T, class = void>
struct HasSize : std::false_type {};
template <class T>
struct HasSize<T, std::void_t<decltype(std::declval<T const&>().size())>> : std::true_type {};

template <class T>
bool Differs(T const& a, T const& b)
{
    if constexpr (std::is_same_v<T, std::string>)
        return a != b;
    else if constexpr (HasSize<T>::value)
        return a.size() != b.size();
    else if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>)
        return !(a == b);
    else if constexpr (std::is_array_v<T>)
        return std::memcmp(&a, &b, sizeof(T)) != 0;
    else
        return false;
}
bool Differs(UnitFact const& a, UnitFact const& b) { return a.guid != b.guid || a.entry != b.entry; }
bool Differs(PullReadIn const& a, PullReadIn const& b) { return a.fromPoint != b.fromPoint || a.hasSpawn != b.hasSpawn; }
bool Differs(RaidFacts const& a, RaidFacts const& b) { return a.on != b.on; }

std::set<std::string>& Changed()
{
    static std::set<std::string> changed;
    return changed;
}

void NoteChanged(Facts const& f)
{
    static Facts const defaults;
#define TB_NOTE(name) if (Differs(f.name, defaults.name)) Changed().insert(#name);
    TB_DCAP_FIELDS_Facts(TB_NOTE)
#undef TB_NOTE
    if (f.pointLiquid)
        Changed().insert("pointLiquid");
}

// ---- the plan, from the exported rows (forever/tools/facts_rfc_rows.py) ----
std::vector<std::string> Split(std::string const& s, char c)
{
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s)
        if (ch == c) { out.push_back(cur); cur.clear(); }
        else cur += ch;
    out.push_back(cur);
    return out;
}

std::shared_ptr<ai::DungeonPlanTable> LoadPlan(char const* path, std::string& name)
{
    auto table = std::make_shared<ai::DungeonPlanTable>();
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line))
    {
        auto c = Split(line, '\t');
        if (c.empty()) continue;
        if (c[0] == "plan")
        {
            name = c[1];
            table->AddPlan(c[1], std::uint32_t(std::stoul(c[2])));
            std::string err;
            table->SetUnits(c[1], c[3], c[4], c[5], c[6], err);
        }
        else if (c[0] == "leg")
            table->AddLeg(c[1], std::uint8_t(std::stoul(c[2])), c[3]);
        else if (c[0] == "step")
        {
            PlanStep step;
            step.leg = std::uint8_t(std::stoul(c[2]));
            step.seq = std::uint16_t(std::stoul(c[3]));
            ai::ParsePlanStepRowKind(c[4], step.kind, step.exactLaunch, step.openProof);
            step.entry = std::uint32_t(std::stoul(c[5]));
            step.x = std::stof(c[6]); step.y = std::stof(c[7]); step.z = std::stof(c[8]);
            step.radius = std::stof(c[9]);
            step.item = std::uint32_t(std::stoul(c[10]));
            step.param = std::uint32_t(std::stoul(c[11]));
            step.flags = std::uint32_t(std::stoul(c[12]));
            step.timeoutS = std::uint16_t(std::stoul(c[13]));
            step.label = c[15];
            auto refusal = ai::ParsePlanEntries(c[14], step.entries) ? table->AddStep(c[1], step) : ai::PlanStepRefusal::BadEntries;
            if (refusal != ai::PlanStepRefusal::None)
                std::fprintf(stderr, "step refused: %s leg %s seq %s\n", c[1].c_str(), c[2].c_str(), c[3].c_str());
        }
        else if (c[0] == "boss")
            table->AddBoss(std::uint32_t(std::stoul(c[1])), std::uint32_t(std::stoul(c[2])));
    }
    table->Seal();
    return table;
}

float Dist2(float ax, float ay, float bx, float by) { return std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by)); }

// ---- the scripted world ----
struct Mob
{
    std::uint64_t handle = 0;
    std::uint32_t entry = 0;
    float x = 0, y = 0, z = 0;
    bool alive = true;
    bool ownWaypoint = false;
    bool boss = false;
    bool critter = false;
    bool spectator = false; // stands near the pull but never joins the fight: the skipped pack of the same entry
    bool packSpawn = false; // one of the step's own unit rows matched to a spawn: the pack-clear hold reads it
    bool spawnLoaded = true; // false: no creature stands on the spawn (its body is gone)
    bool respawnPending = false; // ... and the map says it is waiting to respawn
    // a wait_clear guard: the creature's own DB spawn (the row guards that spawn wherever the creature has walked)
    bool clearGuard = false;
    float clearSpawnX = 0, clearSpawnY = 0, clearSpawnZ = 0;
    bool followsWaypointLeader = false; // a formation member whose living leader walks a waypoint route
    // a fleeing unit read at low health (ObserveCreature: Unit::HasUnitState(UNIT_STATE_FLEEING) and the health percent),
    // whose DB spawn lies at the step's point (the row's own pack running home)
    bool fleeing = false;
    float healthPct = 100.0f;
    bool homeAtStep = false;
    // a wait_clear guard spawn the spawn index lists inside the row's radius (CoreStepWorld::WaitClearSpawns reads it by spawn id)
    std::uint32_t waitSpawnId = 0;
};

class ScriptWorld : public fx::StepWorld
{
public:
    std::string scn = "happy";
    float x = 0, y = 0, z = 0;                  // the lead
    float tx = 0, ty = 0, tz = 0;
    bool walking = false;
    int fightTicks = 0;
    int mana = 100, health = 100;
    int pullsSeen = 0;
    int dead = 0;                               // dead dps bots
    bool wiped = false, wipedOnce = false;
    std::vector<Mob> mobs;
    std::size_t mobsStep = std::size_t(-1);
    std::uint64_t nextHandle = 1000;
    std::set<std::string> notKnown;
    std::uint32_t pathQueries = 0;
    PlanStep const* step = nullptr;             // the step the mobs belong to
    std::size_t stepIndex = 0;
    bool bossDead = false;
    bool critterAdded = false;

    void Prepare(Run const& r)
    {
        step = Current(r);
        stepIndex = r.step;
        if (mobsStep == r.step)
            return;
        mobsStep = r.step;
        mobs.clear();
        bossDead = false;
        if (!step || (step->kind != ai::PlanStepKind::Pull && step->kind != ai::PlanStepKind::Boss))
            return;
        std::vector<std::uint32_t> entries = step->entries;
        if (step->kind == ai::PlanStepKind::Boss && step->entry)
            entries = { step->entry };
        int n = 0;
        for (std::uint32_t e : entries)
        {
            Mob m;
            m.handle = nextHandle++;
            m.entry = e;
            m.x = step->x + float(n) * 2.0f; m.y = step->y; m.z = step->z;
            m.boss = step->kind == ai::PlanStepKind::Boss;
            m.packSpawn = step->kind == ai::PlanStepKind::Pull;
            mobs.push_back(m);
            ++n;
        }
        if (scn == "pack" && step->kind == ai::PlanStepKind::Pull)
        {
            // a patroller 25 yd out (its health read for the flee chase), a unit of the pack 12 yd out (residue band), a
            // unit of the same entry 45 yd out that never joins the fight (a skipped pack's: left alone, spawned
            // elsewhere), and one 55 yd out of the same entries (left, beyond the pack-clear finish's 50 yd, at 21 %)
            for (int k = 0; k < 4; ++k)
            {
                Mob m;
                m.handle = nextHandle++;
                m.entry = entries.front();
                m.x = step->x + (k == 0 ? 25.0f : k == 1 ? step->radius + 5.0f : k == 2 ? step->radius + 45.0f : step->radius + 55.0f);
                m.y = step->y; m.z = step->z;
                m.ownWaypoint = k == 0;
                if (k == 0)
                    m.healthPct = 37.0f; // the chase's finish rule reads a patroller's health too
                else if (k == 2)
                    m.spectator = true;
                else if (k == 3)
                {
                    m.spectator = true; // never joins the fight: the pull read lists it nowhere
                    m.healthPct = 21.0f; // a low survivor: the pack-clear finish reads its health
                }
                mobs.push_back(m);
            }
        }
        if (scn == "critter" && step->kind == ai::PlanStepKind::Pull && !critterAdded)
        {
            // A Black Rat (2110, 1 hp critter) beside the pull: the party stays in combat with it after the pull's units die.
            Mob rat;
            rat.handle = nextHandle++;
            rat.entry = 2110;
            rat.x = step->x + 28.0f; rat.y = step->y; rat.z = step->z;
            rat.critter = true;
            mobs.push_back(rat);
            critterAdded = true;
        }
    }

    // ---- StepWorld ----
    fx::PathObs PathFromLead(float px, float py, float pz) override
    {
        ++pathQueries;
        fx::PathObs p;
        p.valid = true;
        p.points = { PathPoint{ x, y, z }, PathPoint{ (x + px) / 2, (y + py) / 2, (z + pz) / 2 }, PathPoint{ px, py, pz } };
        p.endX = px; p.endY = py; p.endZ = pz;
        p.lengthYd = std::sqrt((px - x) * (px - x) + (py - y) * (py - y) + (pz - z) * (pz - z));
        return p;
    }
    bool LeadSees(float px, float py, float) override { return Dist2(x, y, px, py) < 60.0f; }
    fx::CreatureObs Observe(Mob const& m) const
    {
        fx::CreatureObs c;
        c.handle = m.handle; c.entry = m.entry; c.alive = m.alive;
        c.x = m.x; c.y = m.y; c.z = m.z;
        c.distLead = std::sqrt((x - m.x) * (x - m.x) + (y - m.y) * (y - m.y));
        c.hasSpawn = !m.ownWaypoint; c.spawnX = m.x; c.spawnY = m.y; c.spawnZ = m.z;
        if (m.homeAtStep && step)
        {
            c.spawnX = step->x; c.spawnY = step->y; c.spawnZ = step->z;
        }
        c.ownWaypoint = m.ownWaypoint;
        c.fleeing = m.fleeing;
        c.hostile = true; c.attackable = true; c.normalRank = !m.boss; c.level = 17; c.healthPct = m.healthPct;
        return c;
    }
    std::vector<fx::CreatureObs> CreaturesOfEntry(std::uint32_t entry, float range) override
    {
        std::vector<fx::CreatureObs> out;
        for (Mob const& m : mobs)
        {
            if (m.entry != entry || Dist2(x, y, m.x, m.y) > range)
                continue;
            out.push_back(Observe(m));
        }
        return out;
    }
    bool CreatureOfHandle(std::uint64_t handle, fx::CreatureObs& out) override
    {
        for (Mob const& m : mobs)
        {
            if (m.handle != handle || !m.alive)
                continue;
            out = Observe(m);
            return true;
        }
        return false;
    }
    bool OwnBoss(ai::PlanStep const& s, fx::OwnBossObs& out) override
    {
        if (mobs.empty() || !mobs[0].boss)
            return false;
        out.known = true;
        out.loaded = true;
        out.alive = mobs[0].alive;
        out.entry = mobs[0].entry;
        out.handle = mobs[0].handle;
        out.x = mobs[0].x; out.y = mobs[0].y; out.z = mobs[0].z;
        out.rowX = s.x; out.rowY = s.y;
        return true;
    }
    bool BossSpawns(ai::PlanStep const&, std::vector<fx::BossSpawnObs>& out) override
    {
        for (Mob const& m : mobs)
            if (m.boss)
            {
                fx::BossSpawnObs o;
                o.handle = m.handle; o.isOwn = true; o.loaded = true; o.alive = m.alive; o.entry = m.entry; o.x = m.x; o.y = m.y; o.z = m.z;
                out.push_back(o);
            }
        return !out.empty();
    }
    bool BossPatrol(ai::PlanStep const& s, std::uint32_t& cycleMs) override
    {
        if (!step || step->kind != ai::PlanStepKind::Boss || step->entry != s.entry)
            return false;
        cycleMs = 60000;
        return true;
    }
    bool PackSpawns(std::vector<fx::PackSpawnFact>& out) override
    {
        for (Mob const& m : mobs)
        {
            if (!m.packSpawn)
                continue;
            if (!m.spawnLoaded && !m.respawnPending)
                continue; // the map does not know this spawn: unread, never dead
            fx::PackSpawnFact s;
            s.spawnId = std::uint32_t(m.handle);
            s.entry = m.entry;
            s.role = m.ownWaypoint ? "patrol" : "pack";
            s.alive = m.spawnLoaded && m.alive;
            s.guid = m.spawnLoaded ? m.handle : 0;
            s.hostile = m.spawnLoaded;
            s.attackable = m.spawnLoaded;
            out.push_back(s);
        }
        return !out.empty();
    }
    // wait_clear: the row's guard spawns by spawn id, the way CoreStepWorld::WaitClearSpawns fills them (Map::GetCreatureBySpawnId
    // for the creature, the spawn's role empty for an indexed spawn; a spawn on its own waypoint path is never listed).
    bool WaitClearSpawns(ai::PlanStep const&, std::vector<fx::PackSpawnFact>& out) override
    {
        for (Mob const& m : mobs)
        {
            if (!m.waitSpawnId)
                continue;
            fx::PackSpawnFact s;
            s.spawnId = m.waitSpawnId;
            s.entry = m.entry;
            s.alive = m.alive;
            s.guid = m.handle;
            s.hostile = true;
            s.attackable = true;
            out.push_back(s);
        }
        return !out.empty();
    }
    float clearRange = -1.0f;
    void ClearHostiles(float range, std::vector<fx::ClearObs>& out) override
    {
        clearRange = range;
        for (Mob const& m : mobs)
        {
            if (!m.clearGuard || !m.alive || Dist2(x, y, m.x, m.y) > range)
                continue;
            fx::ClearObs o;
            o.x = m.x; o.y = m.y; o.z = m.z;
            o.entry = m.entry;
            o.hasSpawn = true;
            o.spawnX = m.clearSpawnX; o.spawnY = m.clearSpawnY; o.spawnZ = m.clearSpawnZ;
            o.ownWaypoint = m.ownWaypoint;
            o.followsWaypointLeader = m.followsWaypointLeader;
            out.push_back(o);
        }
    }
    void HopCandidates(float range, float cx, float cy, float, std::vector<fx::HopObs>& out) override
    {
        if (scn != "hop")
            return;
        // a hostile 6 yd from the hop point, in sight, path read (complete): the policy must list it as a hop unit
        fx::HopObs h;
        h.handle = 7777; h.entry = 11520; h.x = cx + 6; h.y = cy; h.z = z;
        h.distLead = Dist2(x, y, h.x, h.y);
        if (h.distLead > range)
            return;
        h.los = true; h.pathRead = true; h.attackable = true;
        h.endX = h.x; h.endY = h.y; h.endZ = h.z; h.pathYd = h.distLead; h.straightYd = h.distLead;
        out.push_back(h);
    }
    bool GroundUnder(fx::CreatureObs const&, float, float&) override { return false; }
    void HostilesNear(float, std::vector<fx::ForwardObs>& out) override
    {
        for (Mob const& m : mobs)
            if (m.alive && !m.critter)
                out.push_back(fx::ForwardObs{ m.entry, m.x, m.y, m.z, 20.0f });
    }
    void NotKnown(char const* field) override { notKnown.insert(field); }
};

// One tick's Facts, the way TbRunFacts.cpp builds them: the pure half only (the world reads are the scripted world's).
void BuildFacts(Facts& f, ScriptWorld& w, Run const& r)
{
    fx::Config cfg;
    cfg.fightForward = true;
    cfg.lightRest = true;
    cfg.packClearMarginYd = 10.0f;
    cfg.packClearRepulls = 3;
    cfg.nearWipeStop = 2;
    cfg.nearWipeStopMinutes = 10;
    cfg.linkedDeath = true;                 // a conf value the glue copies
    cfg.nearWipeStopParty = true;
    cfg.walkBackAfterWonFight = true;
    cfg.retreatAt2Dead = true;
    fx::ApplyConfig(f, cfg);

    char const* names[5] = { "Mtank", "Mpriest", "Mdpsa", "Mdpsb", "Mdpsc" };
    bool partnerAlive = false, partnersAmbient = true;
    for (Mob const& m : w.mobs)
        if (m.alive)
        {
            partnerAlive = true;
            if (!m.critter)
                partnersAmbient = false;
        }
    std::vector<fx::CombatPartners> partners;
    std::vector<fx::PartyEntry> party;
    for (int i = 0; i < 5; ++i)
    {
        fx::PartyEntry e;
        e.name = names[i];
        e.isLead = i == 0;
        e.present = true;
        e.alive = !(w.wiped || (w.scn == "death" && w.dead > 0 && i == 3));
        if (w.scn == "wipe-absent" && i == 4)
            e.present = false;
        e.inCombat = w.fightTicks > 0;
        e.eating = r.phase == Phase::Rest && i == 1;
        e.healer = i == 1;
        e.dps = i >= 2;
        e.canResurrect = i == 1;
        e.usesMana = i == 1 || i == 0;
        e.healthPct = std::uint32_t(w.health);
        e.manaPct = std::uint32_t(w.mana);
        MemberFact& m = e.fact;
        m.name = e.name;
        m.yd = i == 0 ? 0.0f : 4.0f + float(i);
        m.x = w.x + m.yd; m.y = w.y; m.z = w.z;
        m.inCombat = e.inCombat;
        m.tank = i == 0; m.healer = i == 1; m.core = i < 2; m.level = 18; m.healerSight = true;
        m.actedMs = e.inCombat ? 0u : 0xFFFFFFFFu;
        party.push_back(e);
        fx::CombatPartners b;
        b.inCombat = e.inCombat;
        b.read = partnerAlive;
        b.allAmbient = partnersAmbient;
        partners.push_back(b);
    }
    fx::RollUpParty(f, party);

    fx::LeadObs lo;
    lo.alive = !w.wiped;
    lo.x = w.x; lo.y = w.y; lo.z = w.z;
    lo.name = "Mtank";
    lo.moving = w.walking;
    lo.ground.mmapLoaded = true; lo.ground.mapFloorZ = w.z;
    lo.guardRead = f.anyInCombat;
    lo.isTank = true; lo.staying = !w.walking;
    lo.resting = r.phase == Phase::Rest;
    lo.iconsRead = true;
    lo.icons[7] = w.fightTicks > 0 ? 1000 : 0;
    if (f.anyInCombat)
    {
        lo.stayKnown = true; lo.stayX = w.x; lo.stayY = w.y; lo.stayZ = w.z;
        lo.hit = true; lo.hasAttacker = true; lo.attacker.guid = 1000; lo.attacker.entry = 11318; lo.attacker.hitting = true;
        lo.reaching = w.fightTicks == 4; lo.reachAggro = 1;
        lo.inWater = false; lo.casting = true; lo.moveFailed = false; lo.moveFailReason = "none";
    }
    f.pointLiquid = [](float, float, float) { return false; };       // set by the core reader (terrain liquid status)
    std::vector<fx::EngagedObs> engaged;
    if (f.anyInCombat)
    {
        for (Mob const& m : w.mobs)
            if (m.alive && !m.spectator)
            {
                fx::EngagedObs e;
                e.handle = m.handle; e.entry = m.entry; e.x = m.x; e.y = m.y; e.z = m.z; e.distLead = Dist2(w.x, w.y, m.x, m.y);
                e.creature = true;
                e.health = e.maxHealth = 100;
                if (m.critter)
                {
                    e.creatureType = kCreatureCritter;
                    e.health = e.maxHealth = 1;
                }
                e.partyHits = true; e.hitsParty = true;
                engaged.push_back(e);
            }
        std::vector<OwnUnitFact> own;
        for (std::uint64_t h : r.ownFightGuids)
        {
            OwnUnitFact o;
            o.guid = h;
            o.state = OwnUnitState::Unknown; // a handle the glue cannot resolve stays unknown, never alive
            for (Mob const& m : w.mobs)
                if (m.handle == h)
                    o.state = m.alive ? OwnUnitState::Alive : OwnUnitState::Dead;
            own.push_back(o);
        }
        fx::ReadFightFacts(f, r.plan, engaged, &own, nullptr, true, fx::CritterOnlyCombat(partners));
    }
    // The glue resolves the step's own fight record every tick, in and out of combat (ReadStep); the scripted world
    // answers it from its mobs the same way.
    if (!r.stepOwnFought.empty())
    {
        f.stepFightRead = true;
        for (std::uint64_t h : r.stepOwnFought)
        {
            OwnUnitFact o;
            o.guid = h;
            o.state = OwnUnitState::Unknown; // a handle the glue cannot resolve stays unknown, never alive
            for (Mob const& m : w.mobs)
                if (m.handle == h)
                    o.state = m.alive ? OwnUnitState::Alive : OwnUnitState::Dead;
            f.stepFightUnits.push_back(o);
        }
    }
    fx::ReadLeadFacts(f, lo);
}

struct Result
{
    std::size_t step = 0;
    State state = State::Running;
    int ticks = 0;
    bool done = false;
    std::map<std::string, int> orders;
    std::uint64_t fillUs = 0, maxUs = 0;
    std::uint32_t paths = 0;
    bool patrollerHealthChecked = false;
    bool packLeftHealthChecked = false;
    bool stepEngagedReadChecked = false;
    std::vector<std::string> failures;
};

Result RunScenario(ai::DungeonPlan const* plan, std::string const& scn, int maxTicks)
{
    ScriptWorld w;
    w.scn = scn;
    Run r = Start(plan);
    DungeonRun::MoveProbeCache probe;
    Result res;
    std::uint64_t samples = 0;
    for (int tick = 0; tick < maxTicks && !res.done; ++tick)
    {
        w.Prepare(r);
        Facts f;
        auto const t0 = std::chrono::steady_clock::now();
        BuildFacts(f, w, r);
        fx::LeadView lead;
        lead.x = w.x; lead.y = w.y; lead.z = w.z; lead.alive = !w.wiped; lead.mapId = plan->map;
        fx::ReadStepFacts(f, r, lead, probe, w);
        auto const us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
        res.fillUs += std::uint64_t(us);
        res.maxUs = std::max<std::uint64_t>(res.maxUs, std::uint64_t(us));
        ++samples;
        NoteChanged(f);
        // A patroller's health is read for the flee chase's finish rule: the step read gives a percentage, and the fact
        // must carry it (a runner at 1-2 % is chased by it).
        if (scn == "pack" && !f.patrollers.empty() && !res.patrollerHealthChecked)
        {
            res.patrollerHealthChecked = true;
            bool read = false;
            for (UnitFact const& p : f.patrollers)
                read = read || (p.health == 37 && p.maxHealth == 100);
            if (!read)
                res.failures.push_back("a patroller's health did not reach its fact (the flee chase cannot finish it)");
        }
        // A unit the pull read listed nowhere is named by the pack-clear finish only when its health is read: the fact
        // must carry the percentage and the hittable flag (a survivor at 21 % is finished, not walked past).
        if (scn == "pack" && !f.packLeft.empty() && !res.packLeftHealthChecked)
        {
            res.packLeftHealthChecked = true;
            bool read = false;
            for (UnitFact const& p : f.packLeft)
                read = read || (p.health == 21 && p.maxHealth == 100 && p.hostile && p.attackable);
            if (!read)
                res.failures.push_back("a left unit's health did not reach its fact (the pack-clear finish cannot see it)");
        }
        // The step's fought units are resolved by their handles outside every read list (a joiner of another entry): the
        // pack-clear finish and its note read them from stepEngagedLeft, with the fields packLeft carries.
        if (scn == "pack" && w.step && w.step->kind == ai::PlanStepKind::Pull && !r.stepEngagedGuids.empty() &&
            !res.stepEngagedReadChecked)
        {
            res.stepEngagedReadChecked = true;
            bool read = false;
            for (UnitFact const& e : f.stepEngagedLeft)
                read = read || (e.guid && e.hostile && e.attackable && e.maxHealth == 100 && r.stepEngagedGuids.count(e.guid));
            if (!read)
                res.failures.push_back("a step's engaged unit did not reach stepEngagedLeft (the clear cannot finish a joiner)");
        }

        std::string order = Tick(r, f, kTickMs);
        if (r.approachStandWanted)
        {
            PlanStep const* cur = Current(r);
            ApproachStandFound(r, f, true, cur ? cur->x - 20.0f : 0, cur ? cur->y : 0, cur ? cur->z : 0);
        }
        if (r.stallStandInWanted)
        {
            PlanStep const* cur = Current(r);
            StallStandIn(r, true, cur ? cur->x : 0, cur ? cur->y : 0, cur ? cur->z : 0);
        }
        (void)SpeedRateNow(r, f, kTickMs);

        if (!order.empty())
            ++res.orders[order.substr(0, order.find(' '))];
        std::istringstream os(order);
        std::string verb;
        os >> verb;
        PlanStep const* before = w.step;
        if (verb == "move")
        {
            os >> w.tx >> w.ty >> w.tz;
            w.walking = true;
        }
        else if (verb == "pull" || verb == "pullback")
        {
            w.fightTicks = 4;
            w.walking = false;
            // the policy remembers its own fight's units by the handle the facts carried (Run::ownFightGuids is filled by the policy itself)
        }
        if (w.walking)
        {
            float const d = Dist2(w.x, w.y, w.tx, w.ty);
            if (d <= 14.0f) { w.x = w.tx; w.y = w.ty; w.z = w.tz; w.walking = false; }
            else { w.x += (w.tx - w.x) / d * 14.0f; w.y += (w.ty - w.y) / d * 14.0f; w.z = w.tz; }
        }
        if (verb == "revive")
        {
            w.dead = 0;
            if (w.wiped) { w.wiped = false; w.x = 0; w.y = 0; w.z = 0; w.walking = false; }
        }
        if (w.fightTicks > 0 && --w.fightTicks == 0)
        {
            ++w.pullsSeen;
            if (scn == "death" && w.pullsSeen % 3 == 0)
                w.dead = 1;
            if (scn == "wipe" && before && before->kind == ai::PlanStepKind::Boss && !w.wipedOnce)
                w.wiped = true, w.wipedOnce = true;
            if (scn == "rest")
                w.mana = 20, w.health = 50;
            else
                w.mana = 55;
            for (Mob& m : w.mobs)
                if (!m.critter && w.step && Dist2(m.x, m.y, w.step->x, w.step->y) <= w.step->radius + 30.0f)
                    m.alive = false;
            if (scn == "critter")
                for (Mob const& m : w.mobs)
                    if (m.critter && m.alive)
                    {
                        // The party stays in combat with the rat beside the finished pull: the read must end the fight.
                        w.fightTicks = 1;
                        break;
                    }
        }
        if (verb == "rest" || r.phase == Phase::Rest)
        {
            w.mana = std::min(100, w.mana + 15);
            w.health = std::min(100, w.health + 15);
        }
        if (scn == "critter" && r.step != w.stepIndex)
        {
            // The rat's step is behind the run: the world's combat flag goes with it.
            w.fightTicks = 0;
        }
        res.ticks = tick + 1;
        if (r.state == State::Done || r.state == State::Paused)
        {
            res.done = true;
            if (r.state == State::Paused)
                std::fprintf(stderr, "  [%s] paused at step %zu: %s\n", scn.c_str(), r.step, r.note.c_str());
        }
    }
    res.step = r.step;
    res.state = r.state;
    res.paths = w.pathQueries;
    for (std::string const& n : w.notKnown)
        Changed().insert("(notknown) " + n);
    if (samples)
        res.fillUs /= samples;
    return res;
}

// ---- direct checks of the reads a scenario does not reach on its own (the policy asks for them only in rare states) ----
void DirectChecks(ai::DungeonPlan const* plan, std::vector<std::string>& failures)
{
    std::size_t firstPull = 0, firstMove = 0, firstBoss = 0;
    for (std::size_t i = plan->steps.size(); i-- > 0;)
    {
        if (plan->steps[i].kind == ai::PlanStepKind::Pull) firstPull = i;
        if (plan->steps[i].kind == ai::PlanStepKind::Move) firstMove = i;
        if (plan->steps[i].kind == ai::PlanStepKind::Boss) firstBoss = i;
    }
    // forward / shortcut / anchor: the policy asked on the previous tick
    {
        ScriptWorld w;
        Run r = Start(plan);
        r.step = firstMove;
        w.Prepare(r);
        w.x = plan->steps[firstMove].x; w.y = plan->steps[firstMove].y; w.z = plan->steps[firstMove].z;
        r.fightForwardWanted = firstPull;
        r.shortcutWanted = firstMove;
        r.anchorPathWanted = true; r.anchorKnown = true; r.anchorX = w.x + 5; r.anchorY = w.y; r.anchorZ = w.z;
        w.mobs.push_back(Mob{ 4000, 11318, plan->steps[firstPull].x + 3, plan->steps[firstPull].y, plan->steps[firstPull].z, true, false, false });
        Facts f;
        fx::LeadView lead; lead.x = w.x; lead.y = w.y; lead.z = w.z; lead.alive = true; lead.mapId = plan->map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        if (!(f.forwardRead && f.forwardFor == firstPull && f.shortcutRead && f.shortcutFor == firstMove && f.anchorPathRead && f.anchorReachable))
            failures.push_back("forward / shortcut / anchor reads were not filled");
    }
    // an unreadable path: leadPathGood false, no hop (never a direct walk), anchor not reachable
    {
        struct Blind : ScriptWorld { fx::PathObs PathFromLead(float, float, float) override { return fx::PathObs(); } };
        Blind w;
        Run r = Start(plan);
        r.step = firstMove;
        r.anchorPathWanted = true; r.anchorKnown = true;
        w.Prepare(r);
        w.x = plan->steps[firstMove].x - 100; w.y = plan->steps[firstMove].y; w.z = plan->steps[firstMove].z;
        Facts f;
        fx::LeadView lead; lead.x = w.x; lead.y = w.y; lead.z = w.z; lead.alive = true; lead.mapId = plan->map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        if (f.approachKnown || f.leadPathGood || f.anchorReachable || !f.approachRead)
            failures.push_back("an unreadable path must give approachKnown=false, leadPathGood=false, anchorReachable=false");
    }
    // an island (no path from the lead's spot) and a walk back's path that ends short
    {
        struct NoWay : ScriptWorld
        {
            fx::PathObs PathFromLead(float px, float py, float pz) override
            {
                fx::PathObs p;
                p.valid = true; p.noPath = true; p.endX = x; p.endY = y; p.endZ = z;
                (void)px; (void)py; (void)pz;
                return p;
            }
        };
        NoWay w;
        Run r = Start(plan);
        r.step = firstMove;
        w.Prepare(r);
        w.x = plan->steps[firstMove].x - 30; w.y = plan->steps[firstMove].y; w.z = plan->steps[firstMove].z;
        Facts f;
        fx::LeadView lead; lead.x = w.x; lead.y = w.y; lead.z = w.z; lead.alive = true; lead.mapId = plan->map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        if (!f.leadIsland || f.leadPathGood)
            failures.push_back("a lead with no path from its spot must read island, not good path");
        NoWay w2;
        Run r2 = Start(plan);
        r2.step = firstMove + 1; r2.walkBack = true; r2.walkBackDirect = true; r2.walkBackIdx = firstMove;
        w2.Prepare(r2);
        w2.x = plan->steps[firstMove].x - 150; w2.y = plan->steps[firstMove].y; w2.z = plan->steps[firstMove].z;
        Facts g;
        fx::LeadView lead2; lead2.x = w2.x; lead2.y = w2.y; lead2.z = w2.z; lead2.alive = true; lead2.mapId = plan->map;
        DungeonRun::MoveProbeCache probe2;
        fx::ReadStepFacts(g, r2, lead2, probe2, w2);
        NoteChanged(g);
        if (!g.approachIncomplete || g.approachKnown)
            failures.push_back("a walk back whose path ends short must read approachIncomplete");
    }
    // boss search: alive, dead, own dead, not loaded grid, the pool cases (four spawn rows of the entry, one own), and the two orders
    // of a dead-and-gone spawn and a loaded corpse (the corpse must survive the dead-and-gone evidence in either order)
    for (int variant = 0; variant < 10; ++variant)
    {
        ScriptWorld w;
        Run r = Start(plan);
        r.step = firstBoss;
        r.bossSearchWanted = true;
        w.Prepare(r);
        w.x = plan->steps[firstBoss].x; w.y = plan->steps[firstBoss].y; w.z = plan->steps[firstBoss].z;
        if (variant == 1) w.mobs[0].alive = false;
        struct Spawns : ScriptWorld
        {
            int variant = 0;
            bool BossSpawns(ai::PlanStep const& s, std::vector<fx::BossSpawnObs>& out) override
            {
                if (variant >= 8)
                {
                    fx::BossSpawnObs gone;
                    gone.entry = s.entry; gone.loaded = false; gone.gridLoaded = true; gone.respawnPending = true;
                    gone.x = s.x + 80; gone.y = s.y; gone.z = s.z;
                    fx::BossSpawnObs corpse;
                    corpse.entry = s.entry; corpse.handle = 9; corpse.loaded = true; corpse.alive = false;
                    corpse.x = s.x + 40; corpse.y = s.y; corpse.z = s.z;
                    if (variant == 8)
                    {
                        out.push_back(gone);
                        out.push_back(corpse);
                    }
                    else
                    {
                        out.push_back(corpse);
                        out.push_back(gone);
                    }
                    return true;
                }
                if (variant < 4)
                {
                    fx::BossSpawnObs a;
                    a.handle = 9; a.isOwn = variant == 2; a.entry = s.entry; a.x = s.x + 40; a.y = s.y; a.z = s.z;
                    a.loaded = variant != 3; a.gridLoaded = variant != 3; a.alive = variant == 0;
                    out.push_back(a);
                    return true;
                }
                // A pooled boss: four spawn rows, one of them the step's own (row 0). Each case is one reset of the pool.
                for (int i = 0; i < 4; ++i)
                {
                    fx::BossSpawnObs o;
                    o.entry = s.entry; o.isOwn = i == 0; o.x = s.x + 40.0f * float(i); o.y = s.y; o.z = s.z;
                    if (variant == 4)                       // every spot killed, bodies gone
                    {
                        o.loaded = false; o.gridLoaded = false; o.respawnPending = true;
                    }
                    else if (variant == 5)                  // only a non-own spot killed and gone; the own spot never spawned
                    {
                        o.loaded = false; o.gridLoaded = true; o.respawnPending = i == 1;
                    }
                    else if (variant == 6)                  // no spot ever spawned; row 0's grid is not loaded
                    {
                        o.loaded = false; o.gridLoaded = i != 0; o.respawnPending = false;
                    }
                    else                                    // the up spot (a non-own row) lives, at its point
                    {
                        o.loaded = i == 1; o.gridLoaded = true; o.alive = i == 1; o.handle = i == 1 ? 9 : 0;
                    }
                    out.push_back(o);
                }
                return true;
            }
        };
        Spawns sw;
        sw.variant = variant;
        sw.mobs = w.mobs; sw.step = w.step; sw.mobsStep = w.mobsStep; sw.x = w.x; sw.y = w.y; sw.z = w.z;
        Facts f;
        fx::LeadView lead; lead.x = w.x; lead.y = w.y; lead.z = w.z; lead.alive = true; lead.mapId = plan->map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, sw);
        NoteChanged(f);
        bool ok = f.bossSearchRead;
        if (variant == 0) ok = ok && f.bossSearchAlive && f.bossAliveX != 0.0f;
        if (variant == 1) ok = ok && f.bossSearchDead && f.bossSearchCorpseGuid == 9;
        if (variant == 2) ok = ok && f.bossSearchOwnDead;
        if (variant == 3) ok = ok && f.bossSearchUnloaded && !f.bossSearchAlive && !f.bossSearchDead;
        if (variant == 4) ok = ok && f.bossSearchDead && f.bossSearchOwnDead && f.bossSearchCorpseGuid == 0;
        if (variant == 5) ok = ok && f.bossSearchDead && !f.bossSearchOwnDead && !f.bossSearchAlive && !f.bossSearchUnloaded && f.bossSearchCorpseGuid == 0;
        if (variant == 6) ok = ok && !f.bossSearchDead && !f.bossSearchAlive && !f.bossSearchOwnDead && f.bossSearchUnloaded;
        if (variant == 7) ok = ok && f.bossSearchAlive && f.bossSearchAliveEntry == plan->steps[firstBoss].entry && f.bossAliveX == w.x + 40.0f;
        if (variant == 8 || variant == 9)
            ok = ok && f.bossSearchDead && !f.bossSearchOwnDead && f.bossSearchCorpseGuid == 9 && f.bossSearchCorpseX == w.x + 40.0f;
        if (!ok)
            failures.push_back("boss search variant " + std::to_string(variant));
    }
    // the pull row's own spawns (PackSpawns): an alive creature is read, a dead one whose body is gone with its
    // respawn pending is read dead (never alive), and a spawn the map does not know is unread (never counted dead)
    {
        ScriptWorld w;
        Run r = Start(plan);
        r.step = firstPull;
        w.Prepare(r);
        w.x = plan->steps[firstPull].x; w.y = plan->steps[firstPull].y; w.z = plan->steps[firstPull].z;
        std::uint32_t const entry = plan->steps[firstPull].entries.empty() ? 11318 : plan->steps[firstPull].entries.front();
        Mob alive;
        alive.handle = 5001; alive.entry = entry; alive.x = w.x; alive.y = w.y; alive.z = w.z;
        alive.packSpawn = true;
        Mob pending = alive;
        pending.handle = 5002; pending.alive = false; pending.spawnLoaded = false; pending.respawnPending = true;
        Mob unloaded = alive;
        unloaded.handle = 5003; unloaded.alive = false; unloaded.spawnLoaded = false;
        w.mobs = { alive, pending, unloaded };
        Facts f;
        fx::LeadView lead; lead.x = w.x; lead.y = w.y; lead.z = w.z; lead.alive = true; lead.mapId = plan->map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        bool ok = f.stepPackSpawns.size() == 2;
        if (ok)
        {
            PackSpawnFact const& a = f.stepPackSpawns[0];
            PackSpawnFact const& b = f.stepPackSpawns[1];
            ok = a.alive && a.guid == 5001 && a.entry == entry && !b.alive && b.guid == 0 && b.entry == entry;
        }
        if (!ok)
            failures.push_back("pack spawns: a respawn-pending spawn reads dead, an unloaded spawn stays unread");
        else
            std::printf("pack spawns: alive read, respawn pending read dead, unloaded spawn unread: ok\n");
    }
    // the pull read's verdicts on the row's own spawns: a spawn the read classifies as Left is flagged (the pack hold
    // must not wait on a row dev clears at once), and a patrol-role spawn keeps its role for the hold's exclusion
    {
        ScriptWorld w;
        Run r = Start(plan);
        r.step = firstPull;
        w.Prepare(r);
        w.x = plan->steps[firstPull].x; w.y = plan->steps[firstPull].y; w.z = plan->steps[firstPull].z;
        std::uint32_t const entry = plan->steps[firstPull].entries.empty() ? 11318 : plan->steps[firstPull].entries.front();
        Mob left;
        left.handle = 5004; left.entry = entry; left.x = w.x + 38.0f; left.y = w.y; left.z = w.z;
        left.packSpawn = true;
        Mob far;
        far.handle = 5005; far.entry = entry; far.x = w.x + 25.0f; far.y = w.y; far.z = w.z;
        far.ownWaypoint = true; far.packSpawn = true;
        w.mobs = { left, far };
        Facts f;
        fx::LeadView lead; lead.x = w.x; lead.y = w.y; lead.z = w.z; lead.alive = true; lead.mapId = plan->map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        bool leftFlag = false, patrolRole = false;
        for (PackSpawnFact const& s : f.stepPackSpawns)
        {
            if (s.guid == 5004)
                leftFlag = s.readLeft;
            if (s.guid == 5005)
                patrolRole = s.role == "patrol";
        }
        if (f.stepPackSpawns.size() != 2 || !leftFlag || !patrolRole)
            failures.push_back("pack spawns: a spawn the read lists as Left is flagged, a patrol-role spawn keeps its role");
        else
            std::printf("pack spawns: Left flag and patrol role read: ok\n");
    }
    // a wait_clear row guards the spawns its radius holds: a guard that walked 20 yd off its spawn (the row's
    // radius is 12) is still read, so the scan reaches past the radius and the row does not advance on a living pack
    {
        ai::DungeonPlan clearPlan;
        PlanStep wait;
        wait.kind = PlanStepKind::WaitClear;
        wait.x = 0.0f; wait.y = 0.0f; wait.z = 0.0f;
        wait.radius = 12.0f;
        wait.timeoutS = 30;
        clearPlan.steps = { wait };
        Run r = Start(&clearPlan);
        ScriptWorld w;
        w.Prepare(r);
        w.x = 0.0f; w.y = 0.0f; w.z = 0.0f;
        Mob guard;
        guard.handle = 6001; guard.entry = 6232;
        guard.x = 20.0f; guard.y = 0.0f; guard.z = 0.0f;
        guard.clearGuard = true; // its spawn is the row's own point; the creature walked 20 yd off it
        w.mobs = { guard };
        Facts f;
        fx::LeadView lead; lead.x = 0.0f; lead.y = 0.0f; lead.z = 0.0f; lead.alive = true; lead.mapId = clearPlan.map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        if (f.clearUnits.size() != 1 || f.clearUnits[0].entry != 6232 || w.clearRange <= 20.0f)
            failures.push_back("wait_clear: a guard that walked past the row's radius is still read by its spawn");
        else
            std::printf("wait_clear: an off-spawn guard is read past the radius: ok\n");
    }
    // a waypoint patroller guards nothing: the wider scan lists it while its walk is outside the radius (its spawn is
    // the row's point), and the read leaves it out, so the row clears as it did before the spawn binding
    {
        ai::DungeonPlan clearPlan;
        PlanStep wait;
        wait.kind = PlanStepKind::WaitClear;
        wait.x = 0.0f; wait.y = 0.0f; wait.z = 0.0f;
        wait.radius = 12.0f;
        wait.timeoutS = 30;
        clearPlan.steps = { wait };
        Run r = Start(&clearPlan);
        ScriptWorld w;
        w.Prepare(r);
        w.x = 0.0f; w.y = 0.0f; w.z = 0.0f;
        Mob patrol;
        patrol.handle = 6002; patrol.entry = 641;
        patrol.x = 40.0f; patrol.y = 0.0f; patrol.z = 0.0f;
        patrol.clearGuard = true; // its spawn is the row's own point; its walk has taken it 40 yd out
        patrol.ownWaypoint = true;
        w.mobs = { patrol };
        Facts f;
        fx::LeadView lead; lead.x = 0.0f; lead.y = 0.0f; lead.z = 0.0f; lead.alive = true; lead.mapId = clearPlan.map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        if (!f.clearUnits.empty() || WaitClearSpawnLeft(r, clearPlan.steps[0], f) != 0)
            failures.push_back("wait_clear: a waypoint patroller outside the radius guards the row by its spawn");
        else
            std::printf("wait_clear: a waypoint patroller outside the radius guards nothing: ok\n");
    }
    // a creature that only wanders at random stays around its spawn: chased 30 yd out of the radius, its spawn still
    // holds the row (the Gnomeregan wall's 6232 is such a spawn)
    {
        ai::DungeonPlan clearPlan;
        PlanStep wait;
        wait.kind = PlanStepKind::WaitClear;
        wait.x = 0.0f; wait.y = 0.0f; wait.z = 0.0f;
        wait.radius = 12.0f;
        wait.timeoutS = 30;
        clearPlan.steps = { wait };
        Run r = Start(&clearPlan);
        ScriptWorld w;
        w.Prepare(r);
        w.x = 0.0f; w.y = 0.0f; w.z = 0.0f;
        Mob guard;
        guard.handle = 6003; guard.entry = 6232;
        guard.x = 30.0f; guard.y = 0.0f; guard.z = 0.0f;
        guard.clearGuard = true; // its spawn is the row's own point; a chase took it 30 yd out
        // neither fact set: random (or idle) movement, no waypoint leader
        w.mobs = { guard };
        Facts f;
        fx::LeadView lead; lead.x = 0.0f; lead.y = 0.0f; lead.z = 0.0f; lead.alive = true; lead.mapId = clearPlan.map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        if (f.clearUnits.size() != 1 || f.clearUnits[0].entry != 6232 ||
            WaitClearSpawnLeft(r, clearPlan.steps[0], f) != 1)
            failures.push_back("wait_clear: a random-movement guard outside the radius loses its spawn");
        else
            std::printf("wait_clear: a random-movement guard keeps its spawn: ok\n");
    }
    // wait_clear binds to spawn ids (the Gnomeregan wall's 6232, 12-05): the host's creature scan reads it as a follower of a
    // waypoint leader (ObserveCreature: GetFormation()->GetLeader() on WAYPOINT, filled by ClearHostiles), 20 yd off the
    // spawn that is the row's point, so the scan drops it (roams) and the row used to clear with the pack alive. The spawn
    // lookup (CoreStepWorld::WaitClearSpawns: the spawn index's spawns inside the radius, GetCreatureBySpawnId) says alive,
    // so the row holds and pauses at its timeout naming 6232 and spawn 20030255. On 77a6583f9 the scan-only rule reads 0
    // here (asserted below), so the row advanced at the first tick.
    {
        ai::DungeonPlan clearPlan;
        PlanStep wait;
        wait.kind = PlanStepKind::WaitClear;
        wait.x = 0.0f; wait.y = 0.0f; wait.z = 0.0f;
        wait.radius = 12.0f;
        wait.timeoutS = 30;
        PlanStep after;
        after.kind = PlanStepKind::Move;
        after.x = 90.0f; after.y = 0.0f; after.z = 0.0f;
        clearPlan.steps = { wait, after };
        Run r = Start(&clearPlan);
        ScriptWorld w;
        w.Prepare(r);
        Mob guard;
        guard.handle = 6004; guard.entry = 6232;
        guard.x = 20.0f; guard.y = 0.0f; guard.z = 0.0f;
        guard.clearGuard = true;             // ClearHostiles lists it with its spawn at the row's point
        guard.followsWaypointLeader = true;  // the host's formation read: roams, so the scan's spawn binding drops it
        guard.waitSpawnId = 20030255;
        w.mobs = { guard };
        bool oldRuleCleared = false, heldWhole = true, paused = false;
        std::string pauseNote;
        for (int tick = 0; tick < 40 && !paused && r.step == 0; ++tick)
        {
            w.Prepare(r);
            Facts f;
            BuildFacts(f, w, r);
            fx::LeadView lead; lead.x = 0.0f; lead.y = 0.0f; lead.z = 0.0f; lead.alive = true; lead.mapId = clearPlan.map;
            DungeonRun::MoveProbeCache probe;
            fx::ReadStepFacts(f, r, lead, probe, w);
            NoteChanged(f);
            // the scan-only rule of 77a6583f9: neither a creature near the point nor a scan-bound spawn
            std::uint32_t scanOnly = WaitClearCount(clearPlan.steps[0], f);
            for (HostileSpot const& h : f.clearUnits)
                if (WaitClearSpotIsSpawnBound(clearPlan.steps[0], h))
                    ++scanOnly;
            oldRuleCleared = oldRuleCleared || scanOnly == 0;
            Tick(r, f, kTickMs);
            heldWhole = heldWhole && (r.step == 0 || r.state == State::Paused);
            if (r.state == State::Paused)
            {
                paused = true;
                pauseNote = r.note;
            }
        }
        bool const named = pauseNote.find("6232") != std::string::npos && pauseNote.find("20030255") != std::string::npos;
        if (!oldRuleCleared || !heldWhole || r.step != 0 || !paused || !named)
            failures.push_back("wait_clear: a guard spawn alive by its spawn id holds the row and the pause names 6232 / spawn 20030255 (note: " + pauseNote + ")");
        else
            std::printf("wait_clear: a follower of a waypoint leader off its spawn holds by spawn id and pauses naming it: ok\n");
    }
    // the same row once the spawn is read dead: it clears, so the hold ends with the creature
    {
        ai::DungeonPlan clearPlan;
        PlanStep wait;
        wait.kind = PlanStepKind::WaitClear;
        wait.x = 0.0f; wait.y = 0.0f; wait.z = 0.0f;
        wait.radius = 12.0f;
        wait.timeoutS = 30;
        PlanStep after;
        after.kind = PlanStepKind::Move;
        after.x = 90.0f; after.y = 0.0f; after.z = 0.0f;
        clearPlan.steps = { wait, after };
        Run r = Start(&clearPlan);
        ScriptWorld w;
        w.Prepare(r);
        Mob guard;
        guard.handle = 6005; guard.entry = 6232;
        guard.x = 20.0f; guard.y = 0.0f; guard.z = 0.0f;
        guard.alive = false;
        guard.clearGuard = true;
        guard.followsWaypointLeader = true;
        guard.waitSpawnId = 20030255;
        w.mobs = { guard };
        Facts f;
        BuildFacts(f, w, r);
        fx::LeadView lead; lead.x = 0.0f; lead.y = 0.0f; lead.z = 0.0f; lead.alive = true; lead.mapId = clearPlan.map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        Tick(r, f, kTickMs);
        if (r.step != 1 || r.state != State::Running)
            failures.push_back("wait_clear: a guard spawn read dead clears the row");
        else
            std::printf("wait_clear: a dead guard spawn clears the row: ok\n");
    }
    // a fleeing unit of the step's own entry (ObserveCreature fills fleeing and the health percent) 30 yd from the point
    // with its spawn inside the radius is the row's pack running (gate off: the 40 yd row ring), residue the hold pulls
    // again; on 77a6583f9 the fleeing flag made it Left.
    {
        ai::DungeonPlan plan2;
        PlanStep pull;
        pull.kind = PlanStepKind::Pull;
        pull.x = 0.0f; pull.y = 0.0f; pull.z = 0.0f;
        pull.radius = 13.7f;
        pull.entries = { 6212, 6234 };
        plan2.steps = { pull };
        Run r = Start(&plan2);
        ScriptWorld w;
        w.Prepare(r);
        Mob runner;
        runner.handle = 7001; runner.entry = 6234;
        runner.x = 30.0f; runner.y = 0.0f; runner.z = 0.0f;
        runner.fleeing = true; runner.healthPct = 9.0f; runner.homeAtStep = true;
        w.mobs = { runner };
        Facts f;
        fx::LeadView lead; lead.x = 0.0f; lead.y = 0.0f; lead.z = 0.0f; lead.alive = true; lead.mapId = plan2.map;
        DungeonRun::MoveProbeCache probe;
        fx::ReadStepFacts(f, r, lead, probe, w);
        NoteChanged(f);
        if (f.packResidue.size() != 1 || f.packResidue[0].guid != 7001 || !f.packResidue[0].spawnOwned)
            failures.push_back("a fleeing unit of the step's entry whose spawn is in the radius, 30 yd out, is residue");
        else
            std::printf("a fleeing unit of the step's own entry within 40 yd is residue, not Left: ok\n");
    }
    // the lead floor and the lead's facts
    {
        Facts f;
        fx::LeadObs lo;
        lo.alive = true; lo.z = 100.0f; lo.ground.mmapLoaded = true; lo.ground.mapFloorZ = 70.0f;
        lo.casting = true; lo.inWater = false; lo.moveFailed = true; lo.moveFailReason = "no path";
        fx::ReadLeadFacts(f, lo);
        NoteChanged(f);
        if (!f.leadOffFloor || !f.leadCasting || !f.leadMoveFailed)
            failures.push_back("lead facts (off floor, casting, move failed)");
        fx::LeadObs ok2; ok2.z = 71.0f; ok2.ground.mmapLoaded = true; ok2.ground.mapFloorZ = 70.0f;
        Facts g;
        fx::ReadLeadFacts(g, ok2);
        if (g.leadOffFloor)
            failures.push_back("a lead 1 yd over the floor must not read off the floor");
        fx::LeadObs nomesh; nomesh.z = 100.0f; nomesh.ground.mapFloorZ = 70.0f;
        Facts h;
        fx::ReadLeadFacts(h, nomesh);
        if (h.leadOffFloor)
            failures.push_back("with no navmesh the floor cannot be judged: leadOffFloor stays false");
    }
    // a real player in the group (Facts::players) is the core reader's; the roll-up of a bot party with a member in combat and a mana user
    {
        Facts f;
        std::vector<fx::PartyEntry> party(2);
        party[0].name = "T"; party[0].present = true; party[0].alive = true; party[0].isLead = true; party[0].inCombat = true; party[0].usesMana = true; party[0].manaPct = 40; party[0].eating = true;
        party[1].name = "P"; party[1].present = true; party[1].alive = true; party[1].healer = true; party[1].usesMana = true; party[1].manaPct = 70; party[1].healthPct = 60; party[1].canResurrect = true; party[1].dps = false;
        fx::RollUpParty(f, party);
        if (!(f.anyInCombat && f.leadInCombat && f.minManaPct == 40 && f.minHealerManaPct == 70 && f.minHealthPct == 60 && f.rezzer && f.eating == 1))
            failures.push_back("party roll-up");
    }
    // A critter (or a one-hp ambient creature) is never an engaged unit, and a combat flag it holds alone is no fight:
    // the read hands the policy no combat, so a finished pull's fight ends instead of running the ceiling to a pause.
    {
        fx::EngagedObs rat;
        rat.handle = 0xF13000083E00763Dull;
        rat.entry = 2110;
        rat.creature = true;
        rat.creatureType = kCreatureCritter;
        rat.health = rat.maxHealth = 1;
        rat.partyHits = true;
        rat.hitsParty = true;
        Facts f;
        f.anyInCombat = true;
        f.leadInCombat = true;
        f.members.resize(1);
        f.members[0].name = "Mtank";
        f.members[0].inCombat = true;
        std::size_t cut = 0;
        fx::ReadFightFacts(f, nullptr, { rat }, nullptr, &cut, true, true);
        bool ok = cut == 0 && f.engagedRead && f.engagedUnits.empty() && !f.anyInCombat && !f.leadInCombat &&
            !f.staleCombat && !f.members[0].inCombat;
        // A real unit beside it is the fight, and only it is engaged.
        fx::EngagedObs mob = rat;
        mob.handle = 0xF130000F0F000001ull;
        mob.entry = 3853;
        mob.creatureType = kCreatureHumanoid;
        mob.health = mob.maxHealth = 100;
        Facts g;
        g.anyInCombat = true;
        g.leadInCombat = true;
        fx::ReadFightFacts(g, nullptr, { rat, mob }, nullptr, &cut, true, false);
        ok = ok && g.anyInCombat && g.leadInCombat && g.engagedUnits.size() == 1 && g.engagedUnits[0].entry == 3853;
        // One hp is ambient whatever its creature type.
        fx::EngagedObs beetle = rat;
        beetle.creatureType = kCreatureBeast;
        Facts h;
        h.anyInCombat = true;
        fx::ReadFightFacts(h, nullptr, { beetle }, nullptr, &cut, true, true);
        ok = ok && h.engagedUnits.empty() && !h.anyInCombat;
        // The decision over the bots' partner reads: any in-combat bot with an unread or real partner keeps the fight.
        fx::CombatPartners in, out, unread, real;
        in.inCombat = true; in.read = true;
        out.inCombat = false;
        unread.inCombat = true; unread.read = false;
        real.inCombat = true; real.read = true; real.allAmbient = false;
        ok = ok && fx::CritterOnlyCombat({ in }) && fx::CritterOnlyCombat({ out, in }) &&
            !fx::CritterOnlyCombat({ in, unread }) && !fx::CritterOnlyCombat({ in, real }) && !fx::CritterOnlyCombat({ out });
        if (!ok)
            failures.push_back("a critter is never an engaged unit and its combat alone is no fight");
        else
            std::printf("critter engaged read: excluded, its combat alone is no fight: ok\n");
    }
}
}   // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: test_run_facts rows.tsv RUN-S6-F-FIELDS.tsv [--table]\n");
        return 2;
    }
    int failures = 0;
    auto fail = [&](std::string const& why) { ++failures; std::printf("FAIL: %s\n", why.c_str()); };

    std::string name;
    auto table = LoadPlan(argv[1], name);
    ai::DungeonPlan const* plan = table->Find(name);
    if (!plan)
    {
        std::printf("FAIL: plan not found in %s\n", argv[1]);
        return 1;
    }
    std::printf("plan %s: %zu steps\n", name.c_str(), plan->steps.size());

    // ---- the scenarios ----
    for (char const* scn : { "happy", "rest", "death", "wipe", "pack", "hop", "critter" })
    {
        Result res = RunScenario(plan, scn, 4000);
        std::printf("scenario %-6s ticks %4d step %zu/%zu state %s  orders:", scn, res.ticks, res.step, plan->steps.size(), StateName(res.state));
        for (auto const& kv : res.orders)
            std::printf(" %s=%d", kv.first.c_str(), kv.second);
        std::printf("  glue cost per tick: mean %lu us, max %lu us, path queries %u\n", (unsigned long)res.fillUs, (unsigned long)res.maxUs, res.paths);
        bool const walked = res.state == State::Done && res.step >= plan->steps.size();
        if (!walked)
            fail(std::string("scenario ") + scn + " did not walk the plan to its end");
        if (std::string(scn) == "pack" && !res.stepEngagedReadChecked)
            fail("scenario pack never resolved a step's engaged unit (stepEngagedLeft)");
        for (std::string const& why : res.failures)
            fail(std::string("scenario ") + scn + ": " + why);
    }

    {
        std::vector<std::string> bad;
        DirectChecks(plan, bad);
        for (std::string const& b : bad)
            fail(b);
        std::printf("direct checks (forward, shortcut, anchor, unreadable path, boss search x10, lead floor, roll-up): %s\n", bad.empty() ? "ok" : "FAILED");
    }

    // ---- the coverage table ----
    struct Row { std::string field, cls, status; };
    std::vector<Row> rows;
    {
        std::ifstream in(argv[2]);
        std::string line;
        std::getline(in, line);
        while (std::getline(in, line))
        {
            auto c = Split(line, '\t');
            if (c.size() >= 4)
                rows.push_back(Row{ c[0], c[2], c[3] });
        }
    }
    std::set<std::string> declared;
#define TB_DECL(name) declared.insert(#name);
    TB_DCAP_FIELDS_Facts(TB_DECL)
#undef TB_DECL
    declared.insert("pointLiquid");
    if (rows.size() != declared.size())
        fail("the table has " + std::to_string(rows.size()) + " rows, Facts has " + std::to_string(declared.size()) + " fields");
    std::map<std::string, int> byStatus;
    std::map<std::string, int> byClassStatus;
    int notFilledYet = 0;
    for (Row const& r : rows)
    {
        if (!declared.count(r.field))
            fail("table row for unknown field " + r.field);
        ++byStatus[r.status];
        if (r.cls == "A" || r.cls == "yes" || r.cls == "check")
            ++byClassStatus[r.cls + "/" + r.status];
        bool const changed = Changed().count(r.field) != 0;
        if ((r.status == "skipped" || r.status == "never" || r.status == "notknown") && changed)
            fail("field " + r.field + " is " + r.status + " in the table but a scenario changed it from its default");
        if ((r.status == "filled" || r.status == "config" || r.status == "forced") && !changed)
            ++notFilledYet;
        if ((r.cls == "A" || r.cls == "yes") && (r.status == "skipped" || r.status == "never"))
            fail("field " + r.field + " (class " + r.cls + ") must be filled, config, forced or notknown");
    }
    std::printf("table: %zu fields;", rows.size());
    for (auto const& kv : byStatus)
        std::printf(" %s %d,", kv.first.c_str(), kv.second);
    std::printf("\n");
    for (auto const& kv : byClassStatus)
        std::printf("  %s: %d\n", kv.first.c_str(), kv.second);
    std::printf("filled/config/forced fields the scripted scenarios changed from their default: ");
    int changedCount = 0;
    for (Row const& r : rows)
        if ((r.status == "filled" || r.status == "config" || r.status == "forced") && Changed().count(r.field))
            ++changedCount;
    std::printf("%d; not changed from the default (core-only reads, or the value equals the default): %d\n", changedCount, notFilledYet);
    if (argc > 3 && std::string(argv[3]) == "--table")
        for (Row const& r : rows)
            if ((r.status == "filled" || r.status == "config" || r.status == "forced") && !Changed().count(r.field))
                std::printf("  not changed: %s (%s, %s)\n", r.field.c_str(), r.cls.c_str(), r.status.c_str());
    std::printf("notknown answers given by the step world:");
    for (std::string const& n : Changed())
        if (n.rfind("(notknown) ", 0) == 0)
            std::printf(" %s", n.c_str() + 11);
    std::printf("\n");

    // ---- the forcing: a conf that switches unported features on must not reach the facts ----
    {
        Facts f;
        fx::Config cfg;
        fx::ApplyConfig(f, cfg);
        f.standPullPreCc = true; f.totemFocus = true; f.auraGatedTargets = true; f.packFocusSparesTacticUnits = true;
        f.dryWalk = true; f.teleportReturnYd = 120.0f; f.reviveHoldYd = 100.0f; f.lootFfaOn = true; f.rezHold = true;
        f.botKeysForPlayers = true;
        fx::ApplyConfig(f, cfg);
        if (f.standPullPreCc || f.totemFocus || f.auraGatedTargets || f.packFocusSparesTacticUnits || f.dryWalk ||
            f.teleportReturnYd != 0.0f || f.reviveHoldYd != 0.0f || f.lootFfaOn || f.rezHold || f.botKeysForPlayers)
            fail("ApplyConfig left a forced-off feature on");
        else
            std::printf("ApplyConfig forces the unported features off: ok\n");
    }
    // ---- handles ----
    {
        fx::HandleTable<std::uint64_t> t;
        std::uint64_t a = t.Handle(11, 0), b = t.Handle(22, 0), a2 = t.Handle(11, 5);
        std::uint64_t back = 0;
        bool ok = a == a2 && a != b && a != 0 && t.Resolve(a, back) && back == 11 && !t.Resolve(999, back);
        // fill to the cap: the table never grows past it and a handle is never reused
        for (std::uint64_t k = 100; k < 100 + fx::kHandleCap + 50; ++k)
            t.Handle(k, std::uint32_t(k));
        ok = ok && t.Size() <= fx::kHandleCap && t.Issued() > fx::kHandleCap;
        if (!ok)
            fail("handle table");
        else
            std::printf("handle table: stable, resolves back, capped at %zu: ok\n", fx::kHandleCap);
    }
    // ---- an absent member counts dead and far ----
    {
        Facts f;
        std::vector<fx::PartyEntry> party(3);
        party[0].name = "A"; party[0].present = true; party[0].alive = true; party[0].isLead = true; party[0].fact.name = "A";
        party[1].name = "B"; party[1].present = false;
        party[2].name = "C"; party[2].present = true; party[2].alive = false;
        fx::RollUpParty(f, party);
        if (!(f.total == 3 && f.alive == 1 && f.dead == 2 && f.maxMemberYd >= 1000.0f && f.deadNames.size() == 2 && f.members.size() == 1))
            fail("absent member roll-up");
        else
            std::printf("absent member counts dead and 1000 yd away: ok\n");
    }
    // ---- a released member (a ghost) is counted apart from the dead (the full wipe's return waits for its run back)
    {
        Facts f;
        std::vector<fx::PartyEntry> party(3);
        party[0].name = "A"; party[0].present = true; party[0].alive = true; party[0].isLead = true; party[0].fact.name = "A";
        party[1].name = "B"; party[1].present = true; party[1].alive = false; party[1].ghost = true;
        party[2].name = "C"; party[2].present = true; party[2].alive = false;
        fx::RollUpParty(f, party);
        if (!(f.total == 3 && f.alive == 1 && f.dead == 2 && f.ghosts == 1 && f.ghostNames == std::vector<std::string>{"B"}))
            fail("ghost roll-up");
        else
            std::printf("a released member counts as a ghost of the dead: ok\n");
    }
    std::printf("%s\n", failures ? "RESULT: FAIL" : "RESULT: PASS");
    return failures ? 1 : 0;
}
