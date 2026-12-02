#include "game/mobile_world.h"
#include "game/mobile_hud.h"
#include "game/mobile_canvas.h"
#include "game/object.h"
#include "game/gmouse.h"
#include "game/intface.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/game.h"
#include "game/map.h"
#include "game/tile.h"
#include "game/item.h"
#include "plib/gnw/mouse.h"
#include "plib/gnw/gnw.h"
#include <cmath>
#include <set>
#include <map>
namespace fallout {
namespace {
bool active=false,moved=false,following=true,scriptCamera=false,insideUpdate=false,radial=false,held=false,radialMoved=false;
TouchIdentity owner{};
std::set<TouchIdentity> fingers;
float startX=0,startY=0,lastX=0,lastY=0,carryX=0,carryY=0;
unsigned generation=0,mapGeneration=0,seenCamera=0;
Uint32 lastTick=0;
int lastPlayerTile=-1,lastPlayerX=0,lastPlayerY=0,pendingX=0,pendingY=0;
float queuedPanX=0,queuedPanY=0;
#ifdef FALLOUT_NATIVE_UI_QA
unsigned cameraPanUpdates=0;
#endif
unsigned pendingMap=0;
struct Target {
    Object* address=nullptr; int id=-1,pid=-1,elevation=-1; unsigned map=0;
} target,pendingTarget;
int actions[6],actionCount=0,selected=-1,pendingAction=-1;
float radialX=0,radialY=0;
Uint32 downAt=0;
float zoom=1, pinchDistance=0, pinchZoom=1;
float pinchX=0,pinchY=0;
bool pinching=false, multiBlocked=false, pinchRejected=false;
std::map<TouchIdentity,SDL_FPoint> positions;
Object* resolve(Target t) {
    if(t.map!=mapGeneration || t.id<0)return nullptr;
    // Compare identities before dereferencing: deleted/reused addresses are never trusted.
    for(Object* o=obj_find_first();o;o=obj_find_next())
        if(o==t.address && o->id==t.id && o->pid==t.pid && o->elevation==t.elevation
            && o->elevation==map_elevation && !(o->flags&OBJECT_HIDDEN))return o;
    return nullptr;
}
void openRadial() {
    held=true;
    Object* o=resolve(target); if(!o)return;
    actionCount=gameMouseActionList(o,actions);
    if(!actionCount)return;
    radial=true;radialMoved=false;selected=-1;
    radialX=std::clamp(startX*mobile::W/screenGetWidth(),412.f,1568.f);
    radialY=std::clamp(startY*mobile::H/screenGetHeight(),412.f,1097.f);
}
SDL_FRect radialIcon(int index) {
    // CE keeps CANCEL last: always at zero degrees, to the right of the hold.
    float angle=float(M_PI)*(actionCount-1-index)/actionCount;
    return {radialX+std::cos(angle)*330-82,radialY-std::sin(angle)*330-82,164,164};
}
void selectRadial(float x,float y) {
    if(!radialMoved && std::hypot(x-startX,y-startY)>touch_slop(screenGetWidth(),screenGetHeight()))radialMoved=true;
    selected=-1;if(!radialMoved)return;
    for(int i=0;i<actionCount;++i)
        if(mobile::inside(radialIcon(i),x*mobile::W/screenGetWidth(),y*mobile::H/screenGetHeight())) {selected=i;break;}
}

bool ready() {return mobileHudVisible() && gmouse_is_enabled() && intface_is_enabled() && !game_ui_is_disabled()
    && (!isInCombat() || combat_whose_turn()==obj_dude);}
Rect viewport() {
    float x=0,y=screenGetHeight()*180.f/1179,rx=screenGetWidth()*1980.f/2556-1,ry=screenGetHeight()-1;
    mobileWorldPoint(x,y);mobileWorldPoint(rx,ry);
    return {int(x),int(y),int(rx),int(ry)};
}
void pan(float dx,float dy) {
    carryX+=dx;carryY+=dy;
    int ix=int(carryX),iy=int(carryY);carryX-=ix;carryY-=iy;
    if(ix || iy) {
#ifdef FALLOUT_NATIVE_UI_QA
        ++cameraPanUpdates;
#endif
        auto source = mobileWorldSource();
        Rect redraw{source.x, source.y, source.x + source.w - 1, source.y + source.h - 1};
        tile_pan_pixels(ix,iy,viewport(),redraw);
    }
}
void queuePan(float dx,float dy) {
    // Input only records the newest displacement. Repainting inside PollEvent
    // lets high-rate touch events accumulate faster than they can be consumed.
    queuedPanX+=dx;queuedPanY+=dy;
}
bool flushPan() {
    float dx=queuedPanX,dy=queuedPanY;queuedPanX=queuedPanY=0;
    if(dx==0 && dy==0)return false;
    insideUpdate=true;pan(dx,dy);insideUpdate=false;
    return true;
}
void finishGesture() {
    // A normal UP retains its final displacement until this frame is presented.
    // Focus loss, a modal or a map change still discards it via Cancel.
    float dx=queuedPanX,dy=queuedPanY,cx=carryX,cy=carryY;
    mobileWorldCancel();queuedPanX=dx;queuedPanY=dy;carryX=cx;carryY=cy;
}
}
SDL_Rect mobileWorldSource() {
    int w=std::min(screenGetWidth(),int(1040/zoom)),h=std::min(screenGetHeight(),int(480/zoom));
    return {(screenGetWidth()-w)/2,(screenGetHeight()-h)/2,w,h};
}
void mobileWorldPoint(float& x,float& y) {
    auto r=mobileWorldSource();x=r.x+x*r.w/screenGetWidth();y=r.y+y*r.h/screenGetHeight();
}
void mobileWorldCancel() {positions.clear();pinching=false;multiBlocked=false;pinchRejected=false;active=false;moved=false;radial=false;held=false;selected=-1;carryX=carryY=0;queuedPanX=queuedPanY=0;fingers.clear();}
void mobileWorldReset() {
    mobileWorldCancel();zoom=1;fingers.clear();++mapGeneration;following=true;scriptCamera=false;
    seenCamera=tile_camera_generation();lastPlayerTile=-1;lastPlayerX=lastPlayerY=0;lastTick=0;
}
void mobileWorldRecenter() {following=true;scriptCamera=false;seenCamera=tile_camera_generation();carryX=carryY=0;}
bool mobileWorldFollowing() {return following && !scriptCamera;}
bool mobileWorldEvent(const SDL_Event& e)
{
    if(e.type!=SDL_FINGERDOWN && e.type!=SDL_FINGERMOTION && e.type!=SDL_FINGERUP)return false;
    auto id=touch_identity(e.tfinger);
    float x=e.tfinger.x*screenGetWidth(),y=e.tfinger.y*screenGetHeight();
    if(e.type==SDL_FINGERDOWN) positions[id]={x,y};
    if(positions.count(id) && e.type==SDL_FINGERMOTION)positions[id]={x,y};
    if(positions.size()>1 || multiBlocked) {
        active=false;radial=false;held=false;selected=-1;multiBlocked=true;
        if(positions.size()>2)pinchRejected=true;
        if(!pinchRejected && positions.size()==2 && ready() && gmouse_3d_get_mode()<GAME_MOUSE_MODE_CROSSHAIR) {
            auto a=positions.begin()->second,b=std::next(positions.begin())->second;
            float d=std::hypot(a.x-b.x,a.y-b.y),cx=(a.x+b.x)/2,cy=(a.y+b.y)/2;
            if(!pinching) {pinching=true;pinchDistance=std::max(d,1.f);pinchZoom=zoom;pinchX=cx;pinchY=cy;}
            else if(e.type==SDL_FINGERMOTION) {
                float oldX=pinchX,oldY=pinchY;mobileWorldPoint(oldX,oldY);
                zoom=std::clamp(pinchZoom*d/pinchDistance,.5f,1.75f);
                float newX=cx,newY=cy;mobileWorldPoint(newX,newY);
                following=false;scriptCamera=false;queuePan(newX-oldX,newY-oldY);
                pinchX=cx;pinchY=cy;
            }
        } else pinching=false;
        if(e.type==SDL_FINGERUP)positions.erase(id);
        if(positions.empty())finishGesture();
        return true;
    }
    if(e.type==SDL_FINGERDOWN) {
        fingers.insert(id);
        if(fingers.size()!=1){mobileWorldCancel();return true;}
        if(!ready())return false;
        if(e.tfinger.x<=0 || e.tfinger.x>=1 || e.tfinger.y<=0 || e.tfinger.y>=1){active=false;return true;}
        owner=id;active=true;moved=false;startX=lastX=x;startY=lastY=y;carryX=carryY=0;
        touch_set_finger_source(true);downAt=e.tfinger.timestamp;
        float wx=x,wy=y;mobileWorldPoint(wx,wy);
        mouse_set_position(int(wx),int(wy));
        Object* o=object_under_mouse(-1,true,map_elevation);
        target=o?Target{o,o->id,o->pid,o->elevation,mapGeneration}:Target{};
        held=false;radial=false;selected=-1;
        return true;
    }
    bool owned=active && owner==id;
    if(e.type==SDL_FINGERUP)fingers.erase(id);
    if(!owned)return true; // stale UP never falls through to the mouse adapter
    if(!ready() || e.tfinger.x<=0 || e.tfinger.x>=1 || e.tfinger.y<=0 || e.tfinger.y>=1){mobileWorldCancel();return true;}
    // Classify a coalesced DOWN/UP at its event time, even without an intervening frame.
    if(!held && !moved && e.tfinger.timestamp-downAt>=touch_hold_millis()
        && gmouse_3d_get_mode()<GAME_MOUSE_MODE_CROSSHAIR)openRadial();
    if(radial) selectRadial(x,y);
    if(std::hypot(x-startX,y-startY)>touch_slop(screenGetWidth(),screenGetHeight()))moved=true;
    if(moved && !held && gmouse_3d_get_mode()<GAME_MOUSE_MODE_CROSSHAIR) {
        following=false;scriptCamera=false;auto source=mobileWorldSource();queuePan((x-lastX)*source.w/screenGetWidth(),(y-lastY)*source.h/screenGetHeight());
    }
    lastX=x;lastY=y;
    if(e.type==SDL_FINGERUP) {
        if(radial && selected>=0 && actions[selected]!=GAME_MOUSE_ACTION_MENU_ITEM_CANCEL && resolve(target)) {
            pendingTarget=target;pendingAction=actions[selected];pendingMap=mapGeneration;
            GNW_add_input_buffer(MOBILE_WORLD_COMMAND+1);
        }
        if(!moved && !held && x>=0 && y>=0 && x<screenGetWidth()*1980/2556 && y<screenGetHeight()) {
            float wx=x,wy=y;mobileWorldPoint(wx,wy);
            pendingX=int(wx);pendingY=int(wy);pendingMap=mapGeneration;
            GNW_add_input_buffer(MOBILE_WORLD_COMMAND);
        }
        finishGesture();
    }
    return true;
}
bool mobileWorldCommand(int code)
{
    if(code!=MOBILE_WORLD_COMMAND && code!=MOBILE_WORLD_COMMAND+1)return false;
    if(!ready() || pendingMap!=mapGeneration)return true;
    if(code==MOBILE_WORLD_COMMAND+1) {
        Object* o=resolve(pendingTarget);
        if(o)gameMousePerformAction(o,pendingAction);
        pendingTarget={};pendingAction=-1;
        touch_cancel_gestures();
        return true;
    }
    mouse_set_position(pendingX,pendingY);
    gameMouseDirectTouchPrepare(pendingX,pendingY,false);
    gmouse_handle_event(pendingX,pendingY,MOUSE_EVENT_LEFT_BUTTON_UP);
    return true;
}
void mobileWorldTick()
{
    if(insideUpdate)return;
    auto now=SDL_GetTicks();float dt=lastTick?std::min(.05f,(now-lastTick)/1000.f):0;lastTick=now;
    if(generation!=touch_platform_cancel_generation()) {generation=touch_platform_cancel_generation();mobileWorldCancel();}
    if(!mobileHudVisible()) {mobileWorldCancel();lastTick=0;return;}
    if(active && !ready()){mobileWorldCancel();return;}
    if(active && !held && !moved && now-downAt>=touch_hold_millis()
        && gmouse_3d_get_mode()<GAME_MOUSE_MODE_CROSSHAIR)openRadial();
    if(radial && !resolve(target)){mobileWorldCancel();return;}
    if(!ready() || gmouse_3d_get_mode()>=GAME_MOUSE_MODE_CROSSHAIR){queuedPanX=queuedPanY=0;return;}
    bool manualFrame=flushPan();
    if(active || multiBlocked)return;
    if(lastPlayerTile<0){seenCamera=tile_camera_generation();lastPlayerTile=obj_dude->tile;lastPlayerX=obj_dude->x;lastPlayerY=obj_dude->y;}
    if(seenCamera!=tile_camera_generation()) {
        seenCamera=tile_camera_generation();scriptCamera=true;lastPlayerTile=obj_dude->tile;lastPlayerX=obj_dude->x;lastPlayerY=obj_dude->y;
    }
    // Manual and script views stay put while the player is stationary. Resume
    // on the first actual movement, including animation offsets within a tile.
    if(obj_dude->tile!=lastPlayerTile || obj_dude->x!=lastPlayerX || obj_dude->y!=lastPlayerY) {
        following=true;scriptCamera=false;
    }
    lastPlayerTile=obj_dude->tile;lastPlayerX=obj_dude->x;lastPlayerY=obj_dude->y;
    if(!following || scriptCamera || manualFrame)return;
    int x,y;if(tile_coord(obj_dude->tile,&x,&y,map_elevation)!=0)return;
    // Feet anchor: tile centre + continuous movement offsets, independent of
    // each animation frame's bounding box. No player position is modified.
    bool moving=anim_busy(obj_dude)!=0;
    x+=16+(moving?obj_dude->x:0);y+=8+(moving?obj_dude->y:0)-20;
    Rect r=viewport();
    float dx=(r.ulx+r.lrx)*.5f-x,dy=(r.uly+r.lry)*.5f-y;
    // Tile/pixel rounding can oscillate by one pixel after the walking
    // animation ends. Settle inside a small dead zone instead of chasing it.
    if(!moving) {
        if(std::abs(dx)<2.5f){dx=0;carryX=0;}
        if(std::abs(dy)<2.5f){dy=0;carryY=0;}
    }
    if(dx==0 && dy==0)return;
    float k=1-std::exp(-12*dt);
    insideUpdate=true;
    pan(dx*k,dy*k);
    insideUpdate=false;
}
void mobileWorldDraw(mobile::Canvas& ui)
{
    if(!radial)return;
    using namespace mobile;
    const int ids[]={253,255,257,259,261,263,265,302,304};
    for(int i=0;i<actionCount;++i) {
        SDL_FRect r=radialIcon(i);
        int fid=art_id(OBJ_TYPE_INTERFACE,ids[actions[i]]-(i==selected?1:0),0,0,0);
        std::string key="radial-"+std::to_string(fid);
        auto it=ui.textures.find(key);SDL_Texture* texture=nullptr;
        if(it==ui.textures.end()) {
            CacheEntry* handle=nullptr;Art* art=art_ptr_lock(fid,&handle);
            if(art) {
                int w=art_frame_width(art,0,0),h=art_frame_length(art,0,0);
                auto* pixels=art_frame_data(art,0,0);
                auto* surface=SDL_CreateRGBSurfaceWithFormat(0,w,h,32,SDL_PIXELFORMAT_RGBA32);
                if(surface) {
                    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
                        int c=pixels[y*w+x];
                        reinterpret_cast<Uint32*>(static_cast<unsigned char*>(surface->pixels)+y*surface->pitch)[x]=c?SDL_MapRGBA(surface->format,cmap[c*3]*4,cmap[c*3+1]*4,cmap[c*3+2]*4,255):0;
                    }
                    texture=SDL_CreateTextureFromSurface(gSdlRenderer,surface);SDL_FreeSurface(surface);
                    if(texture){SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);ui.textures[key]=texture;}
                }
                art_ptr_unlock(handle);
            }
        } else texture=it->second;
        if(texture) {
            int w,h;SDL_QueryTexture(texture,nullptr,nullptr,&w,&h);float scale=std::min(r.w/w,r.h/h);
            SDL_FRect dst{r.x+(r.w-w*scale)/2,r.y+(r.h-h*scale)/2,w*scale,h*scale};
            SDL_RenderCopyF(gSdlRenderer,texture,nullptr,&dst);
        }
    }
}
#ifdef FALLOUT_NATIVE_UI_QA
#include "../../tests/native_ui_world_qa.inc"
#endif

}
