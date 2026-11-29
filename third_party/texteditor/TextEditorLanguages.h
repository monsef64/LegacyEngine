#pragma once
#include "languages/TextEditorAngelScript.h"
struct TextEditorLanguages { static void registerLanguages() { TextEditor::RegisterLanguage("AngelScript", TextEditorAngelScript::getDefinition, {".as"}); } };
