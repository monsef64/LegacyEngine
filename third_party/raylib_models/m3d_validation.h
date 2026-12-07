// LegacyEngine validation before rmodels' direct array reads and byte bone IDs.
static int LegacyValidateM3D(m3d_t* model) {
    if (model->errcode != M3D_SUCCESS || model->nb_s > 4 || model->numbone > 255 ||
        model->numface > 500000 || model->nummaterial > 4095 || model->numaction > 256) {
        LegacyModelError("Unsupported or incomplete M3D geometry/skeleton data");
        return 0;
    }
    for (unsigned int b = 0; b < model->numbone; ++b) {
        const m3db_t* bone = &model->bone[b];
        if (bone->pos >= model->numvertex || bone->ori >= model->numvertex ||
            (bone->parent != M3D_UNDEF && bone->parent >= b)) {
            LegacyModelError("M3D bones must be valid and parent-before-child for raylib");
            return 0;
        }
    }
    for (unsigned int f = 0; f < model->numface; ++f) {
        const m3df_t* face = &model->face[f];
        if (face->materialid != M3D_UNDEF && face->materialid >= model->nummaterial) {
            return 0;
        }
        for (unsigned int c = 0; c < 3; ++c) {
            if (face->vertex[c] >= model->numvertex) {
                return 0;
            }
            if (face->normal[0] != M3D_UNDEF && face->normal[c] >= model->numvertex) {
                return 0;
            }
            if (face->texcoord[0] != M3D_UNDEF && face->texcoord[c] >= model->numtmap) {
                return 0;
            }
        }
    }
    for (unsigned int s = 0; s < model->numskin; ++s) {
        for (unsigned int b = 0; b < 4; ++b) {
            if (!isfinite(model->skin[s].weight[b]) || model->skin[s].weight[b] < 0 ||
                (model->skin[s].weight[b] > 0 && model->skin[s].boneid[b] >= model->numbone)) {
                return 0;
            }
        }
    }
    return 1;
}
