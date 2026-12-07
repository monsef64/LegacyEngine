// LegacyEngine CPU-only integration support, not part of upstream raylib.
#pragma once
#include "raylib.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
void* LegacyModelAlloc(size_t bytes);
void* LegacyModelCalloc(size_t count, size_t bytes);
void* LegacyModelRealloc(void* pointer, size_t bytes);
void LegacyModelFree(void* pointer);
void LegacyBeginModelMemory(void);
void LegacyEndModelMemory(void);
Model LegacyLoadModel(const char* path);
ModelAnimation* LegacyLoadAnimations(const char* path, int* count);
void LegacyModelError(const char* message);
void LegacyModelLog(int level, const char* format, ...);
FILE* LegacyOpenModelFile(const char* path);
void LegacyCloseModelFile(FILE* file);
void LegacyMaterialMetadata(unsigned int index,
                            const char* name,
                            int transparent,
                            float normalStrength);
void LegacyAnimationMetadata(unsigned int index, const char* name, float duration);
void LegacyModelGeometryCheck(size_t vertices, size_t indices);
Image LegacyLoadImageURI(const char* base, const char* uri);
Matrix LegacyPoseMatrix(Transform pose);
Transform LegacyLocalPose(Transform pose, Transform parent);
Matrix LegacyInversePose(Transform pose);
#ifdef __cplusplus
}
#endif
#undef RL_MALLOC
#undef RL_CALLOC
#undef RL_REALLOC
#undef RL_FREE
#define RL_MALLOC LegacyModelAlloc
#define RL_CALLOC LegacyModelCalloc
#define RL_REALLOC LegacyModelRealloc
#define RL_FREE LegacyModelFree
#define TRACELOG LegacyModelLog
