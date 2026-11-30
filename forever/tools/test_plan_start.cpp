// Every shipped dungeon plan loads and its first leg starts (TBF #546), on the real plan table and start resolver, with no
// game types and no server:
//   python3 forever/tools/test_plan_rows_forever.py --tsv /tmp/plans.tsv
//   g++ -std=c++17 -Wall -Wextra -I. forever/tools/test_plan_start.cpp -o /tmp/test_plan_start
//   /tmp/test_plan_start /tmp/plans.tsv
//
// The TSV, one record a line:
//   P <plan> <map> <cc_priority> <cc_always> <kill_first> <cc_never>
//   L <plan> <leg> <name>
//   S <plan> <leg> <seq> <kind> <entry> <x> <y> <z> <radius> <item> <param> <flags> <timeout_s> <entries>
// Each plan row is fed to the loader's own checks (DungeonPlanTable::SetUnits, AddLeg, AddStep), the table is sealed, and
// for every plan the test checks the first step starts (FromResult::Ok at step 0 both from the beginning and from the
// first leg by its name) and every leg has a name and a step. The counts and the header line are the Python test's.
#include "runtime/DungeonRunPolicy.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace ai;
namespace run = TortoiseBots::DungeonRun;

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

namespace
{
struct PlanData
{
    std::string name;
    std::uint32_t map = 0;
    std::string ccPriority, ccAlways, killFirst, ccNever;
    std::vector<std::pair<std::uint8_t, std::string>> legs;
    std::vector<PlanStep> steps;
};

std::vector<std::string> Split(const std::string& line)
{
    std::vector<std::string> out;
    std::string field;
    std::istringstream in(line);
    while (std::getline(in, field, '\t'))
        out.push_back(field);
    if (!line.empty() && line.back() == '\t')
        out.push_back("");
    return out;
}

void Load(const char* path, std::map<std::string, PlanData>& plans)
{
    std::ifstream in(path);
    CHECK(in.good());
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty())
            continue;
        std::vector<std::string> f = Split(line);
        CHECK(!f.empty());
        if (f[0] == "P" && f.size() == 7)
        {
            PlanData& p = plans[f[1]];
            p.name = f[1];
            p.map = static_cast<std::uint32_t>(std::stoul(f[2]));
            p.ccPriority = f[3];
            p.ccAlways = f[4];
            p.killFirst = f[5];
            p.ccNever = f[6];
        }
        else if (f[0] == "L" && f.size() == 4)
        {
            plans[f[1]].legs.emplace_back(static_cast<std::uint8_t>(std::stoul(f[2])), f[3]);
        }
        else if (f[0] == "S" && f.size() == 15)
        {
            PlanStep step;
            step.leg = static_cast<std::uint8_t>(std::stoul(f[2]));
            step.seq = static_cast<std::uint16_t>(std::stoul(f[3]));
            ParsePlanStepRowKind(f[4], step.kind, step.exactLaunch, step.openProof);
            step.entry = static_cast<std::uint32_t>(std::stoul(f[5]));
            step.x = std::stof(f[6]);
            step.y = std::stof(f[7]);
            step.z = std::stof(f[8]);
            step.radius = std::stof(f[9]);
            step.item = static_cast<std::uint32_t>(std::stoul(f[10]));
            step.param = static_cast<std::uint32_t>(std::stoul(f[11]));
            step.flags = static_cast<std::uint32_t>(std::stoul(f[12]));
            step.timeoutS = static_cast<std::uint16_t>(std::stoul(f[13]));
            CHECK(ParsePlanEntries(f[14], step.entries));
            plans[f[1]].steps.push_back(std::move(step));
        }
        else
        {
            std::cerr << "bad line: " << line << "\n";
            std::exit(2);
        }
    }
}
}

int main(int argc, char** argv)
{
    CHECK(argc == 2);
    std::map<std::string, PlanData> data;
    Load(argv[1], data);
    CHECK(!data.empty());

    DungeonPlanTable table;
    for (auto& [name, p] : data)
    {
        CHECK(table.AddPlan(name, p.map));
        CHECK(table.SetUnits(name, p.ccPriority, p.ccAlways, p.killFirst, p.ccNever));
        for (auto& [leg, legName] : p.legs)
            CHECK(table.AddLeg(name, leg, legName));
        for (PlanStep& step : p.steps)
            CHECK(table.AddStep(name, step) == PlanStepRefusal::None);
    }
    table.Seal();
    CHECK(table.PlanCount() == data.size());

    std::size_t plans = 0;
    for (auto& [name, want] : data)
    {
        DungeonPlan const* plan = table.Find(name);
        CHECK(plan != nullptr);
        CHECK(!plan->steps.empty());
        std::set<std::string> names;
        for (auto& [leg, legName] : plan->legs)
        {
            CHECK(!legName.empty());
            CHECK(names.insert(legName).second);
        }
        CHECK(plan->legs.size() == want.legs.size());
        std::size_t step = 99;
        CHECK(run::ResolveStartStep(*plan, run::StartFrom::Beginning, "", step) == run::FromResult::Ok);
        CHECK(step == 0);
        std::uint8_t const firstLeg = plan->steps.front().leg;
        std::string const firstName = plan->LegName(firstLeg);
        CHECK(!firstName.empty());
        step = 99;
        CHECK(run::ResolveStartStep(*plan, run::StartFrom::Leg, firstName, step) == run::FromResult::Ok);
        CHECK(step == 0);
        std::cout << "plan " << name << " starts leg " << firstName << " (leg " << unsigned(firstLeg) << ") at step 0, "
                  << plan->steps.size() << " steps\n";
        ++plans;
    }
    std::cout << "plan start: PASS (" << plans << " plans)\n";
    return 0;
}
