#pragma once

#include <cctype>
#include <string>

// Project-relative resource path used by RmlUi documents and stylesheets.
inline bool uiAssetPathValid(const std::string& path) {
    if (path.empty()) {
        return true;
    }
    if (path.size() > 512 || path.find('\0') != std::string::npos || path.front() == '/' ||
        path.find('\\') != std::string::npos || path.find(':') != std::string::npos) {
        return false;
    }
    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find('/', start);
        const auto part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return true;
}

inline bool canvasAssetPathValid(const std::string& path, const std::string& expectedExtension) {
    if (path.empty()) {
        return true;
    }
    if (!uiAssetPathValid(path)) {
        return false;
    }
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos) {
        return false;
    }
    std::string extension = path.substr(dot);
    for (char& c : extension) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return extension == expectedExtension;
}

// A screen-space RmlUi document assigned to an entity. The optional stylesheet
// is applied after the document's own head styles so it can override them.
struct Canvas {
    bool enabled = true;
    std::string rml;
    std::string rcss;
};
