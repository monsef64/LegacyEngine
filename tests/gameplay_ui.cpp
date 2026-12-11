#include "editor/editor_history.hpp"
#include "input/input.hpp"
#include "project/project_io.hpp"
#include "scripting/luau_vm.hpp"
#include "ui/gameplay_ui_renderer.hpp"
#include <cassert>

int main() {
    InputState inputState;
    inputState.keys[SDL_SCANCODE_SPACE] = true;
    inputState.pressed[SDL_SCANCODE_SPACE] = true;
    inputState.pendingKeyPressed[SDL_SCANCODE_SPACE] = true;
    inputState.suppressKeyboardKey(SDL_SCANCODE_SPACE);
    assert(!inputState.keys[SDL_SCANCODE_SPACE]);
    assert(!inputState.pressed[SDL_SCANCODE_SPACE]);
    assert(inputState.released[SDL_SCANCODE_SPACE]);
    assert(inputState.pendingKeyReleased[SDL_SCANCODE_SPACE]);
    assert(!inputState.pendingKeyPressed[SDL_SCANCODE_SPACE]);
    assert(inputState.suppressedKeys[SDL_SCANCODE_SPACE]);
    inputState.clear();
    assert(!inputState.suppressedKeys[SDL_SCANCODE_SPACE]);

    const ProjectIO::Meshes meshes{MeshHandle{1},
                                  MeshHandle{2},
                                  MeshHandle{3},
                                  MeshHandle{4},
                                  MeshHandle{5},
                                  MeshHandle{6}};
    World world;
    const Entity canvasEntity = world.create();
    world.add(canvasEntity, ObjectName{"HUD"});
    GameplayUI canvas;
    canvas.width = 1920;
    canvas.height = 1080;
    canvas.editor2D = true;
    GameplayUIElement button;
    button.id = 17;
    button.type = GameplayUIType::Button;
    button.anchor = GameplayUIAnchor::RightMiddle;
    button.name = "Play";
    button.text = "Start game";
    button.imagePath = "UI/Play button.png";
    button.x = -24;
    button.y = 12;
    button.width = 280;
    button.height = 64;
    button.color = {.12f, .28f, .62f, .9f};
    button.textColor = {1, .9f, .7f, 1};
    button.clickEvent = "menu.play";
    button.changeEvent.clear();
    canvas.elements.push_back(button);
    GameplayUIElement slider;
    slider.id = 18;
    slider.type = GameplayUIType::Slider;
    slider.name = "Volume";
    slider.text = "Music";
    slider.minimum = 0;
    slider.maximum = 1;
    slider.value = .72f;
    canvas.elements.push_back(slider);
    world.add(canvasEntity, canvas);

    const auto encoded = ProjectIO::encode(world, "", OrbitCamera{}, meshes);
    ProjectIO::Loaded loaded;
    ProjectIO::decode(encoded, loaded, meshes);
    const auto* roundTrip = loaded.world.tryGet<GameplayUI>(canvasEntity);
    assert(roundTrip && roundTrip->width == 1920 && roundTrip->height == 1080);
    assert(roundTrip->editor2D && roundTrip->elements.size() == 2);
    assert(roundTrip->elements[0].anchor == GameplayUIAnchor::RightMiddle);
    assert(roundTrip->elements[0].imagePath == "UI/Play button.png");
    assert(roundTrip->elements[0].clickEvent == "menu.play");
    assert(roundTrip->elements[1].value == .72f);

    const auto json = parseJson(encoded);
    assert(json.at("version") == 37);
    assert(gameplayUIImagePathValid("UI/Play button.png"));
    assert(!gameplayUIImagePathValid("../outside.png"));
    assert(!gameplayUIImagePathValid("UI\\absolute.png"));
    assert(json.at("objects")[0].at("components").contains("GameplayUI"));
    const auto imagePath = world.get<GameplayUI>(canvasEntity).elements[0].imagePath;
    world.get<GameplayUI>(canvasEntity).elements[0].imagePath.clear();
    const auto withoutImage = parseJson(ProjectIO::encode(world, "", OrbitCamera{}, meshes));
    world.get<GameplayUI>(canvasEntity).elements[0].imagePath = imagePath;
    assert(withoutImage.at("version") != 37);
    assert(!withoutImage.at("objects")[0].at("components")["GameplayUI"]["elements"][0]
                .contains("image"));
    auto malformed = json;
    malformed["objects"][0]["components"]["GameplayUI"]["elements"][0]["anchor"] = 99;
    bool rejected = false;
    try {
        ProjectIO::Loaded invalid;
        ProjectIO::decode(malformed.dump(), invalid, meshes);
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);
    malformed["objects"][0]["components"]["GameplayUI"]["elements"][0]["anchor"] = 1.5;
    rejected = false;
    try {
        ProjectIO::Loaded invalid;
        ProjectIO::decode(malformed.dump(), invalid, meshes);
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);
    malformed = json;
    malformed["objects"][0]["components"]["GameplayUI"]["elements"][0]["image"] =
        "../outside.png";
    rejected = false;
    try {
        ProjectIO::Loaded invalid;
        ProjectIO::decode(malformed.dump(), invalid, meshes);
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);

    EditorHistory history(world);
    world.get<GameplayUI>(canvasEntity).elements[0].text = "Changed";
    history.observe(world, canvasEntity, false);
    Entity selection{};
    assert(history.canUndo() && history.undo(world, selection));
    assert(world.get<GameplayUI>(canvasEntity).elements[0].text == "Start game");
    assert(history.canRedo() && history.redo(world, selection));
    assert(world.get<GameplayUI>(canvasEntity).elements[0].text == "Changed");
    world.get<GameplayUI>(canvasEntity).elements[0].imagePath = "UI/Changed.png";
    history.observe(world, canvasEntity, false);
    assert(history.canUndo() && history.undo(world, selection));
    assert(world.get<GameplayUI>(canvasEntity).elements[0].imagePath == "UI/Play button.png");
    assert(history.canRedo() && history.redo(world, selection));
    assert(world.get<GameplayUI>(canvasEntity).elements[0].imagePath == "UI/Changed.png");

    const auto rect = GameplayUIRuntime::rect(
        world.get<GameplayUI>(canvasEntity), world.get<GameplayUI>(canvasEntity).elements[0], 960, 540);
    assert(rect.x < 960 && rect.y >= 260);

    World interactionWorld;
    const Entity interactionEntity = interactionWorld.create();
    GameplayUI interactionCanvas;
    interactionCanvas.width = 400;
    interactionCanvas.height = 200;
    GameplayUIElement interactiveButton;
    interactiveButton.id = 42;
    interactiveButton.type = GameplayUIType::Button;
    interactiveButton.name = "Play";
    interactiveButton.text = "Play";
    interactiveButton.x = 10;
    interactiveButton.y = 10;
    interactiveButton.width = 100;
    interactiveButton.height = 50;
    interactiveButton.clickEvent = "test.button.clicked";
    interactiveButton.enterEvent = "test.button.entered";
    interactiveButton.leaveEvent = "test.button.left";
    interactionCanvas.elements.push_back(interactiveButton);
    GameplayUIElement interactiveSlider;
    interactiveSlider.id = 43;
    interactiveSlider.type = GameplayUIType::Slider;
    interactiveSlider.name = "Volume";
    interactiveSlider.text = "Volume";
    interactiveSlider.x = 140;
    interactiveSlider.y = 10;
    interactiveSlider.width = 120;
    interactiveSlider.height = 60;
    interactiveSlider.minimum = 0;
    interactiveSlider.maximum = 100;
    interactiveSlider.value = 0;
    interactiveSlider.clickEvent = "test.slider.clicked";
    interactiveSlider.changeEvent = "test.slider.changed";
    interactionCanvas.elements.push_back(interactiveSlider);
    GameplayUIElement interactiveCheckbox;
    interactiveCheckbox.id = 44;
    interactiveCheckbox.type = GameplayUIType::Checkbox;
    interactiveCheckbox.name = "Music";
    interactiveCheckbox.text = "Music";
    interactiveCheckbox.x = 280;
    interactiveCheckbox.y = 10;
    interactiveCheckbox.width = 100;
    interactiveCheckbox.height = 60;
    interactiveCheckbox.checked = false;
    interactiveCheckbox.clickEvent = "test.checkbox.clicked";
    interactiveCheckbox.changeEvent = "test.checkbox.changed";
    interactionCanvas.elements.push_back(interactiveCheckbox);
    interactionWorld.add(interactionEntity, interactionCanvas);

    LuauVM::clearEvents();
    {
        LuauVM listener;
        assert(listener.execute(R"(
            buttonEntered = 0
            buttonLeft = 0
            clickedId = 0
            clickedName = ""
            sliderChanged = -1
            sliderClicked = -1
            checkboxChanged = false
            checkboxClicked = false
            on("test.button.entered", function(id, name)
                buttonEntered = buttonEntered + 1
                enteredId = id
                enteredName = name
            end)
            on("test.button.left", function() buttonLeft = buttonLeft + 1 end)
            on("test.button.clicked", function(id, name)
                clickedId = id
                clickedName = name
            end)
            on("test.slider.changed", function(id, name, value) sliderChanged = value end)
            on("test.slider.clicked", function(id, name, value) sliderClicked = value end)
            on("test.checkbox.changed", function(id, name, value) checkboxChanged = value end)
            on("test.checkbox.clicked", function(id, name, value) checkboxClicked = value end)
        )", "Gameplay UI events"));
        GameplayUIRuntime runtime;
        auto draw = [&](float x,
                        float y,
                        bool inputEnabled = true,
                        bool mouseDown = false,
                        bool mousePressed = false,
                        bool mouseReleased = false) {
            runtime.processInput(interactionWorld,
                                 400,
                                 200,
                                 x,
                                 y,
                                 inputEnabled,
                                 mouseDown,
                                 mousePressed,
                                 mouseReleased,
                                 true);
        };

        draw(20, 20);
        LuauVM::dispatchEvents();
        assert(listener.execute(
            "assert(buttonEntered == 1 and enteredId == 42 and enteredName == 'Play')"));
        assert(runtime.capturesPointer(interactionWorld, 20, 20, 400, 200, true));
        draw(20, 20, true, true, true, false);
        assert(runtime.capturesPointer(interactionWorld, 350, 150, 400, 200, true));
        draw(350, 150, true, false, false, true);
        LuauVM::dispatchEvents();
        assert(listener.execute("assert(buttonLeft == 1 and clickedId == 0)"));
        draw(20, 20);
        draw(20, 20, true, true, true, false);
        draw(20, 20, true, false, false, true);
        LuauVM::dispatchEvents();
        assert(listener.execute(
            "assert(buttonEntered == 2 and buttonLeft == 1 and clickedId == 42 and clickedName == 'Play')"));
        draw(20, 20, false);
        LuauVM::dispatchEvents();
        assert(listener.execute("assert(buttonLeft == 2)"));
        draw(20, 20);
        LuauVM::dispatchEvents();
        assert(listener.execute("assert(buttonEntered == 3)"));

        draw(200, 30, true, true, true, false);
        LuauVM::dispatchEvents();
        assert(listener.execute("assert(math.abs(sliderChanged - 50) < 0.01)"));
        draw(200, 30, true, false, false, true);
        LuauVM::dispatchEvents();
        assert(listener.execute("assert(math.abs(sliderClicked - 50) < 0.01)"));

        draw(300, 30, true, true, true, false);
        draw(300, 30, true, false, false, true);
        LuauVM::dispatchEvents();
        assert(listener.execute("assert(checkboxChanged and checkboxClicked)"));
    }
    LuauVM::clearEvents();
}
