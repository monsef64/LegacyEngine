#version 330 core
uniform vec3 uColor;
in vec2 vUV;
uniform bool uCutout,uTextured;
uniform sampler2D uAlphaTexture;
uniform float uAlpha;
uniform vec2 uTiling;

out vec4 fragColor;

void main() {
    if(uCutout){
        float alpha=uTextured?texture(uAlphaTexture,vUV*uTiling).a:1.;
        if(alpha*uAlpha<.4)discard;
    }
    fragColor = vec4(uColor, 1.0);
}
