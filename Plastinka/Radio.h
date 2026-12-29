#pragma once
#include <esp32-hal-bt.h>
#include <esp_bt.h>
#include <esp_bt_main.h>
#include <esp_bt_device.h>
#include <esp_gap_bt_api.h>
#include <esp_a2dp_api.h>
#include <esp_avrc_api.h>
struct Peer{uint8_t addr[6];char name[40];bool audio;};
constexpr int MAX_PEERS=12;
Peer peers[MAX_PEERS],target={};int found=0;bool haveTarget=false,radioReady=false;
QueueHandle_t btResults;
std::atomic<bool> searching{false},linked{false},connecting{false},linkLost{false},btDirty{false},userDrop{false},nameNew{false};
std::atomic<int> btKey{0};                            // buttons on the headphones
bool pendingConnect=false;uint32_t connectAt=0,srcCheckAt=0,retryAt=0;int retries=0;
static void gapEvent(esp_bt_gap_cb_event_t ev,esp_bt_gap_cb_param_t*p){
  if(ev==ESP_BT_GAP_DISC_RES_EVT){
    Peer q={};auto&r=p->disc_res;memcpy(q.addr,r.bda,6);
    for(int i=0;i<r.num_prop;i++){auto&a=r.prop[i];auto*d=(uint8_t*)a.val;
      if(a.type==ESP_BT_GAP_DEV_PROP_COD){uint32_t c=*(uint32_t*)d;q.audio=((c>>8)&31)==4||(c&(1<<18));}
      if(a.type==ESP_BT_GAP_DEV_PROP_BDNAME)memcpy(q.name,d,min(39,int(a.len)));
      if(a.type==ESP_BT_GAP_DEV_PROP_EIR&&!q.name[0]){uint8_t n=0,*v=esp_bt_gap_resolve_eir_data(d,ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME,&n);
        if(!v)v=esp_bt_gap_resolve_eir_data(d,ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME,&n);if(v&&n)memcpy(q.name,v,min(39,int(n)));}
    }
    xQueueSend(btResults,&q,0);
  }else if(ev==ESP_BT_GAP_DISC_STATE_CHANGED_EVT){searching=p->disc_st_chg.state==ESP_BT_GAP_DISCOVERY_STARTED;btDirty=true;}
  else if(ev==ESP_BT_GAP_CFM_REQ_EVT)esp_bt_gap_ssp_confirm_reply(p->cfm_req.bda,memcmp(target.addr,p->cfm_req.bda,6)==0);
  else if(ev==ESP_BT_GAP_READ_REMOTE_NAME_EVT&&p->read_rmt_name.stat==ESP_BT_STATUS_SUCCESS){strlcpy(target.name,(char*)p->read_rmt_name.rmt_name,sizeof(target.name));nameNew=true;btDirty=true;}
}
static void a2dpEvent(esp_a2d_cb_event_t e,esp_a2d_cb_param_t*p){
  if(e==ESP_A2D_CONNECTION_STATE_EVT){auto s=p->conn_stat.state;Serial.printf("BT link %d\n",s);
    if(s==ESP_A2D_CONNECTION_STATE_CONNECTED){
      if(memcmp(target.addr,p->conn_stat.remote_bda,6)){memset(&target,0,sizeof(target));memcpy(target.addr,p->conn_stat.remote_bda,6);}
      if(!target.name[0])esp_bt_gap_read_remote_name(target.addr);
      haveTarget=true;nameNew=true;connecting=false;linked=true;btDirty=true;}
    if(s==ESP_A2D_CONNECTION_STATE_DISCONNECTED){btActive=false;connecting=false;if(linked.exchange(false))linkLost=true;btDirty=true;}
  }else if(e==ESP_A2D_AUDIO_STATE_EVT){btActive=p->audio_stat.state==ESP_A2D_AUDIO_STATE_STARTED;btDirty=true;}
  else if(e==ESP_A2D_MEDIA_CTRL_ACK_EVT&&p->media_ctrl_stat.cmd==ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY&&p->media_ctrl_stat.status==ESP_A2D_MEDIA_CTRL_ACK_SUCCESS)
    esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START);
}
static int32_t a2dpData(uint8_t*out,int32_t len){
  if(!out||len<=0)return 0;
  if(dacOwns){memset(out,0,len);return len;}
  fillPcm((int16_t*)out,len/4);return len;
}
static void avrcEvent(esp_avrc_tg_cb_event_t e,esp_avrc_tg_cb_param_t*p){
  if(e==ESP_AVRC_TG_PASSTHROUGH_CMD_EVT&&p->psth_cmd.key_state==0)btKey=p->psth_cmd.key_code;
}
void heapLog(const char*w){Serial.printf("Heap %-12s %u, block %u, min %u\n",w,heap_caps_get_free_size(MALLOC_CAP_8BIT),heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));}
// ---------- Shared volume (AVRCP absolute volume), the way phones do it ----------
std::atomic<int> volIn{-1};std::atomic<bool> volCap{false},volReg{false};int volSent=-1;uint32_t volAt=0;static uint8_t avTl=0;
static void ctEvent(esp_avrc_ct_cb_event_t e,esp_avrc_ct_cb_param_t*p){
  if(e==ESP_AVRC_CT_CONNECTION_STATE_EVT){hwVol=false;volCap=false;volReg=false;volSent=-1;
    if(p->conn_stat.connected)esp_avrc_ct_send_get_rn_capabilities_cmd(0);}
  else if(e==ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT){
    bool ok=esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST,&p->get_rn_caps_rsp.evt_set,ESP_AVRC_RN_VOLUME_CHANGE);
    Serial.printf("Headphone volume control: %s\n",ok?"yes":"no");volCap=volReg=ok;}
  else if(e==ESP_AVRC_CT_SET_ABSOLUTE_VOLUME_RSP_EVT){if(!hwVol)Serial.printf("Headphone volume set: %d\n",p->set_volume_rsp.volume);hwVol=true;}
  else if(e==ESP_AVRC_CT_CHANGE_NOTIFY_EVT&&p->change_ntf.event_id==ESP_AVRC_RN_VOLUME_CHANGE){
    volIn=p->change_ntf.event_parameter.volume&127;volReg=true;}   // a notification works once, ask again
}
bool radioBegin(){
  btResults=xQueueCreate(6,sizeof(Peer));
  heapLog("before radio");esp_bt_mem_release(ESP_BT_MODE_BLE);heapLog("BLE freed");
  if(!btStartMode(BT_MODE_CLASSIC_BT))return false;
  heapLog("controller");
  esp_bluedroid_config_t cfg=BT_BLUEDROID_INIT_CONFIG_DEFAULT();
  if(esp_bluedroid_init_with_cfg(&cfg)!=ESP_OK||esp_bluedroid_enable()!=ESP_OK)return false;
  esp_bt_io_cap_t cap=ESP_BT_IO_CAP_NONE;esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE,&cap,sizeof(cap));
  esp_bt_gap_set_device_name("Plastinka");
  if(esp_bt_gap_register_callback(gapEvent)!=ESP_OK)return false;
  if(esp_avrc_ct_register_callback(ctEvent)!=ESP_OK||esp_avrc_ct_init()!=ESP_OK)Serial.println("No volume link");
  if(esp_avrc_tg_register_callback(avrcEvent)==ESP_OK&&esp_avrc_tg_init()==ESP_OK){
    esp_avrc_psth_bit_mask_t m={};
    for(auto k:{ESP_AVRC_PT_CMD_PLAY,ESP_AVRC_PT_CMD_PAUSE,ESP_AVRC_PT_CMD_STOP,ESP_AVRC_PT_CMD_FORWARD,ESP_AVRC_PT_CMD_BACKWARD})
      esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET,&m,k);
    esp_avrc_tg_set_psth_cmd_filter(ESP_AVRC_PSTH_FILTER_SUPPORTED_CMD,&m);
  }
  if(esp_a2d_register_callback(a2dpEvent)!=ESP_OK||esp_a2d_source_register_data_callback(a2dpData)!=ESP_OK||esp_a2d_source_init()!=ESP_OK)return false;
  esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE,ESP_BT_NON_DISCOVERABLE);   // headphones may reconnect by themselves
  Preferences p;if(p.begin("cydbt",true)){haveTarget=p.getBytes("peer",&target,sizeof(target))==sizeof(target);p.end();}
  if(!haveTarget){esp_bd_addr_t b[4];int n=4;             // paired by an older firmware: no need to search again
    if(esp_bt_gap_get_bond_device_num()>0&&esp_bt_gap_get_bond_device_list(&n,b)==ESP_OK&&n>0){memset(&target,0,sizeof(target));memcpy(target.addr,b[0],6);haveTarget=true;}
    Serial.printf("Paired devices: %d\n",esp_bt_gap_get_bond_device_num());}
  radioReady=true;retryAt=millis()+400;
  heapLog("with radio");return true;
}
void btSearch(){
  if(!radioReady||linked||connecting||searching)return;
  found=0;if(haveTarget){peers[0]=target;peers[0].audio=true;if(!target.name[0])strlcpy(peers[0].name,"Прежние наушники",sizeof(target.name));found=1;} // paired headphones do not show up in a search
  retries=99;xQueueReset(btResults);searching=esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY,8,0)==ESP_OK;btDirty=true;
}
void btConnect(const Peer&p){target=p;haveTarget=true;userDrop=false;pendingConnect=true;connecting=true;connectAt=millis();if(searching)esp_bt_gap_cancel_discovery();btDirty=true;}
void btDisconnect(){userDrop=true;retries=99;if(linked||connecting)esp_a2d_source_disconnect(target.addr);connecting=false;pendingConnect=false;btDirty=true;}
void radioPoll(){
  if(!radioReady)return;
  uint32_t now=millis();Peer q;
  static size_t low=99999;size_t m=heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
  if(m+800<low){low=m;Serial.printf("%lu ms: ",(unsigned long)now);heapLog(linked?"linked":connecting?"connecting":searching?"searching":"idle");}
  while(xQueueReceive(btResults,&q,0)){
    int i=0;while(i<found&&memcmp(peers[i].addr,q.addr,6))i++;
    if(i==found){if(found>=MAX_PEERS||!q.audio)continue;peers[found++]=q;}
    else if(q.name[0])strlcpy(peers[i].name,q.name,sizeof(q.name));
    btDirty=true;
  }
  if(volCap){
    if(volReg.exchange(false))esp_avrc_ct_send_register_notification_cmd(avTl=(avTl+1)&15,ESP_AVRC_RN_VOLUME_CHANGE,0);
    if(volume!=volSent&&now-volAt>80){volSent=volume;volAt=now;esp_avrc_ct_send_set_absolute_volume_cmd(avTl=(avTl+1)&15,(volSent*127+VOL_MAX/2)/VOL_MAX);}
  }
  if(pendingConnect&&!searching){pendingConnect=false;connectAt=now;if(esp_a2d_source_connect(target.addr)!=ESP_OK)connecting=false;}
  if(connecting&&!pendingConnect&&now-connectAt>15000){esp_a2d_source_disconnect(target.addr);connecting=false;btDirty=true;}
  // Known headphones: a few automatic attempts after power-on or after the link was lost.
  if(haveTarget&&!linked&&!connecting&&!searching&&!userDrop&&retries<8&&int32_t(now-retryAt)>=0){retries++;retryAt=now+20000;btConnect(target);}
  static bool was=false;if(was!=linked){was=linked;srcCheckAt=now+500;}   // audio starts 1.5 s after the link: service discovery needs the memory first
  if(linked){retries=0;retryAt=now+3000;if(!btActive&&int32_t(now-srcCheckAt)>1000){srcCheckAt=now;esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);}}
  if(nameNew.exchange(false)){Peer old={};Preferences p;if(p.begin("cydbt",false)){
    p.getBytes("peer",&old,sizeof(old));if(memcmp(&old,&target,sizeof(old)))p.putBytes("peer",&target,sizeof(target));p.end();}}
}
