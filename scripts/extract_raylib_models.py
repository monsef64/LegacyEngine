#!/usr/bin/env python3
"""Regenerate the explicitly altered, CPU-only rmodels subset. No compiler required."""
from pathlib import Path
import re
root = Path(__file__).resolve().parents[1] / 'third_party/raylib_models'
s = (root / 'rmodels.upstream.c').read_text()
# Ignore braces in comments and literals without changing source offsets.
masked = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', lambda m:' ' * len(m[0]), s, flags=re.S)
def function(name):
    pattern = r'^(?:static )?(?:ModelAnimation \*|unsigned char \*|BoneInfo \*|cgltf_result |Image |Model |void |bool )' + name + r'\([^;{}]*?\)\s*\{'
    matches=list(re.finditer(pattern, masked, re.M))
    if len(matches)!=1: raise ValueError((name,len(matches)))
    m=matches[0]; depth=1; end=m.end()
    while depth:
        depth += (masked[end]=='{') - (masked[end]=='}'); end+=1
    return s[m.start():end]+'\n'
names = ['LoadModel','UnloadModel','UnloadMesh','LoadModelAnimations','UnloadModelAnimations',
'BuildPoseFromParentJoints','LoadOBJ','LoadFileGLTFCallback','ReleaseFileGLTFCallback',
'LoadImageFromCgltfImage','LoadBoneInfoGLTF','LoadGLTF','GetPoseAtTimeGLTF',
'LoadModelAnimationsGLTF','LoadVOX','m3d_loaderhook','m3d_freehook','LoadM3D','LoadModelAnimationsM3D']
f={n:function(n) for n in names}
f['LoadModel']=f['LoadModel'].replace('for (int i = 0; i < model.meshCount; i++) UploadMesh(&model.meshes[i], false);','/* CPU import: LegacyEngine owns all GPU uploads. */')
f['UnloadMesh']=re.sub(r'    rlUnloadVertexArray\(mesh.vaoId\);\n','',f['UnloadMesh'])
f['UnloadMesh']=re.sub(r'    if \(mesh.vboId != NULL\) for .*?\n','',f['UnloadMesh'])
f['LoadOBJ']=re.sub(r'    char currentDir\[.*?\n\n', '', f['LoadOBJ'], count=1, flags=re.S)
f['LoadOBJ']=re.sub(r'    if \(CHDIR\(currentDir\).*?\n    \}', '', f['LoadOBJ'], flags=re.S)
f['LoadOBJ']=f['LoadOBJ'].replace('rlGetTextureIdDefault()', '0')
f['LoadOBJ']=f['LoadOBJ'].replace('''        return model;
    }

    UnloadFileText''','''        tinyobj_attrib_free(&objAttributes);
        tinyobj_shapes_free(objShapes, objShapeCount);
        tinyobj_materials_free(mats, matCount);
        UnloadFileText(fileText);
        return model;
    }

    UnloadFileText''')
# Keep source material labels and glTF transparency/normal strength in the adapter.
f['LoadOBJ']=f['LoadOBJ'].replace('model.materials[m] = LoadMaterialDefault();', 'model.materials[m] = LoadMaterialDefault();\n            LegacyMaterialMetadata(m, mats ? mats[m].name : NULL, 0, 1.0f);')
f['LoadGLTF']=f['LoadGLTF'].replace('model.materials[j] = LoadMaterialDefault();', 'model.materials[j] = LoadMaterialDefault();\n            LegacyMaterialMetadata(j, data->materials[i].name, data->materials[i].alpha_mode != cgltf_alpha_mode_opaque, data->materials[i].normal_texture.scale);')
# Let the neutral mesh finisher generate missing OBJ normals, rather than
# upstream's placeholder up-vector making unlit geometry look incorrectly shaded.
f['LoadOBJ']=f['LoadOBJ'].replace('model.meshes[meshIndex].normals[localMeshVertexCount*3 + 1] = 1.0f;', 'model.meshes[meshIndex].normals[localMeshVertexCount*3 + 1] = 0.0f;')
# Mesh transforms are baked by raylib, so preserve front faces under reflection
# before the engine receives an identity mesh-node transform.
needle='                meshIndex++;'
at=f['LoadGLTF'].index(needle)
f['LoadGLTF']=f['LoadGLTF'][:at]+'''                if (MatrixDeterminant(worldMatrix) < 0.0f) {
                    Mesh *output = &model.meshes[meshIndex];
                    if (output->indices == NULL) {
                        output->indices = (unsigned int *)RL_CALLOC(output->triangleCount*3, sizeof(unsigned int));
                        for (int index=0; index<output->triangleCount*3; ++index) output->indices[index] = (unsigned int)index;
                    }
                    for (int t=0; t<output->triangleCount; ++t) {
                        unsigned int temp=output->indices[t*3+1]; output->indices[t*3+1]=output->indices[t*3+2]; output->indices[t*3+2]=temp;
                    }
                }
'''+f['LoadGLTF'][at:]
# Widen only destination mesh indices; source accessor formats stay unchanged.
f['LoadGLTF']=f['LoadGLTF'].replace('(unsigned short *)RL_CALLOC(attribute->count, sizeof(unsigned short))','(unsigned int *)RL_CALLOC(attribute->count, sizeof(unsigned int))')
f['LoadGLTF']=f['LoadGLTF'].replace('LOAD_ATTRIBUTE(attribute, 1, unsigned short, model.meshes[meshIndex].indices)', 'LOAD_ATTRIBUTE_CAST(attribute, 1, unsigned short, model.meshes[meshIndex].indices, unsigned int)')
f['LoadGLTF']=f['LoadGLTF'].replace('model.meshes[meshIndex].indices, unsigned short)', 'model.meshes[meshIndex].indices, unsigned int)')
f['LoadGLTF']=re.sub(r'\s*TRACELOG\(LOG_WARNING, "MODEL: \[%s\] Indices data converted from u32 to u16, possible loss of data", fileName\);','',f['LoadGLTF'])
# Validate loaded buffers before any attribute copies. Reject unsupported features
# explicitly rather than silently truncating skeletons, weights or geometry.
needle='''        if (result != cgltf_result_success) TRACELOG(LOG_INFO, "MODEL: [%s] Failed to load mesh/material buffers", fileName);'''
f['LoadGLTF']=f['LoadGLTF'].replace(needle,'''        if (result != cgltf_result_success || !LegacyValidateGLTF(data)) {
            LegacyModelError("Invalid or unsupported glTF model");
            cgltf_free(data); UnloadFileData(fileData); return model;
        }''')
f['LoadVOX']=f['LoadVOX'].replace('(unsigned short *)RL_CALLOC(voxarray.indices.used, sizeof(unsigned short))','(unsigned int *)RL_CALLOC(voxarray.indices.used, sizeof(unsigned int))').replace('memcpy(pmesh->indices, pindices, voxarray.indices.used*sizeof(unsigned short));','for (int index = 0; index < voxarray.indices.used; ++index) pmesh->indices[index] = pindices[index];')
# Keep animation poses LOCAL for LegacyEngine; no upstream parent-order assumptions.
f['LoadModelAnimationsGLTF']=f['LoadModelAnimationsGLTF'].replace('BuildPoseFromParentJoints(bones, animations[a].boneCount, animations[a].keyframePoses[j]);','/* Adapter consumes local poses, including intermediate-node offsets. */')
f['LoadModelAnimationsGLTF']=f['LoadModelAnimationsGLTF'].replace('''        *animCount = 0;
        return NULL;''','''        *animCount = 0;
        cgltf_free(data);
        UnloadFileData(fileData);
        return NULL;''',1)
# M3D output is converted from global to local by the C++ bridge.
# Fix upstream embedded-image stride assumption and null MIME access.
f['LoadImageFromCgltfImage']=f['LoadImageFromCgltfImage'].replace('int stride = (int)cgltfImage->buffer_view->stride? (int)cgltfImage->buffer_view->stride : 1;', 'int stride = 1; // Encoded image bytes are contiguous, not vertex records.')
f['LoadImageFromCgltfImage']=f['LoadImageFromCgltfImage'].replace('else if ((cgltfImage->buffer_view != NULL)', 'else if ((cgltfImage->mime_type != NULL) && (cgltfImage->buffer_view != NULL)')
# Preserve full clip labels and real durations outside raylib's fixed-size names.
f['LoadModelAnimationsGLTF']=f['LoadModelAnimationsGLTF'].replace('animations[a].keyframeCount = (int)(animDuration*GLTF_FRAMERATE) + 1;', 'LegacyAnimationMetadata(a, animData.name, animDuration);\n                animations[a].keyframeCount = (int)ceilf(animDuration*GLTF_FRAMERATE) + 1;')
f['LoadModelAnimationsGLTF']=f['LoadModelAnimationsGLTF'].replace('float time = (float)j / GLTF_FRAMERATE;', 'float time = fminf((float)j / GLTF_FRAMERATE, animDuration);')
# Validate again on the animation read: source files may have changed since model load.
needle='    if (result != cgltf_result_success) TRACELOG(LOG_INFO, "MODEL: [%s] Failed to load animation buffers", fileName);'
f['LoadModelAnimationsGLTF']=f['LoadModelAnimationsGLTF'].replace(needle, '    if (result != cgltf_result_success || !LegacyValidateGLTF(data)) { LegacyModelError("Invalid glTF animation buffers"); cgltf_free(data); UnloadFileData(fileData); return NULL; }')
# M3D bind data remains global, but sampled animation poses stay local.
start=f['LoadModelAnimationsM3D'].index('                        // Child bones are stored')
end=f['LoadModelAnimationsM3D'].index('                    }\n\n                    // Default transform',start)
f['LoadModelAnimationsM3D']=f['LoadModelAnimationsM3D'][:start]+f['LoadModelAnimationsM3D'][end:]
f['LoadModelAnimationsM3D']=f['LoadModelAnimationsM3D'].replace('animations[a].keyframeCount = m3d->action[a].durationmsec/M3D_ANIMDELAY;', 'LegacyAnimationMetadata(a, m3d->action[a].name, m3d->action[a].durationmsec/1000.0f);\n            animations[a].keyframeCount = (m3d->action[a].durationmsec + M3D_ANIMDELAY - 1)/M3D_ANIMDELAY + 1;')
f['LoadModelAnimationsM3D']=f['LoadModelAnimationsM3D'].replace('m3d_pose(m3d, a, i*M3D_ANIMDELAY)', 'm3d_pose(m3d, a, (unsigned int)(i*M3D_ANIMDELAY) > m3d->action[a].durationmsec ? m3d->action[a].durationmsec : (unsigned int)(i*M3D_ANIMDELAY))')
# Check format counts before copying to byte-sized bone IDs or allocating geometry.
for name in ['LoadM3D','LoadModelAnimationsM3D']:
    needle='        else TRACELOG('
    at=f[name].index(needle)
    at=f[name].index('\n',at)+1
    f[name]=f[name][:at]+'''        if (!LegacyValidateM3D(m3d)) {
            LegacyModelError("Raylib M3D model exceeds supported geometry/skeleton counts");
            m3d_free(m3d); UnloadFileData(fileData); return '''+('model;' if name=='LoadM3D' else 'NULL;')+'''
        }
        for (unsigned int a = 0; a < m3d->numaction; ++a) {
            if (!m3d->action[a].durationmsec || m3d->action[a].durationmsec > 86400000) {
                LegacyModelError("Invalid M3D animation duration");
                m3d_free(m3d); UnloadFileData(fileData); return '''+('model;' if name=='LoadM3D' else 'NULL;')+'''
            }
        }
'''+f[name][at:]
# Widen VOX indices, retain one CPU mesh and let the engine cooker split it.
f['LoadVOX']=f['LoadVOX'].replace('unsigned short *pindices', 'unsigned int *pindices').replace('meshescount = 1 + (nbvertices/65536);','meshescount = 1;').replace('int verticesMax = 65532;', 'int verticesMax = nbvertices;')
f['LoadVOX']=f['LoadVOX'].replace('    int ret = Vox_LoadFromMemory', '''    static const unsigned int defaultPalette[256] = {
#include "../../src/models/vox_palette.inc"
    };
    for (int p = 0; p < 256; ++p) {
        unsigned int c = defaultPalette[p];
        voxarray.palette[p] = (VoxColor){(unsigned char)c, (unsigned char)(c >> 8), (unsigned char)(c >> 16), (unsigned char)(c >> 24)};
    }
    int ret = Vox_LoadFromMemory''')
f['GetPoseAtTimeGLTF']=f['GetPoseAtTimeGLTF'].replace('    // Input and output should have the same count', '''    float lastTime = 0;
    if (!input->count || !cgltf_accessor_read_float(input, input->count-1, &lastTime, 1)) return false;
    if (input->count == 1 || time >= lastTime) {
        size_t key = input->count-1;
        if (interpolationType == cgltf_interpolation_type_cubic_spline) key = key*3+1;
        return cgltf_accessor_read_float(output, key, (float *)data, cgltf_num_components(output->type));
    }
    // Input and output should have the same count''')
f['GetPoseAtTimeGLTF']=f['GetPoseAtTimeGLTF'].replace('*r = Vector3CubicHermite(v1, tangent1, v2, tangent2, t);', '*r = Vector3CubicHermite(v1, Vector3Scale(tangent1, duration), v2, Vector3Scale(tangent2, duration), t);')
f['LoadImageFromCgltfImage']=f['LoadImageFromCgltfImage'].replace('LoadImage(TextFormat("%s/%s", texPath, cgltfImage->uri))', 'LegacyLoadImageURI(texPath, cgltfImage->uri)')
# Respect matrix-authored non-joint offsets instead of silently reading default TRS.
f['LoadModelAnimationsGLTF']=f['LoadModelAnimationsGLTF'].replace('Matrix nodeTransform = MatrixMultiply(MatrixMultiply(nodeScale, nodeRotation), nodeTranslation);', '''Matrix nodeTransform = MatrixMultiply(MatrixMultiply(nodeScale, nodeRotation), nodeTranslation);
                    if (n->has_matrix) {
                        cgltf_float local[16]; cgltf_node_transform_local(n, local);
                        nodeTransform = (Matrix){local[0],local[4],local[8],local[12],local[1],local[5],local[9],local[13],local[2],local[6],local[10],local[14],local[3],local[7],local[11],local[15]};
                    }''')
f['GetPoseAtTimeGLTF']=f['GetPoseAtTimeGLTF'].replace('Vector4 outTangent1 = {tmp[0], tmp[1], tmp[2], 0.0f};','Vector4 outTangent1 = {tmp[0], tmp[1], tmp[2], tmp[3]};').replace('Vector4 inTangent2 = {tmp[0], tmp[1], tmp[2], 0.0f};','Vector4 inTangent2 = {tmp[0], tmp[1], tmp[2], tmp[3]};')
pre = '''// ALTERED SOURCE: CPU-only extraction of raylib rmodels.c. See UPSTREAM.md.
// Generated by scripts/extract_raylib_models.py; do not edit this file directly.
'''+s[:s.index('#include "raylib.h"')]+'''
#include "cpu_support.h"
#define RAYMATH_STATIC_INLINE
#include "raymath.h"
#define SUPPORT_FILEFORMAT_OBJ 1
#define SUPPORT_FILEFORMAT_MTL 1
#define SUPPORT_FILEFORMAT_GLTF 1
#define SUPPORT_FILEFORMAT_M3D 1
#define SUPPORT_FILEFORMAT_VOX 1
#define SUPPORT_FILEFORMAT_IQM 0
#define MAX_MATERIAL_MAPS 12
#define GLTF_FRAMERATE 60.0f
#define M3D_ANIMDELAY 17
#define TINYOBJ_MALLOC RL_MALLOC
#define TINYOBJ_CALLOC RL_CALLOC
#define TINYOBJ_REALLOC RL_REALLOC
#define TINYOBJ_FREE RL_FREE
#define TINYOBJ_LOADER_C_IMPLEMENTATION
#include "external/tinyobj_loader_c.h"
#define CGLTF_MALLOC RL_MALLOC
#define CGLTF_FREE RL_FREE
#define CGLTF_IMPLEMENTATION
#include "external/cgltf.h"
#define VOX_MALLOC RL_MALLOC
#define VOX_CALLOC RL_CALLOC
#define VOX_REALLOC RL_REALLOC
#define VOX_FREE RL_FREE
#define VOX_CHECK_MESH_GROWTH(vertices, indices) LegacyModelGeometryCheck(vertices, indices)
#define VOX_LOADER_IMPLEMENTATION
#include "external/vox_loader.h"
#define M3D_MALLOC RL_MALLOC
#define M3D_REALLOC RL_REALLOC
#define M3D_FREE RL_FREE
#define M3D_IMPLEMENTATION
#define M3D_ASCII
#include "external/m3d.h"
#include "gltf_validation.h"
#include "m3d_validation.h"
'''
prototypes='\n'.join(x[:x.index('{')].strip()+';' for x in f.values())+'\n'
(root/'rmodels_cpu.c').write_text('\n'.join(line.rstrip() for line in (pre+prototypes+'\n'+'\n'.join(f.values())).splitlines())+'\n')

with (root/'rmodels_cpu.c').open('a') as out:
    out.write("""
Matrix LegacyPoseMatrix(Transform pose) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(pose.scale.x, pose.scale.y, pose.scale.z), QuaternionToMatrix(pose.rotation)), MatrixTranslate(pose.translation.x, pose.translation.y, pose.translation.z));
}
Transform LegacyLocalPose(Transform pose, Transform parent) {
    Matrix local = MatrixMultiply(LegacyPoseMatrix(pose), MatrixInvert(LegacyPoseMatrix(parent)));
    Transform result;
    MatrixDecompose(local, &result.translation, &result.rotation, &result.scale);
    return result;
}
Matrix LegacyInversePose(Transform pose) { return MatrixInvert(LegacyPoseMatrix(pose)); }
""")
