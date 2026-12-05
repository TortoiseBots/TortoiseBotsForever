#!/usr/bin/env python3
"""Compile actual slice claim reader/seat-distance/memo code against controlled world queries.

No core/server required. Run under the shared build.lock. This tests production function
bodies, not engine pathfinding or full action dispatch; wiring tests cover action guards.
"""
import pathlib, re, subprocess, tempfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
source=(ROOT/'forever/src/slice/SliceBossTactics.cpp').read_text()
def function(name):
    m=re.search(r'^\w[\w :*&<>]* '+name+r'\([^\n]*\)\n\{', source, re.M)
    assert m, name
    end=source.index('\n}',m.end())+2
    return source[m.start():end]
pre=r"""
#include <cassert>
#include <cmath>
#include <ctime>
#include <vector>
#include <algorithm>
#include "ai/playerbot/BossMovementOwnerPolicy.h"
using namespace ai;
struct Unit { float x=0,y=0,z=0; bool alive=true,cc=false; unsigned entry=1;
float GetPositionX(){return x;} float GetPositionY(){return y;} float GetPositionZ(){return z;}
float GetCombatReach(){return 1;} bool IsAlive(){return alive;}
bool HasBreakableByDamageCrowdControlAura(){return cc;} unsigned GetEntry(){return entry;} };
struct InstanceScript { unsigned states[9]{}; unsigned GetData(unsigned i){return states[i];} };
struct Player:Unit {InstanceScript* instance=nullptr; InstanceScript* GetInstanceScript(){return instance;} };
constexpr unsigned IN_PROGRESS=1;

struct Value { time_t Get(){return 0;} };
struct Context { Value value; template<class T> Value* GetValue(const char*,const char*){return &value;} };
struct PlayerbotAI { Context context; bool IsRanged(Player*){return true;} float GetRange(const char*){return 30;}
Context* GetAiObjectContext(){return &context;} static bool IsTank(Player*){return false;} static bool IsHeal(Player*){return false;} };
enum class BossTacticKind {KillFirst};
struct BossTacticRow {BossTacticKind kind=BossTacticKind::KillFirst; unsigned entry=1;};
unsigned TacticSubjectEntry(BossTacticRow const& r){return r.entry;}
struct BossTacticsFight {std::vector<BossTacticRow*> rows;};
struct BossStandTarget {bool valid=true; float x=0,y=0;};
struct Task {bool valid=false; Unit* caster=nullptr; Player* holder=nullptr;};
BossTacticRow row; Unit add,other; Player neighbour; Unit* target=nullptr; Unit* pick=&add;
BossStandTarget seat; bool hazard=false,survival=false,post=false,gather=false,on=true;
int reads=0; unsigned scanScopeEpoch=1; TickMemo<BossMover> ownerMemo;
const char *kAvoidCastFailedPark="avoid",*kFrontStepFailedPark="front";
BossTacticsFight ScanBossTactics(PlayerbotAI*,Player*){++reads;return {{&row}};}
Unit* CurrentTarget(PlayerbotAI*){return target;}
Unit* FindBossKillFirst(PlayerbotAI*,Player*,BossTacticsFight const&){return pick&&pick->alive&&!pick->cc?pick:nullptr;}
struct AoeHazardCircle{};
void CollectDamagingDynObjHazards(PlayerbotAI*,Player*,std::vector<AoeHazardCircle>& r,bool){if(hazard)r.push_back({});}
bool InsideAoeHazard(AoeHazardCircle const&,float,float,float){return true;}
int FreezeAuraOnBot(PlayerbotAI*,Player*,BossTacticsFight const&){return survival;}
bool FleeRowClaims(PlayerbotAI*,Player*,BossTacticsFight const&){return false;}
Task FindBossCastDanger(PlayerbotAI*,Player*,BossTacticsFight const&){return {};}
Unit* FindBossFrontDanger(PlayerbotAI*,Player*,BossTacticsFight const&){return nullptr;}
Task FindBossTankPost(PlayerbotAI*,Player*,BossTacticsFight const&){return {post};}
Task FindTankPostHealDuty(PlayerbotAI*,Player*){return {};}
Task FindBossSeekRead(PlayerbotAI*,Player*,bool){return {gather};}
BossStandTarget FindBossStand(PlayerbotAI*,Player*){return seat;}
bool BossSpreadLive(PlayerbotAI*,Player*){return true;}
Player* NearestGroupMember(Player*,float& yd){yd=2;return &neighbour;}
Player* NearestGroupMember(PlayerbotAI*,Player* p,float& yd){return NearestGroupMember(p,yd);}
float BossSpreadYd(PlayerbotAI*,Player*,float){return 10;}
bool BossSpreadJoinsBot(PlayerbotAI*,Player*){return true;}
bool BossSeeking(PlayerbotAI*,Player*){return false;}
bool BossSpreadSlotApplies(bool joins,bool seeks,bool crowded){return joins&&!seeks&&crowded;}
bool SpreadSlotClear(float yd,float limit){return yd>=limit;}
bool OwnershipOn(){return on;} bool Ready(PlayerbotAI*,Player*){return true;} bool ScanScopeOpen(){return true;}
"""
pre += "constexpr unsigned kViscidusEncounterType="+re.search(r"kViscidusEncounterType\s*=\s*(\d+)",source)[1]+";\n"
main=r"""
int main(){
 PlayerbotAI ai; Player bot;
 InstanceScript instance;bot.instance=&instance;
 assert(!ViscidusEncounterActive(nullptr));assert(!ViscidusEncounterActive(&bot));
 instance.states[8]=IN_PROGRESS;assert(!ViscidusEncounterActive(&bot));
 instance.states[7]=IN_PROGRESS;assert(ViscidusEncounterActive(&bot));
 instance.states[7]=0;assert(!ViscidusEncounterActive(&bot));

 auto check=[&](BossMover expected){
   int before=reads;
   for(int repeat=0;repeat<4;++repeat){
     auto owner=BossMovementOwnerOf(&ai,&bot); assert(owner==expected);
     // Eligible competing seat/spread/reach actions: only one may move this bot.
     bool stand=seat.valid&&!BossMoverYields(owner,BossMover::Stand);
     bool spread=!BossMoverYields(owner,BossMover::Spread);
     bool reach=!CasterReachHeld(owner,true)&&!SeatVetoesReach(seat.valid,owner);
     if(expected==BossMover::KillPickReach) assert(reach&&!stand&&!spread);
     if(expected==BossMover::Stand) assert(stand&&!reach&&!spread);
   }
   assert(reads-before==1);
 };
 add.x=45;
 for(int tick=0;tick<8;++tick){++scanScopeEpoch;bot.x=tick*6;check(BossMover::KillPickReach);}
 // Re-rank: old current kill pick stays out of seat reach even when pending pick is near.
 target=&add;other.x=10;pick=&other;++scanScopeEpoch;check(BossMover::KillPickReach);
 target=&other;pick=&add;++scanScopeEpoch;check(BossMover::KillPickReach);
 // A mid-update world mutation cannot hand movement to a second owner.
 add.alive=false;assert(BossMovementOwnerOf(&ai,&bot)==BossMover::KillPickReach);
 ++scanScopeEpoch;check(BossMover::Stand);
 // Refused reach (ground hazard) must release to seat; removing hazard restores reach next tick.
 add.alive=true;hazard=true;++scanScopeEpoch;check(BossMover::Stand);
 hazard=false;++scanScopeEpoch;check(BossMover::KillPickReach);
 seat.valid=false;++scanScopeEpoch;check(BossMover::Spread);
 survival=true;++scanScopeEpoch;check(BossMover::Survival);
 survival=false;post=true;++scanScopeEpoch;check(BossMover::TankPost);
 post=false;gather=true;++scanScopeEpoch;check(BossMover::Gather);
 gather=false;seat.valid=true;pick=nullptr;target=nullptr;
 Player second;PlayerbotAI ai2;assert(BossMovementOwnerOf(&ai2,&second)==BossMover::Stand);
 on=false;assert(BossMovementOwnerOf(&ai,&bot)==BossMover::None);
}
"""
with tempfile.TemporaryDirectory(prefix='boss-owner-') as tmp:
    cpp=pathlib.Path(tmp)/'test.cpp'; exe=pathlib.Path(tmp)/'test'
    cpp.write_text(pre+'\n'.join(function(n) for n in ['ViscidusEncounterActive','KillFirstListed','KillPickOutOfSeatReach','ReadBossMoverClaims','BossMovementOwnerOf'])+main)
    subprocess.run(['g++','-std=c++17','-O0','-Wall','-Wextra','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS actual claim reader: repeated updates, seat/reach/spread, rerank, hazard, memo, bot isolation, priorities, disabled')
