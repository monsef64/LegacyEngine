// Registered after Vector3 and component services. Shared by compiler and runtime.
void bindInput() {
    using B = ComponentBindings;
    checked(engine->SetDefaultNamespace("Input"));
    const char* devices[]{"Key", "MouseButton", "GamepadButton"};
    const char* phases[]{"Pressed", "Down", "Released"};
    for (int device = 0; device < 3; ++device) {
        for (int phase = 0; phase < 3; ++phase) {
            const auto function = std::string("bool is") + devices[device] + phases[phase];
            for (bool named : {false, true}) {
                components.global(
                    function + (named ? "(const string &in name)" : "(int code)"),
                    [this, device, phase, named](asIScriptGeneric* g) {
                        const auto name = named ? B::read<std::string>(g) : std::string{};
                        const auto code = named ? -1 : B::read<int>(g);
                        B::result(g,
                                  services.inputButton && (named || code >= 0) &&
                                      name.size() <= 128 &&
                                      services.inputButton(device, code, name, phase));
                    });
            }
        }
    }
    const char* vectors[]{"getMousePosition", "getMouseDelta", "getMouseWheelDelta"};
    for (int kind = 0; kind < 3; ++kind) {
        components.global(
            std::string("Vector3 ") + vectors[kind] + "()", [this, kind](asIScriptGeneric* g) {
                B::result(g, services.inputVector ? services.inputVector(kind) : Vec3{});
            });
    }
    components.global(
        "float getInputAxis(const string &in negativeButton, const string &in positiveButton)",
        [this](asIScriptGeneric* g) {
            auto a = B::read<std::string>(g), b = B::read<std::string>(g, 1);
            B::result(g,
                      a.size() <= 128 && b.size() <= 128 && inputQuery
                          ? float(inputQuery(b, 1)) - float(inputQuery(a, 1))
                          : 0.f);
        });
    components.global(
        "Vector3 getInputVector(const string &in leftButton, const string &in rightButton, const string &in downButton, const string &in upButton)",
        [this](asIScriptGeneric* g) {
            Vec3 v{};
            bool valid = true;
            std::string names[4];
            for (int i = 0; i < 4; ++i) {
                names[i] = B::read<std::string>(g, i);
                valid &= names[i].size() <= 128;
            }
            if (inputQuery && valid) {
                v = {float(inputQuery(names[1], 1)) - float(inputQuery(names[0], 1)),
                     float(inputQuery(names[3], 1)) - float(inputQuery(names[2], 1)),
                     0};
                const float length = std::sqrt(dot(v, v));
                if (length > 1) {
                    v = v * (1 / length);
                }
            }
            B::result(g, v);
        });
    for (bool named : {false, true}) {
        components.global(named ? "float getGamepadAxis(const string &in name)"
                                : "float getGamepadAxis(int axis)",
                          [this, named](asIScriptGeneric* g) {
                              const auto name = named ? B::read<std::string>(g) : std::string{};
                              const auto code = named ? -1 : B::read<int>(g);
                              B::result(g,
                                        services.inputPadAxis && (named || code >= 0) &&
                                                name.size() <= 128
                                            ? services.inputPadAxis(code, name)
                                            : 0.f);
                          });
    }
    components.global(
        "Vector3 getGamepadStick(const string &in stick = \"left\")", [this](asIScriptGeneric* g) {
            auto stick = B::read<std::string>(g);
            std::transform(stick.begin(), stick.end(), stick.begin(), [](unsigned char c) {
                return char(std::tolower(c));
            });
            B::result(g,
                      services.inputVector && (stick == "left" || stick == "right")
                          ? services.inputVector(stick == "right" ? 4 : 3)
                          : Vec3{});
        });
    const char* cursors[]{"hideCursor", "showCursor", "isCursorVisible", "isCursorLocked"};
    for (int op = 0; op < 4; ++op) {
        components.global(std::string("bool ") + cursors[op] + "()",
                          [this, op](asIScriptGeneric* g) {
                              B::result(g, services.inputCursor && services.inputCursor(op));
                          });
    }
    components.global("bool lockCursor()",
                      [this](asIScriptGeneric* g) { B::result(g, mouseLock && mouseLock(true)); });
    components.global("bool unlockCursor()",
                      [this](asIScriptGeneric* g) { B::result(g, mouseLock && mouseLock(false)); });
    checked(engine->SetDefaultNamespace(""));
}
