#pragma once
#include "languages/TextEditorLua.h"
struct TextEditorLanguages { static void registerLanguages() { TextEditor::RegisterLanguage("Luau", TextEditorLua::getDefinition, {".luau", ".lua", ".ls"}); } };
