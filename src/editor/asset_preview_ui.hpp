#pragma once
#include <string>

// Consumed by the editor only after an explicit double-click or Open viewer action.
// Browsing, selection and hovering never schedule rendering or thumbnail work.
inline std::string assetViewerRequest;
