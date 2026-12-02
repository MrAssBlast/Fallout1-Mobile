#include "plib/gnw/touch.h"

#include <algorithm>
#include <atomic>
#if defined(__ANDROID__)
#include <jni.h>
#endif
#include <queue>
#include <set>
#include <cmath>

#include "plib/gnw/svga.h"

namespace fallout {

#define TOUCH_PHASE_BEGAN 0
#define TOUCH_PHASE_MOVED 1
#define TOUCH_PHASE_ENDED 2

#define MAX_TOUCHES 10

#define TAP_MAXIMUM_DURATION 75
#define PAN_MINIMUM_MOVEMENT 4
#define LONG_PRESS_MINIMUM_DURATION 500

struct TouchLocation {
    int x;
    int y;
};

struct Touch {
    bool used;
    TouchIdentity fingerId;
    TouchLocation startLocation;
    Uint32 startTimestamp;
    TouchLocation currentLocation;
    Uint32 currentTimestamp;
    int phase;
};

static std::atomic<int> platformSlop { 8 }, platformHold { 500 }, surfaceWidth { 0 }, surfaceHeight { 0 };
static std::atomic<float> platformDensity { 1 };
#if defined(__ANDROID__)
static bool fingerSource = true;
#else
static bool fingerSource = false;
#endif
static bool dragImage = false;
bool touch_using_finger() { return fingerSource; }
void touch_set_finger_source(bool finger) { fingerSource = finger; }
void touch_set_drag_image(bool show) { dragImage = show; }
bool touch_draw_mouse() { return !fingerSource || dragImage; }
void touch_configure_metrics(int slop, int hold, float density, int w, int h) {
    platformSlop = std::max(1, slop); platformHold = std::clamp(hold, 100, 5000);
    platformDensity = std::max(.5f, density); surfaceWidth = w; surfaceHeight = h;
}
float touch_slop(float w, float h) {
    int sw=surfaceWidth.load(), sh=surfaceHeight.load();
    if(sw<=0 || sh<=0) return std::max(1.0f, w * 6 / 640);
    return platformSlop.load() / std::max(.01f, std::min(sw/w, sh/h));
}
unsigned int touch_hold_millis() { return platformHold.load(); }
bool touch_process_platform_event(const SDL_Event* e) {
    if(e->type != TOUCH_PLATFORM_CANCEL) return false;
    touch_request_platform_cancel(); touch_cancel_gestures(); return true;
}
static std::atomic<unsigned int> platformCancelGeneration { 0 };
void touch_request_platform_cancel() { ++platformCancelGeneration; }
unsigned int touch_platform_cancel_generation() { return platformCancelGeneration.load(); }
static void sync_platform_cancel()
{
    static unsigned int seen = 0;
    unsigned int generation = touch_platform_cancel_generation();
    if (seen != generation) {
        seen = generation;
        touch_cancel_gestures();
    }
}
static bool movieTouch = false, movieSkipped = false, movieTapValid = false;
static TouchIdentity movieOwner {};
static float movieX = 0, movieY = 0;
static std::set<TouchIdentity> movieFingers;
void touch_movie_begin() {
    touch_cancel_gestures(); movieTouch = true; movieSkipped = false;
}
bool touch_movie_active() { return movieTouch; }
bool touch_movie_skipped() { return movieSkipped; }
bool touch_movie_handle_back() {
    if (!movieTouch) return false;
    movieSkipped = true;
    return true;
}
void touch_movie_end() {
    movieTouch = false; movieSkipped = false; touch_cancel_gestures();
}
static DirectTouch directTouches;
static DirectTouchPolicy nextPolicy=DirectTouchPolicy::Default;
void touch_set_direct_policy(DirectTouchPolicy p) {nextPolicy=p;}
#if defined(__ANDROID__)
static std::atomic<bool> requestedDirectMode { true };
#else
static std::atomic<bool> requestedDirectMode { false };
#endif
static bool directMode = false;
static bool cancelledMouse = false;
void touch_request_direct_mode(bool direct) {
#if defined(__ANDROID__)
    requestedDirectMode.store(true);
#else
    requestedDirectMode.store(direct);
#endif
}
bool touch_direct_mode() { return directMode; }
bool touch_direct_get_event(DirectTouchEvent* event) { return directTouches.pop(*event); }
bool touch_direct_mouse_cancelled() { return cancelledMouse; }
void touch_direct_set_mouse_cancelled(bool cancelled) { cancelledMouse = cancelled; }

static Touch touches[MAX_TOUCHES];
static Gesture currentGesture;
static std::queue<Gesture> gestureEventsQueue;
void touch_cancel_gestures()
{
    movieTapValid = false; movieFingers.clear();
    directTouches.cancel();
    for (auto& touch : touches) touch.used = false;
    currentGesture = {};
    while (!gestureEventsQueue.empty()) gestureEventsQueue.pop();
}
static void sync_mode()
{
    if (directMode != requestedDirectMode.load()) {
        touch_cancel_gestures();
        directMode = requestedDirectMode.load();
        SDL_Log("CE_TOUCH_MODE direct=%d", directMode);
    }
}
static bool direct_event(SDL_TouchFingerEvent* event, int phase)
{
    sync_platform_cancel();
    if (movieTouch) {
        if (event->touchId == SDL_MOUSE_TOUCHID) return true;
        bool inside = std::isfinite(event->x) && std::isfinite(event->y); // full surface, including bars
        if (phase == TOUCH_PHASE_BEGAN) {
            movieFingers.insert(touch_identity(*event));
            if (movieFingers.size() == 1) {
                movieOwner = touch_identity(*event); movieX = event->x; movieY = event->y; movieTapValid = inside;
            } else movieTapValid = false;
        } else {
            if (touch_identity(*event) == movieOwner) {
                if (!inside || std::hypot(event->x - movieX, event->y - movieY) > 0.02f) movieTapValid = false;
                if (phase == TOUCH_PHASE_ENDED) {
                    if (movieTapValid && movieFingers.size() == 1) movieSkipped = true;
                    movieTapValid = false;
                }
            }
            if (phase == TOUCH_PHASE_ENDED) movieFingers.erase(touch_identity(*event));
        }
        return true;
    }
    sync_mode();
    if (event->touchId == SDL_MOUSE_TOUCHID) return true;
    if (!directMode) return false;
    #ifdef __ANDROID__
    auto view=renderSource();
    directTouches.configure(touch_slop(view.w, view.h), touch_hold_millis());
#else
    directTouches.configure(touch_slop(screenGetWidth(),screenGetHeight()),touch_hold_millis());
#endif
    touch_set_finger_source(true);
    int x = 0, y = 0;
    bool inside = directTouchLogicalPoint(event->x, event->y, screenGetWidth(), screenGetHeight(), x, y);
    if (phase == TOUCH_PHASE_BEGAN) directTouches.down(event->fingerId, x, y, inside, event->timestamp, event->touchId, nextPolicy);
    else if (phase == TOUCH_PHASE_MOVED) directTouches.move(event->fingerId, x, y, inside, event->touchId);
    else directTouches.up(event->fingerId, x, y, inside, event->timestamp, event->touchId);
    return true;
}

static int find_touch(TouchIdentity fingerId)
{
    for (int index = 0; index < MAX_TOUCHES; index++) {
        if (touches[index].fingerId == fingerId) {
            return index;
        }
    }
    return -1;
}

static int find_unused_touch_index()
{
    for (int index = 0; index < MAX_TOUCHES; index++) {
        if (!touches[index].used) {
            return index;
        }
    }
    return -1;
}

static TouchLocation touch_get_start_location_centroid(int* indexes, int length)
{
    TouchLocation centroid;
    centroid.x = 0;
    centroid.y = 0;
    for (int index = 0; index < length; index++) {
        centroid.x += touches[indexes[index]].startLocation.x;
        centroid.y += touches[indexes[index]].startLocation.y;
    }
    centroid.x /= length;
    centroid.y /= length;
    return centroid;
}

static TouchLocation touch_get_current_location_centroid(int* indexes, int length)
{
    TouchLocation centroid;
    centroid.x = 0;
    centroid.y = 0;
    for (int index = 0; index < length; index++) {
        centroid.x += touches[indexes[index]].currentLocation.x;
        centroid.y += touches[indexes[index]].currentLocation.y;
    }
    centroid.x /= length;
    centroid.y /= length;
    return centroid;
}

void touch_handle_start(SDL_TouchFingerEvent* event)
{
    if (direct_event(event, TOUCH_PHASE_BEGAN)) return;
    // On iOS `fingerId` is an address of underlying `UITouch` object. When
    // `touchesBegan` is called this object might be reused, but with
    // incresed `tapCount` (which is ignored in this implementation).
    int index = find_touch(touch_identity(*event));
    if (index == -1) {
        index = find_unused_touch_index();
    }

    if (index != -1) {
        Touch* touch = &(touches[index]);
        touch->used = true;
        touch->fingerId = touch_identity(*event);
        touch->startTimestamp = event->timestamp;
        touch->startLocation.x = static_cast<int>(event->x * screenGetWidth());
        touch->startLocation.y = static_cast<int>(event->y * screenGetHeight());
        touch->currentTimestamp = touch->startTimestamp;
        touch->currentLocation = touch->startLocation;
        touch->phase = TOUCH_PHASE_BEGAN;
    }
}

void touch_handle_move(SDL_TouchFingerEvent* event)
{
    if (direct_event(event, TOUCH_PHASE_MOVED)) return;
    int index = find_touch(touch_identity(*event));
    if (index != -1) {
        Touch* touch = &(touches[index]);
        touch->currentTimestamp = event->timestamp;
        touch->currentLocation.x = static_cast<int>(event->x * screenGetWidth());
        touch->currentLocation.y = static_cast<int>(event->y * screenGetHeight());
        touch->phase = TOUCH_PHASE_MOVED;
    }
}

void touch_handle_end(SDL_TouchFingerEvent* event)
{
    if (direct_event(event, TOUCH_PHASE_ENDED)) return;
    int index = find_touch(touch_identity(*event));
    if (index != -1) {
        Touch* touch = &(touches[index]);
        touch->currentTimestamp = event->timestamp;
        touch->currentLocation.x = static_cast<int>(event->x * screenGetWidth());
        touch->currentLocation.y = static_cast<int>(event->y * screenGetHeight());
        touch->phase = TOUCH_PHASE_ENDED;
    }
}

void touch_process_gesture()
{
    sync_platform_cancel();
    sync_mode();
    if (directMode) { directTouches.tick(SDL_GetTicks()); return; }
    Uint32 sequenceStartTimestamp = -1;
    int sequenceStartIndex = -1;

    // Find start of sequence (earliest touch).
    for (int index = 0; index < MAX_TOUCHES; index++) {
        if (touches[index].used) {
            if (sequenceStartTimestamp > touches[index].startTimestamp) {
                sequenceStartTimestamp = touches[index].startTimestamp;
                sequenceStartIndex = index;
            }
        }
    }

    if (sequenceStartIndex == -1) {
        return;
    }

    Uint32 sequenceEndTimestamp = -1;
    if (touches[sequenceStartIndex].phase == TOUCH_PHASE_ENDED) {
        sequenceEndTimestamp = touches[sequenceStartIndex].currentTimestamp;

        // Find end timestamp of sequence.
        for (int index = 0; index < MAX_TOUCHES; index++) {
            if (touches[index].used
                && touches[index].startTimestamp >= sequenceStartTimestamp
                && touches[index].startTimestamp <= sequenceEndTimestamp) {
                if (touches[index].phase == TOUCH_PHASE_ENDED) {
                    if (sequenceEndTimestamp < touches[index].currentTimestamp) {
                        sequenceEndTimestamp = touches[index].currentTimestamp;

                        // Start over since we can have fingers missed.
                        index = -1;
                    }
                } else {
                    // Sequence is current.
                    sequenceEndTimestamp = -1;
                    break;
                }
            }
        }
    }

    int active[MAX_TOUCHES];
    int activeCount = 0;

    int ended[MAX_TOUCHES];
    int endedCount = 0;

    // Split participating fingers into two buckets - active fingers (currently
    // on screen) and ended (lifted up).
    for (int index = 0; index < MAX_TOUCHES; index++) {
        if (touches[index].used
            && touches[index].currentTimestamp >= sequenceStartTimestamp
            && touches[index].currentTimestamp <= sequenceEndTimestamp) {
            if (touches[index].phase == TOUCH_PHASE_ENDED) {
                ended[endedCount++] = index;
            } else {
                active[activeCount++] = index;
            }

            // If this sequence is over, unmark participating finger as used.
            if (sequenceEndTimestamp != -1) {
                touches[index].used = false;
            }
        }
    }

    if (currentGesture.type == kPan || currentGesture.type == kLongPress) {
        if (currentGesture.state != kEnded) {
            // For continuous gestures we want number of fingers to remain the
            // same as it was when gesture was recognized.
            if (activeCount == currentGesture.numberOfTouches && endedCount == 0) {
                TouchLocation centroid = touch_get_current_location_centroid(active, activeCount);
                currentGesture.state = kChanged;
                currentGesture.x = centroid.x;
                currentGesture.y = centroid.y;
                gestureEventsQueue.push(currentGesture);
            } else {
                currentGesture.state = kEnded;
                gestureEventsQueue.push(currentGesture);
            }
        }

        // Reset continuous gesture if when current sequence is over.
        if (currentGesture.state == kEnded && sequenceEndTimestamp != -1) {
            currentGesture.type = kUnrecognized;
        }
    } else {
        if (activeCount == 0 && endedCount != 0) {
            // For taps we need all participating fingers to be both started
            // and ended simultaneously (within predefined threshold).
            Uint32 startEarliestTimestamp = -1;
            Uint32 startLatestTimestamp = 0;
            Uint32 endEarliestTimestamp = -1;
            Uint32 endLatestTimestamp = 0;

            for (int index = 0; index < endedCount; index++) {
                startEarliestTimestamp = std::min(startEarliestTimestamp, touches[ended[index]].startTimestamp);
                startLatestTimestamp = std::max(startLatestTimestamp, touches[ended[index]].startTimestamp);
                endEarliestTimestamp = std::min(endEarliestTimestamp, touches[ended[index]].currentTimestamp);
                endLatestTimestamp = std::max(endLatestTimestamp, touches[ended[index]].currentTimestamp);
            }

            if (startLatestTimestamp - startEarliestTimestamp <= TAP_MAXIMUM_DURATION
                && endLatestTimestamp - endEarliestTimestamp <= TAP_MAXIMUM_DURATION) {
                TouchLocation currentCentroid = touch_get_current_location_centroid(ended, endedCount);

                currentGesture.type = kTap;
                currentGesture.state = kEnded;
                currentGesture.numberOfTouches = endedCount;
                currentGesture.x = currentCentroid.x;
                currentGesture.y = currentCentroid.y;
                gestureEventsQueue.push(currentGesture);

                // Reset tap gesture immediately.
                currentGesture.type = kUnrecognized;
            }
        } else if (activeCount != 0 && endedCount == 0) {
            TouchLocation startCentroid = touch_get_start_location_centroid(active, activeCount);
            TouchLocation currentCentroid = touch_get_current_location_centroid(active, activeCount);

            // Disambiguate between pan and long press.
            if (abs(currentCentroid.x - startCentroid.x) >= PAN_MINIMUM_MOVEMENT
                || abs(currentCentroid.y - startCentroid.y) >= PAN_MINIMUM_MOVEMENT) {
                currentGesture.type = kPan;
                currentGesture.state = kBegan;
                currentGesture.numberOfTouches = activeCount;
                currentGesture.x = currentCentroid.x;
                currentGesture.y = currentCentroid.y;
                gestureEventsQueue.push(currentGesture);
            } else if (SDL_GetTicks() - touches[active[0]].startTimestamp >= LONG_PRESS_MINIMUM_DURATION) {
                currentGesture.type = kLongPress;
                currentGesture.state = kBegan;
                currentGesture.numberOfTouches = activeCount;
                currentGesture.x = currentCentroid.x;
                currentGesture.y = currentCentroid.y;
                gestureEventsQueue.push(currentGesture);
            }
        }
    }
}

bool touch_get_gesture(Gesture* gesture)
{
    if (gestureEventsQueue.empty()) {
        return false;
    }

    *gesture = gestureEventsQueue.front();
    gestureEventsQueue.pop();

    return true;
}

} // namespace fallout

#if defined(__ANDROID__)
// Java UI only requests a mode; gesture/button state changes on the engine thread.
extern "C" JNIEXPORT void JNICALL
Java_com_alexbatalov_falloutce_StandaloneActivity_configureNativeTouch(JNIEnv*, jclass, jint slop, jint hold, jfloat density, jint w, jint h)
{
    fallout::touch_configure_metrics(slop, hold, density, w, h);
}
extern "C" JNIEXPORT void JNICALL
Java_com_alexbatalov_falloutce_StandaloneActivity_cancelNativeTouch(JNIEnv*, jclass)
{
    SDL_Event event {};
    event.type = fallout::TOUCH_PLATFORM_CANCEL;
    SDL_PushEvent(&event);
}
#endif
