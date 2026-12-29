#pragma once
#pragma GCC push_options
#pragma GCC optimize ("O2")
// Decoder task -> 44.1 kHz stereo ring -> Bluetooth callback or the built-in speaker.
// The task has priority over drawing, so animation can never interrupt music.
#include "src/helix/mp3dec.h"
#include <driver/dac_continuous.h>
#include <freertos/stream_buffer.h>
constexpr int VOL_MAX=20;
constexpr size_t RING=12288, PRIME=9216;            // 70 ms, start after 52 ms
struct Cmd{uint8_t op;int32_t a,b;};                 // 1 open(track,ms) 2 seek(ms)
QueueHandle_t audioCmd;StreamBufferHandle_t ring;HMP3Decoder helix;
std::atomic<int> curTrack{0},volume{14};
std::atomic<bool> paused{true},loaded{false},flushReq{false},eof{false},btActive{false},dacOwns{false},trackError{false};
std::atomic<uint32_t> outMs{0},durMs{0};
std::atomic<unsigned> pulls{0},gaps{0},missing{0},maxDecode{0},maxRead{0},sumDecode{0},frames{0},badFrames{0};
std::atomic<int> vu{0};std::atomic<int> srcRate{0},srcKbps{0};
int gainTab[VOL_MAX+1];std::atomic<bool> hwVol{false};   // the headphones apply the volume themselves

// ---------- Playlist ----------
uint16_t*order=nullptr;int orderPos=0,orderN=0;int scope=-1;bool shuffleOn=false;std::atomic<uint8_t> repeatMode{1}; // 0 off, 1 all, 2 one
SemaphoreHandle_t listMx;
void buildOrder(int first){ // caller holds listMx; the list is one album (scope) or everything
  orderN=orderPos=0;
  if(scope>=0&&albOf[first]!=scope)scope=-1;
  for(int i=0;i<trackCount;i++)if(scope<0||albOf[i]==scope){if(i==first)orderPos=orderN;order[orderN++]=i;}
  if(!shuffleOn)return;
  std::swap(order[0],order[orderPos]);
  for(int i=orderN-1;i>1;i--){int k=1+esp_random()%i;std::swap(order[i],order[k]);}
  orderPos=0;
}
void setShuffle(bool on){Lock l(listMx);shuffleOn=on;if(trackCount)buildOrder(curTrack);}
void selectTrack(int t,int album=-1){Lock l(listMx);scope=album;buildOrder(t);}
void refreshOrder(){Lock l(listMx);if(scope>=0)buildOrder(curTrack);} // the album was edited
int stepTrack(int dir,bool automatic){ // -1: playlist finished
  Lock l(listMx);
  if(!orderN)return -1;
  if(automatic&&repeatMode==2)return curTrack;
  int p=orderPos+dir;
  if(p<0)p=orderN-1;
  if(p>=orderN){if(automatic&&repeatMode==0)return -1;
    if(shuffleOn&&orderN>2){int last=order[orderN-1];buildOrder(order[esp_random()%orderN]);if(order[0]==last)std::swap(order[0],order[orderN-1]);}
    p=0;}
  orderPos=p;return order[p];
}

// ---------- Consumer side: volume, ramps, underrun accounting ----------
void fillPcm(int16_t*v,int n){ // n stereo frames, never blocks
  static bool primed=false;static int g=0,l=0,r=0,el=0,er=0;
  size_t want=n*4,got=0;int target=0;
  bool stop=paused||flushReq;
  if(!stop){
    size_t have=xStreamBufferBytesAvailable(ring);
    if(!primed&&(have>=PRIME||(eof&&have)))primed=true;
    if(primed){
      got=xStreamBufferReceive(ring,v,want,0);pulls++;target=hwVol&&btActive?(volume?32767:0):gainTab[volume];
      if(got<want){if(!eof){gaps++;missing+=want-got;}primed=false;}
    }
  }else if(g>0)got=xStreamBufferReceive(ring,v,want,0);
  int m=got/4,step=stop?g/max(1,m)+1:80;
  for(int i=0;i<m;i++){
    if(g<target)g=min(target,g+step);else if(g>target)g=max(target,g-step);
    int a=v[2*i]*g+el,b=v[2*i+1]*g+er;              // error feedback keeps quiet passages clean
    l=a>>15;r=b>>15;el=a&32767;er=b&32767;v[2*i]=l;v[2*i+1]=r;
  }
  if(m<n){
    int k=min(96,n-m);
    for(int i=0;i<n-m;i++){v[2*(m+i)]=i<k?l*(k-i-1)/k:0;v[2*(m+i)+1]=i<k?r*(k-i-1)/k:0;}
    l=r=g=0;
  }
  if(stop){g=0;primed=paused&&!flushReq?primed:false;}
  if(flushReq){uint8_t trash[256];while(xStreamBufferReceive(ring,trash,sizeof(trash),0)){}primed=false;flushReq=false;}
}
void speakerTask(void*){
  dac_continuous_handle_t dac=nullptr;static int16_t pcm[512];static uint8_t out[256];int e=0;uint32_t quiet=0;
  for(;;){
    bool want=!btActive&&loaded&&(!paused||flushReq);
    if(want)quiet=millis();
    if(btActive||(dac&&!want&&millis()-quiet>150)||(!dac&&!want)){
      if(dac){dac_continuous_disable(dac);dac_continuous_del_channels(dac);dac=nullptr;}
      dacOwns=false;delay(20);continue;
    }
    if(!dac){
      dac_continuous_config_t c={};c.chan_mask=DAC_CHANNEL_MASK_CH1;c.desc_num=4;c.buf_size=1024;c.freq_hz=44100;
      c.clk_src=DAC_DIGI_CLK_SRC_APLL;c.chan_mode=DAC_CHANNEL_MODE_SIMUL;
      if(dac_continuous_new_channels(&c,&dac)!=ESP_OK){dac=nullptr;delay(200);continue;}
      if(dac_continuous_enable(dac)!=ESP_OK){dac_continuous_del_channels(dac);dac=nullptr;delay(200);continue;}
    }
    dacOwns=true;if(btActive)continue;
    fillPcm(pcm,256);
    for(int i=0;i<256;i++){int s=(pcm[2*i]+pcm[2*i+1])/2+32768+e;int q=constrain(s>>8,0,255);e=s-(q<<8);out[i]=q;} // noise shaping
    size_t w=0;dac_continuous_write(dac,out,256,&w,200);
  }
}

// ---------- Resampler: 16-tap windowed sinc, 64 phases with interpolation ----------
#include "fir.h"
int16_t pcmBuf[30+MAX_NCHAN*MAX_NGRAN*MAX_NSAMP],*const pcmOut=pcmBuf+30;int16_t hist[30];uint32_t rsPos=0; // 15 frames of history go right before the new ones
static int16_t inline sat(int v){return v>32767?32767:v<-32768?-32768:v;}
bool push(const int16_t*p,int n){ // blocks while the ring is full; false when a new command arrived
  const uint8_t*b=(const uint8_t*)p;size_t left=n*4;
  while(left){
    size_t s=xStreamBufferSend(ring,b,left,pdMS_TO_TICKS(20));s&=~3u;b+=s;left-=s;
    if(left&&uxQueueMessagesWaiting(audioCmd))return false;
  }
  return true;
}
bool resample(int16_t*in,int n,int rate){             // in[-30..-1] is overwritten with the history
  int16_t*w=in-30,next[30];
  if(n>=15)memcpy(next,in+2*n-30,60);else{memcpy(next,hist+2*n,60-4*n);memcpy(next+30-2*n,in,4*n);}
  memcpy(w,hist,60);memcpy(hist,next,60);
  uint32_t step=(uint64_t(rate)<<16)/44100;static int16_t out[256];int k=0;
  while((rsPos>>16)<uint32_t(n)){
    int i=rsPos>>16,f=rsPos&65535,ph=f>>10,t=f&1023;const int16_t*a=fir[ph],*b=fir[ph+1],*x=w+2*i;
    int l=1<<14,r=1<<14;
    for(int j=0;j<16;j++){int c=a[j]+(((b[j]-a[j])*t)>>10);l+=x[2*j]*c;r+=x[2*j+1]*c;}
    out[k++]=sat(l>>15);out[k++]=sat(r>>15);
    if(k==256){if(!push(out,128))return false;k=0;}
    rsPos+=step;
  }
  rsPos-=uint32_t(n)<<16;
  return !k||push(out,k/2);
}

// ---------- Decoder ----------
// FatFs reserves 4 KB for a sector but SD cards use 512 bytes of it; the rest is the MP3 input window.
// f_open() clears it, which is harmless: a new track starts with an empty window.
FIL song;bool songOpen=false;uint8_t*const inbuf=song.buf+512;static_assert(sizeof(song.buf)==4096,"sector buffer");int inPos=0,inLen=0;bool inEnd=false;
Probe info;
uint64_t srcDone=0,srcTotal=0;int skipLeft=0;bool needSync=true;
void refill(){
  if(inEnd||inLen-inPos>=1536)return;
  memmove(inbuf,inbuf+inPos,inLen-inPos);inLen-=inPos;inPos=0;
  UINT want=2048-(f_tell(&song)&511),n=0;uint32_t t=micros();
  if(f_read(&song,inbuf+inLen,want,&n)!=FR_OK){n=0;trackError=true;}
  t=micros()-t;if(t>maxRead)maxRead=t;
  inLen+=n;if(n<want)inEnd=true;
}
void seekMs(uint32_t ms){
  uint32_t off=0;
  if(info.durMs&&ms){
    float x=min(ms/float(info.durMs),.999f);
    if(info.toc){float q=x*100;int i=min(98,int(q));float a=info.tocTab[i],b=i<99?info.tocTab[i+1]:256;off=(a+(b-a)*(q-i))/256*info.bytes;}
    else off=x*info.bytes;
  }
  f_lseek(&song,info.first+off);inPos=inLen=0;inEnd=false;eof=false;needSync=true;MP3ResetDecoder(helix);
  memset(hist,0,60);rsPos=0;srcDone=uint64_t(ms)*info.sr/1000;skipLeft=ms||!info.delay?0:info.delay+529;
  srcTotal=info.frames&&info.delay?uint64_t(info.frames)*info.spf-info.delay-info.padEnd:0;
  outMs=ms;
}
bool openTrack(int i,uint32_t ms){
  static Rec r;
  if(songOpen)f_close(&song);songOpen=false;
  if(!readRec(i,r)||f_open(&song,(String("0:")+r.path).c_str(),FA_READ)!=FR_OK)return false;
  songOpen=true;if(!probe(&song,r.start,inbuf,2048,info))return false;
  info.durMs=info.durMs?info.durMs:r.durMs;durMs=info.durMs;srcRate=info.sr;seekMs(ms<info.durMs?ms:0);return true;
}
void flushRing(){
  flushReq=true;
  for(int i=0;i<60&&flushReq;i++){if(!btActive&&!dacOwns)break;delay(2);}
  if(flushReq){xStreamBufferReset(ring);flushReq=false;}
}
enum Step{GO,END};
Step decodeStep(){
  refill();
  int left=inLen-inPos;Mpeg h,q;
  if(left<8)return END;
  if(!parseHdr(inbuf+inPos,h)||(h.sr!=info.sr)||(needSync&&inPos+h.len+4<=inLen&&!(parseHdr(inbuf+inPos+h.len,q)&&q.sr==h.sr))){
    if(inEnd&&left<200)return END;
    inPos++;while(inPos<inLen-1&&!(inbuf[inPos]==0xFF&&(inbuf[inPos+1]&0xE0)==0xE0))inPos++;
    needSync=true;return GO;
  }
  if(h.len>left)return inEnd?END:GO;
  needSync=false;srcKbps=h.kbps;
  uint8_t*p=inbuf+inPos;int bytes=left;uint32_t t=micros();
  int e=MP3Decode(helix,&p,&bytes,pcmOut,0);
  t=micros()-t;if(t>maxDecode)maxDecode=t;sumDecode+=t;frames++;
  inPos+=h.len;
  if(e==ERR_MP3_MAINDATA_UNDERFLOW)return GO;          // first frames after a seek
  if(e){badFrames++;memset(pcmOut,0,sizeof(pcmBuf)-60);}
  int n=h.spf;int16_t*s=pcmOut;
  if(h.mono)for(int i=n-1;i>=0;i--)pcmOut[2*i]=pcmOut[2*i+1]=pcmOut[i];
  if(skipLeft){int k=min(skipLeft,n);skipLeft-=k;s+=2*k;n-=k;}
  if(srcTotal&&srcDone+n>srcTotal)n=srcTotal>srcDone?srcTotal-srcDone:0;
  if(!n)return GO;
  int pk=0;for(int i=0;i<2*n;i+=16)pk=max(pk,abs(s[i]));vu=max(pk,vu*7/8);
  if(info.sr==44100?push(s,n):resample(s,n,info.sr)){srcDone+=n;outMs=srcDone*1000/info.sr;}
  return GO;
}
void audioTask(void*){
  Cmd c;int fails=0;bool running=false;
  for(;;){
    if(xQueueReceive(audioCmd,&c,running?0:portMAX_DELAY)){
      Cmd d;while(xQueueReceive(audioCmd,&d,0)){if(d.op==1)c=d;else if(c.op==2)c=d;else c.b=d.b;} // keep only the latest request
      flushRing();
      if(c.op==1){fails=0;curTrack=c.a;running=openTrack(c.a,c.b);loaded=running;if(!running)trackError=true;}
      else if(songOpen){seekMs(c.b);running=true;}
      if(running)continue;
    }
    if(running&&decodeStep()==GO)continue;
    // End of track (or an unreadable one): move on without flushing, so albums stay gapless.
    int n=stepTrack(1,true);
    if(!running&&++fails>=min(trackCount,5))n=-1;
    if(n>=0){curTrack=n;running=openTrack(n,0);loaded=running;if(running)fails=0;else{trackError=true;running=false;
        while(!running&&++fails<min(trackCount,5)&&(n=stepTrack(1,true))>=0){curTrack=n;running=openTrack(n,0);}loaded=running;}}
    else{
      eof=true;for(int i=0;i<200&&xStreamBufferBytesAvailable(ring)&&!paused;i++)delay(5);
      paused=true;running=songOpen&&fails==0;if(running)seekMs(0);loaded=running;
    }
  }
}
uint32_t playMs(){uint32_t o=outMs,lag=xStreamBufferBytesAvailable(ring)/176;return o>lag?o-lag:0;}
void playTrack(int t,uint32_t ms=0){Cmd c={1,t,int32_t(ms)};xQueueSend(audioCmd,&c,pdMS_TO_TICKS(100));}
void seekTo(uint32_t ms){Cmd c={2,0,int32_t(ms)};xQueueSend(audioCmd,&c,pdMS_TO_TICKS(100));}
void togglePlay(){if(!loaded&&trackCount){paused=false;playTrack(curTrack);}else paused=!paused;}
bool audioAlloc(){
  for(int i=0;i<=VOL_MAX;i++)gainTab[i]=i?lrintf(32767*powf(10,-(VOL_MAX-i)*2.0f/20)):0;
  audioCmd=xQueueCreate(6,sizeof(Cmd));listMx=xSemaphoreCreateMutex();ring=xStreamBufferCreate(RING,1);helix=MP3InitDecoder();
  order=(uint16_t*)calloc(max(1,trackCount),2);
  return audioCmd&&ring&&helix&&order;
}
void audioStart(){
  xTaskCreatePinnedToCore(audioTask,"audio",3584,nullptr,5,nullptr,1);
  xTaskCreatePinnedToCore(speakerTask,"speaker",1792,nullptr,6,nullptr,0);
}
#pragma GCC pop_options
