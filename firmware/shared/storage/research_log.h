#pragma once
// Local-only research evidence. The DTN worker is the sole file owner.
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <cerrno>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>

namespace ResearchLog {
enum class Stream : uint8_t { Telemetry=0, Weather=1 };
struct Row {
 Stream stream=Stream::Telemetry;
 uint32_t ms=0, number=0, lost=0;
 char utc[21]{}, payload[384]{};
};
// Fixed-field ASCII CSV: labels are bounded tokens; missing values are empty.
class Fields {
 char* out_; size_t cap_, len_=0; bool first_=true, good_=true;
 public:
 Fields(char* out,size_t cap):out_(out),cap_(cap){out_[0]=0;}
 void add(const char* s){
  if(!good_)return;
  if(!s)s="";
  for(const char* p=s;*p;++p)if(*p==','||*p=='"'||*p=='\r'||*p=='\n'){good_=false;return;}
  size_t n=strlen(s);if(len_+n+(!first_)+1>cap_){good_=false;return;}
  if(!first_)out_[len_++]=',';
  first_=false;memcpy(out_+len_,s,n+1);len_+=n;
 }
 void integer(int64_t v){char b[32];snprintf(b,sizeof(b),"%lld",(long long)v);add(b);}
 void real(double v){char b[32];if(!std::isfinite(v)){add("");return;}int n=snprintf(b,sizeof(b),"%.9g",v);if(n<0||size_t(n)>=sizeof(b)){good_=false;return;}add(b);}
 void optional(int v){if(v<0)add("");else integer(v);}
 bool good()const{return good_;}
};
struct Weather {
 const char* kind="";int valid=-1,history=-1;
 double t=NAN,rh=NAN,p=NAN,dhtT=NAN,dhtRH=NAN,bmeT=NAN,bmeRH=NAN,bmeP=NAN,mslp=NAN,trend=NAN;
 int z=-1,macroState=-1;
 const char* microState="";const char* pattern="";
 double dt=NAN,drh=NAN,dp=NAN,dewGap=NAN;
 int reused=-1,battery=-1;
};
inline bool weatherPayload(Row& r,const Weather& w){
 r.stream=Stream::Weather;Fields f(r.payload,sizeof(r.payload));f.add(w.kind);f.optional(w.valid);f.optional(w.history);
 f.real(w.t);f.real(w.rh);f.real(w.p);f.real(w.dhtT);f.real(w.dhtRH);f.real(w.bmeT);f.real(w.bmeRH);f.real(w.bmeP);f.real(w.mslp);f.real(w.trend);
 f.optional(w.z);f.optional(w.macroState);f.add(w.microState);f.add(w.pattern);f.real(w.dt);f.real(w.drh);f.real(w.dp);f.real(w.dewGap);f.optional(w.reused);f.optional(w.battery);return f.good();
}
inline bool telemetryPayload(Row& r,bool tx,uint32_t origin,uint32_t seq,uint32_t senderUptime,int rc,const char* rxResult,int rssi,double snr,unsigned flags,unsigned hops,bool fix,int32_t lat,int32_t lon,uint32_t duration,const char* event=nullptr){
 r.stream=Stream::Telemetry;Fields f(r.payload,sizeof(r.payload));f.add(event?event:(tx?"TX":"RX"));f.integer(origin);f.integer(seq);f.integer(senderUptime);
 if(tx){f.integer(rc);f.add("");f.add("");f.add("");}else{f.add("");f.add(rxResult);f.integer(rssi);f.real(snr);}
 f.integer(flags);f.integer(hops);if(fix){f.integer(lat);f.integer(lon);}else{f.add("");f.add("");}if(tx)f.integer(duration);else f.add("");return f.good();
}
inline const char* header(Stream s){return s==Stream::Telemetry?
 "recorder_node_id,boot_uuid,record_no,uptime_ms,captured_at_utc,loss_count_before,event,origin_node_id,packet_seq,sender_uptime_s,tx_rc,rx_result,rssi_dbm,snr_db,flags,hop_count,latitude_e7,longitude_e7,tx_duration_ms\n":
 "recorder_node_id,boot_uuid,record_no,uptime_ms,captured_at_utc,loss_count_before,record_type,input_valid,history_count,selected_temperature_c,selected_humidity_percent,station_pressure_hpa,dht20_temperature_c,dht20_humidity_percent,bme680_temperature_c,bme680_humidity_percent,bme680_raw_pressure_hpa,mslp_hpa,macro_pressure_trend_hpa,zambretti_index,macro_state,micro_state,micro_pattern,micro_delta_t_c,micro_delta_rh_pp,micro_delta_p_hpa,dew_point_gap_c,reused_macro,battery_percent\n";}
inline bool directory(const char* p){if(mkdir(p,0700)==0)return true;struct stat st{};return errno==EEXIST&&stat(p,&st)==0&&S_ISDIR(st.st_mode);}
inline bool numberToken(const char* s,uint32_t& value){
 value=0;if(!s)return false;size_t n=strlen(s);if(n<2||n>8)return false;
 for(size_t i=0;i<n;++i){if(s[i]<'0'||s[i]>'9')return false;value=value*10U+uint32_t(s[i]-'0');}
 return value>0&&(n==2||s[0]!='0');
}
// Allocate from the highest retained number across BOTH streams. Only the SD worker calls this.
inline bool recordingDirectory(const char* root,uint32_t node,Stream stream,char* dir,size_t cap){
 if(!root||node<1||node>9999)return false;
 char base[160];int n=snprintf(base,sizeof(base),"%s/%s",root,stream==Stream::Telemetry?"telemetry":"weather");
 if(n<0||size_t(n)>=sizeof(base)||!directory(base))return false;
 n=snprintf(dir,cap,"%s/v%04lu",base,(unsigned long)node);
 return n>0&&size_t(n)<cap&&directory(dir);
}
inline bool nextRecordingNumber(const char* root,uint32_t node,uint32_t& next){
 next=0;uint32_t highest=0;
 for(unsigned i=0;i<2;++i){
  char dir[180];if(!recordingDirectory(root,node,Stream(i),dir,sizeof(dir)))return false;
  DIR* d=opendir(dir);if(!d)return false;int err=0;
  for(;;){errno=0;auto* ent=readdir(d);if(!ent){err=errno;break;}
   const char* name=ent->d_name;size_t len=strlen(name);if(len<6||len>12||strcmp(name+len-4,".csv"))continue;
   char token[9]{};memcpy(token,name,len-4);uint32_t v=0;
   if(numberToken(token,v)&&v>highest)highest=v;
  }
  if(closedir(d)!=0||err)return false;
 }
 if(highest>=99999999U)return false;next=highest+1U;return true;
}
class Writer {
 char path_[224]{}; bool ready_=false;Stream stream_=Stream::Telemetry;
 public:
 bool begin(const char* root,uint32_t node,const char* boot,Stream stream,uint32_t number){
  if(ready_||!root||node<1||node>9999||!boot||strlen(boot)!=36)return false;
  for(size_t i=0;i<36;++i)if(!strchr("0123456789abcdef-",boot[i]))return false;
  if(number<1||number>99999999U)return false;
  char dir[180];if(!recordingDirectory(root,node,stream,dir,sizeof(dir)))return false;
  int n=snprintf(path_,sizeof(path_),"%s/%02lu.csv",dir,(unsigned long)number);if(n<0||size_t(n)>=sizeof(path_))return false;
  int fd=open(path_,O_WRONLY|O_CREAT|O_EXCL,0600);if(fd<0)return false;
  const char* h=header(stream);size_t len=strlen(h);bool ok=write(fd,h,len)==(ssize_t)len&&fsync(fd)==0;if(close(fd)!=0)ok=false;
  stream_=stream;ready_=ok;return ok;
 }
 bool append(uint32_t node,const char* boot,const Row& row){
  if(!ready_||row.stream!=stream_)return false;
  char line[512];int n=snprintf(line,sizeof(line),"%lu,%s,%lu,%lu,%s,%lu,%s\n",(unsigned long)node,boot,(unsigned long)row.number,(unsigned long)row.ms,row.utc,(unsigned long)row.lost,row.payload);
  if(n<=0||size_t(n)>=sizeof(line))return false;
  FILE* f=fopen(path_,"r+b");if(!f)return false;
  bool ok=fseek(f,0,SEEK_END)==0;long pos=ok?ftell(f):-1;
  if(pos<=0)ok=false;
  if(ok)ok=fseek(f,-1,SEEK_END)==0&&fgetc(f)=='\n'&&fseek(f,0,SEEK_END)==0;
  if(ok)ok=fwrite(line,1,size_t(n),f)==size_t(n)&&fflush(f)==0&&fsync(fileno(f))==0;
  char check[512];if(ok)ok=fseek(f,pos,SEEK_SET)==0&&fread(check,1,size_t(n),f)==size_t(n)&&memcmp(check,line,size_t(n))==0;
  if(fclose(f)!=0)ok=false;
  return ok;
 }
};
} // namespace ResearchLog
