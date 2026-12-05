#!/usr/bin/env python3
"""Run under build.lock: production post Execute body + production lifetime state machine.
World queries and movement launch are controlled stubs; no server/pathfinding claim.
"""
import pathlib, subprocess, tempfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
src=(ROOT/'forever/src/slice/SliceBossTactics.cpp').read_text()
start=src.index('bool BossTacticsTankPostAction::Execute(Event&)\n{')
body=src[start:src.index('\n}',start)+2]
pre=r'''
#include <cassert>
#include <cmath>
#include <string>
#include "ai/playerbot/TankPostLifetime.h"
using namespace ai;
struct Unit {bool IsAlive(){return true;} Unit* GetVictim(){return nullptr;}
Unit* GetCharmerOrOwnerPlayerOrPlayerItself(){return this;}};
struct Spline {bool final=true;bool Finalized(){return final;}};
struct Player:Unit {Spline spline;Spline* movespline=&spline;float x=10;
float GetExactDist2dSq(float px,float){return (x-px)*(x-px);}};
struct PlayerbotAI {static bool IsTank(Unit*){return true;} void CastSpell(std::string,Unit*){}};
struct Event{};
enum class BossMover{TankPost};
enum class TankPostDecision{Walk,Hold,Leash,Engage};
struct BossTankPost {bool valid=true;TankPostDecision step=TankPostDecision::Walk;
float x=0,y=0,z=0;Unit* subject=nullptr;};
BossTankPost task;
bool MoverYields(PlayerbotAI*,Player*,BossMover){return false;}
int ScanBossTactics(PlayerbotAI*,Player*){return 0;}
BossTankPost FindBossTankPost(PlayerbotAI*,Player*,int){return task;}
bool clampOK=true,launchOK=true;int launches=0;
bool ClampMoveToBossAnchor(PlayerbotAI*,Player*,float&,float&,float&){return clampOK;}
struct CheckedMove {CheckedMove(PlayerbotAI*){} bool Run(float,float,float){++launches;return launchOK;}};
struct Config {bool dungeonRunTankPostTaunts=false;} sPlayerbotAIConfig;
const char* TauntSpellFor(PlayerbotAI*,Unit*){return nullptr;}
bool Attack(Player*,Unit*){return true;}
struct BossTacticsTankPostAction {PlayerbotAI* ai;Player* bot;float lastX=0,lastY=0;bool hasLast=false;bool Execute(Event&);};
'''
main=r'''
int main(){
 PlayerbotAI ai;Player bot;Event event;BossTacticsTankPostAction action{&ai,&bot};
 clampOK=false;assert(!action.Execute(event));assert(!action.hasLast);assert(launches==0);
 clampOK=true;launchOK=false;assert(!action.Execute(event));assert(!action.hasLast);assert(launches==1);
 launchOK=true;assert(action.Execute(event));assert(action.hasLast);assert(launches==2);
 bot.spline.final=false;assert(action.Execute(event));assert(launches==2);
 bot.spline.final=true;bot.x=12;assert(action.Execute(event));assert(launches==3);
 task.step=TankPostDecision::Hold;bot.x=0;assert(!action.Execute(event));assert(launches==3);
 bot.x=8;assert(action.Execute(event));assert(launches==4);
 TankPostLifetime s;
 auto read=[&](unsigned now){return BeginTankPostRead(s,now,5000,531,15510,15630,99);};
 assert(read(0)); // time zero is a valid initialized record, not a permanent reset sentinel
 UpdateTankPostWave(s,0,120000,false,100,true);assert(s.latched==100&&!s.done);
 for(unsigned now=1000;now<=150000;now+=1000){assert(!read(now));
   UpdateTankPostWave(s,now,120000,true,101,true);assert(s.latched==100&&!s.done);}
 // Death and an already-arrived replacement in the same read updates reservation immediately.
 assert(!read(151000));UpdateTankPostWave(s,151000,120000,false,101,true);
 assert(s.latched==101&&!s.done);
 assert(!read(152000));UpdateTankPostWave(s,152000,120000,false,0,false);
 assert(!s.latched&&!s.done);
 for(unsigned now=153000;now<=273000;now+=1000){read(now);UpdateTankPostWave(s,now,120000,false,0,false);}
 assert(s.done);
 read(274000);UpdateTankPostWave(s,274000,120000,false,102,false);assert(!s.done&&!s.latched);
 read(275000);UpdateTankPostWave(s,275000,120000,false,102,true);assert(s.latched==102&&!s.done);
 assert(read(281000));assert(!s.latched&&!s.done); // stale wipe/re-pull
 UpdateTankPostWave(s,281000,120000,false,103,true);
 assert(BeginTankPostRead(s,281001,5000,531,15510,15630,100));assert(!s.latched); // new boss GUID
 UpdateTankPostWave(s,281001,120000,false,104,true);
 assert(BeginTankPostRead(s,281002,5000,533,15990,16441,100));assert(!s.latched); // different encounter
 TankPostLifetime wrap;BeginTankPostRead(wrap,0xfffffff0u,5000,531,15510,15630,99);
 assert(!BeginTankPostRead(wrap,20,5000,531,15510,15630,99)); // unsigned clock wrap
}
'''
with tempfile.TemporaryDirectory(prefix='tank-post-') as temp:
    cpp=pathlib.Path(temp)/'test.cpp'; exe=pathlib.Path(temp)/'test'
    cpp.write_text(pre+body+main)
    subprocess.run(['g++','-std=c++17','-O0','-Wall','-Wextra','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS post Execute retry/settled/displacement; lifetime waves/deadline/restart/identity/clock wrap')
