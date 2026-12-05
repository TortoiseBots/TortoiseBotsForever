#!/usr/bin/env python3
"""Compile the actual post reader with controlled core queries. Run under build.lock."""
import pathlib, subprocess, tempfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
src=(ROOT/'forever/src/slice/SliceBossTactics.cpp').read_text()
start=src.index('static BossTankPost FindBossTankPostRead(PlayerbotAI* ai,Player* bot,BossTacticsFight const& fight)\n{')
body=src[start:src.index('\n}',start)+2]
start=src.index('struct TankPostRecord :')
record=src[start:src.index('\n};',start)+3]
pre=r'''
#include <cassert>
#include <cmath>
#include <list>
#include <map>
#include <mutex>
#include <vector>
#include "ai/playerbot/TankPostLifetime.h"
#include "ai/playerbot/BossTacticsPolicy.h"
using namespace ai;
using uint32=std::uint32_t;
using ObjectGuid=std::uint64_t;
namespace TortoiseBots {namespace guid {std::uint64_t Key(ObjectGuid id){return id;}}}
struct Unit {ObjectGuid id=0;uint32 entry=0,map=531;float x=0,y=0;bool alive=true,targetable=true;Unit* victim=nullptr;
ObjectGuid GetGUID(){return id;}uint32 GetEntry(){return entry;}uint32 GetMapId(){return map;}
bool IsAlive(){return alive;}bool isTargetableForAttack(){return targetable;}
float GetPositionX(){return x;}float GetPositionY(){return y;}Unit* GetVictim(){return victim;}};
struct Player:Unit{};
struct Creature:Unit{};
namespace BotState{constexpr int BOT_STATE_COMBAT=1;}
std::map<ObjectGuid,Unit*> units;
struct PlayerbotAI {Player* bot;static bool IsTank(Player*){return true;}
bool HasStrategy(const char*,int){return true;}Unit* GetUnit(ObjectGuid id){return units.count(id)?units[id]:nullptr;}};
struct Config{bool dungeonRunTankPost=true;} sPlayerbotAIConfig;
struct Tactics{bool HasTankPostMap(uint32){return true;}};
Tactics GetBossTactics(){return {};}
Player tanks[2];
struct RaidTankRoles {int botIndex;std::vector<Player*> tanks;};
RaidTankRoles GetRaidTankRoles(PlayerbotAI* ai){return {ai->bot==&tanks[0]?0:1,{&tanks[0],&tanks[1]}};}
uint32 now=0;uint32 NowMs(){return now;}
struct BossTacticsFight{std::vector<BossTacticRow const*> rows;std::vector<Unit*> units;};
struct BossTankPost{bool valid=false,arrived=false;Unit* boss=nullptr;Unit* subject=nullptr;
BossTacticRow const* row=nullptr;int tankIndex=-1;float x=0,y=0,z=0;TankPostDecision step=TankPostDecision::Hold;};
std::vector<Creature*> creatures;
namespace Trinity {
struct AllCreaturesOfEntryInRange {uint32 entry;AllCreaturesOfEntryInRange(Player*,uint32 e,float):entry(e){}};
template<class T> struct CreatureListSearcher {std::list<Creature*>& out;T& check;
CreatureListSearcher(Player*,std::list<Creature*>& o,T& c):out(o),check(c){}};
}
namespace Cell {template<class T>void VisitGridObjects(Player*,T& search,float){
for(auto* c:creatures)if(c->entry==search.check.entry)search.out.push_back(c);}}
'''
main=r'''
int main(){
 tanks[0].id=1;tanks[1].id=2;tanks[1].x=10;
 PlayerbotAI ai0{&tanks[0]},ai1{&tanks[1]};
 Creature boss,a,b;boss.id=99;boss.entry=15510;boss.victim=&tanks[0];
 a.id=100;a.entry=15630;a.x=20;b.id=101;b.entry=15630;b.x=1;
 units={{99,&boss},{100,&a},{101,&b}};creatures={&a};
 BossTacticRow row;row.kind=BossTacticKind::TankPost;row.bossEntry=15510;row.targetEntry=15630;
 row.priority=1;row.param=30;row.windowSec=120;
 BossTacticsFight fight{{&row},{&boss}};
 auto read=[&](PlayerbotAI& ai){return FindBossTankPostRead(&ai,ai.bot,fight);};
 auto task=read(ai1);assert(task.valid&&task.subject==&a&&task.arrived);assert(g_tankPosts[2].latched==100);
 creatures.push_back(&b);a.x=45;
 for(now=1000;now<=150000;now+=1000){task=read(ai1);assert(task.valid&&task.subject==&a&&task.arrived);}
 // New closer wave cannot steal a living latch, even outside its arrival radius / after 120s.
 a.alive=false;task=read(ai1);assert(task.subject==&b&&g_tankPosts[2].latched==101);
 boss.victim=&tanks[1];assert(!read(ai1).valid);assert(!g_tankPosts.count(2));
 assert(read(ai0).subject==&b&&g_tankPosts[1].latched==101);
 boss.victim=&tanks[0];assert(!read(ai0).valid);assert(!g_tankPosts.count(1));
 assert(read(ai1).subject==&b&&g_tankPosts[2].latched==101);
 b.alive=false;creatures.clear();++now;read(ai1);assert(!g_tankPosts[2].latched);
 auto start=now;for(now=start+1000;now<=start+121000;now+=1000)read(ai1);
 assert(g_tankPosts[2].done);b.alive=true;b.x=50;creatures={&b};
 task=read(ai1);assert(task.valid&&!task.arrived&&!g_tankPosts[2].done);
 b.x=1;++now;assert(read(ai1).arrived&&g_tankPosts[2].latched==101);
 // Reset before selection: a still-alive old latch must not bleed into a new boss identity.
 boss.id=199;creatures={&a};a.alive=true;a.x=5;++now;
 task=read(ai1);assert(task.subject==&a&&g_tankPosts[2].latched==100);
 creatures={&b};now+=6000;task=read(ai1);assert(task.subject==&b&&g_tankPosts[2].latched==101);
}
'''
with tempfile.TemporaryDirectory(prefix='tank-reader-') as temp:
    cpp=pathlib.Path(temp)/'test.cpp'; exe=pathlib.Path(temp)/'test'
    cpp.write_text(pre+record+'\nstd::mutex g_tankPostMutex;std::map<std::uint64_t,TankPostRecord> g_tankPosts;\n'+body+main)
    subprocess.run(['g++','-std=c++17','-O0','-Wall','-Wextra','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS actual post reader: live latch/closest selection/deadline/death/waves/swap-back/identity/staleness')
