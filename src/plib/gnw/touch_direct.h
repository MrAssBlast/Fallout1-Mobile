// Local modification: presentation/input only; no game or script state.
#ifndef FALLOUT_TOUCH_DIRECT_H
#define FALLOUT_TOUCH_DIRECT_H
#include <cstdint>
#include <deque>
#include <set>
#include <utility>
namespace fallout {
enum class DirectTouchPolicy { Default, Button, Slider };
enum class DirectTouchAction { Preview, Unpreview, Position, Press, Release, Motion, PanBegin, Pan, PanEnd, Cancel };
struct DirectTouchEvent {
    DirectTouchAction action;
    int x, y, dx = 0, dy = 0;
    bool context = false;
};
// Receives already logical coordinates. SDL2's renderer owns the inverse transform.
class DirectTouch {
public:
    void down(int64_t id, int x, int y, bool inside, uint32_t now, int64_t device = 0, DirectTouchPolicy mode = DirectTouchPolicy::Default);
    void move(int64_t id, int x, int y, bool inside, int64_t device = 0);
    void up(int64_t id, int x, int y, bool inside, uint32_t now, int64_t device = 0);
    void tick(uint32_t now);
    void configure(float movement, uint32_t hold) { slop=movement; holdMillis=hold; }
    bool pop(DirectTouchEvent& event);
    void cancel();
private:
    void emit(DirectTouchEvent event);
    void press(int x, int y, bool context);
    std::set<std::pair<int64_t,int64_t>> fingers;
    std::deque<DirectTouchEvent> events;
    std::pair<int64_t,int64_t> primary {};
    int startX = 0, startY = 0, lastX = 0, lastY = 0;
    uint32_t began = 0, holdMillis = 500;
    float slop = 6;
    DirectTouchPolicy policy = DirectTouchPolicy::Default;
    bool blocked = false, panning = false, held = false, overflow = false;
};
bool directTouchLogicalPoint(float x, float y, int width, int height, int& px, int& py);
} // namespace fallout
#endif
