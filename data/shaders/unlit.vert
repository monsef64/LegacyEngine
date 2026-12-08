#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUV;
out vec2 vUV;

uniform mat4 uModelViewProjection;


uniform vec3 uWindDirection;
uniform vec4 uWindDynamics; // strength, speed, spatial frequency, turbulence
uniform vec2 uWindResponse; // grass, trees
uniform float uWindTime;
vec3 windOffset(vec3 world,float height,bool grassCard){
 float phase=dot(world.xz,uWindDirection.xz)*uWindDynamics.z+uWindTime*uWindDynamics.y;
 float gust=sin(phase)+uWindDynamics.w*.5*sin(phase*2.17+world.x*.13-world.z*.19);
 float h=max(height,0.);
 float bend=grassCard?h*h:h*min(h,4.);
 return uWindDirection*(gust*bend*uWindDynamics.x*(grassCard?uWindResponse.x:uWindResponse.y));
}

uniform bool uWindTree;
uniform mat4 uWindModel,uWindViewProjection;
void main() {
    vUV=aUV;
    gl_Position = uModelViewProjection * vec4(aPosition, 1.0);
    if(uWindTree){vec3 p=(uWindModel*vec4(aPosition,1.)).xyz;p+=windOffset(p,aPosition.y*length(uWindModel[1].xyz),false);gl_Position=uWindViewProjection*vec4(p,1.);}

}
