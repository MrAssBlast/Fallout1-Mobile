#ifndef FALLOUT_GAME_MOBILE_HUD_H_
#define FALLOUT_GAME_MOBILE_HUD_H_
#include <SDL.h>
namespace fallout {
constexpr int MOBILE_HUD_COMMAND = 41000;
bool mobileHudEnabled();
int mobileSkilldex();
bool mobileHudVisible();
bool mobileHudEvent(const SDL_Event& e);
bool mobileHudCommand(int code);
void mobileHudTick();
void mobileHudRender();
void mobileHudRendererReset();
void mobileHudMessage(const char* text);
void mobileHudClearMessages();
}
#endif
