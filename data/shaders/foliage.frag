#version 330 core
in vec2 uv;
in vec3 n;
in vec3 worldPosition;
out vec4 fragColor;
uniform vec3 skyAmbient;
uniform sampler2D albedo,normalMap;
uniform int textured,bumped;
uniform vec3 tint;
uniform vec2 tiling;
uniform float normalStrength,materialAlpha;
void main(){
    vec2 p=uv*tiling;
    // Compute derivatives before alpha rejection (shared by all card fragments).
    vec3 dx=dFdx(worldPosition),dy=dFdy(worldPosition);
    vec2 du=dFdx(p),dv=dFdy(p);
    vec4 c=textured==1?textureGrad(albedo,p,du,dv):vec4(1);
    if(c.a*materialAlpha<.4)discard;
    vec3 normal=normalize(n);
    if(!gl_FrontFacing)normal=-normal;
    if(bumped!=0){
        float det=du.x*dv.y-du.y*dv.x;
        if(abs(det)>1e-10){
            vec3 t=(dx*dv.y-dy*du.y)/det;
            vec3 b=(-dx*dv.x+dy*du.x)/det;
            t-=normal*dot(normal,t);
            if(dot(t,t)>1e-10){
                t=normalize(t);
                b=normalize(cross(normal,t))*sign(dot(cross(normal,t),b));
                vec3 mapped=textureGrad(normalMap,p,du,dv).xyz*2.-1.;
                mapped.xy*=normalStrength;
                vec3 result=t*mapped.x+b*mapped.y+normal*mapped.z;
                if(dot(result,result)>1e-10)normal=normalize(result);
            }
        }
    }
    // Two-sided soft foliage lighting; instanced trees and grass share one pass.
    vec3 light=skyAmbient*3.75+vec3(.55*abs(dot(normal,normalize(vec3(.4,1,.25)))));
    fragColor=vec4(c.rgb*tint*light,1);
}
