#pragma once
#pragma GCC push_options
#pragma GCC optimize ("O2")
// Everything is composed off-screen in small slices, so nothing ever flickers.
SPIClass lcdBus(HSPI);
Adafruit_ST7789 lcd(&lcdBus,15,2,-1);
// Panels of these boards differ. Bit 0: blue first, bit 1: inversion. 0 suits the board this was developed on.
uint8_t colorMode=0;
void lcdOrient(uint8_t o){lcd.invertDisplay(colorMode&2);lcd.setRotation(o);uint8_t m=(o==2?0:ST77XX_MADCTL_MX|ST77XX_MADCTL_MY)|(colorMode&1?8:0);lcd.sendCommand(ST77XX_MADCTL,&m,1);}
constexpr int SLICE=3840;               // pixels: 240 x 16
uint16_t *slice=nullptr;
struct Cv{int x,y,w,h;int cx0,cy0,cx1,cy1;int ox;} cv;  // slice rectangle, clip box, page offset
struct RGB{uint8_t r,g,b;};
RGB accent={86,222,190}, bgTop={22,44,46}, bgBot={9,10,14};
constexpr uint16_t rgb(int r,int g,int b){return ((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3);}
constexpr uint16_t WHITE=0xFFFF, SOFT=rgb(168,176,190), DIM=rgb(104,112,126), INK=rgb(14,16,20);
inline uint16_t col(RGB c){return rgb(c.r,c.g,c.b);}
inline RGB mix(RGB a,RGB b,float t){return {uint8_t(a.r+(b.r-a.r)*t),uint8_t(a.g+(b.g-a.g)*t),uint8_t(a.b+(b.b-a.b)*t)};}
static DRAM_ATTR const uint8_t bayer[4][4]={{0,4,1,5},{6,2,7,3},{1,5,0,4},{7,3,6,2}};
inline uint16_t dither(int r,int g,int b,int x,int y){
  int d=bayer[y&3][x&3];
  r+=d;g+=d>>1;b+=d; if(r>255)r=255;if(g>255)g=255;if(b>255)b=255;
  return rgb(r,g,b);
}
inline uint16_t blend(uint16_t bg,uint16_t fg,int a){ // a: 0..32
  uint32_t b=(bg|(bg<<16))&0x07E0F81F,f=(fg|(fg<<16))&0x07E0F81F;
  b=(b+(((f-b)*a)>>5))&0x07E0F81F; return b|(b>>16);
}
inline uint16_t *px(int x,int y){return slice+(y-cv.y)*cv.w+(x-cv.x);}
inline void plot(int x,int y,uint16_t c,int a){
  if(a<=0||x<cv.cx0||x>=cv.cx1||y<cv.cy0||y>=cv.cy1)return;
  uint16_t*p=px(x,y); *p=a>=32?c:blend(*p,c,a);
}
int pageL=0,pageR=240;                  // horizontal limits of the page being drawn during a slide
void clipBox(int x0,int y0,int x1,int y1){
  cv.cx0=max(max(cv.x,pageL),x0);cv.cy0=max(cv.y,y0);cv.cx1=min(min(cv.x+cv.w,pageR),x1);cv.cy1=min(cv.y+cv.h,y1);
}
void noClip(){clipBox(0,0,240,320);}
void background(){
  for(int y=cv.cy0;y<cv.cy1;y++){
    float t=1-y/320.f;t*=t; RGB c=mix(bgBot,bgTop,t);
    uint16_t pat[4];for(int i=0;i<4;i++)pat[i]=dither(c.r,c.g,c.b,i,y);
    uint16_t*p=px(cv.cx0,y);for(int x=cv.cx0;x<cv.cx1;x++)*p++=pat[x&3];
  }
}
void rect(int x,int y,int w,int h,uint16_t c,int a=32){
  x+=cv.ox;int x0=max(x,cv.cx0),x1=min(x+w,cv.cx1),y0=max(y,cv.cy0),y1=min(y+h,cv.cy1);
  for(int j=y0;j<y1;j++){uint16_t*p=px(x0,j);for(int i=x0;i<x1;i++,p++)*p=a>=32?c:blend(*p,c,a);}
}
// Anti-aliased capsule: a line with round ends. Also used for discs (both ends equal).
void capsule(float ax,float ay,float bx,float by,float r,uint16_t c,int a=32){
  ax+=cv.ox;bx+=cv.ox;
  int x0=max(cv.cx0,int(floorf(min(ax,bx)-r-1))),x1=min(cv.cx1,int(ceilf(max(ax,bx)+r+2)));
  int y0=max(cv.cy0,int(floorf(min(ay,by)-r-1))),y1=min(cv.cy1,int(ceilf(max(ay,by)+r+2)));
  if(x0>=x1||y0>=y1)return;
  float dx=bx-ax,dy=by-ay,l2=dx*dx+dy*dy,inv=l2>0?1/l2:0,in2=r>.5f?(r-.5f)*(r-.5f):0,out2=(r+.5f)*(r+.5f);
  for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
    float qx=x-ax,qy=y-ay,t=(qx*dx+qy*dy)*inv;if(t<0)t=0;else if(t>1)t=1;
    qx-=t*dx;qy-=t*dy;float d2=qx*qx+qy*qy;
    if(d2>=out2)continue;
    int k=a;if(d2>in2)k=int(a*(r+.5f-sqrtf(d2))+.5f);
    if(k>0){uint16_t*p=px(x,y);*p=k>=32?c:blend(*p,c,k);}
  }
}
void disc(float x,float y,float r,uint16_t c,int a=32){capsule(x,y,x,y,r,c,a);}
void roundRect(int x,int y,int w,int h,int r,uint16_t c,int a=32){
  int X=x+cv.ox,x0=max(X,cv.cx0),x1=min(X+w,cv.cx1),y0=max(y,cv.cy0),y1=min(y+h,cv.cy1);
  for(int j=y0;j<y1;j++){
    float qy=max(max(y+r-j-.5f,j+.5f-(y+h-r)),0.f);uint16_t*p=px(x0,j);
    for(int i=x0;i<x1;i++,p++){
      int k=a;float qx=max(X+r-i-.5f,i+.5f-(X+w-r));
      if(qx>0&&qy>0){float d=r+.5f-sqrtf(qx*qx+qy*qy);if(d<=0)continue;if(d<1)k=int(a*d);}
      *p=k>=32?c:blend(*p,c,k);
    }
  }
}
void alphaMap(const uint8_t*bits,int w,int h,int x,int y,uint16_t c,int a,int fade){
  int stride=(w+1)/2,y0=max(y,cv.cy0),y1=min(y+h,cv.cy1),x0=max(x,cv.cx0),x1=min(x+w,cv.cx1);
  for(int j=y0;j<y1;j++){
    const uint8_t*row=bits+(j-y)*stride;uint16_t*p=px(x0,j);
    for(int i=x0;i<x1;i++,p++){
      int u=i-x,v=(row[u>>1]>>((u&1)*4))&15;if(!v)continue;
      int k=(v*a*70)>>10;                       // 15*32 -> 32
      if(fade){int e=min(i-cv.cx0,cv.cx1-1-i);if(e<fade)k=k*e/fade;}
      *p=k>=32?c:blend(*p,c,k);
    }
  }
}
void icon(const Icon&i,int cx,int cy,uint16_t c,int a=32){alphaMap(i.bits,i.w,i.h,cx+cv.ox-i.w/2,cy-i.h/2,c,a,0);}
uint32_t nextCp(const char*&s){
  uint8_t c=*s++;if(c<0x80)return c;
  int n=c>=0xF0?3:c>=0xE0?2:c>=0xC0?1:0;uint32_t v=c&(0x3F>>n);
  while(n--&&(uint8_t(*s)&0xC0)==0x80)v=v<<6|(*s++&0x3F);
  return v;
}
const Glyph* glyph(const Font&f,uint32_t cp){
  int a=0,b=f.n-1;
  while(a<=b){int m=(a+b)/2;if(f.g[m].cp==cp)return f.g+m;if(f.g[m].cp<cp)a=m+1;else b=m-1;}
  return cp=='?'?nullptr:glyph(f,'?');
}
int textW(const Font&f,const char*s){int w=0;while(*s){auto g=glyph(f,nextCp(s));if(g)w+=g->adv;}return w;}
int text(const Font&f,int x,int y,const char*s,uint16_t c,int a=32,int fade=0){ // y is the baseline
  x+=cv.ox;
  if(y+f.px/2<cv.cy0||y-f.px-3>=cv.cy1)return x;
  while(*s&&x<cv.cx1){auto g=glyph(f,nextCp(s));if(!g)continue;
    if(x+g->adv+4>cv.cx0)alphaMap(f.bits+g->off,g->w,g->h,x+g->x,y+g->y,c,a,fade);x+=g->adv;}
  return x;
}
void textC(const Font&f,int cx,int y,const char*s,uint16_t c,int a=32){text(f,cx-textW(f,s)/2,y,s,c,a);}
void textR(const Font&f,int rx,int y,const char*s,uint16_t c,int a=32){text(f,rx-textW(f,s),y,s,c,a);}
// Text limited to a box: fades out at the right edge.
void textBox(const Font&f,int x,int y,int w,const char*s,uint16_t c,int a=32){
  Cv k=cv;cv.cx0=max(cv.cx0,x+cv.ox);cv.cx1=min(cv.cx1,x+w+cv.ox);
  if(cv.cx0<cv.cx1){
    if(textW(f,s)<=w)text(f,x,y,s,c,a);
    else{ // fade only the tail
      Cv q=cv;int edge=x+w+k.ox-14;
      cv.cx1=min(q.cx1,edge);if(cv.cx0<cv.cx1)text(f,x,y,s,c,a);
      for(int i=0;i<14;i++){cv.cx0=max(q.cx0,edge+i);cv.cx1=min(q.cx1,edge+i+1);if(cv.cx0<cv.cx1)text(f,x,y,s,c,a*(14-i)/15);}
    }
  }
  cv=k;
}
bool shotMode=false;
void render(int x,int y,int w,int h,void(*scene)()){
  if(x<0){w+=x;x=0;}if(y<0){h+=y;y=0;}w=min(w,240-x);h=min(h,320-y);if(w<=0||h<=0)return;
  int rows=min(SLICE/w,h);
  for(int j=0;j<h;j+=rows){
    int n=min(rows,h-j);cv={x,y+j,w,n,x,y+j,x+w,y+j+n,0};
    background();scene();
    if(shotMode)Serial.write((uint8_t*)slice,w*n*2);
    else{lcd.startWrite();lcd.setAddrWindow(x,y+j,w,n);lcd.writePixels(slice,w*n);lcd.endWrite();}
  }
}
#pragma GCC pop_options
