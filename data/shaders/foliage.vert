#version 330 core
layout(location=0)in vec3 position;
layout(location=1)in vec3 normal;
layout(location=2)in vec2 texcoord;
layout(location=3)in vec4 placement;
layout(location=4)in float yaw;
uniform mat4 vp,terrainModel;
uniform vec2 dimensions;
uniform mat3 terrainNormal;
uniform float time;
uniform int grass;
uniform vec3 eye;
out vec2 uv;out vec3 n;out vec3 worldPosition;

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

void main(){
 vec3 p=position*vec3(dimensions.x,dimensions.y,dimensions.x)*placement.w;
 float angle=grass==2?0.:yaw;
 mat2 rotation=mat2(cos(angle),-sin(angle),sin(angle),cos(angle));p.xz=rotation*p.xz;
 vec3 nn=normal/vec3(dimensions.x,dimensions.y,dimensions.x);nn.xz=rotation*nn.xz;n=normalize(terrainNormal*nn);
 if(grass==2){
  vec3 center=(terrainModel*vec4(placement.xyz,1)).xyz;
  vec3 up=normalize(mat3(terrainModel)*vec3(0,1,0));
  vec3 toward=eye-center;
  vec3 right=cross(up,toward);
  if(dot(right,right)<.000001)right=mat3(terrainModel)*vec3(1,0,0);
  right=normalize(right);
  // Keep terrain scale and vertical anchoring, but face the camera around local up.
  vec3 wp=center+right*p.x*length(terrainModel[0].xyz)+up*p.y*length(terrainModel[1].xyz);
  n=normalize(cross(right,up));
  worldPosition=wp+windOffset(wp,p.y,true);
  gl_Position=vp*vec4(worldPosition,1);
 }else{
  worldPosition=(terrainModel*vec4(p+placement.xyz,1)).xyz;
  worldPosition+=windOffset(worldPosition,p.y,grass!=0);
  gl_Position=vp*vec4(worldPosition,1);
 }
 uv=texcoord;
}
