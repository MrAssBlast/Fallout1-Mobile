// Native accepted HUD. This owns presentation/gestures, never character or combat rules.
#include "game/mobile_hud.h"
#include "game/mobile_world.h"
#include "game/mobile_canvas.h"
#include "game/mobile_start.h"
#include "game/game.h"
#include "game/anim.h"
#include "game/proto.h"
#include "game/gconfig.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/display.h"
#include "game/gmouse.h"
#include "game/gsound.h"
#include "game/intface.h"
#include "game/item.h"
#include "game/map.h"
#include "game/object.h"
#include "game/skill.h"
#include "game/stat.h"
#include "game/tile.h"
#include "game/worldmap.h"
#include "plib/gnw/gnw.h"
#include "plib/gnw/kb.h"
#include "plib/gnw/mouse.h"
#include <deque>
#include <memory>
#include <set>
#include <cmath>

namespace fallout {
namespace {
using namespace mobile;
enum Control { None = -1, Menu, MapButton, Pip, Character, InventoryButton, HandButton, Skilldex, Weapon, Combat, EndTurn, EndCombat, Walk, Log, Close, ModeNext, Use, Recenter };
struct Button { int id; SDL_FRect r; const char* title; float size; };
const Button buttons[] = {
 {Menu,{24,24,244,140},"MENU",76}, {MapButton,{284,24,244,140},"MAP",76},
 {Pip,{544,24,244,140},"PIP",76}, {Character,{804,24,244,140},"CHA",76},
 {InventoryButton,{2010,292,524,132},"INVENTORY",74}, {HandButton,{2010,447,130,130},"",60},
 {Skilldex,{2170,449,364,128},"SKILLDEX",65}, {Weapon,{2004,689,530,207},"",60},
 {Combat,{2252,928,282,226},"COMBAT",56}, {Walk,{24,195,244,156},"WALK",64},
 {Log,{1992,8,556,260},"",28},
 {Recenter,{24,367,244,140},"CENTER",53},
};
std::unique_ptr<Canvas> canvas;
std::deque<std::string> messages;
std::vector<std::string> logLines;
float logOffset = 0, logMax = 0;
bool logDirty = true, logTail = true, active = false, moved = false;
enum Panel { Closed, History };
Uint32 downAt = 0;
bool mouseWeaponUse = false;
Panel panel = Closed;
TouchIdentity owner {};
std::set<TouchIdentity> fingers, passed;
int pressed = None;
float startX = 0, startY = 0, scrollStart = 0;
unsigned cancelGeneration = 0;
SDL_FRect logArea {460,200,1640,720};
bool inputReady() { return mobileHudVisible() && intface_is_enabled() && (!isInCombat() || combat_whose_turn() == obj_dude); }
void cancelGesture() { active = false; moved = false; pressed = None; }
void closePanel() { panel = Closed; cancelGesture(); touch_cancel_gestures(); }
std::string padded(int n) { auto s = std::to_string(n); while (s.size() < 3) s = "0" + s; return s; }
void drawIndexed(const std::string& key, const unsigned char* pixels, int w, int h, SDL_FRect area)
{
    if (!pixels || w <= 0 || h <= 0) return;
    auto& ui = *canvas;
    auto it = ui.textures.find(key);
    SDL_Texture* t;
    if (it == ui.textures.end()) {
        auto* s = SDL_CreateRGBSurfaceWithFormat(0,w,h,32,SDL_PIXELFORMAT_RGBA32);
        if (!s) return;
        for (int y=0;y<h;++y) for(int x=0;x<w;++x) {
            int c = pixels[y*w+x];
            reinterpret_cast<Uint32*>(static_cast<unsigned char*>(s->pixels)+y*s->pitch)[x] =
                c ? SDL_MapRGBA(s->format,cmap[c*3]*4,cmap[c*3+1]*4,cmap[c*3+2]*4,255) : 0;
        }
        t = SDL_CreateTextureFromSurface(gSdlRenderer,s);
        SDL_FreeSurface(s);
        if (!t) return;
        SDL_SetTextureBlendMode(t,SDL_BLENDMODE_BLEND);
        ui.textures[key]=t;
    } else t=it->second;
    float scale=std::min(area.w/w,area.h/h);
    SDL_FRect r{area.x+(area.w-w*scale)/2,area.y+(area.h-h*scale)/2,w*scale,h*scale};
    SDL_RenderCopyF(gSdlRenderer,t,nullptr,&r);
}
void itemArt(Object* item, SDL_FRect area)
{
    if (!item) return;
    int fid=item_inv_fid(item);
    CacheEntry* handle=nullptr;
    auto* art=art_ptr_lock(fid,&handle);
    if (!art) return;
    drawIndexed("item-"+std::to_string(fid),art_frame_data(art,0,0),art_frame_width(art,0,0),art_frame_length(art,0,0),area);
    art_ptr_unlock(handle);
}
const char* modeName(const InterfaceHudState& s)
{
    if(s.action==INTERFACE_ITEM_ACTION_RELOAD) return "RELOAD";
    if(s.action==INTERFACE_ITEM_ACTION_USE) return s.item && proto_action_can_use_on(s.item->pid)?"USE ON":"USE";
    if(s.hitMode==HIT_MODE_PUNCH) return s.aiming?"AIMED PUNCH":"PUNCH";
    if(s.hitMode==HIT_MODE_KICK) return s.aiming?"AIMED KICK":"KICK";
    switch(item_w_anim(obj_dude,s.hitMode)) {
    case ANIM_THROW_ANIM:return s.aiming?"AIMED THROW":"THROW";
    case ANIM_THRUST_ANIM:return s.aiming?"AIMED THRUST":"THRUST";
    case ANIM_SWING_ANIM:return s.aiming?"AIMED SWING":"SWING";
    case ANIM_FIRE_SINGLE:return s.aiming?"AIMED SHOT":"SINGLE";
    case ANIM_FIRE_BURST:case ANIM_FIRE_CONTINUOUS:return "BURST";
    default:return s.aiming?"AIMED ATTACK":"ATTACK";
    }
}
void refreshLog()
{
    if(!logDirty) return;
    logLines.clear();
    for(auto& m:messages) {
        // Break even a single long token: no disappearing overflow.
        std::string line;
        for(char c:m) {
            if(c=='\n' || canvas->width(line+c,32)>logArea.w-40) {
                logLines.push_back(line); line.clear();
                if(c=='\n') continue;
            }
            line+=c;
        }
        if(!line.empty()) logLines.push_back(line);
    }
    logMax=std::max(0.0f,float(logLines.size())*48-logArea.h+24);
    if(logTail) logOffset=logMax;
    else logOffset=std::clamp(logOffset,0.0f,logMax);
    logDirty=false;
}
int hit(float x,float y)
{
    if(panel==History) return inside({1790,955,330,130},x,y)?Close:None;
    if(gmouse_3d_get_mode()>=GAME_MOUSE_MODE_CROSSHAIR && inside({710,1035,560,112},x,y))return Close;
    if(isInCombat() && inside({2252,928,282,108},x,y)) return EndTurn;
    if(isInCombat() && inside({2252,1046,282,108},x,y)) return EndCombat;
    for(auto& b:buttons) if((b.id!=Recenter || !mobileWorldFollowing()) && inside(b.r,x,y)) return b.id;
    return None;
}
bool inUi(float x,float y)
{
    return (gmouse_3d_get_mode()>=GAME_MOUSE_MODE_CROSSHAIR && inside({710,1035,560,112},x,y)) || panel!=Closed || x>=1980 || inside({8,8,1060,172},x,y) || inside({24,195,244,156},x,y) || (!mobileWorldFollowing() && inside({24,367,244,140},x,y));
}
void commit(int id)
{
    if(id==Recenter){mobileWorldRecenter();return;}
    if(id==Log) {panel=History;logTail=true;logDirty=true;return;}
    if(id==Close) {
        if(panel==Closed && gmouse_3d_get_mode()>=GAME_MOUSE_MODE_CROSSHAIR){gmouse_3d_set_mode(GAME_MOUSE_MODE_MOVE);gmouse_set_cursor(MOUSE_CURSOR_NONE);touch_cancel_gestures();}
        closePanel();return;
    }
    if(id==Weapon) id=ModeNext;
    if(id==ModeNext) {if(!intfaceHudState().disabled)intface_toggle_item_state();return;}
    if(id==Use && intfaceHudState().disabled && gmouse_3d_get_mode()<GAME_MOUSE_MODE_CROSSHAIR)return;
    if(id==Walk) {
        bool running=false;
        configGetBool(&game_config,GAME_CONFIG_PREFERENCES_KEY,GAME_CONFIG_RUNNING_KEY,&running);
        configSetBool(&game_config,GAME_CONFIG_PREFERENCES_KEY,GAME_CONFIG_RUNNING_KEY,!running);
        return;
    }
    // Queue semantic commands. Do not enter modal/combat loops inside SDL_PollEvent.
    closePanel();
    if(id==EndTurn) GNW_add_input_buffer(KEY_SPACE);
    else if(id==EndCombat) GNW_add_input_buffer(KEY_RETURN);
    else GNW_add_input_buffer(MOBILE_HUD_COMMAND+id);
}
}
bool mobileHudEnabled() { return mobileStartEnabled(); }
bool mobileHudVisible()
{
    return mobileHudEnabled() && interfaceWindow!=-1 && !intface_is_hidden()
        && obj_dude && win_is_uncovered(display_win);
}
void mobileHudRendererReset() { canvas.reset(); cancelGesture(); fingers.clear(); }
void mobileHudClearMessages()
{
    mobileWorldReset();messages.clear();logLines.clear();logOffset=0;logDirty=true;logTail=true;panel=Closed;cancelGesture();
}
void mobileHudMessage(const char* text)
{
    if(!text || !*text)return;
    messages.emplace_back(text,std::min<size_t>(std::char_traits<char>::length(text),4096));
    if(messages.size()>100) {
        // Preserve the same visible line if the bounded head is evicted.
        if(canvas && !logTail) {
            auto old=messages.front(); size_t chars=0,lines=1;
            std::string line;
            for(char c:old) {if(c=='\n'||canvas->width(line+c,32)>logArea.w-40){++lines;line.clear();}if(c!='\n')line+=c;}
            logOffset=std::max(0.0f,logOffset-float(lines)*48);
        }
        messages.pop_front();
    }
    logDirty=true;
}
bool mobileHudEvent(const SDL_Event& e)
{
    if(touch_movie_active()) { cancelGesture();fingers.clear();passed.clear();return false; }
    if((e.type==SDL_MOUSEBUTTONDOWN || e.type==SDL_MOUSEBUTTONUP || e.type==SDL_MOUSEMOTION) && mobileHudVisible()) {
        int x=e.type==SDL_MOUSEMOTION?e.motion.x:e.button.x,y=e.type==SDL_MOUSEMOTION?e.motion.y:e.button.y;
        Uint32 which=e.type==SDL_MOUSEMOTION?e.motion.which:e.button.which;
        if(which==SDL_TOUCH_MOUSEID)return true;
        touch_set_finger_source(false);
        float nx=x*W/screenGetWidth(),ny=y*H/screenGetHeight();
        if(inUi(nx,ny) || active) {
            if(e.type==SDL_MOUSEBUTTONDOWN && (e.button.button==SDL_BUTTON_LEFT || (e.button.button==SDL_BUTTON_RIGHT && hit(nx,ny)==Weapon)) && inputReady()) {
                pressed=hit(nx,ny);mouseWeaponUse=e.button.button==SDL_BUTTON_LEFT;active=true;moved=false;startX=nx;startY=ny;scrollStart=logOffset;if(pressed!=None && pressed!=Log)gsound_red_butt_press(0,0);
            }else if(e.type==SDL_MOUSEMOTION && active) {
                if(std::hypot(nx-startX,ny-startY)>touch_slop(W,H))moved=true;
                if(panel==History && moved){logOffset=std::clamp(scrollStart-(ny-startY),0.0f,logMax);logTail=logOffset>=logMax-2;}
            }else if(e.type==SDL_MOUSEBUTTONUP && (e.button.button==SDL_BUTTON_LEFT || (e.button.button==SDL_BUTTON_RIGHT && pressed==Weapon)) && active) {
                int action=pressed;bool valid=!moved && action!=None && hit(nx,ny)==action;
                cancelGesture();if(valid){if(action!=Log)gsound_red_butt_release(0,0);commit(action==Weapon && mouseWeaponUse?Use:action);}
            }
            return true;
        }
    }
    if(cancelGeneration!=touch_platform_cancel_generation()) {
        cancelGeneration=touch_platform_cancel_generation();cancelGesture();
    }
    if(e.type==SDL_WINDOWEVENT && (e.window.event==SDL_WINDOWEVENT_FOCUS_LOST || e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED)) {cancelGesture();fingers.clear();mobileWorldCancel();}
    if(e.type==SDL_KEYDOWN && (e.key.keysym.sym==SDLK_ESCAPE || e.key.keysym.sym==SDLK_AC_BACK) && mobileHudVisible()) {
        if(panel!=Closed) {closePanel();return true;}
        if(gmouse_3d_get_mode()>=GAME_MOUSE_MODE_CROSSHAIR) {gmouse_3d_set_mode(GAME_MOUSE_MODE_MOVE);gmouse_set_cursor(MOUSE_CURSOR_NONE);touch_cancel_gestures();return true;}
    }
    if(e.type!=SDL_FINGERDOWN && e.type!=SDL_FINGERMOTION && e.type!=SDL_FINGERUP) return false;
    if(!mobileHudVisible() && !active && passed.empty()){fingers.clear();return false;}
    if(e.tfinger.touchId==SDL_MOUSE_TOUCHID)return false;
    auto id=touch_identity(e.tfinger);
    float x=e.tfinger.x*W,y=e.tfinger.y*H;
    if(e.type==SDL_FINGERDOWN) {
        fingers.insert(id);
        if(fingers.size()>1) {
            if(!active && !passed.empty() && !inUi(x,y)) {
                passed.insert(id);return mobileWorldEvent(e);
            }
            bool consumed=active;
            cancelGesture();passed.clear();mobileWorldCancel();touch_cancel_gestures();
            return consumed || mobileHudVisible();
        }
        if(!inputReady() || !inUi(x,y)) {passed.insert(id);return mobileHudVisible()?mobileWorldEvent(e):false;}
        touch_set_finger_source(true);
        active=true;owner=id;downAt=e.tfinger.timestamp;startX=x;startY=y;scrollStart=logOffset;moved=false;pressed=hit(x,y);
        if(pressed!=None && pressed!=Log)gsound_red_butt_press(0,0);
        // Original stage sounds: successful release once, with downstream shortcut audio suppressed.
        return true;
    }
    if(passed.count(id)) {if(e.type==SDL_FINGERUP){passed.erase(id);fingers.erase(id);}return mobileWorldEvent(e);}
    bool owned=active && owner==id;
    if(e.type==SDL_FINGERUP) fingers.erase(id);
    if(!owned) return mobileHudVisible() && (inUi(x,y) || !fingers.empty());
    if(!inputReady()) {cancelGesture();return true;}
    if(std::hypot(x-startX,y-startY)>touch_slop(W,H))moved=true;
    if(panel==History && moved && inside(logArea,startX,startY)) {
        logOffset=std::clamp(scrollStart-(y-startY),0.0f,logMax);logTail=logOffset>=logMax-2;
    }
    if(e.type==SDL_FINGERUP) {
        int action=pressed;
        bool valid=!moved && action!=None && action==hit(x,y);
        if(action==Weapon && e.tfinger.timestamp-downAt>=touch_hold_millis()) action=Use;
        cancelGesture();
        if(valid){if(action!=Log)gsound_red_butt_release(0,0);commit(action);}
    }
    return true;
}
void mobileHudTick()
{
    if(!mobileHudVisible() || touch_movie_active()) {cancelGesture();panel=Closed;}
    if(active && touch_using_finger() && pressed==Weapon && !moved && inputReady()
        && SDL_GetTicks()-downAt>=touch_hold_millis()) {
        gsound_red_butt_release(0,0);
        cancelGesture();commit(Use); // once per hold; the remaining UP is consumed
    }
}
bool mobileHudCommand(int code)
{
    if(code<MOBILE_HUD_COMMAND || code>MOBILE_HUD_COMMAND+Use) return false;
    if(!inputReady()) return true;
    int id=code-MOBILE_HUD_COMMAND;
    touch_cancel_gestures();
    int key=-1;
    switch(id) {
    case Menu:key=KEY_LOWERCASE_O;break;
    case Pip:key=KEY_LOWERCASE_P;break;
    case Character:key=KEY_LOWERCASE_C;break;
    case InventoryButton:key=KEY_LOWERCASE_I;break;
    case HandButton:key=KEY_LOWERCASE_B;break;
    case Skilldex:key=KEY_LOWERCASE_S;break;
    case Combat:key=KEY_LOWERCASE_A;break;
    case Use:
        if(gmouse_3d_get_mode()>=GAME_MOUSE_MODE_CROSSHAIR && intfaceHudState().action!=INTERFACE_ITEM_ACTION_RELOAD) {
            gmouse_3d_set_mode(GAME_MOUSE_MODE_MOVE);
            gmouse_set_cursor(MOUSE_CURSOR_NONE);
        } else key=-20;
        break;
    case MapButton:
        if (worldmap_open_from_hud() < 0) gsound_play_sfx_file("iisxxxx1");
        break;
    }
    if(key!=-1)game_handle_input(key,isInCombat(),true);
    touch_cancel_gestures();
    return true;
}
void mobileHudRender()
{
    if(!mobileHudVisible()) return;
    if(!canvas)canvas=std::make_unique<Canvas>(false);
    auto& ui=*canvas;
    float sx,sy;SDL_RenderGetScale(gSdlRenderer,&sx,&sy);
    SDL_Rect oldClip;SDL_RenderGetClipRect(gSdlRenderer,&oldClip);
    bool clipped=SDL_RenderIsClipEnabled(gSdlRenderer);
    SDL_RenderSetScale(gSdlRenderer,sx*screenGetWidth()/W,sy*screenGetHeight()/H);
    SDL_RenderSetClipRect(gSdlRenderer,nullptr);
    ui.draw("m04/chassis",{1980,0,576,1179});
    ui.draw("m04/console",{8,8,1060,172});
    bool enabled=inputReady();
    bool running=false;configGetBool(&game_config,GAME_CONFIG_PREFERENCES_KEY,GAME_CONFIG_RUNNING_KEY,&running);
    for(auto& b:buttons) {
        if(b.id==Recenter && mobileWorldFollowing())continue;
        bool down=active && pressed==b.id && !moved;
        if(b.id==HandButton){ui.tile("metal-tile",b.r,246,180);ui.frame("plate-off",b.r,6,8);ui.draw(down?"m04/world-bigreddn":"m04/world-bigredup",{b.r.x+12,b.r.y+12,b.r.w-24,b.r.h-24});}
        else if(b.id==Log || b.id==Weapon || b.id==Combat)continue;
        else ui.plate(b.r,b.id==Walk?(running?"RUN":"WALK"):b.title,down,!enabled,b.size);
    }
    ui.draw("m04/monitor",{1992,8,556,260});
    std::vector<std::string> compact;
    for(auto it=messages.rbegin();it!=messages.rend() && compact.size()<5;++it) {
        auto v=ui.wrap(*it,496,26); compact.insert(compact.begin(),v.begin(),v.end());
    }
    int first=std::max(0,int(compact.size())-5);
    for(int i=first;i<int(compact.size());++i)ui.text(compact[i],2020,30+(i-first)*41,26,green);
    auto s=intfaceHudState();
    ui.heading("AP",{2004,620,55,44},32);
    for(int i=0;i<10;++i) {
        const char* light=s.actionPoints<0?"m04/world-hlred":i<s.actionPoints?"m04/world-hlgrn":i<s.actionPoints+s.bonusMove?"m04/world-hlyel":nullptr;
        SDL_FRect r{2080+float(i)*44,631,26,26};
        fill(r,{8,14,5,255});if(light)ui.draw(light,r);
    }
    if(s.item && item_get_type(s.item)==ITEM_TYPE_WEAPON && item_w_max_ammo(s.item)>0) {
        int max=item_w_max_ammo(s.item),ammo=item_w_curr_ammo(s.item);
        SDL_FRect r{2004,670,530,12};fill(r,{10,16,8,255});outline(r,{109,116,62,255},2);
        fill({2007,673,524*float(std::clamp(ammo,0,max))/max,6},gold);
    }
    ui.draw("m04/weapon",{2004,689,530,207});
    ui.fit(intface_is_item_right_hand()?"HAND II":"HAND I",{2022,698,152,30},22,gold);
    ui.heading(s.item?item_name(s.item):"UNARMED",{2180,698,332,40},34,gold,false);
    if(active && pressed==Weapon && !moved) outline({2008,693,522,199},gold,4);
    itemArt(s.item,{2040,742,280,114});
    ui.heading(modeName(s),{2324,758,196,52},30,gold);
    ui.fit("AP "+std::to_string(s.apCost),{2022,855,140,30},25,gold);
    if(s.item && item_get_type(s.item)==ITEM_TYPE_WEAPON && item_w_max_ammo(s.item)>0)
        ui.fit(std::to_string(item_w_curr_ammo(s.item))+" / "+std::to_string(item_w_max_ammo(s.item)),{2335,855,180,30},25,gold,true);
    ui.heading("HP",{2004,928,80,108},44);
    ui.number({2086,936,140,85},padded(critter_get_hits(obj_dude)));
    ui.heading("AC",{2004,1046,80,108},44);
    ui.number({2086,1054,140,85},padded(stat_level(obj_dude,STAT_ARMOR_CLASS)));
    if(isInCombat()){
        ui.plate({2252,928,282,108},"END TURN",active&&pressed==EndTurn,!enabled,45);
        ui.plate({2252,1046,282,108},"END COMBAT",active&&pressed==EndCombat,!enabled,40);
    }else{
        ui.draw("m04/world-endanim",{2252,928,282,226});
        ui.heading("COMBAT",{2264,942,258,65},54);
    }
    int flags[]={PC_FLAG_ADDICTED,PC_FLAG_SNEAKING,PC_FLAG_LEVEL_UP_AVAILABLE},row=0;
    for(int i=0;i<3;++i)if(is_pc_flag(flags[i])){
        drawIndexed("status-"+std::to_string(i),intfaceStatusArt(i),130,21,{1512,32+float(row++)*74,444,70});
    }
    if(gmouse_3d_get_mode()>=GAME_MOUSE_MODE_CROSSHAIR)ui.plate({710,1035,560,112},"CANCEL TARGET",active&&!moved&&pressed==Close,false,40);
    if(panel!=Closed){
        SDL_SetRenderDrawBlendMode(gSdlRenderer,SDL_BLENDMODE_BLEND);fill({0,0,W,H},{0,0,0,145});SDL_SetRenderDrawBlendMode(gSdlRenderer,SDL_BLENDMODE_NONE);
        ui.tile("metal-tile",{410,85,1740,1020},246,180);ui.frame("plate-off",{410,85,1740,1020},6,14);
        ui.heading("MESSAGE LOG",{460,110,1640,72},55);
        if(panel==History){
            ui.draw("m04/monitor",logArea);refreshLog();
            SDL_Rect clip{int(logArea.x+18),int(logArea.y+12),int(logArea.w-36),int(logArea.h-24)};
            SDL_RenderSetClipRect(gSdlRenderer,&clip);
            for(size_t i=0;i<logLines.size();++i) {
                float y=logArea.y+20+i*48-logOffset;
                if(y>logArea.y-48 && y<logArea.y+logArea.h)ui.text(logLines[i],logArea.x+20,y,32,green);
            }
            SDL_RenderSetClipRect(gSdlRenderer,nullptr);
            ui.plate({1790,955,330,130},"BACK",active&&pressed==Close,false,58);
        }
    }
    mobileWorldDraw(ui);
    SDL_RenderSetScale(gSdlRenderer,sx,sy);
    SDL_RenderSetClipRect(gSdlRenderer,clipped?&oldClip:nullptr);
}
} // namespace fallout
