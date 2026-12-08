#version 330 core
layout(location=0)in vec3 position;layout(location=1)in vec2 texcoord;layout(location=2)in vec3 normal;
uniform mat4 vp,model;uniform int mode;uniform float time,speed,waveHeight,waveLength,waveSpeed;
out vec3 localPoint;out vec3 worldPoint;out vec3 surfaceNormal;out vec2 uv;
void main(){surfaceNormal=transpose(inverse(mat3(model)))*normal;localPoint=position;worldPoint=(model*vec4(position,1)).xyz;
if(mode==0){float k=6.2831853/waveLength,t=time*speed*waveSpeed;
worldPoint.y+=waveHeight*(.6*sin(k*dot(worldPoint.xz,vec2(.8,.6))-t*1.4)+.28*sin(k*1.73*dot(worldPoint.xz,vec2(-.6,.8))-t*1.9)+.12*sin(k*2.61*dot(worldPoint.xz,vec2(.3,.95))-t*2.6));}
uv=texcoord;gl_Position=vp*vec4(worldPoint,1);}
