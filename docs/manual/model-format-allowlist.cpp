// Display-free manual probe; link with section GC to exercise actual entry guards
// without invoking Assimp or touching model files.
#include "models/model_import.hpp"
#include <iostream>
int main() {
    const char* accepted[]{
        "a.obj", "a.glb", "a.gltf", "A.OBJ", "A.GLB", "A.GLTF", "a.fbx", "A.FBX"};
    const char* rejected[]{"a.mdl", "a.MDL", "a.md2", "a.blend", "a.mesh"};
    for (const auto* path : accepted) {
        if (!importableModel(path)) {
            return 1;
        }
    }
    for (const auto* path : rejected) {
        if (importableModel(path)) {
            return 1;
        }
    }
    std::cout << "Model source formats=" << modelImportExtensions()
              << "; accepted 8/8, rejected 5/5\n";
}
