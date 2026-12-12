#pragma once

#include "TextEditorC.h"

// Compact syntax definitions for the RmlUi markup and RCSS text assets.
struct TextEditorMarkup {
    static const TextEditor::Language* rmlDefinition() {
        static bool initialized = false;
        static TextEditor::Language language;
        if (!initialized) {
            language.name = "RML";
            language.caseSensitive = false;
            language.commentStart = "<!--";
            language.commentEnd = "-->";
            language.hasSingleQuotedStrings = true;
            language.hasDoubleQuotedStrings = true;
            language.stringEscape = '\\';
            language.isPunctuation = TextEditorC::isPunctuation;
            language.getIdentifier = TextEditorC::getIdentifier;
            language.getNumber = TextEditorC::getNumber;
            for (const char* word : {"rml", "head", "body", "title", "div", "span", "p",
                                     "button", "input", "textarea", "select", "option", "img",
                                     "link", "style", "script", "label", "progress", "h1", "h2",
                                     "h3", "ul", "ol", "li", "table", "tr", "td"}) {
                language.keywords.insert(word);
            }
            for (const char* word : {"id", "class", "type", "href", "src", "value", "style",
                                     "name", "disabled", "checked", "selected", "max", "min",
                                     "step", "placeholder", "title", "width", "height"}) {
                language.identifiers.insert(word);
            }
            initialized = true;
        }
        return &language;
    }

    static const TextEditor::Language* rcssDefinition() {
        static bool initialized = false;
        static TextEditor::Language language;
        if (!initialized) {
            language.name = "RCSS";
            language.caseSensitive = false;
            language.commentStart = "/*";
            language.commentEnd = "*/";
            language.hasSingleQuotedStrings = true;
            language.hasDoubleQuotedStrings = true;
            language.stringEscape = '\\';
            language.isPunctuation = TextEditorC::isPunctuation;
            language.getIdentifier = TextEditorC::getIdentifier;
            language.getNumber = TextEditorC::getNumber;
            for (const char* word : {"important", "inherit", "initial", "none", "auto", "block",
                                     "inline", "inline-block", "absolute", "relative", "fixed",
                                     "visible", "hidden", "transparent", "center", "left", "right",
                                     "top", "bottom", "cover", "contain", "repeat", "nowrap",
                                     "bold", "normal", "italic", "solid", "pointer", "default"}) {
                language.keywords.insert(word);
            }
            for (const char* word : {"color", "background", "background-color", "background-image",
                                     "position", "display", "width", "height", "left", "right",
                                     "top", "bottom", "margin", "padding", "border", "font-size",
                                     "font-family", "font-weight", "text-align", "vertical-align",
                                     "opacity", "overflow", "pointer-events", "z-index", "cursor",
                                     "border-radius", "box-sizing", "line-height"}) {
                language.declarations.insert(word);
            }
            initialized = true;
        }
        return &language;
    }
};
