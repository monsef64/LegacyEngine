#pragma once

#include <MyGUI_InputManager.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_map>

// SDL3 input adapter for MyGUI. KeyCode values are physical scan codes in MyGUI,
// so the mapping is explicit rather than treating SDL's USB scancodes as aliases.
class MyGuiInputBridge {
  public:
    void process(const SDL_Event& event) {
        auto& input = MyGUI::InputManager::getInstance();
        switch (event.type) {
        case SDL_EVENT_KEY_DOWN: {
            const auto code = keyCode(event.key.scancode);
            if (!code) {
                break;
            }
            keyState_[static_cast<int>(event.key.scancode)] = *code;
            input.injectKeyPress(*code);
            break;
        }
        case SDL_EVENT_KEY_UP: {
            const auto found = keyState_.find(static_cast<int>(event.key.scancode));
            if (found != keyState_.end()) {
                input.injectKeyRelease(found->second);
                keyState_.erase(found);
            } else if (const auto code = keyCode(event.key.scancode)) {
                input.injectKeyRelease(*code);
            }
            break;
        }
        case SDL_EVENT_TEXT_INPUT: {
            const MyGUI::UString text(event.text.text);
            for (const auto codepoint : text.asUTF32()) {
                if (codepoint <= 0x10ffff && !(codepoint >= 0xd800 && codepoint <= 0xdfff)) {
                    input.injectKeyPress(MyGUI::KeyCode::None, static_cast<MyGUI::Char>(codepoint));
                }
            }
            break;
        }
        case SDL_EVENT_MOUSE_MOTION:
            mouseX_ = rounded(event.motion.x);
            mouseY_ = rounded(event.motion.y);
            input.injectMouseMove(mouseX_, mouseY_, wheelPosition_);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            mouseX_ = rounded(event.button.x);
            mouseY_ = rounded(event.button.y);
            const auto button = mouseButton(event.button.button);
            if (button != MyGUI::MouseButton::None) {
                mouseState_[button.getValue()] = true;
                input.injectMousePress(mouseX_, mouseY_, button);
            }
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            mouseX_ = rounded(event.button.x);
            mouseY_ = rounded(event.button.y);
            const auto button = mouseButton(event.button.button);
            if (button != MyGUI::MouseButton::None) {
                mouseState_[button.getValue()] = false;
                input.injectMouseRelease(mouseX_, mouseY_, button);
            }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            mouseX_ = rounded(event.wheel.mouse_x);
            mouseY_ = rounded(event.wheel.mouse_y);
            const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
            wheelRemainder_ += direction * event.wheel.y;
            const int steps =
                static_cast<int>(std::clamp(std::round(wheelRemainder_), -1000000.0f, 1000000.0f));
            if (steps != wheelPosition_) {
                wheelPosition_ = steps;
                input.injectMouseMove(mouseX_, mouseY_, wheelPosition_);
            }
            break;
        }
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            releaseAll();
            break;
        default:
            break;
        }
    }

    void releaseAll() {
        auto& input = MyGUI::InputManager::getInstance();
        for (const auto& item : keyState_) {
            input.injectKeyRelease(item.second);
        }
        keyState_.clear();
        for (int button = 0; button < MyGUI::MouseButton::MAX; ++button) {
            if (mouseState_[button]) {
                input.injectMouseRelease(
                    mouseX_,
                    mouseY_,
                    MyGUI::MouseButton(static_cast<MyGUI::MouseButton::Enum>(button)));
                mouseState_[button] = false;
            }
        }
    }

  private:
    int mouseX_ = 0, mouseY_ = 0, wheelPosition_ = 0;
    float wheelRemainder_ = 0;
    bool mouseState_[MyGUI::MouseButton::MAX]{};
    std::unordered_map<int, MyGUI::KeyCode> keyState_;

    static int rounded(float value) {
        return static_cast<int>(std::clamp(std::round(value), -1000000.0f, 1000000.0f));
    }

    static MyGUI::MouseButton mouseButton(Uint8 button) {
        switch (button) {
        case SDL_BUTTON_LEFT:
            return MyGUI::MouseButton::Left;
        case SDL_BUTTON_RIGHT:
            return MyGUI::MouseButton::Right;
        case SDL_BUTTON_MIDDLE:
            return MyGUI::MouseButton::Middle;
        case SDL_BUTTON_X1:
            return MyGUI::MouseButton::Button3;
        case SDL_BUTTON_X2:
            return MyGUI::MouseButton::Button4;
        default:
            return MyGUI::MouseButton::None;
        }
    }

    static std::optional<MyGUI::KeyCode> keyCode(SDL_Scancode scan) {
        using K = MyGUI::KeyCode;
        switch (scan) {
        case SDL_SCANCODE_ESCAPE:
            return K::Escape;
        case SDL_SCANCODE_1:
            return K::One;
        case SDL_SCANCODE_2:
            return K::Two;
        case SDL_SCANCODE_3:
            return K::Three;
        case SDL_SCANCODE_4:
            return K::Four;
        case SDL_SCANCODE_5:
            return K::Five;
        case SDL_SCANCODE_6:
            return K::Six;
        case SDL_SCANCODE_7:
            return K::Seven;
        case SDL_SCANCODE_8:
            return K::Eight;
        case SDL_SCANCODE_9:
            return K::Nine;
        case SDL_SCANCODE_0:
            return K::Zero;
        case SDL_SCANCODE_MINUS:
            return K::Minus;
        case SDL_SCANCODE_EQUALS:
            return K::Equals;
        case SDL_SCANCODE_BACKSPACE:
            return K::Backspace;
        case SDL_SCANCODE_TAB:
            return K::Tab;
        case SDL_SCANCODE_Q:
            return K::Q;
        case SDL_SCANCODE_W:
            return K::W;
        case SDL_SCANCODE_E:
            return K::E;
        case SDL_SCANCODE_R:
            return K::R;
        case SDL_SCANCODE_T:
            return K::T;
        case SDL_SCANCODE_Y:
            return K::Y;
        case SDL_SCANCODE_U:
            return K::U;
        case SDL_SCANCODE_I:
            return K::I;
        case SDL_SCANCODE_O:
            return K::O;
        case SDL_SCANCODE_P:
            return K::P;
        case SDL_SCANCODE_LEFTBRACKET:
            return K::LeftBracket;
        case SDL_SCANCODE_RIGHTBRACKET:
            return K::RightBracket;
        case SDL_SCANCODE_RETURN:
            return K::Return;
        case SDL_SCANCODE_LCTRL:
            return K::LeftControl;
        case SDL_SCANCODE_A:
            return K::A;
        case SDL_SCANCODE_S:
            return K::S;
        case SDL_SCANCODE_D:
            return K::D;
        case SDL_SCANCODE_F:
            return K::F;
        case SDL_SCANCODE_G:
            return K::G;
        case SDL_SCANCODE_H:
            return K::H;
        case SDL_SCANCODE_J:
            return K::J;
        case SDL_SCANCODE_K:
            return K::K;
        case SDL_SCANCODE_L:
            return K::L;
        case SDL_SCANCODE_SEMICOLON:
            return K::Semicolon;
        case SDL_SCANCODE_APOSTROPHE:
            return K::Apostrophe;
        case SDL_SCANCODE_GRAVE:
            return K::Grave;
        case SDL_SCANCODE_LSHIFT:
            return K::LeftShift;
        case SDL_SCANCODE_BACKSLASH:
            return K::Backslash;
        case SDL_SCANCODE_Z:
            return K::Z;
        case SDL_SCANCODE_X:
            return K::X;
        case SDL_SCANCODE_C:
            return K::C;
        case SDL_SCANCODE_V:
            return K::V;
        case SDL_SCANCODE_B:
            return K::B;
        case SDL_SCANCODE_N:
            return K::N;
        case SDL_SCANCODE_M:
            return K::M;
        case SDL_SCANCODE_COMMA:
            return K::Comma;
        case SDL_SCANCODE_PERIOD:
            return K::Period;
        case SDL_SCANCODE_SLASH:
            return K::Slash;
        case SDL_SCANCODE_RSHIFT:
            return K::RightShift;
        case SDL_SCANCODE_KP_MULTIPLY:
            return K::Multiply;
        case SDL_SCANCODE_LALT:
            return K::LeftAlt;
        case SDL_SCANCODE_SPACE:
            return K::Space;
        case SDL_SCANCODE_CAPSLOCK:
            return K::Capital;
        case SDL_SCANCODE_F1:
            return K::F1;
        case SDL_SCANCODE_F2:
            return K::F2;
        case SDL_SCANCODE_F3:
            return K::F3;
        case SDL_SCANCODE_F4:
            return K::F4;
        case SDL_SCANCODE_F5:
            return K::F5;
        case SDL_SCANCODE_F6:
            return K::F6;
        case SDL_SCANCODE_F7:
            return K::F7;
        case SDL_SCANCODE_F8:
            return K::F8;
        case SDL_SCANCODE_F9:
            return K::F9;
        case SDL_SCANCODE_F10:
            return K::F10;
        case SDL_SCANCODE_NUMLOCKCLEAR:
            return K::NumLock;
        case SDL_SCANCODE_SCROLLLOCK:
            return K::ScrollLock;
        case SDL_SCANCODE_KP_7:
            return K::Numpad7;
        case SDL_SCANCODE_KP_8:
            return K::Numpad8;
        case SDL_SCANCODE_KP_9:
            return K::Numpad9;
        case SDL_SCANCODE_KP_MINUS:
            return K::Subtract;
        case SDL_SCANCODE_KP_4:
            return K::Numpad4;
        case SDL_SCANCODE_KP_5:
            return K::Numpad5;
        case SDL_SCANCODE_KP_6:
            return K::Numpad6;
        case SDL_SCANCODE_KP_PLUS:
            return K::Add;
        case SDL_SCANCODE_KP_1:
            return K::Numpad1;
        case SDL_SCANCODE_KP_2:
            return K::Numpad2;
        case SDL_SCANCODE_KP_3:
            return K::Numpad3;
        case SDL_SCANCODE_KP_0:
            return K::Numpad0;
        case SDL_SCANCODE_KP_PERIOD:
            return K::Decimal;
        case SDL_SCANCODE_NONUSBACKSLASH:
            return K::OEM_102;
        case SDL_SCANCODE_F11:
            return K::F11;
        case SDL_SCANCODE_F12:
            return K::F12;
        case SDL_SCANCODE_F13:
            return K::F13;
        case SDL_SCANCODE_F14:
            return K::F14;
        case SDL_SCANCODE_F15:
            return K::F15;
        case SDL_SCANCODE_KP_ENTER:
            return K::NumpadEnter;
        case SDL_SCANCODE_RCTRL:
            return K::RightControl;
        case SDL_SCANCODE_KP_DIVIDE:
            return K::Divide;
        case SDL_SCANCODE_RALT:
            return K::RightAlt;
        case SDL_SCANCODE_PAUSE:
            return K::Pause;
        case SDL_SCANCODE_HOME:
            return K::Home;
        case SDL_SCANCODE_UP:
            return K::ArrowUp;
        case SDL_SCANCODE_PAGEUP:
            return K::PageUp;
        case SDL_SCANCODE_LEFT:
            return K::ArrowLeft;
        case SDL_SCANCODE_RIGHT:
            return K::ArrowRight;
        case SDL_SCANCODE_END:
            return K::End;
        case SDL_SCANCODE_DOWN:
            return K::ArrowDown;
        case SDL_SCANCODE_PAGEDOWN:
            return K::PageDown;
        case SDL_SCANCODE_INSERT:
            return K::Insert;
        case SDL_SCANCODE_DELETE:
            return K::Delete;
        case SDL_SCANCODE_LGUI:
            return K::LeftWindows;
        case SDL_SCANCODE_RGUI:
            return K::RightWindows;
        default:
            return std::nullopt;
        }
    }
};
