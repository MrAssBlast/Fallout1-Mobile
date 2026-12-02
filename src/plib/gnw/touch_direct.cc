#include "plib/gnw/touch_direct.h"
#include <cmath>
#include <algorithm>
#include <cstdlib>
namespace fallout {
bool directTouchLogicalPoint(float x, float y, int width, int height, int& px, int& py)
{
    // SDL2 clamps letterbox finger events to exactly 0 or 1. Reject those edges
    // rather than turning a bar tap into a world/menu action. No second scaling.
    if (!std::isfinite(x) || !std::isfinite(y) || width <= 0 || height <= 0
        || x <= 0 || x >= 1 || y <= 0 || y >= 1) return false;
    px = std::min(static_cast<int>(x * width), width - 1);
    py = std::min(static_cast<int>(y * height), height - 1);
    return true;
}
void DirectTouch::emit(DirectTouchEvent event)
{
    // The consumer polls once per rendered frame. Keep the latest held position,
    // not a growing replay of high-rate MotionEvents. Never cross a press,
    // release or cancellation boundary; those must remain separate polls.
    if (event.action == DirectTouchAction::Motion && !events.empty()
        && events.back().action == DirectTouchAction::Motion) {
        events.back() = event;
        return;
    }
    if (events.size() >= 64) {
        events.clear();
        events.push_back({ DirectTouchAction::Cancel, lastX, lastY });
        blocked = true;
        held = panning = false;
    } else {
        events.push_back(event);
    }
}
void DirectTouch::press(int x, int y, bool context)
{
    // GNW may consume one poll to exit a previous button and another to enter
    // this button. Position first, then click; users do not need mouse hover.
    emit({ DirectTouchAction::Position, x, y });
    emit({ DirectTouchAction::Position, x, y });
    emit({ DirectTouchAction::Press, x, y, 0, 0, context });
}
void DirectTouch::cancel()
{
    events.clear();
    events.push_back({ DirectTouchAction::Cancel, lastX, lastY });
    fingers.clear();
    blocked = panning = held = overflow = false;
}
void DirectTouch::down(int64_t finger, int x, int y, bool inside, uint32_t now, int64_t device, DirectTouchPolicy mode)
{
    const auto id = std::make_pair(device,finger);
    if (overflow || fingers.count(id) || fingers.size() >= 10) {
        if (fingers.size() >= 10) overflow = true;
        blocked = true;
        emit({ DirectTouchAction::Cancel, lastX, lastY });
        return;
    }
    fingers.insert(id);
    if (fingers.size() != 1) {
        events.clear();
        emit({ DirectTouchAction::Cancel, lastX, lastY });
        blocked = true;
        held = panning = false;
        return;
    }
    primary = id;
    startX = lastX = x; startY = lastY = y;
    began = now;
    policy = mode;
    blocked = !inside;
    panning = held = false;
    if (!blocked && policy == DirectTouchPolicy::Button) emit({DirectTouchAction::Preview,x,y});
    if (!blocked && policy == DirectTouchPolicy::Slider) { held=true; press(x,y,false); }
}
void DirectTouch::move(int64_t finger, int x, int y, bool inside, int64_t device)
{
    const auto id = std::make_pair(device,finger);
    if (fingers.empty() || id != primary || blocked) return;
    if (!inside) {
        events.clear();
        emit({ DirectTouchAction::Cancel, lastX, lastY });
        blocked = true; held = panning = false;
        return;
    }
    if (policy == DirectTouchPolicy::Button && std::hypot(x-startX,y-startY)>=slop) {
        events.clear(); emit({DirectTouchAction::Cancel,lastX,lastY}); blocked=true; return;
    }
    if (held) {
        emit({ DirectTouchAction::Motion, x, y });
    } else if (!panning && (std::hypot(x - startX, y - startY) >= slop)) {
        panning = true;
        emit({ DirectTouchAction::PanBegin, startX, startY, x - startX, y - startY });
    } else if (panning && (x != lastX || y != lastY)) {
        emit({ DirectTouchAction::Pan, x, y, x - lastX, y - lastY });
    }
    lastX = x; lastY = y;
}
void DirectTouch::tick(uint32_t now)
{
    if (policy != DirectTouchPolicy::Button && !fingers.empty() && !blocked && !panning && !held && now - began >= holdMillis) {
        held = true;
        press(lastX, lastY, true);
    }
}
void DirectTouch::up(int64_t finger, int x, int y, bool inside, uint32_t now, int64_t device)
{
    const auto id = std::make_pair(device,finger);
    if (!fingers.count(id)) return;
    // A coalesced motion may arrive only in FINGERUP. Classify it before tap.
    if (id == primary && !blocked && inside) move(finger, x, y, inside, device);
    if (id == primary && !blocked) {
        if (!inside) emit({ DirectTouchAction::Cancel, lastX, lastY });
        else if (held) emit({ DirectTouchAction::Release, x, y });
        else if (panning) emit({ DirectTouchAction::PanEnd, x, y });
        else if (policy == DirectTouchPolicy::Button || now - began < holdMillis) {
            if (policy == DirectTouchPolicy::Button) emit({DirectTouchAction::Unpreview,x,y});
            press(x, y, false);
            emit({ DirectTouchAction::Release, x, y });
        }
        // A completed long hold never falls back to a tap if pumping stalled.
    }
    fingers.erase(id);
    if (fingers.empty()) { blocked = overflow; panning = held = false; }
}
bool DirectTouch::pop(DirectTouchEvent& event)
{
    if (events.empty()) return false;
    event = events.front(); events.pop_front(); return true;
}
} // namespace fallout
