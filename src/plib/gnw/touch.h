#ifndef FALLOUT_PLIB_GNW_TOUCH_H
#define FALLOUT_PLIB_GNW_TOUCH_H

#include <SDL.h>
#include <utility>
#include "plib/gnw/touch_direct.h"

namespace fallout {
using TouchIdentity = std::pair<SDL_TouchID, SDL_FingerID>;
inline TouchIdentity touch_identity(const SDL_TouchFingerEvent& e) { return {e.touchId, e.fingerId}; }
constexpr Uint32 TOUCH_PLATFORM_CANCEL = SDL_USEREVENT + 19;
bool touch_process_platform_event(const SDL_Event* event);
void touch_configure_metrics(int slop, int holdMillis, float density, int surfaceWidth, int surfaceHeight);
float touch_slop(float logicalWidth, float logicalHeight);
unsigned int touch_hold_millis();
bool touch_using_finger();
void touch_set_finger_source(bool finger);
void touch_set_drag_image(bool show);
bool touch_draw_mouse();


enum GestureType {
    kUnrecognized,
    kTap,
    kLongPress,
    kPan,
};

enum GestureState {
    kPossible,
    kBegan,
    kChanged,
    kEnded,
};

struct Gesture {
    GestureType type;
    GestureState state;
    int numberOfTouches;
    int x;
    int y;
};

// Every MVE owns fresh taps, including letterbox; entry gestures cannot skip it.
bool touch_movie_active();
void touch_request_platform_cancel();
unsigned int touch_platform_cancel_generation();
void touch_movie_begin();
bool touch_movie_skipped();
bool touch_movie_handle_back();
void touch_movie_end();
void touch_request_direct_mode(bool direct);
bool touch_direct_mode();
void touch_set_direct_policy(DirectTouchPolicy policy);
bool touch_direct_get_event(DirectTouchEvent* event);
void touch_cancel_gestures();
bool touch_direct_mouse_cancelled();
void touch_direct_set_mouse_cancelled(bool cancelled);

void touch_handle_start(SDL_TouchFingerEvent* event);
void touch_handle_move(SDL_TouchFingerEvent* event);
void touch_handle_end(SDL_TouchFingerEvent* event);
void touch_process_gesture();
bool touch_get_gesture(Gesture* gesture);

} // namespace fallout

#endif /* FALLOUT_PLIB_GNW_TOUCH_H */
