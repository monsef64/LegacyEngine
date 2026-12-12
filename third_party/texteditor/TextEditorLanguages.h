#pragma once
#include "languages/TextEditorLua.h"
#include "languages/TextEditorMarkup.h"
struct TextEditorLanguages {
    static void registerLanguages() {
        TextEditor::RegisterLanguage("Luau", TextEditorLua::getDefinition, {".luau", ".lua", ".ls"});
        TextEditor::RegisterLanguage("RML", TextEditorMarkup::rmlDefinition, {".rml"});
        TextEditor::RegisterLanguage("RCSS", TextEditorMarkup::rcssDefinition, {".rcss"});
    }
};
