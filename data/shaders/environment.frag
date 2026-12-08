#version 330 core
in vec3 localPoint;in vec3 worldPoint;in vec3 surfaceNormal;in vec2 uv;out vec4 fragColor;
uniform mat4 vp,model,inverseModel;uniform vec3 eye,tint;uniform int mode,steps;
uniform int transparentWater,contactCount,waterStyle,meshWater;
uniform float waveHeight,waveLength,waveSpeed;
uniform vec4 contacts[16];
uniform float contactStrength;
uniform float handedness,time,opacity,speed,noiseScale,coverage,density,waveScale,waveStrength,foam;
// Engine equivalents of Godot's screen/depth and inverse camera inputs.
uniform sampler2D sceneColor, sceneDepth;
uniform mat4 inverseVP;
uniform vec4 viewport;
uniform int refractionMode,reflectionMode,traceSteps;
uniform float waterIOR,absorption,traceDistance,edgeFade;
vec3 unproject(vec2 p,float depth){vec4 h=inverseVP*vec4(p*2.-1.,depth*2.-1.,1.);return h.xyz/h.w;}
bool onScreen(vec2 p){return all(greaterThan(p,vec2(.001)))&&all(lessThan(p,vec2(.999)));}
bool traceWater(vec3 origin,vec3 direction,out vec2 hit){
 float previous=-1.;
 for(int i=1;i<=1024;++i){
  if(i>traceSteps)break;
  float t=traceDistance*float(i)/float(traceSteps);
  vec3 p=origin+direction*t;
  vec4 clip=vp*vec4(p,1.);if(clip.w<=0.)break;
  vec2 uv=clip.xy/clip.w*.5+.5;if(!onScreen(uv))break;
  float depth=texture(sceneDepth,uv).r;if(depth>=.999999){previous=-1.;continue;}
  vec3 surface=unproject(uv,depth);
  float delta=length(p-eye)-length(surface-eye);
  if(previous<0.&&delta>=0.&&delta<max(.2,traceDistance/float(traceSteps)*2.)) {hit=uv;return true;}
  previous=delta;
 }
 return false;
}
float hash(vec3 p){p=fract(p*.1031);p+=dot(p,p.yzx+33.33);return fract((p.x+p.y)*p.z);}
float noise(vec3 p){vec3 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);return mix(mix(mix(hash(i),hash(i+vec3(1,0,0)),f.x),mix(hash(i+vec3(0,1,0)),hash(i+vec3(1,1,0)),f.x),f.y),mix(mix(hash(i+vec3(0,0,1)),hash(i+vec3(1,0,1)),f.x),mix(hash(i+vec3(0,1,1)),hash(i+vec3(1,1,1)),f.x),f.y),f.z);}
// Value noise with no sine/hash textures; used only for subtle water surface detail.
float waterNoise(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);return mix(mix(hash(vec3(i,0)),hash(vec3(i+vec2(1,0),0)),f.x),mix(hash(vec3(i+vec2(0,1),0)),hash(vec3(i+vec2(1),0)),f.x),f.y);}
float cloud(vec3 p){return .65*noise(p)+.35*noise(p*2.07+11.);}
void main(){
 gl_FragDepth=gl_FragCoord.z;
 if(mode==0){
  // Interpolated base normals plus analytic wave slopes avoid triangle-flat
  // specular highlights on the displaced surface.
  vec2 p=(meshWater!=0?worldPoint.xz:vec2(uv.x*2.,uv.y))*waveScale;
  float styleDetail=waterStyle==4?2.4:waterStyle==3?.4:waterStyle==7?.65:1.;
  p*=styleDetail;
  vec2 drift=vec2(time*speed*.027,-time*speed*.11);
  float detail=waterNoise(p+drift)*.65+waterNoise(p*2.13-drift*.7+17.)*.35;
  float contactFoam=0.;
  // Bounded world-space surface contacts: expanding rings and a foamy collar.
  for(int i=0;i<16;++i){if(i>=contactCount)break;
   float radius=contacts[i].w;
   float d=length(worldPoint-contacts[i].xyz);
   float band=max(0.,d-radius);
   float envelope=exp(-band*2.)*smoothstep(radius*.6,radius,d);
   detail+=sin(band*14.-time*5.)*envelope*contactStrength*.18;
   contactFoam+=envelope*(.55+.45*sin(band*14.-time*5.))*contactStrength;
  }
  vec3 dx=dFdx(worldPoint),dy=dFdy(worldPoint),viewDir=normalize(eye-worldPoint);
  vec3 n=normalize(surfaceNormal);
  float k=6.2831853/waveLength,t=time*speed*waveSpeed;
  vec2 slope=waveHeight*k*(.6*vec2(.8,.6)*cos(k*dot(worldPoint.xz,vec2(.8,.6))-t*1.4)
   +.28*1.73*vec2(-.6,.8)*cos(k*1.73*dot(worldPoint.xz,vec2(-.6,.8))-t*1.9)
   +.12*2.61*vec2(.3,.95)*cos(k*2.61*dot(worldPoint.xz,vec2(.3,.95))-t*2.6));
  n=normalize(vec3(n.x-slope.x*n.y,n.y,n.z-slope.y*n.y));
  if(dot(n,viewDir)<0.)n=-n;
  vec3 rx=cross(dy,n),ry=cross(n,dx);float det=dot(dx,rx);
  float detailAttenuation=1./(1.+dot(fwidth(p),fwidth(p))*4.);
  vec3 gradient=(rx*dFdx(detail)+ry*dFdy(detail))*(sign(det)/max(abs(det),.000001));
  n=normalize(n-gradient*waveStrength*.12*detailAttenuation);
  float nv=clamp(dot(n,viewDir),0.,1.);float f=1.-nv;float fresnel=.02+.98*f*f*f*f*f;
  vec3 reflected=reflect(-viewDir,n);
  vec3 sky=mix(vec3(.48,.63,.72),vec3(.12,.27,.42),clamp(reflected.y,0.,1.));
  if(waterStyle==8){
   vec2 screenUV=(gl_FragCoord.xy-viewport.xy)/viewport.zw;
   float depth=texture(sceneDepth,screenUV).r;
   vec3 behind=unproject(screenUV,min(depth,.999999));
   float thickness=depth>=.999999?traceDistance:length(behind-worldPoint);
   bool underwater=!gl_FrontFacing;
   float eta=underwater?waterIOR:1./waterIOR;
   float r0=(1.-waterIOR)/(1.+waterIOR);r0*=r0;
   float F=r0+(1.-r0)*pow(1.-nv,5.);
   vec3 transmitted=refract(-viewDir,n,eta);
   if(dot(transmitted,transmitted)<.00001)F=1.; // Snell window / total internal reflection.
   vec2 refractedUV=screenUV;
   if(refractionMode==1){
    vec4 projected=vp*vec4(worldPoint+transmitted*min(thickness,.1),1.);
    vec2 candidate=projected.xy/projected.w*.5+.5;
    if(projected.w>0.&&onScreen(candidate)){
     float d=texture(sceneDepth,candidate).r;
     if(d>=.999999||length(unproject(candidate,d)-eye)>length(worldPoint-eye))refractedUV=candidate;
    }
   }else if(refractionMode==2){vec2 hit;if(traceWater(worldPoint+transmitted*.03,transmitted,hit))refractedUV=hit;}
   vec3 transmission=texture(sceneColor,refractedUV).rgb;
   vec3 absorbColor=max(vec3(.001),vec3(1.)-tint);
   vec3 attenuation=exp(-absorbColor*absorption*thickness);
   transmission=transmission*attenuation+tint*(1.-attenuation);
   if(reflectionMode!=0){vec2 hit;if(traceWater(worldPoint+reflected*.03,reflected,hit)){
    float border=min(min(hit.x,1.-hit.x),min(hit.y,1.-hit.y));
    sky=mix(sky,texture(sceneColor,hit).rgb,smoothstep(0.,.05,border));
   }}
   float shore=1.-smoothstep(0.,edgeFade,thickness);
   vec3 color=mix(transmission,sky,F);
   color=mix(color,vec3(.95),shore*foam*detail);
   fragColor=vec4(color,opacity*smoothstep(0.,edgeFade,thickness));return;
  }
  float bank=smoothstep(.55,1.,abs(uv.x*2.-1.));
  vec3 waterTint=tint;
  if(waterStyle==2)waterTint=mix(tint,vec3(.015,.10,.19),.8);
  if(waterStyle==3)waterTint=mix(tint,vec3(.07,.18,.13),.65);
  if(waterStyle==4)waterTint=mix(tint,vec3(.13,.31,.34),.5);
  if(waterStyle==5)waterTint=mix(tint,vec3(.02,.55,.48),.8);
  if(waterStyle==6)waterTint=mix(tint,vec3(.12,.15,.045),.85);
  if(waterStyle==7)waterTint=mix(tint,vec3(.15,.14,.085),.9);
  if(waterStyle==7)sky=mix(vec3(.37,.35,.23),vec3(.65,.64,.48),clamp(reflected.y,0.,1.));
  vec3 body=waterTint*mix(.55,.9,bank);
  vec3 light=normalize(vec3(.4,.85,.25)),halfway=normalize(viewDir+light);
  float nh=max(dot(n,halfway),0.),nl=max(dot(n,light),0.);
  float baseRoughness=waterStyle==7?.1:waterStyle==3?.12:waterStyle==4?.32:.18;
  float roughness=clamp(baseRoughness+length(fwidth(n))*.4,baseRoughness,.5),a2=roughness*roughness;
  float denom=nh*nh*(a2-1.)+1.;float specular=min(a2/(3.14159*denom*denom)*.018*nl,1.);
  float edgeMask=meshWater!=0?0.:smoothstep(.82,.99,abs(uv.x*2.-1.));
  float edgeFoam=foam*edgeMask*smoothstep(.48,.78,detail);
  if(waterStyle==4)edgeFoam+=foam*smoothstep(.58,.85,detail);
  if(waterStyle==6)edgeFoam+=.12*smoothstep(.65,.8,detail);
  float shoreFade=meshWater!=0?1.:(1.-smoothstep(.94,1.,abs(uv.x*2.-1.)));
  vec3 c=mix(body,sky,fresnel)+vec3(1.,.96,.85)*specular+vec3(.65,.72,.7)*edgeFoam;
  float alpha=clamp(opacity+fresnel*(1.-opacity),0.,1.)*shoreFade;
  if(transparentWater!=0||waterStyle==1||waterStyle==5){
   // Physically motivated grazing reflection, low face-on opacity and tint.
   // Standard alpha transmission shows underlying scene geometry; no screen copy.
   c=mix(waterTint*.7,sky,fresnel)+vec3(1.,.96,.85)*specular;
   alpha=clamp(opacity*.42+fresnel*(1.-opacity*.42),0.,1.)*
     shoreFade;
  }
  c=mix(c,vec3(.78,.88,.9),clamp(contactFoam,0.,.8));
  alpha=max(alpha,clamp(contactFoam,0.,.75)*shoreFade);
  fragColor=vec4(c,alpha);return;
 }
 vec3 wind=vec3(time*speed,0,time*speed*.3);
 if(mode==1){float n=cloud(worldPoint*noiseScale+wind);float a=smoothstep(1.-coverage-.1,1.-coverage+.1,n)*density*opacity;
  float edge=((1.-smoothstep(.25,.5,abs(localPoint.x)))*(1.-smoothstep(.25,.5,abs(localPoint.z))));fragColor=vec4(tint*(.75+.25*n),clamp(a*edge,0.,1.));return;}
 // Render back faces only, including when the eye is inside the box.
 if(gl_FrontFacing==(handedness>0.))discard;
 vec3 ro=(inverseModel*vec4(eye,1)).xyz,rd=normalize(localPoint-ro);
 vec3 inv=1./mix(rd,vec3(.00001),lessThan(abs(rd),vec3(.00001)));
 vec3 a=(-.5-ro)*inv,b=(.5-ro)*inv;
 vec3 lo=min(a,b),hi=max(a,b);float nearT=max(max(lo.x,lo.y),lo.z),farT=min(min(hi.x,hi.y),hi.z);nearT=max(nearT,0.);
 if(farT<=nearT)discard;
 float dt=(farT-nearT)/float(steps),alpha=0.,light=0.;
 for(int i=0;i<24;++i){if(i>=steps||alpha>.97)break;vec3 q=ro+rd*(nearT+(float(i)+.5)*dt);vec3 wp=(model*vec4(q,1)).xyz;
  float n=cloud(wp*noiseScale+wind);float edge=(1.-smoothstep(.2,.5,abs(q.x)))*(1.-smoothstep(.2,.5,abs(q.z)))*(1.-smoothstep(.2,.5,abs(q.y)));
  float d=max(0.,n-(1.-coverage))*density*edge;
  float hit=1.-exp(-d*dt*12.);light+=(1.-alpha)*hit*(.65+.35*(q.y+.5));alpha+=(1.-alpha)*hit;
 }
 vec4 clip=vp*model*vec4(ro+rd*nearT,1);gl_FragDepth=clamp(clip.z/clip.w*.5+.5,0.,1.);
 fragColor=vec4(tint*(alpha>.0001?light/alpha:1.),alpha*opacity);
}
