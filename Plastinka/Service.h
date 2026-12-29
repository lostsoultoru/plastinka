#pragma once
#include "Rescue.h"
void stats(){
  Serial.printf("v%s heap %u min %u block %u | track %d/%d %s %lu/%lu ms %d Hz %d kbps vol %d\n",VERSION,heap_caps_get_free_size(MALLOC_CAP_8BIT),heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
    curTrack+1,trackCount,paused?"paused":"playing",(unsigned long)playMs(),(unsigned long)durMs,srcRate.load(),srcKbps.load(),volume.load());
  unsigned f=frames.exchange(0),s=sumDecode.exchange(0);
  Serial.printf("audio ring %u/%u pulls %u gaps %u missing %u | decode avg %u max %u us, read max %u us, bad %u | BT %d active %d speaker %d\n",xStreamBufferBytesAvailable(ring),RING,pulls.load(),gaps.load(),missing.load(),
    f?s/f:0,maxDecode.exchange(0),maxRead.exchange(0),badFrames.load(),int(linked),int(btActive),int(dacOwns));
  static uint32_t at=0;uint32_t now=millis();
  Serial.printf("ui %lu fps, frame avg %lu max %lu us | touch cal %d taps %u rejects %u | page %d asleep %d stack %u",(unsigned long)(uiFrames*1000/max<uint32_t>(1,now-at)),(unsigned long)(uiBusy/max<uint32_t>(1,uiFrames)),(unsigned long)uiMax,calibrated,touchDowns.load(),touchRejects.load(),page,asleep,uxTaskGetStackHighWaterMark(nullptr));
  for(const char*n:{"audio","speaker","touch"}){auto h=xTaskGetHandle(n);if(h)Serial.printf(" %s %u",n,uxTaskGetStackHighWaterMark(h));}
  Serial.printf(" | chip %.0f C, album %d (%d tracks)\n",temperatureRead(),scope,orderN);sdLog();at=now;uiFrames=uiBusy=uiMax=0;
}
#ifdef FLASHCARD
bool putLine=false;
void putFile(){ // "PUT size name\n" then data in acknowledged 1 KB blocks
  String l=Serial.readStringUntil('\n');int sp=l.indexOf(' ');uint32_t n=l.toInt();String name="0:/"+l.substring(sp+1);
  auto*f=new FIL;static uint8_t b[1024];int e=f_open(f,name.c_str(),FA_WRITE|FA_CREATE_ALWAYS);Serial.printf("PUT %d %lu %s\n",e,(unsigned long)n,name.c_str());Serial.flush();if(e)return;
  Serial.updateBaudRate(460800);
  for(uint32_t p=0;p<n;){uint32_t k=min<uint32_t>(1024,n-p);UINT w=0;if(!readExact(b,k,4000)||f_write(f,b,k,&w)!=FR_OK||w!=k)break;p+=k;Serial.write('K');}
  f_close(f);delete f;Serial.flush();delay(20);Serial.updateBaudRate(115200);
}
#endif
void screenshot(){ // raw RGB565, 240x320, for tools/shot.py
  Serial.println("SHOT");Serial.flush();Serial.updateBaudRate(460800);delay(60);
  shotMode=true;render(0,0,240,320,scene);shotMode=false;Serial.flush();delay(20);Serial.updateBaudRate(115200);
}
void serialPoll(){
  static char line[24];static int n=-1;
  while(Serial.available()){
    char c=Serial.read();
    if(matchMagic(c)){paused=true;delay(60);serialUpdate();return;}
    if(n>=0){ // @x,y simulates a tap, @x,y,x2,y2 a swipe
      if(c=='\n'||c=='\r'){line[n]=0;n=-1;int v[4]={},k=0;for(char*q=line;k<4&&*q;){v[k++]=strtol(q,&q,10);if(*q==',')q++;else break;}int a=v[0],b=v[1],x=v[2],y=v[3];
        if(k>=2){TouchEv e={0,int16_t(a),int16_t(b)};onTouch(e);if(k==4){for(int i=1;i<=4;i++){e={1,int16_t(a+(x-a)*i/4),int16_t(b+(y-b)*i/4)};onTouch(e);uiFrame();}a=x;b=y;}e={2,int16_t(a),int16_t(b)};onTouch(e);}}
      else if(n<23)line[n++]=c;continue;}
    switch(c){
      case '@':n=0;break;case '?':stats();break;case '$':screenshot();break;
      case 'c':calibrate();break;case 'r':albFlush(true,uiRec);saveState(true);ESP.restart();break;
      case 'R':paused=true;saveState(true);{Lock l(auxMx);auxClose();f_unlink("0:/.cyd/library.bin");}ESP.restart();break; // index everything again
      case 'm':go(BLUE);break;case 's':linked?btDisconnect():btSearch();break;
      case 'x':go(PLAYER);break;case 'l':go(LIST);break;
      case 'i':settingsTap(4);break;
      case 'o':settingsTap(3);break;
      case 'p':case 'n':case 'b':case '+':case '-':case 'h':case 'e':lastTouch=millis();doAction(c);break;
    }
  }
}
static int splashI,splashN;static char splashName[64];static const char*splashMsg="";
void splash(){
  disc(120,120,44,rgb(24,26,32));for(int r=40;r>20;r-=5){disc(120,120,r,rgb(34,37,45));disc(120,120,r-1,rgb(24,26,32));}
  disc(120,120,17,col(accent));disc(120,120,3.5f,INK);
  textC(fBig,120,200,"Plastinka",WHITE);textC(fMid,120,228,splashMsg,SOFT);
  if(splashN){roundRect(30,250,180,4,2,WHITE,6);roundRect(30,250,max(4,180*splashI/splashN),4,2,col(accent));textBox(fSmall,30,274,180,splashName,DIM);}
}
void onIndex(int i,int n,const char*name){splashI=i;splashN=n;strlcpy(splashName,name,sizeof(splashName));splashMsg="Готовлю библиотеку";render(0,0,240,320,splash);}
void appSetup(){
  Serial.setRxBufferSize(2048);Serial.setClockSource(UART_CLK_SRC_APB);Serial.begin(115200);Serial.println("RESCUE Plastinka " VERSION);
  rescueWindow(700);
  backlightBegin();backlight(0);
  lcdBus.begin(14,12,13,15);
  Preferences p;if(p.begin("cydscreen",true)){orientation=p.getUChar("rotate",0);colorMode=p.getUChar("cmode",0)&3;p.end();}
  if(p.begin("cydstate",true)){uint8_t s[8];if(p.getBytes("set",s,8)==8){volume=min<int>(s[0],VOL_MAX);shuffleOn=s[1];repeatMode=s[2]%3;bright=s[3]%4;sleepIdx=s[4]%5;}p.end();}
  lcd.init(240,320);lcd.setSPISpeed(40000000);setOrientation();
  slice=(uint16_t*)malloc(SLICE*2);
  splashMsg="Читаю карту";render(0,0,240,320,splash);backlight(brightPwm[bright]);light=brightPwm[bright];
  Serial.printf("Boot heap %u, block %u\n",ESP.getFreeHeap(),heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  heapLog("boot");touchBegin();
  SPI.begin(18,19,23,5);
  for(;;){
    libraryBuild(onIndex);if(trackCount)break;
    Serial.printf("Card: %s\n",sdError);splashMsg=sdError;splashN=0;render(0,0,240,320,splash);
    uint32_t t=millis();while(millis()-t<4000){while(Serial.available()){char c=Serial.read();if(matchMagic(c))serialUpdate();
#ifdef FLASHCARD
      if(c=='>'){putFile();t=millis();}
#endif
    }delay(5);}
    ESP.restart();
  }
  Serial.printf("Loop stack left after indexing %u\n",uxTaskGetStackHighWaterMark(nullptr));heapLog("library");tex=(uint8_t*)calloc(COV,COV);pal=(Pal*)calloc(256,sizeof(Pal));rows=new Row[8];
  bool ok=audioAlloc()&&tex&&pal&&rows;if(!ok)Serial.println("Out of memory");
  if(!radioBegin())Serial.println("Bluetooth failed");
  uint32_t q[2]={};if(p.begin("cydstate",true)){p.getBytes("pos",q,8);if(uint32_t h=p.getUInt("alb",0))scope=albFind(h);p.end();}
  int t=0;if(q[0]){Rec*r=new Rec;for(int i=0;i<trackCount;i++)if(readRec(i,*r)&&r->hash==q[0]){t=i;break;}delete r;}
  curTrack=t;{Lock l(listMx);buildOrder(t);}
  loadTrackArt(t);audioStart();playTrack(t,t||q[0]?q[1]:0);   // resumes paused at the saved position
  if(!calibrated)calibrate();
  lastTouch=frameNow=millis();invalAll();stats();
}
void appLoop(){
  static TickType_t t=xTaskGetTickCount();
  radioPoll();serialPoll();uiFrame();
  TickType_t n=xTaskGetTickCount();TickType_t step=pdMS_TO_TICKS(asleep?66:33);
  if(n-t>=step){t=n;vTaskDelay(1);}else vTaskDelayUntil(&t,step);   // a late frame does not wait for another period
}
