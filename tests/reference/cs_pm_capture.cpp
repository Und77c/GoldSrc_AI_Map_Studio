// Offline 32-bit GoldSrc DLL API host. Only the documented PM_Init/PM_Move callbacks run.
// Engine callbacks describe analytic dry ground, wall, step or ramp geometry.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define NOMINMAX
#include "extdll.h"
#undef vec3_t
typedef float vec3_t[3];
#include "pm_defs.h"
#include "pm_movevars.h"
#include "in_buttons.h"

static playermove_t move;
static movevars_t vars;
static bool wall;
static int terrain;
static pmtrace_t sweep(float* a,float* b,int,int) {
    pmtrace_t t{};
    t.ent=-1; t.fraction=1; t.inopen=1;
    const float bottom=move.usehull==1?18.0f:36.0f;
    auto plane=[&](int axis,float normal,float bound){
        float da=normal*(a[axis]-bound), db=normal*(b[axis]-bound);
        if(da<0){t.startsolid=1; t.allsolid=db<0; t.fraction=0; t.ent=0;}
        else if(db<0 && da>=0){
            float f=std::max(0.f,(da-0.03125f)/(da-db));
            if(f<t.fraction){
                t.fraction=f;t.ent=0;
                std::fill_n(t.plane.normal,3,0.f);
                t.plane.normal[axis]=normal;t.plane.dist=bound*normal;
            }
        }
    };
    plane(2,1,bottom);
    if(terrain==6){
        // Intersection of x>=64 and z<floor+16. Sweep both boundary planes.
        const float top=bottom+16;
        if(a[0]>=64 && a[2]<top){t.startsolid=1;t.fraction=0;t.ent=0;}
        if(a[0]<64 && b[0]>=64){
            float f=(64-a[0])/(b[0]-a[0]);
            if(a[2]+f*(b[2]-a[2])<top) plane(0,-1,64);
        }
        if(a[2]>=top && b[2]<top){
            float f=(top-a[2])/(b[2]-a[2]);
            if(a[0]+f*(b[0]-a[0])>=64) plane(2,1,top);
        }
    }
    if(terrain==7){
        const float norm=std::sqrt(1.25f);
        const float da=(a[2]-.5f*a[0]-bottom)/norm, db=(b[2]-.5f*b[0]-bottom)/norm;
        if(da<0){t.startsolid=1;t.fraction=0;t.ent=0;}
        else if(db<0){
            float f=std::max(0.f,(da-.03125f)/(da-db));
            if(f<t.fraction){
                t.fraction=f;t.ent=0;t.plane.normal[0]=-.5f/norm;t.plane.normal[1]=0;t.plane.normal[2]=1/norm;
                t.plane.dist=bottom/norm;
            }
        }
    }
    if(wall)plane(0,-1,112);
    for(int i=0;i<3;++i)t.endpos[i]=a[i]+t.fraction*(b[i]-a[i]);
    return t;
}
static pmtrace_t* line(float* a,float* b,int,int,int){ static pmtrace_t t; t=sweep(a,b,0,-1);return &t;}
static int testPosition(float* a,pmtrace_t*){return sweep(a,a,0,-1).startsolid ? 0:-1;}
static int contents(float* p,int* actual){int c=p[2]<0?-2:-1;if(actual)*actual=c;return c;}
static void logMessage(char*,...) {}
static const char* info(const char*,const char*){return "0";}
static void setup(float aa) {
    move={};vars={};
    vars.gravity=800;vars.stopspeed=75;vars.maxspeed=250;vars.accelerate=10;
    vars.airaccelerate=aa;vars.friction=4;vars.edgefriction=2;vars.stepsize=18;
    vars.maxvelocity=2000;vars.entgravity=1;
    move.movevars=&vars;move.friction=1;move.gravity=1;move.maxspeed=250;
    move.clientmaxspeed=250;move.movetype=MOVETYPE_WALK;move.multiplayer=1;
    move.onground=0;move.flags=FL_ONGROUND;move.origin[2]=36.03125f;
    move.view_ofs[2]=17;move.numphysent=1;move.physents[0].solid=SOLID_BSP;
    for(int h=0;h<2;++h)for(int axis=0;axis<3;++axis){
        float s=axis==2?(h?18.f:36.f):16.f;move.player_mins[h][axis]=-s;move.player_maxs[h][axis]=s;
    }
    move.PM_PlayerTrace=sweep;move.PM_TraceLine=line;move.PM_TestPlayerPosition=testPosition;
    move.PM_PointContents=contents;move.PM_Info_ValueForKey=info;
    move.COM_FileSize=[](char*){return -1;};
    move.COM_LoadFile=[](char*,int,int*)->byte*{return nullptr;};
    move.PM_TraceTexture=[](int,float*,float*)->const char*{return "concrete";};
    move.PM_PlaySound=[](int,const char*,float,float,int,int){};
    move.PM_PlaybackEventFull=[](int,int,unsigned short,float,float*,float*,float,float,int,int,int,int){};
    move.RandomLong=[](int32 a,int32){return a;};
    move.RandomFloat=[](float a,float){return a;};
    move.Con_Printf=move.Con_DPrintf=logMessage;
    move.Sys_FloatTime=[](){return double(move.time);};
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    HMODULE dll=LoadLibraryExA(argv[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll){std::fprintf(stderr,"LoadLibrary error %lu\n",GetLastError());return 3;}
    auto api=reinterpret_cast<int (*)(DLL_FUNCTIONS*,int)>(GetProcAddress(dll,"GetEntityAPI"));
    static DLL_FUNCTIONS game{};
    if(!api||!api(&game,INTERFACE_VERSION)||!game.pfnPM_Move||!game.pfnPM_Init)return 4;
    setup(10);
    game.pfnPM_Init(&move);
    std::puts("case,tick,aa,forward,right,yaw_deg,jump,duck,x,y,z,vx,vy,vz,ground,ducked,stamina,eye");
    for(int scenario=0;scenario<10;++scenario){
        float aa=scenario==2?100.f:10.f;
        setup(aa);wall=scenario==4;terrain=scenario;
        if(scenario==9)move.velocity[0]=500;
        for(int tick=0;tick<190;++tick){
            int forward=tick<125, right=0, jump=0, duck=0;
            float yaw=0;
            if(scenario==1||scenario==2||scenario==5){
                jump=tick==42||tick==112;
                if(tick>42 && tick<110){right=1;forward=0;yaw=float(tick-42)*(scenario==5?0.72f:0.45f);}
            }else if(scenario==9){forward=0;jump=tick<100;}
            else if(scenario==3){duck=tick>=20 && tick<80;}
            else if(scenario==4){yaw=25;}
            else if(scenario==8){
                forward=tick<52 || tick>=128;right=(tick>=52 && tick<128)?-1:0;
                yaw=float((tick*7)%73)-31.5f;jump=tick==60;duck=tick>=78 && tick<96;
            }
            move.cmd={};move.cmd.msec=10;move.frametime=.01f;move.time=tick*.01f;
            move.cmd.forwardmove=250.f*forward;move.cmd.sidemove=250.f*right;
            move.cmd.viewangles[1]=yaw;move.cmd.buttons=(jump?IN_JUMP:0)|(duck?IN_DUCK:0);
            move.runfuncs=0;move.numtouch=0;
            game.pfnPM_Move(&move,1);
            std::printf("%d,%d,%.0f,%d,%d,%.8g,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%d,%d,%.9g,%.9g\n",
                scenario,tick+1,aa,forward,right,yaw,jump,duck,move.origin[0],move.origin[1],move.origin[2],
                move.velocity[0],move.velocity[1],move.velocity[2],move.onground!=-1,move.usehull==1,move.fuser2,move.view_ofs[2]);
        }
    }
    return 0;
}
