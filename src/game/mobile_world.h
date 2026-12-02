#ifndef FALLOUT_GAME_MOBILE_WORLD_H_
#define FALLOUT_GAME_MOBILE_WORLD_H_
#include <SDL.h>
namespace fallout {
constexpr int MOBILE_WORLD_COMMAND = 42000;
SDL_Rect mobileWorldSource();
void mobileWorldPoint(float& x, float& y);
bool mobileWorldEvent(const SDL_Event&);
void mobileWorldCancel();
void mobileWorldReset();
void mobileWorldTick();
namespace mobile { struct Canvas; }
void mobileWorldDraw(mobile::Canvas&);
bool mobileWorldCommand(int code);
void mobileWorldRecenter();
bool mobileWorldFollowing();
#ifdef FALLOUT_NATIVE_UI_QA
void mobileWorldQa();
#endif
}
#endif
