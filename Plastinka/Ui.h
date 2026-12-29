#pragma once
#pragma GCC push_options
#ifndef FLASHCARD
#pragma GCC optimize ("O2")
#endif
enum Page:uint8_t{PLAYER,LIST,BLUE,SETUP,ALBUM,EDIT,PAGES};
Rec uiRec;                                           // shared scratch record of the interface
inline int32_t since(uint32_t t){return int32_t(millis()-t);} // signed: a mark made during this frame is never "49 days ago"
void setOrientation(){lcdOrient(orientation);}
Page page=PLAYER,nextPage=PLAYER;float slide=0;int slideDir=1;uint32_t slideAt=0;  // slide 0..1 while changing pages
// ---------- Settings ----------
uint8_t bright=3,sleepIdx=2,timerIdx=0;uint32_t timerAt=0;
const uint8_t brightPwm[]={24,70,140,255};const int sleepSec[]={15,30,60,300,0},timerMin[]={0,15,30,60};
bool saveDirty=false;uint32_t dirtyAt=0;
void markSave(){saveDirty=true;dirtyAt=millis();}
void saveState(bool withPos){
  Preferences p;if(!p.begin("cydstate",false))return;
  uint8_t s[8]={uint8_t(int(volume)),shuffleOn,repeatMode,bright,sleepIdx};uint8_t o[8]={};p.getBytes("set",o,8);
  if(memcmp(s,o,8))p.putBytes("set",s,8);
  extern uint32_t shownHash;uint32_t q[2]={shownHash,withPos?playMs():0},w[2]={};p.getBytes("pos",w,8);
  if(shownHash&&memcmp(q,w,8))p.putBytes("pos",q,8);
  uint32_t a=scope>=0?albums[scope].hash:0;if(p.getUInt("alb",0)!=a)p.putUInt("alb",a);
  p.end();saveDirty=false;
}
// ---------- Screen state ----------
uint32_t shownHash=0;int shownTrack=-1;char title[96]="",artist[136]="";
struct Pal{uint32_t rb,g;};Pal*pal=nullptr;uint8_t*tex=nullptr;
constexpr int CX=110,CY=120;constexpr float R_OUT=77,R_COV=59.5f;
float angle=0,spin=0,arm=62,armTo=62;int discX=0;               // arm: degrees away from the disc centre
enum Swap:uint8_t{IDLE,OUT_,IN_};Swap swapSt=IDLE;uint32_t swapAt=0;int swapDir=1;
float press[8]={};uint32_t frameNow=0;int titleW=0;uint32_t titleAt=0;
bool dragBar=false,dragVol=false;float dragPos=0;
char toastText[64]="";uint32_t toastUntil=0;
float scrollP[PAGES]={},scrollV=0;int albTab=0,openAlb=-1;std::vector<uint16_t> view;   // tab of the list page, opened album and its tracks
bool listDrag=false;
uint32_t lastTouch=0;bool asleep=false;float light=0;uint32_t uiFrames=0,uiBusy=0,uiMax=0;
struct Dirty{int16_t x,y,w,h;};Dirty dirty[10];int dirtyN=0;
void inval(int x,int y,int w,int h){
  for(int i=0;i<dirtyN;i++){auto&d=dirty[i];if(x>=d.x&&y>=d.y&&x+w<=d.x+d.w&&y+h<=d.y+d.h)return;
    if(d.x>=x&&d.y>=y&&d.x+d.w<=x+w&&d.y+d.h<=y+h){d=dirty[--dirtyN];i--;}}
  if(dirtyN==10){dirty[0]={0,0,240,320};dirtyN=1;return;}
  dirty[dirtyN++]={int16_t(x),int16_t(y),int16_t(w),int16_t(h)};
}
void invalAll(){inval(0,0,240,320);}
void toast(const char*s){strlcpy(toastText,s,sizeof(toastText));toastUntil=millis()+2200;inval(0,164,240,36);}
void timeStr(uint32_t ms,char*o){uint32_t s=ms/1000;if(s>=3600)sprintf(o,"%lu:%02lu:%02lu",(unsigned long)(s/3600),(unsigned long)(s/60%60),(unsigned long)(s%60));else sprintf(o,"%lu:%02lu",(unsigned long)(s/60),(unsigned long)(s%60));}

// ---------- Cover ----------
void setTheme(RGB a){accent=a;bgTop={uint8_t(a.r*.27f+8),uint8_t(a.g*.27f+8),uint8_t(a.b*.27f+10)};}
void generatedCover(uint32_t h){ // tracks without art get their own colours
  RGB a=hueColor(h),b=hueColor(h,1.1f),d={uint8_t(b.r/4),uint8_t(b.g/4),uint8_t(b.b/3)};setTheme(a);
  for(int i=0;i<256;i++){RGB c=i<200?mix(a,d,i/199.f):mix(mix(a,d,.4f),{255,255,255},(i-200)/55.f);pal[i]={uint32_t(c.r)<<16|c.b,c.g};}
  for(int y=0;y<COV;y++)for(int x=0;x<COV;x++){float v=(x*.6f+y)*.95f+14*sinf((x-y)*.045f)+(esp_random()&1);tex[y*COV+x]=constrain(int(v),0,199);}
  for(int y=0;y<56;y++)for(int x=0;x<56;x++){int k=(iNote.bits[y*28+x/2]>>((x&1)*4))&15;if(k>3)tex[(y+32)*COV+x+30]=200+k*55/15;}
}
void loadTrackArt(int t){
  Rec&r=uiRec;shownTrack=t;
  if(!readRec(t,r)){title[0]=artist[0]=0;return;}
  strlcpy(title,r.title,sizeof(title));strlcpy(artist,r.artist,sizeof(artist));if(r.album[0]){if(artist[0])strlcat(artist," · ",sizeof(artist));strlcat(artist,r.album,sizeof(artist));}shownHash=r.hash;titleW=textW(fBig,title);titleAt=millis();
  bool ok=false;
  if(r.coverOk){
    Lock l(auxMx);char n[32];covName(r.hash,n);
    if(auxOpen(n)){uint8_t h[776];UINT k=0;
      if(f_lseek(&aux,0)==FR_OK&&f_read(&aux,h,776,&k)==FR_OK&&k==776&&!memcmp(h,&COV_MAGIC,4)){
        for(int i=0;i<256;i++)pal[i]={uint32_t(h[8+i*3])<<16|h[10+i*3],h[9+i*3]};
        ok=true;for(int i=0;i<COV*COV&&ok;i+=1800)ok=f_read(&aux,tex+i,1800,&k)==FR_OK&&k==1800;
        if(ok)setTheme({h[4],h[5],h[6]});}
    }
  }
  if(!ok)generatedCover(r.hash);
}

// ---------- Player screen ----------
// The cover inside the vinyl ring: fixed-point bilinear rotation, one row, runs from IRAM.
IRAM_ATTR __attribute__((optimize("O3"),noinline)) void coverRow(uint16_t*p,int n,int32_t u,int32_t v,int32_t c,int32_t s,int x,const uint8_t*by){
  const uint8_t*T=tex;const Pal*P=pal;
  for(;n>0;n--,u+=c,v-=s,x++){
    uint32_t fu=(u>>12)&15,fv=(v>>12)&15;const uint8_t*t=T+(v>>16)*COV+(u>>16);
    uint32_t w3=fu*fv,w1=fu*16-w3,w2=fv*16-w3,w0=256-fu*16-w2;
    const Pal&a=P[t[0]],&b=P[t[1]],&d=P[t[COV]],&e=P[t[COV+1]];
    uint32_t rb=a.rb*w0+b.rb*w1+d.rb*w2+e.rb*w3,g=a.g*w0+b.g*w1+d.g*w2+e.g*w3;
    uint32_t q=by[x&3],R=(rb>>24)+q,G=(g>>8)+(q>>1),B=((rb>>8)&255)+q;
    if(R>255)R=255;if(G>255)G=255;if(B>255)B=255;
    *p++=((R&0xF8)<<8)|((G&0xFC)<<3)|(B>>3);
  }
}
__attribute__((optimize("O2"))) void drawDisc(int cx,float ang){
  int X=cx+cv.ox;if(X+86<cv.cx0||X-86>=cv.cx1||CY+88<cv.cy0||CY-86>=cv.cy1)return;
  int32_t c=lrintf(cosf(ang)*65536),s=lrintf(sinf(ang)*65536);constexpr int32_t MID=((COV/2)<<16)-32768,LIM=((COV-1)<<16)-1;
  float tr=accent.r/255.f*.28f+.72f,tg=accent.g/255.f*.28f+.72f,tb=accent.b/255.f*.28f+.76f;
  int x0=max(cv.cx0,X-86),x1=min(cv.cx1,X+87);if(x0>=x1)return;
  auto edge=[&](int xa,int xb,int y,int dy){             // everything that is not plain cover: rim, vinyl, shadow
    uint16_t*p=px(xa,y);
    for(int x=xa;x<xb;x++,p++){
      int dx=x-X;float r=sqrtf(dx*dx+dy*dy);
      if(r>=R_OUT+.5f){float q=sqrtf(dx*dx+(dy-2)*(dy-2));if(q<85){int k=int((85-q)*1.6f);if(k>12)k=12;*p=blend(*p,0,k);}continue;}
      uint16_t out=0;
      if(r<R_COV+.5f)coverRow(&out,1,constrain(c*dx+s*dy+MID,0,LIM),constrain(-s*dx+c*dy+MID,0,LIM),0,0,x,bayer[y&3]);
      if(r>R_COV-.5f){                                   // grooves and two light cones
        float iv=1/r,h=(dx*.83f+dy*-.56f)*iv,k=(dx*.56f+dy*.83f)*iv;h*=h;h*=h;h*=h;k*=k;k*=k;k*=k;k*=k;
        int gr=int(r);float base=17+((gr*7)%5)*2.2f+(gr==68?-9:0)+h*62+k*20;if(r>R_OUT-1.6f)base+=26;if(r<R_COV+1.6f)base=8;
        uint16_t vin=dither(int(base*tr),int(base*tg),int(base*tb),x,y);
        if(r<R_COV+.5f)out=blend(out,vin,int((r-R_COV+.5f)*32));
        else if(r>R_OUT-.5f)out=blend(*p,vin,int((R_OUT+.5f-r)*32));
        else out=vin;
      }
      *p=out;
    }
  };
  for(int y=max(cv.cy0,CY-86);y<min(cv.cy1,CY+88);y++){
    int dy=y-CY,inner=abs(dy)<58?int(sqrtf(58.f*58.f-dy*dy)):-1;
    if(inner<0){edge(x0,x1,y,dy);continue;}
    int a=constrain(X-inner,x0,x1),b=constrain(X+inner+1,x0,x1);
    edge(x0,a,y,dy);edge(b,x1,y,dy);
    if(a<b){int dx=a-X;coverRow(px(a,y),b-a,c*dx+s*dy+MID,-s*dx+c*dy+MID,c,s,a,bayer[y&3]);}
  }
  disc(cx,CY,8,rgb(206,210,218));disc(cx,CY,4,rgb(12,13,16)); // spindle
}
void drawArm(){
  if(cv.cx1+0<=cv.ox+158||cv.cy1<40||cv.cy0>206)return;
  float a=(150-arm)*DEG_TO_RAD,c=cosf(a),s=sinf(a);constexpr float X=214,Y=60;
  uint16_t metal=rgb(204,210,220),shade=rgb(120,128,142);
  disc(X,Y+1,15,rgb(20,22,28),20);disc(X,Y,13.5f,rgb(44,48,58));disc(X,Y,12,rgb(34,37,45));
  capsule(X-c*9,Y-s*9,X-c*17,Y-s*17,4.5f,shade);capsule(X-c*9,Y-s*9,X-c*17,Y-s*17,3.3f,metal);
  capsule(X,Y,X+c*68,Y+s*68,1.7f,metal);
  float a2=a+.35f,hx=X+c*68,hy=Y+s*68;capsule(hx,hy,hx+cosf(a2)*13,hy+sinf(a2)*13,3.4f,rgb(26,28,34));
  capsule(hx+cosf(a2)*3,hy+sinf(a2)*3,hx+cosf(a2)*10,hy+sinf(a2)*10,1.4f,col(accent));
  disc(X,Y,6,metal);disc(X,Y,3,shade);
}
constexpr int BTN_X[5]={24,70,120,170,216};constexpr int BTN_Y=293;
void drawPlayer(){
  uint16_t ac=col(accent);char s[24];
  if(cv.cy0<42){ // top bar: every icon owns a 48-pixel-wide zone
    if(press[5]>0)disc(24,21,20,ac,int(press[5]*9));if(press[6]>0)disc(216,21,20,ac,int(press[6]*9));
    bool blink=connecting&&(frameNow/350&1);icon(iBt,24,21,linked?ac:blink?WHITE:connecting?DIM:SOFT);
    icon(iMinus,72,21,press[7]>0?WHITE:SOFT);icon(iPlus,168,21,press[7]>0?WHITE:SOFT);
    int v=volume;roundRect(90,19,60,4,2,WHITE,6);if(v)roundRect(90,19,max(4,v*60/VOL_MAX),4,2,WHITE,28);
    if(dragVol)disc(90+v*60/VOL_MAX,21,5,WHITE);
    icon(iList,216,21,SOFT);
  }
  if(cv.cy1>34&&cv.cy0<208){drawDisc(CX+discX,angle);drawArm();}
  if(cv.cy1>200&&cv.cy0<240){
    int k=32;
    if(titleW<=216)textC(fBig,120,219,title,WHITE,k);
    else{ // marquee
      int gap=48,span=titleW+gap;float t=int32_t(frameNow-titleAt)/1000.f-1.6f;float cyc=span/32.f+1.6f;t=t<0?0:fmodf(t,cyc);int off=min(int(t*32),span);if(off>=span)off=0;
      Cv q=cv;clipBox(max(cv.cx0,10+cv.ox),cv.cy0,min(cv.cx1,230+cv.ox),cv.cy1);
      if(cv.cx0<cv.cx1){text(fBig,12-off,219,title,WHITE);text(fBig,12-off+span,219,title,WHITE);}
      cv=q;
    }
    int aw=textW(fMid,artist);if(aw<=216)textC(fMid,120,236,artist,SOFT);else textBox(fMid,12,236,216,artist,SOFT);
  }
  if(cv.cy1>240&&cv.cy0<268){
    uint32_t d=durMs,p=min<uint32_t>(playMs(),d);float f=dragBar?dragPos:d?p/float(d):0;if(dragBar)p=f*d;
    roundRect(12,246,216,4,2,WHITE,6);int w=int(f*216+.5f);if(w>3)roundRect(12,246,w,4,2,ac);
    disc(12+f*216,247.5f,dragBar?7:4.5f,dragBar?WHITE:ac);
    timeStr(p,s);text(fSmall,12,264,s,dragBar?WHITE:SOFT);timeStr(d,s);textR(fSmall,228,264,s,SOFT);
    if(scope>=0&&!shuffleOn)sprintf(s,"%d / %d",orderPos+1,orderN);else if(scope>=0)sprintf(s,"альбом: %d",orderN);else sprintf(s,"%d / %d",shownTrack+1,trackCount);textC(fSmall,120,264,s,DIM);
  }
  if(cv.cy1>264){
    for(int i=0;i<5;i++)if(i!=2&&press[i]>0)disc(BTN_X[i],BTN_Y,23,ac,int(press[i]*10));
    icon(iShuffle,BTN_X[0],BTN_Y,shuffleOn?ac:DIM);if(shuffleOn)disc(BTN_X[0],BTN_Y+15,1.8f,ac);
    icon(iPrev,BTN_X[1],BTN_Y,WHITE);icon(iNext,BTN_X[3],BTN_Y,WHITE);
    int rm=repeatMode;icon(rm==2?iRepeat1:iRepeat,BTN_X[4],BTN_Y,rm?ac:DIM);if(rm)disc(BTN_X[4],BTN_Y+15,1.8f,ac);
    disc(120,BTN_Y,24.5f-press[2]*3,ac);icon(paused?iPlay:iPause,paused?121:120,BTN_Y,INK);
  }
  if(toastText[0]&&cv.cy1>164&&cv.cy0<200){int w=min(224,textW(fMid,toastText)+28);roundRect(120-w/2,168,w,28,14,rgb(30,33,41));textBox(fMid,120-w/2+14,187,w-26,toastText,WHITE);}
}

// ---------- Lists ----------
constexpr int ROW=48,HEAD=44;
struct Row{int i=-1;char t[88],a[56];uint32_t d;};Row*rows=nullptr;
void rowsReset(){for(int i=0;i<8;i++)rows[i].i=-1;}
Row&rowAt(int i,int slot){Row&w=rows[slot%8];if(w.i!=i&&readRec(i,uiRec)){w.i=i;strlcpy(w.t,uiRec.title,sizeof(w.t));strlcpy(w.a,uiRec.artist[0]?uiRec.artist:"Неизвестный исполнитель",sizeof(w.a));w.d=uiRec.durMs;}return w;}
Row&albRow(int a,int slot){Row&w=rows[slot%8];AlbName n;if(w.i!=10000+a&&albName(a,n)){w.i=10000+a;strlcpy(w.t,n.name,sizeof(w.t));w.d=n.rgb[0]<<16|n.rgb[1]<<8|n.rgb[2];}
  int c=albums[a].count,u=c%10,t=c/10%10;sprintf(w.a,"%d %s",c,t!=1&&u==1?"трек":t!=1&&u>1&&u<5?"трека":"треков");return w;}
int albAt(int k){for(int a=0;a<albumCount;a++)if(albums[a].count&&!k--)return a;return -1;} // empty albums are hidden
int albShown(){int n=0;for(int a=0;a<albumCount;a++)n+=albums[a].count>0;return n;}
int rowCount(Page p){return p==LIST?(albTab?albShown()+1:trackCount):p==ALBUM?view.size():p==EDIT?trackCount:0;}
void openView(int a){openAlb=a;view.clear();if(a>=0){view.reserve(albums[a].count);for(int i=0;i<trackCount;i++)if(albOf[i]==a)view.push_back(i);}rowsReset();}
void header(const char*t,const Icon*right){
  if(cv.cy0>=HEAD)return;
  clipBox(cv.x,0,cv.x+cv.w,HEAD);background();
  icon(iBack,22,22,WHITE);
  if(t)textBox(fBig,44,28,right?150:190,t,WHITE);
  else{ // two tabs
    uint16_t ac=col(accent);textC(fMid,82,27,"Треки",albTab?DIM:WHITE);textC(fMid,152,27,"Альбомы",albTab?WHITE:DIM);
    if(albTab)roundRect(120,36,64,3,1,ac);else roundRect(60,36,44,3,1,ac);
  }
  if(right)icon(*right,216,22,SOFT);rect(0,HEAD-1,240,1,WHITE,3);noClip();
}
int pressedRow=-1;
void drawList(Page pg){ // tracks, albums, one album, or picking tracks for an album
  uint16_t ac=col(accent);clipBox(cv.x,HEAD,cv.x+cv.w,320);
  float sy=scrollP[pg];int first=max(0,int(sy)/ROW),n=rowCount(pg);bool alb=pg==LIST&&albTab;
  for(int i=first;i<n&&i<first+7;i++){
    int y=HEAD+i*ROW-int(sy);if(y>=cv.cy1||y+ROW<=cv.cy0)continue;
    if(i==pressedRow&&pg==page)roundRect(6,y+3,226,ROW-6,10,WHITE,4);
    if(alb){
      if(!i){disc(25,y+24,16,ac,8);icon(iPlus,25,y+24,ac);text(fMid,52,y+29,"Новый альбом",ac);continue;}
      int a=albAt(i-1);if(a<0)break;Row&w=albRow(a,i);bool on=a==scope;
      if(on)roundRect(6,y+3,226,ROW-6,10,ac,5);
      disc(25,y+24,17,rgb(30,32,38));disc(25,y+24,14.5f,rgb(20,21,26));disc(25,y+24,10,rgb(w.d>>16,w.d>>8&255,w.d&255));disc(25,y+24,2.4f,INK);
      textBox(fMid,52,y+21,172,w.t,on?ac:WHITE);text(fSmall,52,y+37,w.a,SOFT);continue;
    }
    int t=pg==ALBUM?view[i]:i;Row&w=rowAt(t,i);bool cur=pg!=EDIT&&t==curTrack;char s[16];
    if(cur)roundRect(6,y+3,226,ROW-6,10,ac,5);
    if(pg==EDIT){bool on=albOf[t]==openAlb;disc(22,y+24,11,on?ac:rgb(70,75,88));if(on){capsule(17,y+24,20.5f,y+28,1.2f,INK);capsule(20.5f,y+28,27.5f,y+20,1.2f,INK);}else disc(22,y+24,9.3f,rgb(20,22,28));}
    else if(cur){float lv=paused?0:min(1.f,vu/20000.f);for(int k=0;k<4;k++){float h=3+(paused?0:13*lv*(.45f+.55f*fabsf(sinf(frameNow*.004f*(1+k*.37f)+k*1.7f))));rect(15+k*4,int(y+ROW/2+8-h),3,int(h),ac);}}
    else{sprintf(s,"%d",i+1);textC(fSmall,22,y+28,s,DIM);}
    timeStr(w.d,s);int dw=textW(fSmall,s);textR(fSmall,226,y+28,s,DIM);
    textBox(fMid,42,y+21,178-dw,w.t,cur?ac:WHITE);textBox(fSmall,42,y+37,178-dw,pg==EDIT&&albOf[t]!=NO_ALB&&albOf[t]!=openAlb?"Сейчас в другом альбоме":w.a,SOFT);
  }
  if(alb&&n==1){textC(fMid,120,200,"Альбомов пока нет",SOFT);}
  int total=n*ROW,vh=320-HEAD;
  if(total>vh){int h=max(24,vh*vh/total);roundRect(235,HEAD+int((vh-h)*sy/(total-vh)),3,h,1,WHITE,8);}
  noClip();
  if(pg==LIST)header(nullptr,&iGear);
  else{static AlbName nm;static int have=-1;if(have!=openAlb){have=openAlb;albName(openAlb,nm);}
    if(pg==ALBUM)header(nm.name,&iPlus);else header("Выбери треки",nullptr);}
}
void drawBlue(){
  uint16_t ac=col(accent);char s[48];clipBox(cv.x,HEAD,cv.x+cv.w,320);
  const char*st=!radioReady?"Bluetooth не запустился":linked?"Подключено":connecting?"Подключаюсь…":searching?"Ищу наушники…":found?"Выбери устройство":"Включи наушники и начни поиск";
  text(fSmall,16,HEAD+20,st,linked?ac:SOFT);
  if(linked||connecting){
    roundRect(8,HEAD+30,224,64,12,WHITE,4);icon(iPhones,32,HEAD+62,ac);
    textBox(fMid,54,HEAD+67,168,target.name[0]?target.name:"Наушники",WHITE);
    roundRect(8,HEAD+106,224,46,12,WHITE,pressedRow==100?10:4);textC(fMid,120,HEAD+134,linked?"Отключить":"Отмена",WHITE);
  }else{
    for(int i=0;i<found;i++){int y=HEAD+30+i*ROW-int(scrollP[BLUE]);if(y>=cv.cy1||y+ROW<=cv.cy0)continue;
      roundRect(8,y,224,ROW-6,12,WHITE,pressedRow==i?10:4);icon(iPhones,30,y+21,SOFT);
      if(!peers[i].name[0])sprintf(s,"%02X:%02X:%02X",peers[i].addr[3],peers[i].addr[4],peers[i].addr[5]);else strlcpy(s,peers[i].name,sizeof(s));
      textBox(fMid,52,y+26,172,s,WHITE);}
    if(!found){
      for(int k=0;k<3;k++){float q=searching?fmodf(frameNow/1800.f+k/3.f,1):.33f*(k+1);disc(120,190,22+q*46,ac,int((1-q)*5));}
      disc(120,190,24,ac);icon(iBt,120,190,INK);
      textC(fMid,120,284,searching?"Поиск идёт":haveTarget&&target.name[0]?"Подключить прежние":"Начать поиск",WHITE);}
  }
  noClip();header("Bluetooth",linked||connecting?nullptr:&iSync);
}
const char*const setNames[]={"Яркость","Экран гаснет","Таймер сна","Перевернуть экран","Цвета экрана","Калибровка касаний","Перечитать карту"};
void setValue(int i,char*s){*s=0;
  if(i==0)sprintf(s,"%d %%",(bright+1)*25);
  if(i==1){int v=sleepSec[sleepIdx];if(!v)strcpy(s,"никогда");else if(v<60)sprintf(s,"%d с",v);else sprintf(s,"%d мин",v/60);}
  if(i==2){if(!timerIdx)strcpy(s,"выкл");else sprintf(s,"%lu мин",(unsigned long)max(1,int((timerAt-frameNow+59999)/60000)));}
}
void drawSetup(){
  char s[24];
  for(int i=0;i<7;i++){int y=HEAD+3+i*37;if(y>=cv.cy1||y+37<=cv.cy0)continue;
    roundRect(8,y,224,34,10,WHITE,pressedRow==i?10:3);if(i==4){disc(170,y+17,8,rgb(255,0,0));disc(191,y+17,8,rgb(0,255,0));disc(212,y+17,8,rgb(0,0,255));}
    text(fMid,20,y+22,setNames[i],WHITE);setValue(i,s);if(*s)textR(fMid,222,y+22,s,col(accent));}
  textC(fSmall,120,317,"Plastinka " VERSION,DIM);header("Настройки",nullptr);
}
void drawPage(Page p,int ox){cv.ox=ox;if(p==PLAYER)drawPlayer();else if(p==BLUE)drawBlue();else if(p==SETUP)drawSetup();else drawList(p);}
void scene(){
  if(page==nextPage){drawPage(page,0);return;}
  int o=int(240*slide);Cv k=cv;
  // Each page is limited to its own half, so the two never overlap.
  auto half=[&](Page p,int ox){cv=k;pageL=max(0,ox);pageR=min(240,ox+240);noClip();if(cv.cx0<cv.cx1)drawPage(p,ox);};
  half(page,-slideDir*o);half(nextPage,slideDir*(240-o));cv=k;pageL=0;pageR=240;
}
void go(Page p){if(page!=nextPage||p==page)return;nextPage=p;static const int8_t depth[]={0,1,-1,2,2,3};slideDir=depth[p]>depth[page]?1:-1;
  slide=0;slideAt=millis();scrollV=0;pressedRow=-1;if(page==PLAYER&&p==LIST&&!albTab){int m=max(0,trackCount*ROW-(320-HEAD));scrollP[LIST]=constrain(int(curTrack)*ROW-2*ROW,0,m);}else if(p!=LIST)scrollP[p]=0;rowsReset();}
void goBack(){
  if(page==EDIT){refreshOrder();if(albums[openAlb].count){openView(openAlb);go(ALBUM);}else go(LIST);markSave();}
  else go(page==SETUP||page==ALBUM?LIST:PLAYER);
}

// ---------- Actions ----------
void change(int dir){ // manual next / previous
  if(!trackCount)return;
  if(dir<0&&playMs()>4000){seekTo(0);return;}
  int t=stepTrack(dir,false);swapDir=dir;playTrack(t);curTrack=t;
}
void setVolume(int v){v=constrain(v,0,VOL_MAX);if(v!=volume){volume=v;markSave();}press[7]=1;inval(48,0,144,42);}
void doAction(char k){
  switch(k){
    case 'p':togglePlay();press[2]=1;if(paused)markSave();break;
    case 'n':change(1);press[3]=1;break;
    case 'b':change(-1);press[1]=1;break;
    case '+':setVolume(volume+1);break;
    case '-':setVolume(volume-1);break;
    case 'h':setShuffle(!shuffleOn);press[0]=1;markSave();toast(shuffleOn?"Случайный порядок":"По порядку");break;
    case 'e':repeatMode=(repeatMode+1)%3;press[4]=1;markSave();toast(repeatMode==0?"Повтор выключен":repeatMode==1?"Повтор всех треков":"Повтор одного трека");break;
  }
  if(page==PLAYER)inval(0,264,240,56);
}
#ifdef FLASHCARD      // the test build must fit the old 1.25 MB slot
void backlightBegin(){pinMode(21,OUTPUT);}
void backlight(int v){digitalWrite(21,v>10);}
#else
void backlightBegin(){ledcAttach(21,5000,8);}
void backlight(int v){ledcWrite(21,v);}
#endif
void calibrate();
void settingsTap(int i){
  if(i==0){bright=(bright+1)%4;markSave();}
  if(i==1){sleepIdx=(sleepIdx+1)%5;markSave();}
  if(i==2){timerIdx=(timerIdx+1)%4;timerAt=millis()+timerMin[timerIdx]*60000;}
  if(i==3){orientation^=2;setOrientation();Preferences p;p.begin("cydscreen",false);p.putUChar("rotate",orientation);p.end();
    if(calibrated){p.begin("cydmp3",false);p.putUChar("calrot",calRotation);p.end();}}
  if(i==4){colorMode=(colorMode+1)&3;setOrientation();Preferences p;p.begin("cydscreen",false);p.putUChar("cmode",colorMode);p.end();}
  if(i==5)calibrate();
  if(i==6){albFlush(true,uiRec);saveState(true);ESP.restart();}
  invalAll();
}
// ---------- Touch ----------
int downX,downY,lastY;uint32_t downAt,moveAt;bool moved=false,swallow=false,discTouch=false;uint32_t repeatVolAt=0;int volHold=0;
int rowHit(int x,int y){
  if(y<HEAD)return -1;
  float scrollY=scrollP[page];
  if(page==LIST||page==ALBUM||page==EDIT){int i=(y-HEAD+int(scrollY))/ROW;return i<rowCount(page)?i:-1;}
  if(page==SETUP){int i=(y-HEAD-1)/37;return i<7?i:-1;}
  if(linked||connecting)return y>=HEAD+100&&y<HEAD+158?100:-1;
  if(!found)return y>120?200:-1;
  int i=(y-HEAD-30+int(scrollY))/ROW;return y>=HEAD+30&&i<found?i:-1;
}
void onTouch(const TouchEv&e){
  int x=e.x,y=e.y;uint32_t now=millis();lastTouch=now;float&scrollY=scrollP[page];
  if(e.type==0)Serial.printf("Tap %d,%d z%d\n",x,y,rawZ.load());
  if(asleep){if(e.type==0){asleep=false;swallow=true;invalAll();}return;}
  if(swallow){if(e.type==2)swallow=false;return;}
  if(e.type==0){
    downX=x;downY=lastY=y;downAt=moveAt=now;moved=false;discTouch=dragBar=dragVol=false;volHold=0;scrollV=0;
    if(page!=nextPage){swallow=true;return;}
    if(page==PLAYER){ // zones touch each other: there are no dead gaps between buttons
      if(y<46){
        if(x<48){press[5]=1;go(BLUE);swallow=true;}else if(x>=192){press[6]=1;go(LIST);swallow=true;}
        else if(x<88){doAction('-');volHold=-1;repeatVolAt=now+450;}else if(x>=152){doAction('+');volHold=1;repeatVolAt=now+450;}
        else{dragVol=true;setVolume(lrintf((x-90)*VOL_MAX/60.f));}
        inval(0,0,240,42);
      }else if(y>=267){int i=x<47?0:x<95?1:x<145?2:x<193?3:4;doAction("hbpne"[i]);}
      else if(y>=236){dragBar=durMs>0;dragPos=constrain((x-12)/216.f,0.f,1.f);inval(0,238,240,30);}
      else discTouch=true;
    }else{
      if(y<HEAD){if(x<(page==LIST?50:120))goBack();
        else if(page==LIST&&x<192){int t=x>=114;if(t!=albTab){albTab=t;scrollP[LIST]=0;rowsReset();}}
        else if(page==LIST)go(SETUP);else if(x>=180&&page==ALBUM)go(EDIT);else if(x>=180&&page==BLUE)btSearch();swallow=true;invalAll();return;}
      pressedRow=rowHit(x,y);listDrag=true;invalAll();
    }
  }else if(e.type==1){
    if(abs(x-downX)>9||abs(y-downY)>9)moved=true;
    if(dragBar){dragPos=constrain((x-12)/216.f,0.f,1.f);inval(0,238,240,30);}
    if(dragVol)setVolume(lrintf((x-90)*VOL_MAX/60.f));
    if(listDrag&&moved&&page!=SETUP){
      if(pressedRow>=0)pressedRow=-1;
      int total=page!=BLUE?rowCount(page)*ROW:linked||connecting?0:found*ROW+40;float m=max(0,total-(320-HEAD));
      float d=lastY-y;scrollY=constrain(scrollY+d,0.f,m);uint32_t dt=max<uint32_t>(1,now-moveAt);scrollV=scrollV*.6f+d/dt*.4f;lastY=y;moveAt=now;invalAll();
    }
  }else{
    volHold=0;
    if(dragBar){dragBar=false;seekTo(uint32_t(dragPos*durMs));inval(0,238,240,30);}
    if(dragVol){dragVol=false;inval(48,0,144,42);}
    if(discTouch){int d=x-downX;if(abs(d)>36&&abs(d)>abs(y-downY))doAction(d<0?'n':'b');else if(!moved)doAction('p');discTouch=false;}
    if(listDrag){listDrag=false;int i=pressedRow;pressedRow=-1;
      if(now-moveAt>80)scrollV=0;
      if(!moved&&i>=0){
        if(page==LIST&&albTab){int a=i?albAt(i-1):albNew();if(a<0)toast("Не получилось создать");else{openView(a);go(i?ALBUM:EDIT);}}
        else if(page==LIST||page==ALBUM){int t=page==ALBUM?view[i]:i,sc=page==ALBUM?openAlb:-1;
          bool same=t==curTrack&&loaded;swapDir=t<curTrack?-1:1;selectTrack(t,sc);paused=false;if(!same){playTrack(t);curTrack=t;}markSave();go(PLAYER);}
        else if(page==EDIT){albSet(i,albOf[i]==openAlb?NO_ALB:openAlb);}
        else if(page==SETUP)settingsTap(i);
        else if(i==100)btDisconnect();
        else if(i==200){if(haveTarget&&target.name[0]&&!searching)btConnect(target);else btSearch();}
        else if(i<found)btConnect(peers[i]);
      }
      invalAll();}
  }
}
void calibrate(){
  paused=true;bool was=calibrated;Pt old[3];memcpy(old,cal,sizeof(old));calibrated=false;delay(20);
  static int tx,ty,step;const int xs[]={20,219,20,120},ys[]={20,20,299,160};Pt got[3];bool ok=true;
  auto view=[]{textC(fBig,120,110,step<3?"Нажми на кружок":"Проверка: нажми ещё раз",WHITE);char s[16];sprintf(s,"%d из 4",step+1);textC(fMid,120,134,s,SOFT);disc(tx,ty,13,col(accent));disc(tx,ty,4,INK);};
  uint32_t t0=millis();
  for(step=0;step<4&&ok;step++){
    tx=xs[step];ty=ys[step];render(0,0,240,320,view);
    while(rawDown&&millis()-t0<40000)delay(5);
    delay(180);long sx=0,sy=0;int n=0;
    while(n<14){if(millis()-t0>40000){ok=false;break;}
      if(rawDown){if(n>=0){sx+=rawX;sy+=rawY;}n++;}else n=sx=sy=0;delay(8);}
    if(!ok)break;
    Pt p={int(sx/n),int(sy/n)};Serial.printf("Cal %d: %d,%d\n",step,p.x,p.y);
    if(step<3)got[step]=p;
    if(step==2){memcpy(cal,got,sizeof(cal));calRotation=orientation;ok=labs(cross(cal[1],cal[2]))>4000000;}
    if(step==3){Pt q=toScreen(p);Serial.printf("Check %d,%d\n",q.x,q.y);if(abs(q.x-120)>16||abs(q.y-160)>16){step=-1;}} // off target: repeat
  }
  while(rawDown)delay(5);
  if(ok){Preferences p;p.begin("cydmp3",false);p.putBytes("touchSPI1",cal,sizeof(cal));p.putUChar("calrot",calRotation);p.end();calibrated=true;toast("Калибровка сохранена");}
  else{memcpy(cal,old,sizeof(cal));calibrated=was;}
  xQueueReset(touchQ);swallow=false;lastTouch=millis();invalAll();
}
// ---------- Frame ----------
void uiFrame(){
  uint32_t now=millis();float dt=min<uint32_t>(now-frameNow,100)/1000.f;frameNow=now;
  TouchEv e;while(xQueueReceive(touchQ,&e,0))onTouch(e);
  if(volHold&&int32_t(now-repeatVolAt)>=0){repeatVolAt=now+110;setVolume(volume+volHold);}
  if(int k=btKey.exchange(0)){Serial.printf("Headset key %02x\n",k);
    if(k==ESP_AVRC_PT_CMD_FORWARD)doAction('n');else if(k==ESP_AVRC_PT_CMD_BACKWARD)doAction('b');else if(k==ESP_AVRC_PT_CMD_STOP){if(!paused)doAction('p');}else doAction('p');}
  if(int k=volIn.exchange(-1);k>=0){                    // volume buttons on the headphones
    int v=(k*VOL_MAX+63)/127;Serial.printf("Headphone volume %d -> %d\n",k,v);
    if(hwVol&&v!=volume&&since(volAt)>500){volSent=v;setVolume(v);}}
  if(linkLost.exchange(false)){paused=true;toast("Наушники отключены");markSave();}
  if(trackError.exchange(false))toast("Трек не читается");
  if(timerIdx&&int32_t(now-timerAt)>=0){timerIdx=0;paused=true;markSave();}
  now=frameNow=millis();
  if(albPending&&page!=EDIT&&page==nextPage)albFlush(false,uiRec);
  static bool wasPaused=true;static uint32_t posSaved=0;
  if(wasPaused!=paused){wasPaused=paused;press[2]=max(press[2],.4f);if(paused)markSave();inval(0,264,240,56);}
  if(saveDirty&&since(dirtyAt)>1500)saveState(true);
  if(!paused&&now-posSaved>60000){posSaved=now;saveState(true);}
  // Light
  int lim=sleepSec[sleepIdx];if(lim&&!asleep&&since(lastTouch)>lim*1000)asleep=true;
  float want=asleep?0:brightPwm[bright];if(light!=want){light+=(want-light)*min(1.f,dt*(asleep?4:12));if(fabsf(light-want)<1.5f)light=want;backlight(int(light));}
  // Track change: the disc slides out, the cover is swapped off-screen, the new disc slides in.
  if(swapSt==IDLE&&curTrack!=shownTrack&&trackCount){
    if(page==PLAYER&&!asleep&&page==nextPage&&shownTrack>=0){swapSt=OUT_;swapAt=now;}
    else{loadTrackArt(curTrack);angle=0;invalAll();markSave();}
  }
  if(swapSt==OUT_){float t=min(1.f,(now-swapAt)/200.f);discX=-swapDir*int(t*t*205);
    if(t>=1){loadTrackArt(curTrack);angle=0;spin=0;swapSt=IN_;swapAt=millis();discX=swapDir*225;invalAll();swapDir=1;markSave();}
    inval(0,34,240,174);}
  else if(swapSt==IN_){float t=min(1.f,(now-swapAt)/340.f),q=1-t;static int from=0;if(!from)from=discX;discX=int(from*q*q*q);if(t>=1){discX=0;swapSt=IDLE;from=0;}inval(0,34,240,174);}
  // Disc and tonearm
  bool run=!paused&&loaded&&swapSt!=OUT_;float goal=run&&arm<38.5f?1:0;
  spin+=constrain(goal-spin,-dt*1.6f,dt*1.1f);angle+=spin*dt*1.15f;if(angle>TWO_PI)angle-=TWO_PI;
  uint32_t d=durMs;armTo=run&&swapSt==IDLE?37.3f-8*(d?min(1.f,playMs()/float(d)):0):62;
  float da=armTo-arm;static float armDrawn=0;
  if(fabsf(da)>.02f)arm+=fabsf(da)<.6f?da:constrain(da*dt*7,-dt*75,dt*75);
  if(!asleep){
    if(page!=nextPage){float t=min(1.f,(now-slideAt)/240.f);slide=1-(1-t)*(1-t)*(1-t);if(t>=1){page=nextPage;slide=0;}invalAll();}
    else if(page==PLAYER){
      if(fabsf(arm-armDrawn)>.25f){armDrawn=arm;inval(158,40,82,166);}
      if(spin>0.001f)inval(CX-60,CY-60,121,121);
      if(titleW>216&&int32_t(now-titleAt)>1500)inval(0,200,240,28);
      static uint32_t sec=~0u;static int wpx=-1;uint32_t pm=playMs();int w=d?pm*216ULL/d:0;if(pm/1000!=sec||w!=wpx){sec=pm/1000;wpx=w;inval(0,238,240,30);}
      for(int i=0;i<8;i++)if(press[i]>0){press[i]=max(0.f,press[i]-dt*4);if(i<5)inval(BTN_X[i]-25,265,50,55);else inval(i==5?0:i==6?192:48,0,i==7?144:48,42);}
      static bool lk=false;if(connecting||lk!=linked){static uint32_t b=0;if(lk!=linked||now-b>350){b=now;lk=linked;inval(0,0,48,42);}}
      if(toastText[0]&&int32_t(now-toastUntil)>0){toastText[0]=0;inval(0,164,240,36);}
    }else if(page==LIST||page==ALBUM||page==EDIT){float&scrollY=scrollP[page];
      if(!listDrag&&fabsf(scrollV)>.02f){float m=max(0,rowCount(page)*ROW-(320-HEAD));scrollY+=scrollV*dt*1000;scrollV*=powf(.04f,dt);if(scrollY<0||scrollY>m){scrollY=constrain(scrollY,0.f,m);scrollV=0;}invalAll();}
      int ci=page==ALBUM?int(std::find(view.begin(),view.end(),uint16_t(curTrack))-view.begin()):int(curTrack);if(!paused&&page!=EDIT&&!(page==LIST&&albTab)&&ci<rowCount(page)){int y=HEAD+ci*ROW-int(scrollY);if(y<320&&y>0)inval(12,max(HEAD,y+12),22,min(ROW-16,320-y));}
    }else if(page==BLUE){if(btDirty.exchange(false))invalAll();if(searching&&!found)inval(48,118,144,144);}
    else if(timerIdx){static uint32_t m=0;if(now/10000!=m){m=now/10000;invalAll();}}
    if(page!=BLUE&&btDirty.exchange(false))inval(0,0,240,42);
    uint32_t t=micros();int n=dirtyN;
    for(int i=0;i<n;i++)render(dirty[i].x,dirty[i].y,dirty[i].w,dirty[i].h,scene);
    dirtyN=0;t=micros()-t;if(n){uiFrames++;uiBusy+=t;if(t>uiMax)uiMax=t;}
  }else dirtyN=0;
}
#pragma GCC pop_options
