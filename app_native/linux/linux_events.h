// SDL3 events as the upstream input mapper reads them (App::InputEvent). SDL3 keeps SDL2's scancode, modifier,
// mouse button, gamepad button and gamepad axis numbers.
#pragma once
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>

#include "input/input_mapper.h"

namespace linux_port {

inline ::App::InputEvent ToInputEvent(const SDL_Event& e) {
    using Type = ::App::InputEvent::Type;
    ::App::InputEvent out;
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        out.type = e.type == SDL_EVENT_KEY_DOWN ? Type::KeyDown : Type::KeyUp;
        out.scancode = static_cast<int>(e.key.scancode);
        out.repeat = e.key.repeat;
        out.mods = e.key.mod;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        out.type = Type::MouseMotion;
        out.x = static_cast<int>(e.motion.x);
        out.y = static_cast<int>(e.motion.y);
        out.dx = static_cast<int>(e.motion.xrel);
        out.dy = static_cast<int>(e.motion.yrel);
        out.from_touch = e.motion.which == SDL_TOUCH_MOUSEID;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        out.type = Type::MouseButton;
        out.button = e.button.button;
        out.down = e.button.down;
        out.x = static_cast<int>(e.button.x);
        out.y = static_cast<int>(e.button.y);
        out.from_touch = e.button.which == SDL_TOUCH_MOUSEID;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        out.type = Type::Wheel;
        out.wheel_x = static_cast<int>(e.wheel.x);
        out.wheel_y = static_cast<int>(e.wheel.y);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        out.type = Type::PadButton;
        out.pad = static_cast<int>(e.gbutton.which);
        out.button = e.gbutton.button;
        out.down = e.gbutton.down;
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        out.type = Type::PadAxis;
        out.pad = static_cast<int>(e.gaxis.which);
        out.axis = e.gaxis.axis;
        out.value = e.gaxis.value;
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
        out.type = e.type == SDL_EVENT_GAMEPAD_ADDED ? Type::PadAdded : Type::PadRemoved;
        out.pad = static_cast<int>(e.gdevice.which);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        out.type = Type::FocusLost;
        break;
    default:
        break;
    }
    return out;
}

// A controller-only deadzone for each stick (percent), on each axis, before the mapper: the rest of the travel is
// stretched to the full range. 0 leaves upstream's behaviour as it is. Keyboard and mouse are not affected.
inline void ApplyDeadzone(::App::InputEvent& e, int left, int right) {
    if (e.type != ::App::InputEvent::Type::PadAxis || e.axis < 0 || e.axis > 3) {
        return;
    }
    const int zone = (e.axis < 2 ? left : right) * 32767 / 100;
    const int size = std::abs(e.value);
    const int out = size <= zone ? 0 : (size - zone) * 32767 / (32767 - zone);
    e.value = e.value < 0 ? -std::min(out, 32767) : std::min(out, 32767);
}

}  // namespace linux_port
