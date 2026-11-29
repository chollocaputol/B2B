#pragma once
// Read-only, bounded USB retrieval of one enrolled vessel's retained files.
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <dirent.h>
#include <sys/stat.h>
#include <cerrno>
#include "research_log.h"
namespace ResearchExport {
constexpr unsigned Chunk=192;
struct Request { char stream=0, operation=0, boot[37]{}; uint32_t offset=0; };
inline bool uuid(const char* s){if(!s||strlen(s)!=36||s[14]!='4'||!strchr("89ab",s[19]))return false;for(unsigned i=0;i<36;++i){if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;}else if(!strchr("0123456789abcdef",s[i]))return false;}return true;}
inline const char* folder(char s){return s=='T'?"telemetry":s=='W'?"weather":s=='D'?"study_sf":nullptr;}
inline bool token(char stream,const char* name){uint32_t n=0;return uuid(name)||((stream=='T'||stream=='W')&&ResearchLog::numberToken(name,n));}
inline const char* ext(char s){return s=='D'?".jsonl":".csv";}
inline bool parse(const char* line, Request& r){
 r=Request{}; char number[10]{};int end=0;
 if(sscanf(line,"SD R %c %36s %9[0-9]%n",&r.stream,r.boot,number,&end)==3&&end&&line[end]==0&&token(r.stream,r.boot))r.operation='R';
 else {r=Request{};end=0;if(sscanf(line,"SD L %c %9[0-9]%n",&r.stream,number,&end)!=2||!end||line[end])return false;r.operation='L';}
 if(!folder(r.stream))return false;
 for(const char* p=number;*p;++p)r.offset=r.offset*10+uint32_t(*p-'0');
 return r.operation=='R'?r.offset<=64000000:r.offset<=10000;
}
inline uint32_t crc(const unsigned char* p,size_t n){uint32_t x=0xffffffffU;while(n--){x^=*p++;for(unsigned i=0;i<8;++i)x=(x>>1)^((x&1)?0xedb88320U:0U);}return ~x;}
// Response is a single ASCII line with identity, offset, extent and CRC. Caller emits it once.
inline bool reply(const char* root,uint32_t node,const Request& r,char* out,size_t cap){
 const char* f=folder(r.stream);if(!root||!f||node<1||node>9999||!out||cap<512)return false;
 char dir[180];int n=snprintf(dir,sizeof(dir),"%s/%s/v%04lu",root,f,(unsigned long)node);if(n<0||size_t(n)>=sizeof(dir))return false;
 if(r.operation=='L'){
  DIR* d=opendir(dir);if(!d){if(errno!=ENOENT)return false;snprintf(out,cap,"[REX] END %lu %c %lu",(unsigned long)node,r.stream,(unsigned long)r.offset);return true;}
  char boot[37]{};unsigned index=0;bool found=false;int err=0;for(;;){errno=0;auto* e=readdir(d);if(!e){err=errno;break;}const char* name=e->d_name;size_t len=strlen(name),suffix=strlen(ext(r.stream));if(len<=suffix||len-suffix>36||strcmp(name+len-suffix,ext(r.stream)))continue;memset(boot,0,sizeof(boot));memcpy(boot,name,len-suffix);if(!token(r.stream,boot))continue;if(index++==r.offset){found=true;break;}}
  if(closedir(d)!=0||err)return false;
  if(found)snprintf(out,cap,"[REX] LIST %lu %c %lu %s",(unsigned long)node,r.stream,(unsigned long)r.offset,boot);
  else snprintf(out,cap,"[REX] END %lu %c %lu",(unsigned long)node,r.stream,(unsigned long)r.offset);
  return true;
 }
 if(r.operation!='R'||!token(r.stream,r.boot))return false;
 char path[224];n=snprintf(path,sizeof(path),"%s/%s%s",dir,r.boot,ext(r.stream));if(n<0||size_t(n)>=sizeof(path))return false;
 struct stat st{};if(stat(path,&st)!=0||!S_ISREG(st.st_mode)||st.st_size<0||st.st_size>64000000||r.offset>uint32_t(st.st_size))return false;
 FILE* file=fopen(path,"rb");if(!file)return false;
 unsigned char b[Chunk];size_t wanted=uint32_t(st.st_size)-r.offset;if(wanted>Chunk)wanted=Chunk;
 bool ok=fseek(file,long(r.offset),SEEK_SET)==0&&fread(b,1,wanted,file)==wanted&&!ferror(file);
 if(fclose(file)!=0)ok=false;if(!ok)return false;
 char hex[Chunk*2+1];for(size_t i=0;i<wanted;++i){hex[i*2]="0123456789abcdef"[b[i]>>4];hex[i*2+1]="0123456789abcdef"[b[i]&15];}hex[wanted*2]=0;
 n=snprintf(out,cap,"[REX] DATA %lu %c %s %lu %lu %lu %08lx %s",(unsigned long)node,r.stream,r.boot,(unsigned long)r.offset,(unsigned long)st.st_size,(unsigned long)wanted,(unsigned long)crc(b,wanted),wanted?hex:"-");return n>0&&size_t(n)<cap;
}
}
