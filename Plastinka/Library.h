#pragma once
// The card is indexed at boot, before Bluetooth takes most of the memory.
// Results live on the card in /.cyd: library.bin (one 512-byte record per track) and *.cov (cover textures).
#include "ff.h"
#include <miniz.h>
#include <esp32/rom/tjpgd.h>
constexpr int COV=120, MAX_TRACKS=1000;
constexpr uint32_t COV_MAGIC=0x31565943, LIB_MAGIC=0x35445943;
struct Rec{
  char path[256],title[96],artist[64],album[60];
  uint32_t size,start,durMs,coverPos,coverLen,hash;
  uint8_t coverType,coverOk,accent[3],pad[7];
};
static_assert(sizeof(Rec)==512,"record size");
int trackCount=0;
bool sdOk=false;const char*sdError="";
FIL aux;String auxPath;SemaphoreHandle_t auxMx;   // one shared file window for index and covers
struct Lock{SemaphoreHandle_t m;Lock(SemaphoreHandle_t x):m(x){xSemaphoreTake(m,portMAX_DELAY);}~Lock(){xSemaphoreGive(m);}};
bool auxOpen(const char*path){
  if(auxPath==path)return true;
  if(auxPath.length())f_close(&aux);
  auxPath="";if(f_open(&aux,path,FA_READ)!=FR_OK)return false;
  auxPath=path;return true;
}
void auxClose(){if(auxPath.length())f_close(&aux);auxPath="";}
bool readRec(int i,Rec&r){
  Lock l(auxMx);UINT n=0;
  return i>=0&&i<trackCount&&auxOpen("0:/.cyd/library.bin")&&f_lseek(&aux,512u*(i+1))==FR_OK&&f_read(&aux,&r,512,&n)==FR_OK&&n==512;
}
bool writeRec(int i,const Rec&r){
  Lock l(auxMx);auxClose();UINT n=0;if(f_open(&aux,"0:/.cyd/library.bin",FA_READ|FA_WRITE)!=FR_OK)return false;
  bool ok=f_lseek(&aux,512u*(i+1))==FR_OK&&f_write(&aux,&r,512,&n)==FR_OK&&n==512;return f_close(&aux)==FR_OK&&ok;
}
uint32_t fnv(const char*s,uint32_t size){uint32_t h=2166136261u;while(*s)h=(h^uint8_t(*s++))*16777619u;return (h^size)*16777619u;}
void covName(uint32_t hash,char*out){sprintf(out,"0:/.cyd/%08lx.cov",(unsigned long)hash);}

// ---------- Albums: a folder on the card, else the album tag, else made on the device ----------
struct AlbName{char name[60];uint8_t rgb[4];};       // albums.bin, one per album
struct Alb{uint32_t hash;uint16_t count;bool art;};
constexpr int MAX_ALB=250;constexpr uint8_t NO_ALB=255;
Alb*albums=nullptr;int albumCount=0,albCap=MAX_ALB;uint8_t*albOf=nullptr;uint8_t*albDirty=nullptr;std::atomic<int> albPending{0};
uint32_t albHash(const char*s){return fnv(s,7);}
RGB hueColor(uint32_t h,float add=0){float hue=(h%360)/60.f+add;auto c=[&](float o){float q=fmodf(hue+o,6);return uint8_t(70+165*constrain(fabsf(q-3)-1,0.f,1.f));};return RGB{c(0),c(4),c(2)};}
bool albName(int a,AlbName&n){Lock l(auxMx);UINT k=0;memset(&n,0,sizeof(n));
  return a>=0&&a<albumCount&&auxOpen("0:/.cyd/albums.bin")&&f_lseek(&aux,64u*a)==FR_OK&&f_read(&aux,&n,64,&k)==FR_OK&&k==64;}
bool albPut(int a,const AlbName&n){Lock l(auxMx);auxClose();UINT k=0;if(f_open(&aux,"0:/.cyd/albums.bin",FA_WRITE|FA_OPEN_ALWAYS)!=FR_OK)return false;
  bool ok=f_lseek(&aux,64u*a)==FR_OK&&f_write(&aux,&n,64,&k)==FR_OK&&k==64;return f_close(&aux)==FR_OK&&ok;}
int albFind(uint32_t h){for(int i=0;i<albumCount;i++)if(albums[i].hash==h)return i;return -1;}
int albNew(){ // empty album with the first free number; 16 spare places until the next start
  if(albumCount>=albCap)return -1;
  AlbName n={};uint32_t h;int k=1;do{sprintf(n.name,"Альбом %d",k++);h=albHash(n.name);}while(albFind(h)>=0);
  RGB c=hueColor(h);n.rgb[0]=c.r;n.rgb[1]=c.g;n.rgb[2]=c.b;if(!albPut(albumCount,n))return -1;
  albums[albumCount]={h,0,false};return albumCount++;
}
void albSet(int t,uint8_t a){
  if(albOf[t]==a)return;if(albOf[t]!=NO_ALB)albums[albOf[t]].count--;albOf[t]=a;if(a!=NO_ALB)albums[a].count++;
  if(!(albDirty[t>>3]>>(t&7)&1)){albDirty[t>>3]|=1<<(t&7);albPending++;}
}
void albFlush(bool all,Rec&r){ // memory is updated at once, the card one track at a time so the music never waits
  for(int t=0;t<trackCount&&albPending;t++)if(albDirty[t>>3]>>(t&7)&1){
    AlbName n={};uint8_t a=albOf[t];if(a!=NO_ALB)albName(a,n);
    if(readRec(t,r)){memcpy(r.album,n.name,60);writeRec(t,r);
      if(a!=NO_ALB&&r.coverOk&&!albums[a].art){albums[a].art=true;memcpy(n.rgb,r.accent,3);albPut(a,n);}}
    albDirty[t>>3]&=~(1<<(t&7));albPending--;if(!all)return;
  }
}

// ---------- MPEG frame headers ----------
struct Mpeg{int sr,kbps,spf,len,side;bool mono;};
bool parseHdr(const uint8_t*b,Mpeg&m){
  if(b[0]!=0xFF||(b[1]&0xE0)!=0xE0)return false;
  int ver=(b[1]>>3)&3,lay=(b[1]>>1)&3,br=b[2]>>4,sr=(b[2]>>2)&3;
  if(ver==1||lay!=1||br==0||br==15||sr==3)return false;
  static const uint16_t v1[]={0,32,40,48,56,64,80,96,112,128,160,192,224,256,320},v2[]={0,8,16,24,32,40,48,56,64,80,96,112,128,144,160};
  static const uint16_t rates[]={44100,48000,32000};
  bool one=ver==3;m.sr=rates[sr]>>(one?0:ver==2?1:2);m.kbps=one?v1[br]:v2[br];m.spf=one?1152:576;
  m.len=(one?144000:72000)*m.kbps/m.sr+((b[2]>>1)&1);m.mono=(b[3]>>6)==3;
  m.side=(one?(m.mono?17:32):(m.mono?9:17))+((b[1]&1)?0:2);
  return true;
}
struct Probe{uint32_t first,bytes,frames,durMs;int sr,spf,delay,padEnd;bool toc;uint8_t tocTab[100];};
uint32_t be32(const uint8_t*p){return p[0]<<24|p[1]<<16|p[2]<<8|p[3];}
bool probe(FIL*f,uint32_t start,uint8_t*buf,int cap,Probe&o){
  UINT n;Mpeg m,q;uint32_t base=start,fsz=f_size(f);
  memset(&o,0,sizeof(o));
  for(int tries=0;tries<32;tries++){
    if(f_lseek(f,base)!=FR_OK||f_read(f,buf,cap,&n)!=FR_OK||n<200)return false;
    for(int i=0;i+4<int(n);i++){
      if(!parseHdr(buf+i,m))continue;
      if(i+m.len+4<=int(n)){if(!parseHdr(buf+i+m.len,q)||q.sr!=m.sr)continue;}
      else if(i>0)break;                               // re-read with this frame at the front
      if(i+200>int(n)&&i>0)break;
      o.first=base+i;o.sr=m.sr;o.spf=m.spf;o.bytes=fsz-o.first;
      uint8_t*x=buf+i+4+m.side;
      if(!memcmp(x,"Xing",4)||!memcmp(x,"Info",4)){
        uint32_t fl=be32(x+4);uint8_t*p=x+8;
        if(fl&1){o.frames=be32(p);p+=4;}
        if(fl&2){uint32_t b=be32(p);if(b&&b<=o.bytes)o.bytes=b;p+=4;}
        if(fl&4){memcpy(o.tocTab,p,100);o.toc=true;p+=100;}
        if(fl&8)p+=4;
        if(p+24<buf+n&&(!memcmp(p,"LAME",4)||!memcmp(p,"Lav",3))){o.delay=p[21]<<4|p[22]>>4;o.padEnd=(p[22]&15)<<8|p[23];}
        o.first+=m.len;
      }else if(!memcmp(buf+i+36,"VBRI",4))o.frames=be32(buf+i+36+14);
      o.durMs=o.frames?uint64_t(o.frames)*o.spf*1000/o.sr:uint64_t(o.bytes)*8/m.kbps;
      return true;
    }
    uint32_t step=0;for(int i=1;i+4<int(n);i++)if(parseHdr(buf+i,m)&&i+m.len+4>int(n)){step=i;break;}
    base+=step?step:n-4;
    if(base>=fsz)return false;
  }
  return false;
}

// ---------- ID3 ----------
void putCp(char*&o,char*end,uint32_t c){
  if(c<32)c=' ';
  if(c<0x80){if(o+1<end)*o++=c;}
  else if(c<0x800){if(o+2<end){*o++=0xC0|c>>6;*o++=0x80|(c&63);}else end=o;}
  else if(c<0x10000){if(o+3<end){*o++=0xE0|c>>12;*o++=0x80|((c>>6)&63);*o++=0x80|(c&63);}}
}
uint32_t cp1251(uint8_t c){
  if(c>=0xC0)return 0x410+c-0xC0;
  switch(c){case 0xA8:return 0x401;case 0xB8:return 0x451;case 0xAA:return 0x404;case 0xBA:return 0x454;case 0xAF:return 0x407;case 0xBF:return 0x457;
    case 0xB2:return 0x406;case 0xB3:return 0x456;case 0xA5:return 0x490;case 0xB4:return 0x491;case 0xB9:return 0x2116;case 0xAB:case 0xBB:return c;
    case 0x91:return 0x2018;case 0x92:return 0x2019;case 0x93:return 0x201C;case 0x94:return 0x201D;case 0x96:return 0x2013;case 0x97:return 0x2014;case 0x85:return 0x2026;}
  return c<0x80?c:' ';
}
void decodeText(const uint8_t*b,int n,char*out,int cap){
  if(n<2)return;
  char*o=out,*end=out+cap;int enc=*b++;n--;
  if(enc==1||enc==2){
    bool be=enc==2;if(n>=2&&b[0]==0xFF&&b[1]==0xFE){be=false;b+=2;n-=2;}else if(n>=2&&b[0]==0xFE&&b[1]==0xFF){be=true;b+=2;n-=2;}
    for(int i=0;i+1<n;i+=2){uint16_t c=be?b[i]<<8|b[i+1]:b[i+1]<<8|b[i];if(!c)break;if(c>=0xD800&&c<0xE000)continue;putCp(o,end,c);}
  }else if(enc==3){for(int i=0;i<n&&b[i]&&o+1<end;i++)*o++=b[i];
    while(o>out&&(uint8_t(o[-1])&0xC0)==0x80)o--;                 // never cut a character in half
    if(o>out&&uint8_t(o[-1])>=0xC0){int have=0;const char*q=o;while(have<4&&q<out+cap&&(uint8_t(*q)&0xC0)==0x80&&q<out+(n<cap-1?n:cap-1)){q++;have++;}
      int need=uint8_t(o[-1])>=0xF0?3:uint8_t(o[-1])>=0xE0?2:1;if(have>=need)o+=need;else o--;}
  }else{ // "Latin-1": very often really Windows-1251
    int hi=0,lat=0;for(int i=0;i<n&&b[i];i++){if(b[i]>=0xC0||b[i]==0xA8||b[i]==0xB8||b[i]==0xB3||b[i]==0xBF)hi++;else if(isalpha(b[i]))lat++;}
    bool cyr=hi>=2&&hi>lat;
    for(int i=0;i<n&&b[i];i++)putCp(o,end,cyr?cp1251(b[i]):b[i]);
  }
  while(o>out&&o[-1]==' ')o--;
  *o=0;
}
void nameFromPath(Rec&r){
  const char*b=strrchr(r.path,'/');String s=b?b+1:r.path;s.remove(max(0,int(s.length())-4));s.replace('_',' ');s.trim();
  int d=s.indexOf(" - ");
  if(d>0){if(!r.artist[0]){String a=s.substring(0,d);a.trim();strlcpy(r.artist,a.c_str(),sizeof(r.artist));}s=s.substring(d+3);s.trim();}
  strlcpy(r.title,s.c_str(),sizeof(r.title));
}
void parseTags(FIL*f,Rec&r){
  uint8_t h[10];UINT n;static uint8_t t[260];
  r.start=0;f_lseek(f,0);
  while(f_read(f,h,10,&n)==FR_OK&&n==10&&!memcmp(h,"ID3",3)){
    uint32_t len=(h[6]&127)<<21|(h[7]&127)<<14|(h[8]&127)<<7|(h[9]&127),p=r.start+10,end=p+len;
    int ver=h[3];bool uns=h[5]&0x80;int hl=ver==2?6:10;
    if(h[5]&0x40&&ver>2){f_lseek(f,p);f_read(f,h,4,&n);p+=ver==4?((h[0]&127)<<21|(h[1]&127)<<14|(h[2]&127)<<7|(h[3]&127)):be32(h)+4;}
    int bestCover=-1;
    while(p+hl<end){
      if(f_lseek(f,p)!=FR_OK||f_read(f,h,hl,&n)!=FR_OK||int(n)!=hl||!h[0])break;
      uint32_t sz;uint8_t fl=0;
      if(ver==2)sz=h[3]<<16|h[4]<<8|h[5];
      else{sz=ver==4?((h[4]&127)<<21|(h[5]&127)<<14|(h[6]&127)<<7|(h[7]&127)):be32(h+4);fl=h[9];}
      uint32_t d=p+hl;if(!sz||d+sz>end)break;p=d+sz;
      bool title=!memcmp(h,ver==2?"TT2":"TIT2",hl==6?3:4),art=!memcmp(h,ver==2?"TP1":"TPE1",hl==6?3:4),pic=!memcmp(h,ver==2?"PIC":"APIC",hl==6?3:4),alb=!memcmp(h,ver==2?"TAL":"TALB",hl==6?3:4);
      if(!title&&!art&&!pic&&!alb)continue;
      if((ver==4&&(fl&0x0C))||(ver==3&&(fl&0xC0)))continue;       // compressed or encrypted
      if(ver==4&&(fl&1)){f_lseek(f,d+4);d+=4;sz-=4;}
      if(f_read(f,t,min<uint32_t>(sz,sizeof(t)),&n)!=FR_OK)break;
      if(title){memset(r.title,0,sizeof(r.title));decodeText(t,n,r.title,sizeof(r.title));}
      else if(art){memset(r.artist,0,sizeof(r.artist));decodeText(t,n,r.artist,sizeof(r.artist));}
      else if(alb){memset(r.album,0,sizeof(r.album));decodeText(t,n,r.album,sizeof(r.album));}
      else{
        int i=1;if(ver==2)i=4;else{while(i<int(n)&&t[i])i++;i++;}
        if(i>=int(n))continue;
        int kind=t[i++];
        if(t[0]==1||t[0]==2){while(i+1<int(n)&&(t[i]||t[i+1]))i+=2;i+=2;}else{while(i<int(n)&&t[i])i++;i++;}
        if(i+4>=int(n))continue;
        int type=t[i]==0xFF&&t[i+1]==0xD8?1:!memcmp(t+i,"\x89PNG",4)?2:0,score=kind==3?2:1;
        if(type&&score>bestCover){bestCover=score;r.coverPos=d+i;r.coverLen=sz-i;r.coverType=type|((uns||(ver==4&&(fl&2)))?0x80:0);}
      }
    }
    r.start+=10+len;f_lseek(f,r.start);
  }
  if(!r.title[0])nameFromPath(r);
  String d=r.path;int e=d.lastIndexOf('/');if(e>0){d=d.substring(d.lastIndexOf('/',e-1)+1,e);while(d.length()>59)d.remove(d.length()-1);
    while(d.length()&&d.length()>=57&&uint8_t(d[d.length()-1])>=0x80)d.remove(d.length()-1);memset(r.album,0,sizeof(r.album));strlcpy(r.album,d.c_str(),sizeof(r.album));}
}

#pragma GCC push_options
#pragma GCC optimize ("Os")
// ---------- Cover art: baseline JPEG and PNG, any size, reduced to a 120x120 palette texture ----------
struct Src{FIL*f;uint32_t left;bool uns;uint8_t last;uint8_t buf[512];UINT n,p;
  int get(){if(p>=n){if(!left||f_read(f,buf,min<uint32_t>(left,512),&n)!=FR_OK||!n){n=p=0;return -1;}left-=n;p=0;}return buf[p++];}
  int byte(){int c=get();if(uns&&last==0xFF&&c==0){last=0;c=get();}last=c;return c;}
  UINT read(uint8_t*d,UINT k){UINT i=0;for(;i<k;i++){int c=byte();if(c<0)break;if(d)d[i]=c;}return i;}
};
struct Scaler{
  uint8_t*rgb=nullptr;uint32_t*acc=nullptr;int w=0,h=0,side=0,ox=0,oy=0,win=0,done=0;
  bool begin(int W,int H,int block){
    w=W;h=H;side=min(W,H);if(side<8)return false;ox=(W-side)/2;oy=(H-side)/2;
    win=min(COV,block*COV/side+3);rgb=(uint8_t*)calloc(COV*COV,3);acc=(uint32_t*)calloc(win*COV,16);return rgb&&acc;
  }
  void add(int x,int y,int r,int g,int b){
    x-=ox;y-=oy;if(unsigned(x)>=unsigned(side)||unsigned(y)>=unsigned(side))return;
    int x0=x*COV/side,x1=max(x0+1,(x+1)*COV/side),y0=y*COV/side,y1=max(y0+1,(y+1)*COV/side);
    if(side>=COV){x1=x0+1;y1=y0+1;}
    for(int j=y0;j<y1&&j<COV;j++)for(int i=x0;i<x1&&i<COV;i++){uint32_t*a=acc+((j%win)*COV+i)*4;a[0]+=r;a[1]+=g;a[2]+=b;a[3]++;}
  }
  void finish(int srcRow){ // all source rows above srcRow are complete
    int to=srcRow>=h?COV:constrain((srcRow-oy)*COV/side,0,COV);
    for(;done<to;done++){uint32_t*a=acc+(done%win)*COV*4;uint8_t*o=rgb+done*COV*3;
      for(int i=0;i<COV;i++,a+=4,o+=3)if(a[3]){o[0]=a[0]/a[3];o[1]=a[1]/a[3];o[2]=a[2]/a[3];}
      memset(acc+(done%win)*COV*4,0,COV*16);}
  }
  ~Scaler(){free(rgb);free(acc);}
};
struct JpgCtx{Src*s;Scaler*o;};
static UINT jpgIn(JDEC*j,BYTE*b,UINT n){return ((JpgCtx*)j->device)->s->read(b,n);}
static UINT jpgOut(JDEC*j,void*bmp,JRECT*r){
  Scaler*o=((JpgCtx*)j->device)->o;uint8_t*p=(uint8_t*)bmp;
  if(r->left==0)o->finish(r->top);
  for(int y=r->top;y<=r->bottom;y++)for(int x=r->left;x<=r->right;x++,p+=3)o->add(x,y,p[0],p[1],p[2]);
  return 1;
}
bool decodeJpg(Src&s,Scaler&o){
  void*work=malloc(4096);if(!work)return false;
  JDEC j;JpgCtx c={&s,&o};bool ok=false;int e=jd_prepare(&j,jpgIn,work,4096,&c);
  if(e==JDR_OK){
    int sc=0;while(sc<3&&int(min(j.width,j.height)>>(sc+1))>=COV)sc++;
    if(o.begin(j.width>>sc,j.height>>sc,16)){e=jd_decomp(&j,jpgOut,sc);ok=e==JDR_OK;if(ok)o.finish(1<<20);}
  }
  if(!ok)Serial.printf("  jpeg code %d (progressive files need tools/prepare_covers.py)\n",e);
  free(work);return ok;
}
bool decodePng(Src&s,Scaler&o){
  uint8_t h[29];if(s.read(h,29)!=29||memcmp(h+12,"IHDR",4))return false;
  uint32_t w=be32(h+16),ht=be32(h+20);int bd=h[24],ct=h[25];
  if(h[28]||w>4096||ht>4096||!w||!ht){Serial.println("  png: interlaced or too large");return false;}
  s.read(nullptr,4);
  int ch=ct==2?3:ct==4?2:ct==6?4:1,rb=(w*ch*bd+7)/8,bpp=max(1,ch*bd/8);
  if(!o.begin(w,ht,1))return false;
  auto*inf=(tinfl_decompressor*)malloc(sizeof(tinfl_decompressor));
  uint8_t*dict=(uint8_t*)malloc(TINFL_LZ_DICT_SIZE),*cur=(uint8_t*)calloc(rb+1,1),*prev=(uint8_t*)calloc(rb+1,1),*in=(uint8_t*)malloc(1024),*pal=(uint8_t*)calloc(768,1);
  bool ok=false;
  if(inf&&dict&&cur&&prev&&in&&pal){
    tinfl_init(inf);uint32_t left=0,row=0,col=0,ofs=0;size_t have=0,ip=0;bool end=false;
    while(row<ht){
      if(ip>=have&&!end){
        while(!left){uint8_t k[8];if(s.read(k,8)!=8){end=true;break;}uint32_t len=be32(k);
          if(!memcmp(k+4,"IDAT",4)){left=len;if(!len)s.read(nullptr,4);}
          else if(!memcmp(k+4,"PLTE",4)&&len<=768){s.read(pal,len);s.read(nullptr,4);}
          else if(!memcmp(k+4,"IEND",4)){end=true;break;}
          else s.read(nullptr,len+4);}
        if(!end){have=s.read(in,min<uint32_t>(left,1024));ip=0;left-=have;if(!left)s.read(nullptr,4);if(!have)end=true;}
      }
      size_t is=have-ip,os=TINFL_LZ_DICT_SIZE-ofs;
      tinfl_status st=tinfl_decompress(inf,in+ip,&is,dict,dict+ofs,&os,TINFL_FLAG_PARSE_ZLIB_HEADER|(end?0:TINFL_FLAG_HAS_MORE_INPUT));
      ip+=is;
      for(size_t i=0;i<os&&row<ht;i++){
        cur[col++]=dict[ofs+i];
        if(col<=uint32_t(rb))continue;
        col=0;uint8_t*c=cur+1,*p=prev+1;
        switch(cur[0]){
          case 1:for(int k=bpp;k<rb;k++)c[k]+=c[k-bpp];break;
          case 2:for(int k=0;k<rb;k++)c[k]+=p[k];break;
          case 3:for(int k=0;k<rb;k++)c[k]+=((k>=bpp?c[k-bpp]:0)+p[k])>>1;break;
          case 4:for(int k=0;k<rb;k++){int a=k>=bpp?c[k-bpp]:0,b=p[k],q=k>=bpp?p[k-bpp]:0,e=a+b-q,x=abs(e-a),y=abs(e-b),z=abs(e-q);c[k]+=x<=y&&x<=z?a:y<=z?b:q;}break;
        }
        int stp=bd==16?2:1;
        for(uint32_t x=0;x<w;x++){
          int r,g,b;
          if(ct==2||ct==6){uint8_t*q=c+x*ch*stp;r=q[0];g=q[stp];b=q[2*stp];}
          else{int v=bd>=8?c[x*ch*stp]:(c[x*bd/8]>>(8-bd-(x*bd)%8))&((1<<bd)-1);
            if(ct==3){r=pal[v*3];g=pal[v*3+1];b=pal[v*3+2];}else r=g=b=bd<8?v*255/((1<<bd)-1):v;}
          o.add(x,row,r,g,b);
        }
        row++;o.finish(row);std::swap(cur,prev);
        if(!(row&63))delay(1);
      }
      ofs=(ofs+os)&(TINFL_LZ_DICT_SIZE-1);
      if(st<0||(st==TINFL_STATUS_DONE&&row<ht)||(end&&!os))break;
    }
    ok=row>=ht;if(ok)o.finish(1<<20);
  }
  free(inf);free(dict);free(cur);free(prev);free(in);free(pal);return ok;
}
RGB pickAccent(const uint8_t*p){
  float bin[24]={},cr[24]={},cg[24]={},cb[24]={},all=0;
  for(int i=0;i<COV*COV;i+=2){const uint8_t*c=p+i*3;int hi=max(c[0],max(c[1],c[2])),lo=min(c[0],min(c[1],c[2])),d=hi-lo;
    if(hi<50||d<30)continue;
    float hue=hi==c[0]?(c[1]-c[2])/float(d):hi==c[1]?2+(c[2]-c[0])/float(d):4+(c[0]-c[1])/float(d);if(hue<0)hue+=6;
    int k=int(hue*4)%24;float q=float(d)/hi*d;bin[k]+=q;cr[k]+=c[0]*q;cg[k]+=c[1]*q;cb[k]+=c[2]*q;all+=q;}
  int b=0;for(int i=1;i<24;i++)if(bin[i]>bin[b])b=i;
  if(all<COV*COV*1.5f)return {214,220,232};              // black-and-white cover
  float r=cr[b]/bin[b],g=cg[b]/bin[b],l=cb[b]/bin[b],m=235/max(r,max(g,l));r*=m;g*=m;l*=m;
  float y=.3f*r+.59f*g+.11f*l;if(y<130){float t=(130-y)/(255-y);r+=(255-r)*t;g+=(255-g)*t;l+=(255-l)*t;}
  return {uint8_t(r),uint8_t(g),uint8_t(l)};
}
bool writeCov(const uint8_t*p,uint32_t hash,uint8_t*accent){
  struct Box{uint16_t a,n;uint8_t axis;float score;};
  constexpr int N=COV*COV;
  auto*ix=(uint16_t*)malloc(N*2);auto*box=(Box*)malloc(256*sizeof(Box));auto*out=(uint8_t*)malloc(N+776);
  bool ok=ix&&box&&out;
  if(ok){
    for(int i=0;i<N;i++)ix[i]=i;
    auto rate=[&](Box&b){int lo[3]={255,255,255},hi[3]={};for(int i=b.a;i<b.a+b.n;i++)for(int k=0;k<3;k++){int v=p[ix[i]*3+k];lo[k]=min(lo[k],v);hi[k]=max(hi[k],v);}
      int r=(hi[0]-lo[0])*3,g=(hi[1]-lo[1])*4,l=(hi[2]-lo[2])*2;b.axis=g>=r&&g>=l?1:r>=l?0:2;float m=max(r,max(g,l));b.score=m*m*sqrtf(b.n);};
    int count=1;box[0]={0,N,0,0};rate(box[0]);
    while(count<256){int k=0;for(int i=1;i<count;i++)if(box[i].score>box[k].score)k=i;
      Box&b=box[k];if(b.score<=0||b.n<2)break;
      int half=b.n/2,ax=b.axis;std::nth_element(ix+b.a,ix+b.a+half,ix+b.a+b.n,[&](uint16_t x,uint16_t y){return p[x*3+ax]<p[y*3+ax];});
      Box c={uint16_t(b.a+half),uint16_t(b.n-half),0,0};b.n=half;rate(b);rate(c);box[count++]=c;}
    memset(out,0,776);memcpy(out,&COV_MAGIC,4);RGB a=pickAccent(p);out[4]=a.r;out[5]=a.g;out[6]=a.b;memcpy(accent,out+4,3);
    for(int k=0;k<count;k++){uint32_t s[3]={};Box&b=box[k];for(int i=b.a;i<b.a+b.n;i++){for(int c=0;c<3;c++)s[c]+=p[ix[i]*3+c];out[776+ix[i]]=k;}
      for(int c=0;c<3;c++)out[8+k*3+c]=s[c]/b.n;}
    char name[32];covName(hash,name);auto*f=new FIL;UINT w=0;
    ok=f_open(f,name,FA_WRITE|FA_CREATE_ALWAYS)==FR_OK;
    if(ok){ok=f_write(f,out,N+776,&w)==FR_OK&&w==N+776;f_close(f);if(!ok)f_unlink(name);}
    delete f;
  }
  free(ix);free(box);free(out);return ok;
}
bool makeCover(FIL*f,Rec&r){
  auto*s=new Src();bool own=false;FIL*g=f;
  s->left=r.coverLen;s->uns=r.coverType&0x80;int type=r.coverType&3;
  if(!type){ // no embedded art: cover.jpg / folder.jpg next to the track
    String dir=r.path;dir.remove(dir.lastIndexOf('/')+1);g=new FIL;own=true;
    for(const char*n:{"cover.jpg","folder.jpg","cover.png","folder.png"})if(f_open(g,("0:"+dir+n).c_str(),FA_READ)==FR_OK){type=strstr(n,"png")?2:1;s->left=f_size(g);break;}
  }else f_lseek(f,r.coverPos);
  bool ok=false;
  if(type){s->f=g;uint32_t t=millis();{Scaler o;ok=type==1?decodeJpg(*s,o):decodePng(*s,o);if(ok){free(o.acc);o.acc=nullptr;ok=writeCov(o.rgb,r.hash,r.accent);}}
    Serial.printf("  cover %s %lu ms\n",ok?"ok":"failed",(unsigned long)(millis()-t));}
  if(own){if(type)f_close(g);delete g;}
  delete s;return ok;
}

#pragma GCC pop_options
// ---------- Index ----------
struct Ent{String path;uint32_t size;};
static bool entLess(const char*a,const char*b){int c=strcasecmp(a,b);return c?c<0:strcmp(a,b)<0;}
void walk(std::vector<Ent>&out){
  std::vector<String> dirs;dirs.push_back("/");auto*fi=new FILINFO;auto*d=new FF_DIR;
  for(size_t i=0;i<dirs.size()&&i<300;i++){
    String base=dirs[i];
    if(f_opendir(d,("0:"+base).c_str())!=FR_OK)continue;
    while(f_readdir(d,fi)==FR_OK&&fi->fname[0]){
      if(fi->fname[0]=='.'||(fi->fattrib&(AM_HID|AM_SYS)))continue;
      String p=base+fi->fname;if(p.length()>250)continue;
      if(fi->fattrib&AM_DIR){dirs.push_back(p+"/");continue;}
      int n=p.length();
      if(n>4&&!strcasecmp(p.c_str()+n-4,".mp3")&&fi->fsize>4096&&out.size()<MAX_TRACKS)out.push_back({p,uint32_t(fi->fsize)});
    }
    f_closedir(d);
  }
  delete fi;delete d;
  std::sort(out.begin(),out.end(),[](const Ent&a,const Ent&b){return entLess(a.path.c_str(),b.path.c_str());});
}
#ifdef FLASHCARD   // test build: a small FAT volume in unused flash instead of the card
#include <esp_partition.h>
extern "C"{
#include "diskio_impl.h"
}
const esp_partition_t*fp;
static DSTATUS fcInit(BYTE){return 0;}
static DRESULT fcRead(BYTE,BYTE*b,uint32_t s,unsigned n){return esp_partition_read(fp,s*512,b,n*512)==ESP_OK?RES_OK:RES_ERROR;}
static DRESULT fcWrite(BYTE,const BYTE*b,uint32_t s,unsigned n){
  static uint8_t t[4096];
  while(n){uint32_t e=s/8*8,o=s-e,k=min<uint32_t>(8-o,n);esp_partition_read(fp,e*512,t,4096);memcpy(t+o*512,b,k*512);
    if(esp_partition_erase_range(fp,e*512,4096)!=ESP_OK||esp_partition_write(fp,e*512,t,4096)!=ESP_OK)return RES_ERROR;s+=k;b+=k*512;n-=k;}
  return RES_OK;}
static DRESULT fcIoctl(BYTE,BYTE c,void*p){if(c==GET_SECTOR_COUNT)*(LBA_t*)p=fp->size/512;if(c==GET_SECTOR_SIZE)*(WORD*)p=512;if(c==GET_BLOCK_SIZE)*(DWORD*)p=8;return RES_OK;}
bool flashCard(){
  static ff_diskio_impl_t io={fcInit,fcInit,fcRead,fcWrite,fcIoctl};static FATFS fs;
  fp=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);if(!fp)return false;Serial.printf("Flash volume at %lx, %lu KB\n",(unsigned long)fp->address,(unsigned long)fp->size/1024);
  ff_diskio_register(0,&io);
  if(f_mount(&fs,"0:",1)==FR_OK)return true;
  void*w=malloc(4096);MKFS_PARM o={FM_FAT|FM_SFD,1,8,512,4096};int e=f_mkfs("0:",&o,w,4096);free(w);Serial.printf("mkfs %d\n",e);return f_mount(&fs,"0:",1)==FR_OK;
}
#endif
void libraryBuild(void(*progress)(int,int,const char*)){
  auxMx=xSemaphoreCreateMutex();
#ifdef FLASHCARD
  sdOk=flashCard();
#else
  static FATFS*fs=new FATFS;                          // FatFs directly on the driver: the VFS layer would cost 5 KB more
  for(int hz:{20000000,10000000}){uint8_t d=sdcard_init(5,&SPI,hz);if(d==0xFF)continue;
    char v[3]={char('0'+d),':',0};if(d==0&&f_mount(fs,v,1)==FR_OK){sdFast(d,hz);sdOk=true;break;}
    f_mount(nullptr,v,0);sdcard_uninit(d);delay(50);}
#endif
  if(!sdOk){sdError="Карта памяти не найдена";return;}
  std::vector<Ent> ents;walk(ents);
  if(ents.empty()){sdError="На карте нет MP3";return;}
  f_mkdir("0:/.cyd");f_chmod("0:/.cyd",AM_HID,AM_HID);
  auto*oldF=new FIL,*newF=new FIL,*f=new FIL;auto*r=new Rec,*o=new Rec;uint8_t*buf=(uint8_t*)malloc(2048);auto*pb=new Probe;UINT n=0;
  uint32_t head[128]={};int oldN=0,j=0,fresh=0;bool haveO=false;
  bool oldOpen=f_open(oldF,"0:/.cyd/library.bin",FA_READ)==FR_OK;
  if(oldOpen&&f_read(oldF,head,512,&n)==FR_OK&&n==512&&head[0]==LIB_MAGIC)oldN=head[1];
  bool ok=f_open(newF,"0:/.cyd/library.new",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK;
  memset(head,0,sizeof(head));if(ok)ok=f_write(newF,head,512,&n)==FR_OK;
  int count=0;albums=(Alb*)calloc(MAX_ALB,sizeof(Alb));albOf=(uint8_t*)malloc(ents.size()+1);albDirty=(uint8_t*)calloc(ents.size()/8+1,1);
  auto*af=new FIL;bool afOk=f_open(af,"0:/.cyd/albums.bin",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK;
  auto album=[&](Rec&r,int t){ // register the track's album
    albOf[t]=NO_ALB;if(!r.album[0]||!afOk)return;
    uint32_t h=albHash(r.album);int a=albFind(h);bool fresh=a<0;
    if(fresh){if(albumCount>=MAX_ALB)return;a=albumCount++;albums[a]={h,0,false};}
    albOf[t]=a;albums[a].count++;
    if(fresh||(r.coverOk&&!albums[a].art)){AlbName w={};UINT k;memcpy(w.name,r.album,60);w.name[59]=0;RGB c=hueColor(h);w.rgb[0]=c.r;w.rgb[1]=c.g;w.rgb[2]=c.b;
      if(r.coverOk){memcpy(w.rgb,r.accent,3);albums[a].art=true;}f_lseek(af,64u*a);f_write(af,&w,64,&k);}
  };
  for(size_t i=0;i<ents.size()&&ok;i++){
    auto next=[&]{haveO=j<oldN&&f_read(oldF,o,512,&n)==FR_OK&&n==512;j++;};
    if(!haveO&&j<oldN)next();
    while(haveO&&entLess(o->path,ents[i].path.c_str()))next();
    if(haveO&&ents[i].path==o->path&&ents[i].size==o->size){*r=*o;}
    else{
      progress(i,ents.size(),strrchr(ents[i].path.c_str(),'/')+1);
      memset(r,0,sizeof(*r));strlcpy(r->path,ents[i].path.c_str(),sizeof(r->path));r->size=ents[i].size;r->hash=fnv(r->path,r->size);
      if(f_open(f,("0:"+ents[i].path).c_str(),FA_READ)!=FR_OK)continue;
      Serial.printf("+ %s\n",r->path);
      parseTags(f,*r);
      bool good=probe(f,r->start,buf,2048,*pb);
      if(good){r->durMs=pb->durMs;r->coverOk=makeCover(f,*r);}
      f_close(f);fresh++;
      if(!good){Serial.println("  not a playable MP3, skipped");continue;}
    }
    ok=f_write(newF,r,512,&n)==FR_OK&&n==512;album(*r,count);count++;
  }
  if(ok){head[0]=LIB_MAGIC;head[1]=count;f_lseek(newF,0);ok=f_write(newF,head,512,&n)==FR_OK;}
  ok=f_close(newF)==FR_OK&&ok;if(oldOpen)f_close(oldF);
  if(ok){f_unlink("0:/.cyd/library.bin");ok=f_rename("0:/.cyd/library.new","0:/.cyd/library.bin")==FR_OK;}
  if(afOk)f_close(af);delete af;
  delete oldF;delete newF;delete f;delete r;delete o;delete pb;free(buf);
  if(ok)trackCount=count;else sdError="Не удалось записать на карту";
  if(ok&&!count)sdError="На карте нет MP3";
  Serial.printf("Library: %d tracks, %d new, %d albums\n",trackCount,fresh,albumCount);
  if(albumCount+16<MAX_ALB){auto*q=(Alb*)realloc(albums,(albumCount+16)*sizeof(Alb));if(q)albums=q;albCap=albumCount+16;}
}
