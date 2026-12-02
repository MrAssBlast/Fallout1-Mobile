#include "fps_limiter.h"

#include <SDL.h>

namespace fallout {

FpsLimiter::FpsLimiter(unsigned int fps)
    : _fps(fps)
    , _ticks(0)
{
}

void FpsLimiter::mark()
{
    _ticks = SDL_GetTicks();
}

void FpsLimiter::throttle() const
{
    // Sample once: crossing the frame deadline between two clock reads can
    // underflow an unsigned delay and put the game to sleep for days.
    const unsigned int elapsed = SDL_GetTicks() - _ticks;
    const unsigned int budget = 1000 / _fps;
    if (elapsed < budget) {
        SDL_Delay(budget - elapsed);
    }
}

} // namespace fallout
