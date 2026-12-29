#pragma once
// XPT2046 is sampled by its own task every 5 ms, independent of drawing and decoding.
// Taps are queued, so a tap made during a redraw or an SD read is never lost.
constexpr int T_CS=33,T_CLK=25,T_DIN=32,T_DOUT=39,T_IRQ=36;
struct Pt{int x,y;};
struct TouchEv{uint8_t type;int16_t x,y;}; // 0 down, 1 move, 2 up
Pt cal[3];
bool calibrated=false;uint8_t orientation=0,calRotation=0;
QueueHandle_t touchQ;
std::atomic<int> rawX{0},rawY{0},rawZ{0};std::atomic<bool> rawDown{false};
std::atomic<unsigned> touchDowns{0},touchRejects{0};
static uint16_t xfer(uint16_t data,int bits=16){
  uint16_t v=0;
  for(int i=bits-1;i>=0;i--){
    digitalWrite(T_DIN,(data>>i)&1);delayMicroseconds(1);
    digitalWrite(T_CLK,HIGH);delayMicroseconds(1);
    v=(v<<1)|digitalRead(T_DOUT);digitalWrite(T_CLK,LOW);
  }
  return v;
}
// Five X/Y pairs: sort, drop the extremes, average the rest. A wide spread means bad contact.
static bool sampleRaw(int&x,int&y,int&z){
  if(digitalRead(T_IRQ))return false;
  constexpr int N=5;int a[N],b[N];
  digitalWrite(T_CS,LOW);
  xfer(0xB1,8);int z1=xfer(0xC1)>>3,z2=xfer(0x91)>>3;xfer(0x91);
  for(int i=0;i<N;i++){bool last=i==N-1;a[i]=xfer(last?0xD0:0xD1)>>3;b[i]=xfer(last?0:0x91)>>3;}
  digitalWrite(T_CS,HIGH);delayMicroseconds(20);
  z=z1+4095-z2;
  std::sort(a,a+N);std::sort(b,b+N);
  x=(a[1]+a[2]+a[3])/3;y=(b[1]+b[2]+b[3])/3;
  bool ok=z>40&&x>50&&y>50&&x<4050&&y<4050&&a[3]-a[1]<90&&b[3]-b[1]<90;
  if(!ok)touchRejects++;
  return ok;
}
long cross(Pt a,Pt b){return long(a.x-cal[0].x)*(b.y-cal[0].y)-long(a.y-cal[0].y)*(b.x-cal[0].x);}
Pt toScreen(Pt p){
  long d=cross(cal[1],cal[2]);if(!d)return {-99,-99};
  int x=20+199LL*cross(p,cal[2])/d,y=20+279LL*cross(cal[1],p)/d;
  if(orientation!=calRotation){x=239-x;y=319-y;}
  return {x,y};
}
void touchTask(void*){
  int good=0,bad=0;bool down=false;float fx=0,fy=0,px_=0,py_=0;int sx=0,sy=0;TickType_t t=xTaskGetTickCount();
  for(;;){
    vTaskDelayUntil(&t,pdMS_TO_TICKS(5));
    int rx,ry,z;bool ok=sampleRaw(rx,ry,z);
    rawDown=ok;if(ok){rawX=rx;rawY=ry;rawZ=z;}
    if(!calibrated){down=false;good=0;continue;}
    Pt p={0,0};
    if(ok){p=toScreen({rx,ry});if(p.x<-25||p.x>264||p.y<-25||p.y>344)ok=false;p.x=constrain(p.x,0,239);p.y=constrain(p.y,0,319);}
    if(!down){
      if(!ok){if(++bad>1)good=0;continue;}
      bad=0;
      if(good&&(abs(p.x-fx)>14||abs(p.y-fy)>14))good=0;   // finger still settling
      if(!good){fx=p.x;fy=p.y;good=1;continue;}
      fx=(fx+p.x)/2;fy=(fy+p.y)/2;
      down=true;good=0;px_=fx;py_=fy;sx=fx;sy=fy;touchDowns++;
      TouchEv e={0,int16_t(fx),int16_t(fy)};xQueueSend(touchQ,&e,0);
    }else if(!ok){
      if(++bad>=5){down=false;bad=good=0;TouchEv e={2,int16_t(px_),int16_t(py_)};xQueueSend(touchQ,&e,pdMS_TO_TICKS(20));}
    }else{
      bad=0;
      if(abs(p.x-fx)+abs(p.y-fy)>70&&good<2){good++;continue;} // one-off spike
      good=0;px_=fx;py_=fy;fx+=(p.x-fx)*.45f;fy+=(p.y-fy)*.45f;
      if(abs(fx-sx)+abs(fy-sy)>=2){sx=fx;sy=fy;TouchEv e={1,int16_t(fx),int16_t(fy)};
        if(uxQueueSpacesAvailable(touchQ)>3)xQueueSend(touchQ,&e,0);}
    }
  }
}
void touchBegin(){
  pinMode(T_CS,OUTPUT);digitalWrite(T_CS,HIGH);pinMode(T_CLK,OUTPUT);digitalWrite(T_CLK,LOW);
  pinMode(T_DIN,OUTPUT);pinMode(T_DOUT,INPUT);pinMode(T_IRQ,INPUT);
  Preferences p;
  if(p.begin("cydmp3",true)){
    calibrated=p.getBytes("touchSPI1",cal,sizeof(cal))==sizeof(cal)&&labs(cross(cal[1],cal[2]))>4000000;
    calRotation=p.getUChar("calrot",orientation);p.end();
  }
  touchQ=xQueueCreate(16,sizeof(TouchEv));
  xTaskCreatePinnedToCore(touchTask,"touch",1536,nullptr,7,nullptr,1);
}
