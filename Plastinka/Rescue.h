#pragma once
// USB update without the BOOT button. Host side: tools/update.py
// The first moments after every reset accept an update, so even a broken build can be replaced.
#include <Update.h>
#include <esp_rom_crc.h>
static bool readExact(uint8_t*b,size_t n,uint32_t ms){
  size_t k=0;uint32_t t=millis();
  while(k<n&&millis()-t<ms){int a=Serial.available();if(a){k+=Serial.read(b+k,min<size_t>(a,n-k));t=millis();}else delay(1);}
  return k==n;
}
static bool serialUpdate(){ // called after the host sent "CYDUPD"
  uint8_t h[8];if(!readExact(h,8,1500))return false;
  uint32_t size,want,crc=0;memcpy(&size,h,4);memcpy(&want,h+4,4);
  if(size<100000||size>0x1E0000||!Update.begin(size)){Serial.printf("UPD ERR begin %s\n",Update.errorString());return false;}
  static uint8_t buf[1024];
  Serial.println("UPD READY");Serial.flush();Serial.updateBaudRate(460800);
  bool ok=true;
  for(uint32_t p=0;p<size&&ok;){size_t n=min<uint32_t>(sizeof(buf),size-p);
    ok=readExact(buf,n,4000);if(ok){crc=esp_rom_crc32_le(crc,buf,n);ok=Update.write(buf,n)==n;}
    if(ok){Serial.write('K');p+=n;}}
  Serial.flush();delay(20);Serial.updateBaudRate(115200);delay(50);
  if(ok&&crc!=want){Serial.println("UPD ERR crc");ok=false;}
  if(ok)ok=Update.end(true);else Update.abort();
  Serial.println(ok?"UPD OK":"UPD FAILED");Serial.flush();
  if(ok){delay(100);ESP.restart();}
  return false;
}
static bool matchMagic(char c){static const char m[]="CYDUPD";static int i=0;i=c==m[i]?i+1:(c=='C'?1:0);if(i==6){i=0;return true;}return false;}
static void rescueWindow(uint32_t ms){uint32_t t=millis();while(millis()-t<ms){if(Serial.available()){if(matchMagic(Serial.read()))serialUpdate();}else delay(1);}}
