#include "plib/gnw/svga.h"
#include "game/mobile_hud.h"
#include "game/mobile_world.h"
#include "game/mobile_start.h"
#include "game/gdialog.h"
#include "game/worldmap.h"

#include "plib/gnw/gnw.h"
#include "plib/gnw/grbuf.h"
#include "plib/gnw/mouse.h"
#include "plib/gnw/touch.h"
#include "plib/gnw/winmain.h"

namespace fallout {

static bool createRenderer(int width, int height);
static void destroyRenderer();

// screen rect
Rect scr_size;

// 0x6ACA18
ScreenBlitFunc* scr_blit = GNW95_ShowRect;

SDL_Window* gSdlWindow = NULL;
SDL_Surface* gSdlSurface = NULL;
SDL_Renderer* gSdlRenderer = NULL;
SDL_Texture* gSdlTexture = NULL;
SDL_Surface* gSdlTextureSurface = NULL;

// TODO: Remove once migration to update-render cycle is completed.
FpsLimiter sharedFpsLimiter;
static bool fitMovie = false;
static bool movieFrameReady = false;
static int blockLegacyFrame = 0;
static SDL_Texture* worldBackground = nullptr;
static SDL_Rect worldBackgroundCrop{};
static bool previousWorldFrame = false;
static bool fitMovieFrame = true;
static SDL_Rect movieFrame = {};
void renderFitMovie(bool enabled, bool fitFrame)
{
    fitMovie = enabled;
    movieFrameReady = false;
    fitMovieFrame = fitFrame;
    movieFrame = { (screenGetWidth() - 640) / 2, (screenGetHeight() - 480) / 2, 640, 480 };
    SDL_RenderSetLogicalSize(gSdlRenderer, enabled ? 640 : screenGetWidth(), enabled ? 480 : screenGetHeight());
}
void renderBlockLegacy(bool blocked) { blockLegacyFrame = std::max(0, blockLegacyFrame + (blocked ? 1 : -1)); }

// Presentation only: the existing decoder/blitter supplies the complete frame bounds.
void renderMovieFrameRect(const SDL_Rect& frame)
{
    if (fitMovie && frame.w > 0 && frame.h > 0) movieFrameReady = true;
    if (!fitMovie || !fitMovieFrame || frame.w <= 0 || frame.h <= 0) return;
    movieFrame = frame;
    SDL_RenderSetLogicalSize(gSdlRenderer, frame.w, frame.h);
}

// 0x4CB310
void GNW95_SetPaletteEntries(unsigned char* palette, int start, int count)
{
    if (gSdlSurface != NULL && gSdlSurface->format->palette != NULL) {
        SDL_Color colors[256];

        if (count != 0) {
            for (int index = 0; index < count; index++) {
                colors[index].r = palette[index * 3] << 2;
                colors[index].g = palette[index * 3 + 1] << 2;
                colors[index].b = palette[index * 3 + 2] << 2;
                colors[index].a = 255;
            }
        }

        SDL_SetPaletteColors(gSdlSurface->format->palette, colors, start, count);
        SDL_BlitSurface(gSdlSurface, NULL, gSdlTextureSurface, NULL);
    }
}

// 0x4CB568
void GNW95_SetPalette(unsigned char* palette)
{
    if (gSdlSurface != NULL && gSdlSurface->format->palette != NULL) {
        SDL_Color colors[256];

        for (int index = 0; index < 256; index++) {
            colors[index].r = palette[index * 3] << 2;
            colors[index].g = palette[index * 3 + 1] << 2;
            colors[index].b = palette[index * 3 + 2] << 2;
            colors[index].a = 255;
        }

        SDL_SetPaletteColors(gSdlSurface->format->palette, colors, 0, 256);
        SDL_BlitSurface(gSdlSurface, NULL, gSdlTextureSurface, NULL);
    }
}

// 0x4CB850
void GNW95_ShowRect(unsigned char* src, unsigned int srcPitch, unsigned int a3, unsigned int srcX, unsigned int srcY, unsigned int srcWidth, unsigned int srcHeight, unsigned int destX, unsigned int destY)
{
    buf_to_buf(src + srcPitch * srcY + srcX, srcWidth, srcHeight, srcPitch, (unsigned char*)gSdlSurface->pixels + gSdlSurface->pitch * destY + destX, gSdlSurface->pitch);

    SDL_Rect srcRect;
    srcRect.x = destX;
    srcRect.y = destY;
    srcRect.w = srcWidth;
    srcRect.h = srcHeight;

    SDL_Rect destRect;
    destRect.x = destX;
    destRect.y = destY;
    SDL_BlitSurface(gSdlSurface, &srcRect, gSdlTextureSurface, &destRect);
}

bool svga_init(VideoOptions* video_options)
{
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengl");

    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        return false;
    }

    Uint32 windowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI;

    if (video_options->fullscreen) {
        windowFlags |= SDL_WINDOW_FULLSCREEN;
    }

    gSdlWindow = SDL_CreateWindow(GNW95_title, SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        video_options->width * video_options->scale,
        video_options->height * video_options->scale,
        windowFlags);
    if (gSdlWindow == NULL) {
        return false;
    }

    if (!createRenderer(video_options->width, video_options->height)) {
        destroyRenderer();

        SDL_DestroyWindow(gSdlWindow);
        gSdlWindow = NULL;

        return false;
    }

    gSdlSurface = SDL_CreateRGBSurface(0,
        video_options->width,
        video_options->height,
        8,
        0,
        0,
        0,
        0);
    if (gSdlSurface == NULL) {
        destroyRenderer();

        SDL_DestroyWindow(gSdlWindow);
        gSdlWindow = NULL;
    }

    SDL_Color colors[256];
    for (int index = 0; index < 256; index++) {
        colors[index].r = index;
        colors[index].g = index;
        colors[index].b = index;
        colors[index].a = 255;
    }

    SDL_SetPaletteColors(gSdlSurface->format->palette, colors, 0, 256);

    scr_size.ulx = 0;
    scr_size.uly = 0;
    scr_size.lrx = video_options->width - 1;
    scr_size.lry = video_options->height - 1;

    mouse_blit_trans = NULL;
    scr_blit = GNW95_ShowRect;
    mouse_blit = GNW95_ShowRect;

    return true;
}

void svga_exit()
{
    destroyRenderer();

    if (gSdlWindow != NULL) {
        SDL_DestroyWindow(gSdlWindow);
        gSdlWindow = NULL;
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

int screenGetWidth()
{
    // TODO: Make it on par with _xres;
    return rectGetWidth(&scr_size);
}

int screenGetHeight()
{
    // TODO: Make it on par with _yres.
    return rectGetHeight(&scr_size);
}

static bool createRenderer(int width, int height)
{
    gSdlRenderer = SDL_CreateRenderer(gSdlWindow, -1, 0);
    if (gSdlRenderer == NULL) {
        return false;
    }

    if (SDL_RenderSetLogicalSize(gSdlRenderer, width, height) != 0) {
        return false;
    }

    gSdlTexture = SDL_CreateTexture(gSdlRenderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, width, height);
    if (gSdlTexture == NULL) {
        return false;
    }

    Uint32 format;
    if (SDL_QueryTexture(gSdlTexture, &format, NULL, NULL, NULL) != 0) {
        return false;
    }

    gSdlTextureSurface = SDL_CreateRGBSurfaceWithFormat(0, width, height, SDL_BITSPERPIXEL(format), format);
    if (gSdlTextureSurface == NULL) {
        return false;
    }

    return true;
}

static void destroyRenderer()
{
    mobileHudRendererReset();
    if(worldBackground)SDL_DestroyTexture(worldBackground);
    worldBackground=nullptr;previousWorldFrame=false;
    if (gSdlTextureSurface != NULL) {
        SDL_FreeSurface(gSdlTextureSurface);
        gSdlTextureSurface = NULL;
    }

    if (gSdlTexture != NULL) {
        SDL_DestroyTexture(gSdlTexture);
        gSdlTexture = NULL;
    }

    if (gSdlRenderer != NULL) {
        SDL_DestroyRenderer(gSdlRenderer);
        gSdlRenderer = NULL;
    }
}

void handleWindowSizeChanged()
{
    destroyRenderer();
    createRenderer(screenGetWidth(), screenGetHeight());
    if (fitMovie) SDL_RenderSetLogicalSize(gSdlRenderer, movieFrame.w, movieFrame.h);
}

SDL_Rect renderSource()
{
    if(fitMovie)return movieFrame;
#ifdef __ANDROID__
    if(!mobileStartEnabled())return {0,0,screenGetWidth(),screenGetHeight()};
    if(mobileHudVisible())return mobileWorldSource();
    return {(screenGetWidth()-1040)/2,(screenGetHeight()-480)/2,1040,480};
#else
    return {0,0,screenGetWidth(),screenGetHeight()};
#endif
}
void renderMapInput(SDL_Event& e)
{
    if(fitMovie || touch_movie_active())return;
    auto r=renderSource();
    if(e.type==SDL_FINGERDOWN || e.type==SDL_FINGERMOTION || e.type==SDL_FINGERUP) {
        // Keep letterbox invalid; a cropped presentation must not make it clickable.
        if(e.tfinger.x<=0 || e.tfinger.x>=1 || e.tfinger.y<=0 || e.tfinger.y>=1)return;
        e.tfinger.x=(r.x+e.tfinger.x*r.w)/screenGetWidth();
        e.tfinger.y=(r.y+e.tfinger.y*r.h)/screenGetHeight();
    } else if(e.type==SDL_MOUSEMOTION) {
        e.motion.x=r.x+e.motion.x*r.w/screenGetWidth();e.motion.y=r.y+e.motion.y*r.h/screenGetHeight();
        e.motion.xrel=e.motion.xrel*r.w/screenGetWidth();e.motion.yrel=e.motion.yrel*r.h/screenGetHeight();
    } else if(e.type==SDL_MOUSEBUTTONDOWN || e.type==SDL_MOUSEBUTTONUP) {
        e.button.x=r.x+e.button.x*r.w/screenGetWidth();e.button.y=r.y+e.button.y*r.h/screenGetHeight();
    }
}

static void freezeWorldBackground()
{
    if (!previousWorldFrame) return;
    // Native panels can bypass renderPresent on entry. Capture here as well as
    // on the Classic transition, before any modal pixels replace this texture.
    auto* replacement = SDL_CreateTexture(gSdlRenderer, SDL_PIXELFORMAT_RGB888,
        SDL_TEXTUREACCESS_STREAMING, screenGetWidth(), screenGetHeight());
    if (replacement) {
        if (worldBackground) SDL_DestroyTexture(worldBackground);
        worldBackground = gSdlTexture;
        gSdlTexture = replacement;
        previousWorldFrame = false;
    }
}

void renderWorldBackground(const SDL_FRect& destination)
{
    freezeWorldBackground();
    auto crop=worldBackground?worldBackgroundCrop:mobileWorldSource();
    SDL_RenderCopyF(gSdlRenderer,worldBackground?worldBackground:gSdlTexture,&crop,&destination);
}

void renderPresent()
{
    // A native modal owns the display while legacy code prepares a movie or
    // loads a map/save. The first decoded movie frame explicitly releases this.
    if (blockLegacyFrame && !fitMovie) return;
    if (fitMovie && !movieFrameReady) return;
#ifdef FALLOUT_NATIVE_UI_QA
    Uint64 qaStart = SDL_GetPerformanceCounter();
#endif
    mobileWorldTick();
#ifdef FALLOUT_NATIVE_UI_QA
    Uint64 qaTick = SDL_GetPerformanceCounter();
#endif
    bool world=mobileHudVisible()&&!touch_movie_active();
    if (previousWorldFrame && !world) freezeWorldBackground();
    if(world)worldBackgroundCrop=mobileWorldSource();
    previousWorldFrame=world;
    // During play only the camera crop is presented. Uploading the entire
    // display-sized software surface each frame costs several milliseconds,
    // even when most of those pixels are hidden behind the native HUD.
    SDL_Rect uploadRect = world ? mobileWorldSource() : SDL_Rect{0, 0, screenGetWidth(), screenGetHeight()};
    auto* uploadPixels = static_cast<Uint8*>(gSdlTextureSurface->pixels)
        + uploadRect.y * gSdlTextureSurface->pitch
        + uploadRect.x * gSdlTextureSurface->format->BytesPerPixel;
    SDL_UpdateTexture(gSdlTexture, &uploadRect, uploadPixels, gSdlTextureSurface->pitch);
#ifdef FALLOUT_NATIVE_UI_QA
    Uint64 qaUpload = SDL_GetPerformanceCounter();
#endif
    if (!touch_movie_active() && mobileDialogueSuppressLegacyFrame()) return;
    SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, 255);
    SDL_RenderClear(gSdlRenderer);
    auto source=renderSource();
    SDL_RenderCopy(gSdlRenderer, gSdlTexture, &source, NULL);
#ifdef FALLOUT_NATIVE_UI_QA
    Uint64 qaWorld = SDL_GetPerformanceCounter();
#endif
    mobileHudRender();
    mobileDialogueRender();
    mobileMapRender();
#ifdef FALLOUT_NATIVE_UI_QA
    Uint64 qaUi = SDL_GetPerformanceCounter();
#endif
    SDL_RenderPresent(gSdlRenderer);
#ifdef FALLOUT_NATIVE_UI_QA
    Uint64 qaPresent = SDL_GetPerformanceCounter();
    static Uint64 tickTicks = 0, uploadTicks = 0, worldTicks = 0, uiTicks = 0, presentTicks = 0;
    static unsigned qaFrames = 0;
    tickTicks += qaTick - qaStart;
    uploadTicks += qaUpload - qaTick;
    worldTicks += qaWorld - qaUpload;
    uiTicks += qaUi - qaWorld;
    presentTicks += qaPresent - qaUi;
    if (++qaFrames == 240) {
        double scale = 1000.0 / SDL_GetPerformanceFrequency() / qaFrames;
        SDL_Log("UI_PERF_RENDER frames=%u camera=%.2f upload=%.2f world=%.2f ui=%.2f present=%.2f ms",
            qaFrames, tickTicks * scale, uploadTicks * scale, worldTicks * scale,
            uiTicks * scale, presentTicks * scale);
        qaFrames = 0;
        tickTicks = uploadTicks = worldTicks = uiTicks = presentTicks = 0;
    }
#endif
}

} // namespace fallout
