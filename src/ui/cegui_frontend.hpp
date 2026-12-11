#pragma once

#include <SDL3/SDL.h>
#include <memory>
#include <string>
#include <vector>

// Runtime-selectable CEGUI command/menu frontend. Existing editor panels and
// keyboard shortcuts remain shared with ImGui; CEGUI owns the menu bar and
// toolbar while all authoring tools retain their established behaviour.
class CeguiFrontend {
public:
    enum class Action {
        OpenProject,
        OpenRecentProject,
        SaveProject,
        SaveProjectAs,
        NewLevel,
        SaveLevel,
        ExportGame,
        Quit,
        Undo,
        Redo,
        Duplicate,
        Copy,
        Paste,
        Parent,
        Play,
        Pause,
        Stop,
        ToggleSeparateGame,
        ToggleGameFullscreen,
        CreateObject,
        ToggleMainPanel,
        ToggleAnimation,
        ToggleAnimator,
        ToggleLighting,
        ToggleOcclusion,
        ToggleNavigation,
        ResetLayout,
        BackupProject,
        FixProject,
        InputSettings,
        Tags,
        Layers,
        DiscordSettings,
        RenderingSettings,
        ScriptEditor,
        EditorSettings,
        ShowFPS,
        ShowProfiler,
        ShowGameColliders,
        Documentation,
        ScriptReference,
        GitHub,
        About,
        ReturnToImGui,
    };

    struct Command {
        Action action{};
        int value{};
    };
    struct HeaderMetrics {
        float toolbarTop{};
        float bottom{};
    };

    CeguiFrontend();
    ~CeguiFrontend();
    CeguiFrontend(const CeguiFrontend&) = delete;
    CeguiFrontend& operator=(const CeguiFrontend&) = delete;

    bool setActive(bool active, SDL_Window* window);
    bool active() const;
    bool initialized() const;
    const std::string& error() const;
    HeaderMetrics headerMetrics(float logicalWindowHeight) const;

    // Consume pointer events only when a CEGUI descendant owns the pointer.
    // Key/character events are also injected for menu navigation, then left for
    // ImGui's shared editor panels and global shortcuts.
    bool processEvent(const SDL_Event& event, SDL_Window* window);
    void setRecentProjects(const std::vector<std::string>& paths);
    void setPlaybackState(bool playing, bool paused, bool separateGame,
                          bool hasGameWindow, bool gameFullscreen);
    void update(float deltaSeconds, int pixelWidth, int pixelHeight);
    void render();
    std::vector<Command> takeActions();
    void shutdown();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
