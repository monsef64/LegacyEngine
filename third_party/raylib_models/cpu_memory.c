// LegacyEngine integration: loader-local allocation ledger and C-only OOM escape.
// The C++ owner calls upstream unload routines first. Any partial allocations
// left by a rejected/failed load are reclaimed when the import scope ends.
#include "cpu_support.h"
#include <setjmp.h>
#if defined(_MSC_VER)
#define MODEL_TLS __declspec(thread)
#else
#define MODEL_TLS _Thread_local
#endif
typedef union Allocation Allocation;
union Allocation {
    max_align_t alignment;
    struct {
        Allocation *previous, *next;
        size_t size;
    } value;
};
static MODEL_TLS Allocation* allocations;
static MODEL_TLS jmp_buf failure;
static MODEL_TLS int loading;
static void failAllocation(void) {
    LegacyModelError("Raylib model loader allocation failed or size overflowed");
    if (loading) {
        longjmp(failure, 1);
    }
}
void LegacyBeginModelMemory(void) {
    allocations = NULL;
}
void LegacyEndModelMemory(void) {
    while (allocations) {
        LegacyModelFree(allocations + 1);
    }
}
void* LegacyModelAlloc(size_t bytes) {
    if (bytes > SIZE_MAX - sizeof(Allocation)) {
        failAllocation();
        return NULL;
    }
    Allocation* entry = malloc(sizeof(Allocation) + (bytes ? bytes : 1));
    if (!entry) {
        failAllocation();
        return NULL;
    }
    entry->value.previous = NULL;
    entry->value.next = allocations;
    entry->value.size = bytes;
    if (allocations) {
        allocations->value.previous = entry;
    }
    allocations = entry;
    return entry + 1;
}
void* LegacyModelCalloc(size_t count, size_t bytes) {
    if (bytes && count > SIZE_MAX / bytes) {
        failAllocation();
        return NULL;
    }
    size_t size = count * bytes;
    void* result = LegacyModelAlloc(size);
    if (result) {
        memset(result, 0, size);
    }
    return result;
}
void LegacyModelFree(void* pointer) {
    if (!pointer) {
        return;
    }
    Allocation* entry = ((Allocation*)pointer) - 1;
    if (entry->value.previous) {
        entry->value.previous->value.next = entry->value.next;
    } else {
        allocations = entry->value.next;
    }
    if (entry->value.next) {
        entry->value.next->value.previous = entry->value.previous;
    }
    free(entry);
}
void* LegacyModelRealloc(void* pointer, size_t bytes) {
    if (!pointer) {
        return LegacyModelAlloc(bytes);
    }
    if (!bytes) {
        LegacyModelFree(pointer);
        return NULL;
    }
    Allocation* entry = ((Allocation*)pointer) - 1;
    void* result = LegacyModelAlloc(bytes);
    if (result) {
        memcpy(result, pointer, entry->value.size < bytes ? entry->value.size : bytes);
        LegacyModelFree(pointer);
    }
    return result;
}
Model LegacyLoadModel(const char* path) {
    if (setjmp(failure)) {
        loading = 0;
        return (Model){0};
    }
    loading = 1;
    Model result = LoadModel(path);
    loading = 0;
    return result;
}
ModelAnimation* LegacyLoadAnimations(const char* path, int* count) {
    *count = 0;
    if (setjmp(failure)) {
        loading = 0;
        *count = 0;
        return NULL;
    }
    loading = 1;
    ModelAnimation* result = LoadModelAnimations(path, count);
    loading = 0;
    return result;
}
Material LoadMaterialDefault(void) {
    Material result = {0};
    result.maps = RL_CALLOC(12, sizeof(MaterialMap));
    result.maps[MATERIAL_MAP_ALBEDO].color = (Color){255, 255, 255, 255};
    result.maps[MATERIAL_MAP_METALNESS].color = (Color){255, 255, 255, 255};
    return result;
}

void LegacyModelGeometryCheck(size_t vertices, size_t indices) {
    if (vertices > 1500000 - 4 || indices > 1500000 - 6) {
        LegacyModelError("VOX model exceeds generated geometry count limit");
        if (loading) {
            longjmp(failure, 1);
        }
    }
}
