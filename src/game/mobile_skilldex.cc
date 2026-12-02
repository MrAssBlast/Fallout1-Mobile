#include "game/mobile_hud.h"
#include "game/mobile_canvas.h"
#include "game/gsound.h"
#include "game/object.h"
#include "game/skill.h"
#include "game/game.h"
#include "audio_engine.h"
#include <cmath>
#include <set>
namespace fallout {
int mobileSkilldex()
{
    using namespace mobile;
    int oldW,oldH;SDL_RenderGetLogicalSize(gSdlRenderer,&oldW,&oldH);
    SDL_Rect oldClip;SDL_RenderGetClipRect(gSdlRenderer,&oldClip);
    bool clipped=SDL_RenderIsClipEnabled(gSdlRenderer);
    touch_cancel_gestures();kb_clear();
    SDL_RenderSetLogicalSize(gSdlRenderer,int(W),int(H));SDL_RenderSetClipRect(gSdlRenderer,nullptr);
    SDL_PumpEvents();SDL_FlushEvents(SDL_FINGERDOWN,SDL_FINGERMOTION);
    int result=-1;
    {
        Canvas ui(false);
        const int skills[]={SKILL_SNEAK,SKILL_LOCKPICK,SKILL_STEAL,SKILL_TRAPS,SKILL_FIRST_AID,SKILL_DOCTOR,SKILL_SCIENCE,SKILL_REPAIR};
        SDL_FRect cards[8];
        for(int i=0;i<8;++i)cards[i]={510.f+(i%4)*390,250.f+(i/4)*305,360,280};
        SDL_FRect cancel{1750,945,310,122};
        auto hit=[&](float x,float y){for(int i=0;i<8;++i)if(inside(cards[i],x,y))return i+1;return inside(cancel,x,y)?0:-1;};
        bool active=false,moved=false,focused=true;int pressed=-1;
        float ox=0,oy=0;TouchIdentity owner{};std::set<TouchIdentity> fingers;
        unsigned generation=touch_platform_cancel_generation();
        auto down=[&](float x,float y){active=true;moved=false;ox=x;oy=y;pressed=hit(x,y);if(pressed>=0)gsound_lrg_butt_press(0,0);};
        auto move=[&](float x,float y){if(std::hypot(x-ox,y-oy)>touch_slop(W,H))moved=true;};
        auto up=[&](float x,float y){move(x,y);if(active && !moved && pressed>=0 && hit(x,y)==pressed){gsound_lrg_butt_release(0,0);result=pressed;}active=false;pressed=-1;};
        while(result<0 && game_user_wants_to_quit==0) {
            SDL_Event e;
            while(SDL_PollEvent(&e)) {
                touch_process_platform_event(&e);
                if(generation!=touch_platform_cancel_generation()){generation=touch_platform_cancel_generation();active=false;pressed=-1;}
                if(e.type==SDL_WINDOWEVENT){
                    if(e.window.event==SDL_WINDOWEVENT_FOCUS_LOST){focused=false;active=false;pressed=-1;fingers.clear();audioEnginePause();}
                    if(e.window.event==SDL_WINDOWEVENT_FOCUS_GAINED){focused=true;audioEngineResume();}
                    if(e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED){active=false;pressed=-1;fingers.clear();SDL_RenderSetLogicalSize(gSdlRenderer,int(W),int(H));}
                }
                if(!focused)continue;
                if(e.type==SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym==SDLK_ESCAPE || e.key.keysym.sym==SDLK_AC_BACK || e.key.keysym.sym==SDLK_s)){result=0;active=false;}
                if(e.type==SDL_MOUSEBUTTONDOWN && e.button.which!=SDL_TOUCH_MOUSEID && e.button.button==SDL_BUTTON_LEFT)down(e.button.x,e.button.y);
                if(e.type==SDL_MOUSEMOTION && e.motion.which!=SDL_TOUCH_MOUSEID && active)move(e.motion.x,e.motion.y);
                if(e.type==SDL_MOUSEBUTTONUP && e.button.which!=SDL_TOUCH_MOUSEID && e.button.button==SDL_BUTTON_LEFT)up(e.button.x,e.button.y);
                if(e.type!=SDL_FINGERDOWN && e.type!=SDL_FINGERMOTION && e.type!=SDL_FINGERUP)continue;
                if(e.tfinger.touchId==SDL_MOUSE_TOUCHID)continue;
                auto id=touch_identity(e.tfinger);float x=e.tfinger.x*W,y=e.tfinger.y*H;
                if(e.type==SDL_FINGERDOWN){
                    touch_set_finger_source(true);fingers.insert(id);
                    if(fingers.size()==1){owner=id;down(x,y);}else{active=false;pressed=-1;}
                }else if(id==owner && active){
                    if(e.type==SDL_FINGERUP)up(x,y);else move(x,y);
                }
                if(e.type==SDL_FINGERUP)fingers.erase(id);
            }
            if(focused && result<0) {
                SDL_SetRenderDrawColor(gSdlRenderer,0,0,0,255);SDL_RenderClear(gSdlRenderer);
                SDL_RenderCopy(gSdlRenderer,gSdlTexture,nullptr,nullptr);
                SDL_SetRenderDrawBlendMode(gSdlRenderer,SDL_BLENDMODE_BLEND);fill({0,0,W,H},{0,0,0,170});SDL_SetRenderDrawBlendMode(gSdlRenderer,SDL_BLENDMODE_NONE);
                ui.tile("metal-tile",{450,90,1670,1020},246,180);ui.frame("plate-off",{450,90,1670,1020},6,12);
                ui.heading("SKILLDEX",{510,118,1500,85},70);
                for(int i=0;i<8;++i){
                    bool held=active&&!moved&&pressed==i+1;
                    ui.draw("m02/tags-"+std::to_string(skills[i])+(held?"-on":"-off"),cards[i]);
                    ui.fit(std::to_string(skill_level(obj_dude,skills[i]))+"%",{cards[i].x+12,cards[i].y+cards[i].h-64,cards[i].w-24,54},48,held?SDL_Color{0,0,0,255}:green,true);
                }
                ui.plate(cancel,"CANCEL",active&&!moved&&pressed==0,false,52);
                SDL_RenderPresent(gSdlRenderer);
            }
            soundUpdate();SDL_Delay(focused?16:40);
        }
    }
    SDL_RenderSetLogicalSize(gSdlRenderer,oldW,oldH);SDL_RenderSetClipRect(gSdlRenderer,clipped?&oldClip:nullptr);
    touch_cancel_gestures();kb_clear();SDL_FlushEvents(SDL_FINGERDOWN,SDL_FINGERMOTION);
    return std::max(0,result);
}
}
