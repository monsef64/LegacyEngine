#version 330 core
in vec3 vNormal;
in vec3 vWorldPosition;
in vec2 vCheckerUV;
in vec2 vUV;
uniform sampler2D uMaterialTexture, uNormalTexture;
uniform bool uHasMaterialTexture, uBumped, uTransparent, uTree;
uniform float uMaterialAlpha;
uniform float uNormalStrength;
uniform vec2 uTiling;
uniform bool uCheckerboard;
uniform sampler2D uCheckerTexture;
uniform sampler2DArrayShadow uShadowTexture;
uniform float uSpecular;
uniform vec3 uCameraPosition, uColor;
uniform bool uReflective;
uniform samplerCube uEnvironmentCube;
uniform sampler2D uEnvironmentPanorama;
uniform int uEnvironmentType;
uniform vec3 uEnvironmentColor;
uniform vec3 uSkyAmbient = vec3(.12);
uniform bool uBakedSoft;
uniform bool uLightBaked[16];
uniform int uDynamicShadowBase[16];
uniform int uLightCount;
uniform sampler2DArray uCookieTexture;
uniform vec4 uCookieRight[16]; // xyz local X, w cot(outer angle), zero disables
uniform vec3 uCookieUp[16];
uniform bool uSoftShadows;
uniform vec4 uLightPosition[16];  // xyz, type
uniform vec4 uLightColor[16];     // rgb * intensity, range
uniform vec4 uLightDirection[16]; // xyz, outer cone cosine
uniform vec4
    uLightShadow[16]; // layer, bias, inner cone cosine, active resolution / atlas resolution
uniform mat4 uShadowMatrix[12];
uniform int uCascadeCount[16];
uniform vec4 uCascadeSplits[16];
uniform vec4 uShadowView; // forward, -dot(near-plane center, forward)
out vec4 fragColor;
int cubeFace(vec3 d) {
    vec3 a = abs(d);
    if (a.x >= a.y && a.x >= a.z) {
        return d.x >= 0.0 ? 0 : 1;
    }
    if (a.y >= a.z) {
        return d.y >= 0.0 ? 2 : 3;
    }
    return d.z >= 0.0 ? 4 : 5;
}
// Each lookup bilinearly filters four *depth comparisons*, not stored depths.
// This keeps shadow boundaries continuous as they move between map texels.
float shadowTap(
    vec2 uv, int layer, float depth, vec2 center, vec2 gradient, float scale, vec2 texel) {
    uv = clamp(uv, texel * .5, vec2(scale) - texel * .5);
    float receiverDepth = depth + dot(gradient, (uv - center) / scale);
    return texture(uShadowTexture, vec4(uv, float(layer), receiverDepth));
}
float mapVisibility(int i, int layer, vec3 normal, vec3 toLight, vec3 worldDx, vec3 worldDy) {
    mat4 lightMatrix = uShadowMatrix[layer];
    vec4 projected = lightMatrix * vec4(vWorldPosition, 1.0);
    if (projected.w <= 0.0) {
        return 1.0;
    }
    vec3 p = projected.xyz / projected.w * .5 + .5;
    if (any(lessThan(p, vec3(0.0))) || any(greaterThan(p, vec3(1.0)))) {
        return 1.0;
    }
    vec2 texel = 1.0 / vec2(textureSize(uShadowTexture, 0).xy);
    float scale = uLightShadow[i].w;
    // Analytic projection derivatives from unconditional world derivatives.
    // Taking dFdx inside this divergent light/shadow branch is undefined.
    vec4 dx = lightMatrix * vec4(worldDx, 0.0), dy = lightMatrix * vec4(worldDy, 0.0);
    vec3 dpdx = (dx.xyz * projected.w - projected.xyz * dx.w) * (.5 / (projected.w * projected.w));
    vec3 dpdy = (dy.xyz * projected.w - projected.xyz * dy.w) * (.5 / (projected.w * projected.w));
    float determinant = dpdx.x * dpdy.y - dpdx.y * dpdy.x;
    vec2 gradient = vec2(0.0);
    if (abs(determinant) > 1e-10) {
        gradient =
            clamp(vec2(dpdy.y * dpdx.z - dpdx.y * dpdy.z, dpdx.x * dpdy.z - dpdy.x * dpdx.z) /
                      determinant,
                  vec2(-8.0),
                  vec2(8.0));
    }
    float bias = uLightShadow[i].y * (1.0 + 2.0 * (1.0 - max(dot(normal, toLight), 0.0)));
    // Cover the half-texel footprint of the hardware bilinear comparison.
    bias += .5 * dot(abs(gradient), texel / scale);
    float depth = p.z - bias;
    vec2 center = p.xy * scale;
    if (!uSoftShadows || scale < .3) {
        return shadowTap(center, layer, depth, center, gradient, scale, texel);
    }
    vec2 coord = center / texel + .5;
    vec2 fraction = fract(coord), base = (floor(coord) - .5) * texel;
    float sum = 0.0;
    if (scale < .6) {
        // Separable 3x3 tent, integrated exactly into four bilinear taps.
        vec2 wx = vec2(3.0 - 2.0 * fraction.x, 1.0 + 2.0 * fraction.x);
        vec2 wy = vec2(3.0 - 2.0 * fraction.y, 1.0 + 2.0 * fraction.y);
        vec2 ox = vec2((2.0 - fraction.x) / wx.x - 1.0, fraction.x / wx.y + 1.0);
        vec2 oy = vec2((2.0 - fraction.y) / wy.x - 1.0, fraction.y / wy.y + 1.0);
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 2; ++x) {
                sum += wx[x] * wy[y] *
                       shadowTap(base + vec2(ox[x], oy[y]) * texel,
                                 layer,
                                 depth,
                                 center,
                                 gradient,
                                 scale,
                                 texel);
            }
        }
        return sum / 16.0;
    }
    // Separable 5x5 tent, integrated into nine bilinear taps (not 25).
    vec3 wx = vec3(4.0 - 3.0 * fraction.x, 7.0, 1.0 + 3.0 * fraction.x);
    vec3 wy = vec3(4.0 - 3.0 * fraction.y, 7.0, 1.0 + 3.0 * fraction.y);
    vec3 ox = vec3(
        (3.0 - 2.0 * fraction.x) / wx.x - 2.0, (3.0 + fraction.x) / 7.0, fraction.x / wx.z + 2.0);
    vec3 oy = vec3(
        (3.0 - 2.0 * fraction.y) / wy.x - 2.0, (3.0 + fraction.y) / 7.0, fraction.y / wy.z + 2.0);
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            sum += wx[x] * wy[y] *
                   shadowTap(base + vec2(ox[x], oy[y]) * texel,
                             layer,
                             depth,
                             center,
                             gradient,
                             scale,
                             texel);
        }
    }
    return sum / 144.0;
}
float visibility(int i, vec3 normal, vec3 toLight, vec3 worldDx, vec3 worldDy) {
    int base = uBakedSoft && uLightBaked[i] ? uDynamicShadowBase[i] : int(uLightShadow[i].x);
    if (base < 0) {
        return 1.0;
    }
    if (int(uLightPosition[i].w) == 1) {
        return mapVisibility(i,
                             base + cubeFace(vWorldPosition - uLightPosition[i].xyz),
                             normal,
                             toLight,
                             worldDx,
                             worldDy);
    }
    if (uCascadeCount[i] <= 1) {
        return mapVisibility(i, base, normal, toLight, worldDx, worldDy);
    }
    float depth = dot(vWorldPosition, uShadowView.xyz) + uShadowView.w;
    vec4 splits = uCascadeSplits[i];
    if (depth < 0.0 || depth > splits.w) {
        return 1.0;
    }
    int cascade = 0;
    if (depth > splits.x) {
        cascade = 1;
    }
    if (depth > splits.y) {
        cascade = 2;
    }
    if (depth > splits.z) {
        cascade = 3;
    }
    float value = mapVisibility(i, base + cascade, normal, toLight, worldDx, worldDy);
    float start = cascade == 0 ? 0.0 : splits[cascade - 1];
    float end = splits[cascade];
    float blend = smoothstep(mix(start, end, 0.9), end, depth);
    if (blend > 0.0) {
        float next = cascade == 3
                         ? 1.0
                         : mapVisibility(i, base + cascade + 1, normal, toLight, worldDx, worldDy);
        value = mix(value, next, blend);
    }
    return value;
}
in vec2 vLightmapUV;
uniform sampler2D uLightmap;
uniform sampler2D uIndirectLightmap;
uniform bool uHasIndirectLightmap;
uniform int uLightmapGrid;

uniform bool uStochastic;
vec2 stochasticHash(vec2 x){return fract(sin(vec2(dot(x,vec2(127.1,311.7)),dot(x,vec2(269.5,183.3))))*43758.5453);}
vec3 stochasticTile(sampler2D tex,vec2 cell,vec2 p,vec2 dx,vec2 dy,bool normalMap){
    vec2 h=stochasticHash(cell);float angle=floor(h.x*4.)*1.5707963;
    mat2 r=mat2(cos(angle),-sin(angle),sin(angle),cos(angle));vec3 value=textureGrad(tex,r*p+h,r*dx,r*dy).rgb;
    if(normalMap){value=value*2.-1.;value.xy=transpose(r)*value.xy;}return value;
}
vec3 stochasticSample(sampler2D tex,vec2 p,vec2 dx,vec2 dy,bool normalMap){
    vec2 q=vec2(p.x-p.y*.57735027,p.y*1.15470054),cell=floor(q),f=fract(q),a=cell,b,c;vec3 w;
    if(f.x+f.y<1.){b=cell+vec2(1,0);c=cell+vec2(0,1);w=vec3(1.-f.x-f.y,f.x,f.y);}
    else{a=cell+vec2(1,1);b=cell+vec2(0,1);c=cell+vec2(1,0);w=vec3(f.x+f.y-1.,1.-f.x,1.-f.y);}
    w=w*w*w;w/=max(dot(w,vec3(1)),.00001);
    return stochasticTile(tex,a,p,dx,dy,normalMap)*w.x+stochasticTile(tex,b,p,dx,dy,normalMap)*w.y+stochasticTile(tex,c,p,dx,dy,normalMap)*w.z;
}

void main() {
    vec3 worldDx = dFdx(vWorldPosition), worldDy = dFdy(vWorldPosition);
    vec2 uv = vUV * uTiling;
    vec2 uvDx = dFdx(uv), uvDy = dFdy(uv);
    // Cutout keeps leaves in the opaque depth-writing/instancing path; no
    // object sorting or blended leaf overdraw. Derivatives precede discard.
    vec4 treeTexel=uTree&&uHasMaterialTexture?textureGrad(uMaterialTexture,uv,uvDx,uvDy):vec4(1);
    if(uTree&&treeTexel.a*uMaterialAlpha<.4)discard;
    vec3 geometricNormal=normalize(vNormal);
    if(uTree&&!gl_FrontFacing)geometricNormal=-geometricNormal;
    vec3 normal = geometricNormal;
    if (uBumped) {
        float det = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
        if (abs(det) > 1e-10) {
            vec3 t = (worldDx * uvDy.y - worldDy * uvDx.y) / det;
            vec3 b = (-worldDx * uvDy.x + worldDy * uvDx.x) / det;
            t -= normal * dot(normal, t);
            if (dot(t, t) > 1e-10) {
                t = normalize(t);
                b = normalize(cross(normal, t)) * sign(dot(cross(normal, t), b));
                vec3 mapped = uStochastic ? stochasticSample(uNormalTexture,uv,uvDx,uvDy,true) : textureGrad(uNormalTexture, uv, uvDx, uvDy).xyz * 2.0 - 1.0;
                mapped.xy *= uNormalStrength;
                vec3 n = t * mapped.x + b * mapped.y + normal * mapped.z;
                if (dot(n, n) > 1e-10) {
                    normal = normalize(n);
                }
            }
        }
    }
    vec3 albedo = uColor;
    vec4 texel = uTree?treeTexel:uHasMaterialTexture ? (uStochastic ? vec4(stochasticSample(uMaterialTexture,uv,uvDx,uvDy,false),1) : texture(uMaterialTexture, uv)) : vec4(1);
    albedo *= texel.rgb;
    float alpha = uTransparent ? texel.a * uMaterialAlpha : 1.0;
    if (alpha < 0.001) {
        discard;
    }
    if (uCheckerboard) {
        albedo *= texture(uCheckerTexture, vCheckerUV).rgb;
    }
    vec3 viewDirection = normalize(uCameraPosition - vWorldPosition);
    vec3 baked = uLightmapGrid > 0 ? pow(textureLod(uLightmap, vLightmapUV, 0.0).rgb, vec3(2.0)) * 16.0 : vec3(0);
    vec3 result = albedo * uSkyAmbient;
    vec3 staticDirect = vec3(0), staticVisible = vec3(0);
    for (int i = 0; i < uLightCount; ++i) {
        int type = int(uLightPosition[i].w);
        vec3 delta = uLightPosition[i].xyz - vWorldPosition;
        float dist = length(delta), attenuation = 1.0;
        vec3 toLight = -uLightDirection[i].xyz;
        if (type != 0) {
            if (dist >= uLightColor[i].w) {
                continue;
            }
            toLight = delta / max(dist, .0001);
            float falloff = max(1.0 - dist * dist / (uLightColor[i].w * uLightColor[i].w), 0.0);
            attenuation = falloff * falloff / (1.0 + .09 * dist + .032 * dist * dist);
            if (type == 2) {
                attenuation *= smoothstep(
                    uLightDirection[i].w, uLightShadow[i].z, dot(-toLight, uLightDirection[i].xyz));
            }
        }
        float diffuse = max(dot(normal, toLight), 0.0);
        float geometricDiffuse = max(dot(geometricNormal, toLight), 0.0);
        bool bakedLight = uLightmapGrid > 0 && uLightBaked[i];
        if (attenuation <= 0.0 || (diffuse <= 0.0 && (!bakedLight || geometricDiffuse <= 0.0))) {
            continue;
        }
        vec3 halfDirection = normalize(toLight + viewDirection);
        float specular = diffuse > 0.0 ? uSpecular * pow(max(dot(normal, halfDirection), 0.0), 64.0) : 0.0;
        float shadow = visibility(i, normal, toLight, worldDx, worldDy);
        vec3 cookie=vec3(1);
        if(type==2 && uCookieRight[i].w>0.) {
            vec3 fromLight=-delta;
            float depth=dot(fromLight,uLightDirection[i].xyz);
            if(depth<=.0001)continue;
            vec2 uv=vec2(dot(fromLight,uCookieRight[i].xyz),dot(fromLight,uCookieUp[i]))*(.5*uCookieRight[i].w/depth)+.5;
            if(any(lessThan(uv,vec2(0)))||any(greaterThan(uv,vec2(1))))continue;
            vec4 texel=texture(uCookieTexture,vec3(uv,float(i)));
            cookie=texel.rgb*texel.a;
        }
        vec3 energy = uLightColor[i].rgb * attenuation * cookie;
        if (bakedLight) {
            // Keep realtime occluders on baked receivers. This irradiance-weighted
            // shadow mask is exact for one static light, approximate for overlapping lights.
            // The atlas was baked against the geometric normal. Re-light its
            // visibility with the mapped normal instead of cancelling normal detail
            // out of the staticVisible/staticDirect ratio.
            staticDirect += geometricDiffuse * energy;
            staticVisible += diffuse * energy * shadow;
            result += vec3(specular) * energy * shadow;
        } else {
            result += (albedo * diffuse + vec3(specular)) * energy * shadow;
        }
    }
    if (uLightmapGrid > 0) {
        vec3 mask = vec3(1);
        for (int channel = 0; channel < 3; ++channel)
            if (staticDirect[channel] > 0.00001)
                mask[channel] = clamp(staticVisible[channel] / staticDirect[channel], 0.0, 8.0);
        // Indirect transport is static and must not receive the direct-light shadow mask.
        vec3 indirect = uHasIndirectLightmap
            ? pow(textureLod(uIndirectLightmap, vLightmapUV, 0.0).rgb, vec3(2.0)) * 16.0
            : vec3(0);
        result += albedo * (baked * mask + indirect);
    }
    if(uReflective) {
        vec3 ray=reflect(-viewDirection,normal);
        vec3 env=mix(vec3(.08,.09,.11),vec3(.35,.48,.65),clamp(ray.y*.5+.5,0.,1.));
        if(uEnvironmentType==0)env=texture(uEnvironmentCube,ray).rgb;
        if(uEnvironmentType==1) {
            vec2 uv=vec2(atan(ray.z,ray.x)*.159154943+.5,.5-asin(clamp(ray.y,-1.,1.))*.318309886);
            env=texture(uEnvironmentPanorama,uv).rgb;
        }
        float f0=mix(.04,.95,uSpecular);
        float fresnel=f0+(1.-f0)*pow(1.-max(dot(normal,viewDirection),0.),5.);
        env=max(env*uEnvironmentColor,vec3(0));
        if(uEnvironmentType==1)env=pow(env/(env+vec3(1)),vec3(1./2.2));
        result=mix(result,env,fresnel);
    }
    fragColor = vec4(result, alpha);
}
