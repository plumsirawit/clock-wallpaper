#version 320 es
precision highp float;
precision highp int;
out vec4 o;
uniform vec2 uRes, uOrigin;          // output size; photo px at the top-left corner
uniform float uScale, uDrift, uSpot, uExpo, uNight, uStars, uBlue, uMoonLit, uPitch, uFocal;
uniform sampler2D tDial, tNum, tTower, tMat, tCloud, tMinute, tHour, tSky;
uniform mat3 uDial, uEq;             // photo px -> dial plane; wall frame -> equatorial
uniform vec2 uAng;                   // minute, hour angle (clockwise from XII)
uniform vec3 uSun, uMoon, uAmb, uSunCol, uSunDisc, uCloudSun, uCloudAmb;
uniform vec4 uSkyBox;                // photo-space rectangle covered by tSky

float h1(vec2 p){ vec3 q=fract(vec3(p.xyx)*.1031); q+=dot(q,q.yzx+33.33); return fract((q.x+q.y)*q.z); }
vec3 h3(vec3 p){ p=fract(p*vec3(.1031,.1030,.0973)); p+=dot(p,p.yxz+33.33); return fract((p.xxy+p.yxx)*p.zyx); }
float vn(vec2 p){ vec2 i=floor(p),f=fract(p); f=f*f*(3.-2.*f);
  return mix(mix(h1(i),h1(i+vec2(1,0)),f.x),mix(h1(i+vec2(0,1)),h1(i+vec2(1,1)),f.x),f.y); }
float fbm(vec2 p){ float a=.5,s=0.; for(int i=0;i<4;i++){ s+=a*vn(p); p=mat2(1.6,1.2,-1.2,1.6)*p; a*=.5; } return s; }

vec3 viewDir(vec2 p){ vec2 c=vec2(p.x-1024.,576.-p.y)/uFocal; float s=sin(uPitch),k=cos(uPitch);
  return normalize(vec3(c.x, c.y*k+s, -(k-c.y*s))); }

float cloudAt(vec2 p){
  const float T=900.; vec2 vel=vec2(.22,-.05); float a=0.;
  for(int i=0;i<2;i++){ float ph=fract(uDrift/T+float(i)*.5); float w=1.-abs(2.*ph-1.);
    a+=w*texture(tCloud,(p-vel*T*(ph-.5))/vec2(2048,1152)).r; }
  a*=smoothstep(0.,.16,a);
  float d=fbm(p*vec2(.035,.06)+uDrift*.004);
  return clamp(a*(.72+.56*d),0.,1.);
}
vec3 stars(vec3 d){
  vec3 e=uEq*d, a=abs(e), c=vec3(0); float px=1./(uFocal*uScale);
  vec2 uv; float f;
  if(a.x>a.y&&a.x>a.z){uv=e.yz/a.x;f=e.x>0.?0.:1.;}else if(a.y>a.z){uv=e.xz/a.y;f=e.y>0.?2.:3.;}else{uv=e.xy/a.z;f=e.z>0.?4.:5.;}
  float j=1./sqrt(1.+dot(uv,uv));
  for(int l=0;l<2;l++){ float K=l==0?26.:9.; vec2 g=uv*K,i=floor(g); vec3 r=h3(vec3(i+100.,f*7.+float(l)*31.+3.));
    vec2 q=(g-i-(.15+.7*r.xy))/K*j; float m=pow(r.z,l==0?6.:3.);
    float s=px*(l==0?.75:1.05);
    vec3 tint=mix(vec3(1.,.78,.58),vec3(.72,.83,1.),fract(r.z*57.3));
    c+=tint*m*(l==0?.55:1.3)*exp(-dot(q,q)/(2.*s*s)); }
  return c;
}
vec3 sky(vec2 p){
  vec3 d=viewDir(p); vec3 c=texture(tSky,(p-uSkyBox.xy)/uSkyBox.zw).rgb*uExpo;
  c=max(mix(vec3(dot(c,vec3(.25,.6,.15))),c,1.28),0.);
  float up=clamp(1.-p.y/1152.,0.,1.);
  c+=uNight*mix(vec3(.0125,.0105,.0125),vec3(.0016,.0030,.0085),smoothstep(0.,.75,up));  // night floor + city glow
  c=mix(c,c*vec3(.45,.75,1.25)+mix(vec3(.030,.062,.150),vec3(.006,.017,.060),smoothstep(0.,.9,up)),uBlue*.8);   // blue hour
  c+=stars(d)*uStars*smoothstep(-.1,.5,up);
  // sun: limb-soft disc and aureole
  float cs=dot(d,uSun), ang=acos(clamp(cs,-1.,1.));
  c+=uSunDisc*(smoothstep(.0085,.0070,ang)*30.+.55*exp(-ang*38.)+.10*exp(-ang*9.));
  // moon with its true phase (drawn about twice life size)
  float mr=.0105, mc=dot(d,uMoon); vec3 mglow=vec3(0);
  if(mc>.9){ vec3 rel=d-uMoon*mc; float r=length(rel)/mr;
    if(r<1.1){ vec3 n=normalize(rel/mr-uMoon*sqrt(max(1.-r*r,0.)));
      vec3 mr3=normalize(cross(vec3(0,1,0),uMoon)); vec2 mu=vec2(dot(rel,mr3),dot(rel,cross(uMoon,mr3)))/mr;
      float maria=smoothstep(.38,.62,fbm(mu*2.1+7.3)), lit=smoothstep(-.04,.35,dot(n,uSun));
      float al=(.95-.42*maria)*(.9+.2*fbm(mu*9.));
      c+=smoothstep(1.03,.97,r)*vec3(1.,.96,.88)*al*(lit+.006*uNight)*mix(.35,1.15,uNight); }
    mglow=smoothstep(.9,.985,mc)*vec3(.75,.85,1.)*uMoonLit*(.05*exp(-max(r-1.,0.)*.22)+.012*exp(-r*.04)); }
  c+=mglow;
  float a=cloudAt(p);
  if(a>.001){
    vec2 L=uSun.y>-.1?vec2(uSun.x,-uSun.y):vec2(uMoon.x,-uMoon.y); L=normalize(L+vec2(1e-4));
    float shade=clamp(1.+(a-cloudAt(p+L*9.))*2.2,.55,1.5);
    float ph=.75+1.1*pow(max(cs,0.),10.)+.25*pow(max(cs,0.),2.);
    vec3 cc=uCloudSun*ph*shade+uCloudAmb+uNight*(vec3(.022,.018,.017)*(1.3-up)+vec3(.05,.058,.072)*uMoonLit*(.4+2.5*pow(max(mc,0.),30.)));
    cc=mix(cc,cc*vec3(.6,.8,1.2)+vec3(.030,.036,.066),uBlue*.8);
    c=mix(c,cc,clamp(a*1.15,0.,.95)); }
  return c;
}
const vec3 Ls=vec3(-.631,.301,.715);    // key spotlight: on a rooftop across the square, up and to the left
const vec3 Lw=vec3(.160,-.760,.630);    // street light washing up the wall
vec3 lampC=vec3(0);                     // key light arriving at the current pixel
// ---- the hands: ray-marched solids. Dial space: x right, y up, z out of the wall; 1 unit = inner ring radius ----
const vec3 Vd=normalize(vec3(.02,-1.,1.));                 // towards the viewer, from the dial's foreshortening
float pix=.01;                                            // dial units per output pixel
const float ZH=.066, ZM=.135;                               // stand-off of hour and minute hand
vec3 rotz(vec3 p,float a){ float c=cos(a),s=sin(a); return vec3(c*p.x-s*p.y,s*p.x+c*p.y,p.z); }  // into the hand's frame
float outline(sampler2D t,vec2 p){ vec2 b=max(abs(p)-1.55,0.); return (textureLod(t,vec2(p.x,-p.y)/3.2+.5,0.).r-.5)*.16+length(b); }
float smin(float a,float b,float k){ float h=max(k-abs(a-b),0.)/k; return min(a,b)-h*h*k*.25; }
float ell(vec3 p,vec3 r){ float k=length(p/r); return k*(k-1.)/length(p/(r*r)); }
float mapMinute(vec3 p){                                    // gilded plate with softly rounded edges
  p=rotz(p,uAng.x); p.z-=ZM; float d=outline(tMinute,p.xy);
  float t=.0055+.0095*sqrt(clamp(-d/.022,0.,1.)); vec2 w=vec2(d+.003,abs(p.z)-t+.003);
  float r=min(max(w.x,w.y),0.)+length(max(w,0.))-.003;
  float hub=max(length(p.xy)-.040,abs(p.z-.002)-.013)-.006;
  r=min(r,ell(p-vec3(0,-.452,0),vec3(.040,.040,.022)));
  return min(r,hub);
}
float mapHour(vec3 p){
  p=rotz(p,uAng.y); p.z-=ZH; float d=outline(tHour,p.xy);
  float t=.004+.75*clamp(-d,0.,.024); float r=max(d,abs(p.z)-t)*.75;
  // sun: domed face in a raised rim
  vec3 s=p-vec3(0,.67,.004); float R=length(s.xy);
  float ball=ell(s,vec3(.094,.094,.050));
  float ax=abs(s.x); vec2 e=vec2(ax-.033,s.y-.020);         // brow, nose, cheeks: shallow repousse, not a drawing
  ball-=.0060*exp(-(ax*ax/.00016+(s.y+.004)*(s.y+.004)/.0009))
       +.0045*exp(-((ax-.040)*(ax-.040)+(s.y+.030)*(s.y+.030))/.0005)-.0045*exp(-dot(e,e)/.00016);
  float rim=length(vec2(R-.104,s.z+.002))-.0095;
  r=min(r,min(ball*.8,rim));
  // crescent: a hollowed ball, thick at the back and sharp at the horns
  vec3 m=p-vec3(0,-.415,0);
  float cr=max(ell(m,vec3(.152,.160,.052)),-ell(m-vec3(0,-.066,.012),vec3(.124,.142,.16)));
  float prof=ell(vec3(abs(m.x)-.030,m.y-.066,m.z-.006),vec3(.034,.030,.030)); prof=smin(prof,ell(m-vec3(0,.052,.016),vec3(.012,.026,.024)),.012);
  r=min(r,smin(cr*.7,prof*.8,.008));
  return min(r,max(length(p.xy)-.052,abs(p.z)-.012)-.004);
}
float mapHands(vec3 p){ return min(min(mapMinute(p),mapHour(p)),max(length(p.xy)-.028,p.z-ZM)); }
// the clock face: z=0 is the enamelled ring; the stone inside it lies WALL deeper
const float WALL=.045;
float slab(float d,float z,float h){ vec2 w=vec2(d+.004,z-h+.004); return min(max(w.x,w.y),0.)+length(max(w,0.))-.004; }
float mapGilt(vec3 p){                                      // rings and numerals standing on the enamel
  if(p.z>.05) return p.z-.026;
  float r=length(p.xy-vec2(-.011,.006)), k=min(abs(r-1.066)-.022,abs(r-1.530)-.021);
  float e=slab(k,p.z,.012+.006*sqrt(clamp(-k/.022,0.,1.)));
  vec2 u=vec2(p.x,-p.y)/3.3+.5; float d=(textureLod(tNum,u,0.).r-.5)*.16;
  return min(e,slab(d,p.z,.013+.0045*sqrt(clamp(-d/.016,0.,1.)))); }
vec2 fold(vec2 p){ p=abs(p); if(p.y>p.x) p=p.yx;             // 12-fold symmetry down to one spoke along +x
  const vec2 m=vec2(-.258819,.965926); p-=2.*max(dot(p,m),0.)*m; return vec2(p.x,abs(p.y)); }
float mapSteel(vec3 p){                                     // twelve spokes and the star at the centre
  vec2 q=fold(p.xy); float z=p.z+.018;
  float bar=max(length(vec2(q.y,z))-.0095,max(.12-q.x,q.x-1.05));
  float star=dot(q-vec2(.205,0),normalize(vec2(.0258,.092)));      // edge from tip (r=.205) to valley (r=.117)
  return min(bar,slab(star,z,.004+.05*clamp(-star,0.,.1))); }
float mapStone(vec3 p){ float r=length(p.xy); return min(p.z+WALL,max(1.045-r,p.z)); }
float map(vec3 p){ return min(min(mapHands(p),mapGilt(p)),min(mapSteel(p),mapStone(p))); }
vec3 mapN(vec3 p){ vec2 e=vec2(1,-1)*clamp(pix*.4,.0018,.0045);
  return normalize(e.xyy*map(p+e.xyy)+e.yyx*map(p+e.yyx)+e.yxy*map(p+e.yxy)+e.xxx*map(p+e.xxx)); }
float shade(vec3 p,vec3 l,float k){                         // soft shadow; penumbra widens with distance
  if(l.z<.04) return 1.; float s=1.,t=.006,end=(ZM+.05-p.z)/l.z; end=min(end,1.2);
  for(int i=0;i<36&&t<end;i++){ float d=map(p+l*t); s=min(s,.5+.5*d*k/t); if(s<=0.) break; t+=clamp(d,.006,.08); }
  s=clamp(s,0.,1.); return s*s*(3.-2.*s); }
// ambient occlusion: how much closer the geometry is than open space, at five scales from crevice to stand-off gap
float occlusion(vec3 p,vec3 n){
  float o=0.,w=1.,h=.006;
  for(int i=0;i<5;i++){ vec3 s=p+n*h; float d=map(s); o+=w*max(h-d,0.)/h; w*=.72; h*=1.9; }
  return clamp(1.-o*.36,0.,1.); }
float mirrorOcc(vec3 p,vec3 r){                             // does the reflection see sky, or another part of the hands?
  float s=1.,t=.008; for(int i=0;i<12;i++){ float d=map(p+r*t); s=min(s,.15+9.*d/t); if(d<.0008) return 0.; t+=clamp(d,.008,.05); if(t>.35) break; }
  return clamp(s,0.,1.); }
vec3 envGold(vec3 r,float rough){                           // what polished metal up there would mirror
  float w=.04+rough*.6; float up=smoothstep(-w,w,r.y+.05);
  float lum=.55+.9*smoothstep(.25,.75,vn(r.xy*3.1+r.z*2.+5.)); // clouds
  float side=clamp(r.x*sign(uSun.x),-1.,1.)*smoothstep(-.1,.2,uSun.y); lum*=1.+.55*side;
  vec3 skyc=uAmb*mix(2.1,1.2,clamp(r.y*1.2,0.,1.))*lum+uNight*vec3(.020,.024,.036);
  float town=vn(vec2(atan(r.x,r.z)*5.,2.)); vec3 gnd=uAmb*(.025+.24*town*town*smoothstep(-.8,-.05,r.y))+uNight*vec3(.030,.021,.013);
  vec3 c=mix(gnd,skyc,up); return mix(c,uAmb*vec3(.075,.068,.055)+uNight*.004+lampC*vec3(.050,.042,.030),smoothstep(.15,-.15,r.z)); }  // the wall behind
float ggx(float nh,float a){ float d=nh*nh*(a*a-1.)+1.; return a*a/(d*d); }
vec3 gilt(vec3 p,vec3 n,vec3 spotC,bool iron){
  vec3 b=vec3(vn(p.xy*38.),vn(p.yx*38.+31.),0)-.5; n=normalize(n+vec3(b.xy,0)*(p.z<.03?.07:.16));   // hand-beaten surface
  float wear=vn(p.xy*24.+9.), ro=mix(.16,.34,wear); vec3 F0=vec3(1.,.82,.34)*mix(1.,.86,wear);
  if(iron) F0=vec3(.10,.095,.09);      // iron spindle
  float nv=max(dot(n,Vd),.02); vec3 F=F0+(1.-F0)*pow(1.-nv,5.)*.6, r=reflect(-Vd,n);
  float ao=occlusion(p,n), mo=mirrorOcc(p+n*.002,r);
  vec3 c=F*mix(F0*envGold(normalize(n+vec3(0,-.6,.2)),.5)*.28,envGold(r,ro),mo)*mix(.25,1.,ao);   // occluded: gold mirrored in gold
  float sv=uSunCol.g>.003?shade(p+n*.004,uSun,22.):0., nl=max(dot(n,uSun),0.);
  c+=uSunCol*sv*nl*(F0*.13+F*min(ggx(max(dot(n,normalize(uSun+Vd)),0.),ro)*.10,6.));
  if(uSpot>0.){ float pv=shade(p+n*.004,Ls,14.), pl=max(dot(n,Ls),0.);
    vec3 H=normalize(Ls+Vd); float nh=max(dot(n,H),0.);      // gilding: satin body, broad sheen, tight glint
    c+=spotC*pv*pl*mix(.35,1.,ao)*(F0*.12+F*(min(ggx(nh,ro+.12)*.24,1.7)+min(ggx(nh,.15)*.055,2.2)));
    c+=F0*spotC*.022*ao; }
  return c; }
vec3 paint(vec3 alb,vec3 p,vec3 n,vec3 spotC,float wash,float gloss){   // stone, enamel and steel
  float ao=occlusion(p,n)*mix(.72,1.,clamp(map(p+vec3(0,.05,.07))/.085,0.,1.));
  vec3 c=alb*(uAmb*ao+uNight*vec3(.022,.028,.048)*ao);
  if(uSunCol.g>.003){ float nl=max(dot(n,uSun),0.)*smoothstep(0.,.12,uSun.z+.12); if(nl>0.) c+=uSunCol*shade(p+n*.003,uSun,18.)*nl*(alb+gloss*ggx(max(dot(n,normalize(uSun+Vd)),0.),.35)*.004); }
  if(uSpot>0.){ float sh=shade(p+n*.003,Ls,14.);
    c+=spotC*sh*max(dot(n,Ls),0.)/.715*(alb+gloss*ggx(max(dot(n,normalize(Ls+Vd)),0.),.35)*.0025);
    c+=vec3(1.,.60,.31)*uSpot*.85*wash*max(dot(n,Lw),0.)*alb*ao; }
  vec3 r=reflect(-Vd,n); return c+gloss*envGold(r,.4)*(.035+.25*pow(1.-max(dot(n,Vd),0.),5.))*ao; }
vec3 face3d(vec2 q,vec3 spotC,float wash){                  // q: dial plane, y up. Everything inside the outer ring.
  vec3 d=Vd/Vd.z, p; float z=ZM+.045;
  for(int i=0;i<72;i++){ p=vec3(q,0)+d*z; float h=map(p); if(h<.0008) break; z-=max(h*.62,.0008); if(z<-WALL) break; }
  z=max(z,-WALL); p=vec3(q,0)+d*z; vec3 n=mapN(p);
  float ha=mapHands(p), gi=mapGilt(p), st=mapSteel(p), wa=mapStone(p), m=min(min(ha,gi),min(st,wa));
  if(m==ha) return gilt(p,n,spotC,length(p.xy)<.050&&p.z<ZM-.022&&abs(p.z-ZH)>.018);
  if(m==gi) return gilt(p,n,spotC,false);
  if(m==st) return paint(vec3(.150,.143,.125)*(.8+.4*vn(p.xy*30.)),p,n,spotC,wash,.35);
  vec2 u=vec2(p.x,-p.y)/3.3+.5; vec3 t=textureLod(tDial,u,clamp(log2(pix*500.)-.5,0.,4.)).rgb; vec3 alb=pow(t,vec3(2.2));
  if(length(p.xy)<1.052&&p.z>-WALL+.004) alb=vec3(.016,.017,.018);   // iron edge of the ring
  bool stone=p.z<-.030;
  if(stone){ vec2 e=vec2(.004,0); vec3 k=vec3(.3,.5,.2);       // mortar joints and tooling catch raking light
    float hx=dot(textureLod(tDial,u+e.xy*.3,1.).rgb-textureLod(tDial,u-e.xy*.3,1.).rgb,k), hy=dot(textureLod(tDial,u+e.yx*.3,1.).rgb-textureLod(tDial,u-e.yx*.3,1.).rgb,k);
    n=normalize(n+vec3(-hx,hy,0)*2.2); }
  alb*=mix(1.,mix(.74,1.,smoothstep(.02,.40,alb.g)),uSpot);
  return paint(alb,p,n,spotC,wash,stone?0.:.6); }

void main(){
  vec2 s=vec2(gl_FragCoord.x,uRes.y-gl_FragCoord.y), p=uOrigin+s/uScale;
  vec4 t=texture(tTower,p/vec2(2048,1152),-.6); vec3 c=vec3(0);
  if(p.y<0.) t=vec4(0);
  vec3 dq=uDial*vec3(p,1); vec2 q=dq.xy/dq.z, jx=dFdx(q), jy=dFdy(q); pix=length(jx);   // derivatives must stay outside branches
  if(t.a<.996) c=sky(p);
  vec3 bg=c;
  if(t.a>.003){
    vec3 alb=pow(t.rgb/t.a,vec3(2.2)); vec4 m=texture(tMat,p/vec2(2048,1152));
    vec3 n=vec3(m.rg*2.-1.,0); n.z=sqrt(max(1.-dot(n.xy,n.xy),.02)); float gold=m.b;
    vec3 V=-viewDir(p);
    float rd=length(q), face=smoothstep(1.568,1.553,rd)*step(400.,p.y);
    vec2 e=(p-vec2(988,712))/vec2(178,150); float er=length(e);        // narrow beam: hot centre, soft edge, faint spill
    float beam=pow(1.-smoothstep(.10,1.38,er),1.5)+.035*exp(-er*.9);
    float wash=step(780.,p.x)*exp(-max(1190.-p.y,0.)/230.)+.10*step(p.x,780.)*exp(-max(1190.-p.y,0.)/120.);
    float sunV=1., spV=1., ao=1.;
    float ndl=max(dot(n,uSun),0.)*smoothstep(0.,.12,uSun.z+.12+abs(n.x)*.5);
    vec3 spotC=vec3(1.,.83,.60)*uSpot*3.0*beam; lampC=spotC;
    vec3 nr=normalize(vec3(n.xy*1.5,n.z));                              // raking light brings out the stone
    vec3 lightS=spotC*max(dot(nr,Ls),0.)/.715*spV+vec3(1.,.60,.31)*uSpot*.85*wash*max(dot(nr,Lw),0.);
    alb*=mix(1.,mix(.74,1.,smoothstep(.02,.40,alb.g)),uSpot*(1.-gold));
    alb=mix(alb,alb*vec3(1.03,.95,.72),gold*uSpot);                   // gilding under a warm lamp
    vec3 f=alb*(uAmb*ao+uSunCol*ndl*sunV+lightS+uNight*vec3(.022,.028,.048)*(1.+2.*uMoonLit*max(dot(n,uMoon),0.)));
    f+=gold*alb*(uSunCol*sunV*pow(max(dot(n,normalize(uSun+V)),0.),18.)*1.2+spotC*spV*(min(ggx(max(dot(nr,normalize(Ls+V)),0.),.30)*.10,.7)-.12));
    if(face>0.){ vec3 a=vec3(0);                            // 8x supersampling
      for(int i=0;i<8;i++){ vec2 o=vec2(float(i)*.125-.4375,fract(float(i)*.375+.0625)-.5);
        vec2 k=q+jx*o.x+jy*o.y; a+=min(face3d(vec2(k.x,-k.y),spotC,wash),1.6)*.125; }
      f=mix(f,a,face); }
    float halo=textureLod(tMat,p/vec2(2048,1152),4.2).b*.6+textureLod(tMat,p/vec2(2048,1152),5.6).b*.6;
    if(face>0.) halo+=.35*exp(-max(mapHands(vec3(q.x,-q.y+ZM,ZM)),0.)/.035);
    f+=spotC*vec3(1.,.80,.45)*halo*.026;
    c=mix(bg,f,t.a);
  }
  c=max(c,0.); c=mix(c,1.-(1.-.7)*exp(-(c-.7)/.3),step(.7,c));    // soft shoulder
  c=pow(c,vec3(1./2.2));
  c+=(h1(gl_FragCoord.xy)+h1(gl_FragCoord.xy+71.7)-1.)/255.;       // dither: no banding in dark skies
  o=vec4(c,1);
}
