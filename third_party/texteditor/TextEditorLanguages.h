#pragma once
#include "languages/TextEditorLua.h"
struct TextEditorLanguages { static void registerLanguages() { TextEditor::RegisterLanguage("Lua", TextEditorLua::getDefinition, {".luau", ".lua", ".ls"}); } };
