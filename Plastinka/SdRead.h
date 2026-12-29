#pragma once
// Sector reads for the SD card. The stock driver answers every hiccup with delay(100), which is longer than
// the audio buffer. This one verifies the CRC and retries at once. Initialisation and writing stay stock.
#include <diskio_impl.h>
extern "C" char CRC7(const char*,int);extern "C" unsigned short CRC16(const char*,int);
DSTATUS ff_sd_initialize(uint8_t);DRESULT ff_sd_write(uint8_t,const uint8_t*,DWORD,UINT);DRESULT ff_sd_ioctl(uint8_t,uint8_t,void*);
struct{std::atomic<unsigned> reads{0},noToken{0},badCmd{0},noData{0},crc{0},stop{0},fail{0},maxUs{0},sumUs{0};}sdStat;
static int sdHz=20000000;constexpr int SD_CS=5;
static inline uint8_t sdByte(){return SPI.transfer(0xFF);}
static bool sdReady(uint32_t ms){uint32_t t=millis();do{if(sdByte()==0xFF)return true;}while(millis()-t<ms);return false;}
static uint8_t sdCmd(uint8_t c,uint32_t a){
  uint8_t p[6]={uint8_t(c|0x40),uint8_t(a>>24),uint8_t(a>>16),uint8_t(a>>8),uint8_t(a),0};p[5]=(CRC7((char*)p,5)<<1)|1;
  SPI.writeBytes(p,6);if(c==12)sdByte();
  for(int i=0;i<32;i++){uint8_t r=sdByte();if(!(r&0x80))return r;}
  return 0xFF;
}
static DRESULT sdFastRead(uint8_t d,uint8_t*b,DWORD sec,UINT n){
  static bool block=sdcard_type(d)==CARD_SDHC;
  uint32_t t0=micros();SPI.beginTransaction(SPISettings(sdHz,MSBFIRST,SPI_MODE0));
  sdStat.reads++;
  for(int tries=0;n&&tries<8;tries++){
    digitalWrite(SD_CS,LOW);bool multi=n>1;
    if(!sdReady(200)){digitalWrite(SD_CS,HIGH);sdByte();continue;}
    uint8_t r=sdCmd(multi?18:17,block?sec:sec<<9);
    if(r){if(r==0xFF)sdStat.noToken++;else sdStat.badCmd++;}
    else while(n){
      uint32_t t=millis();uint8_t k;while((k=sdByte())==0xFF&&millis()-t<200){}
      if(k!=0xFE){sdStat.noData++;break;}
      SPI.transferBytes(nullptr,b,512);uint16_t c=SPI.transfer16(0xFFFF);
      if(c!=CRC16((char*)b,512)){sdStat.crc++;break;}
      b+=512;sec++;n--;tries=0;if(!multi)break;
    }
    if(multi){if(sdCmd(12,0)==0xFF)sdStat.stop++;sdReady(200);}
    digitalWrite(SD_CS,HIGH);sdByte();               // one more byte lets the card release the bus
  }
  SPI.endTransaction();t0=micros()-t0;sdStat.sumUs+=t0;if(t0>sdStat.maxUs)sdStat.maxUs=t0;
  if(n)sdStat.fail++;
  return n?RES_ERROR:RES_OK;
}
static DSTATUS sdFastStatus(uint8_t){return 0;}
void sdFast(uint8_t d,int hz){sdHz=hz;static const ff_diskio_impl_t io={ff_sd_initialize,sdFastStatus,sdFastRead,ff_sd_write,ff_sd_ioctl};ff_diskio_register(d,&io);}
void sdLog(){unsigned n=sdStat.reads.exchange(0);
  Serial.printf("sd reads %u avg %u max %u us | no token %u bad cmd %u no data %u crc %u stop %u FAILED %u\n",n,n?sdStat.sumUs.exchange(0)/n:0,sdStat.maxUs.exchange(0),
    sdStat.noToken.load(),sdStat.badCmd.load(),sdStat.noData.load(),sdStat.crc.load(),sdStat.stop.load(),sdStat.fail.load());}
