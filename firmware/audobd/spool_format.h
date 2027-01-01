#pragma once
#include <stddef.h>
#include <stdint.h>

// Stored payload is an exact concatenation of stream protocol 2 frames.
// This scanner establishes the last complete frame after an interrupted write.
inline uint8_t spoolFrameSize(const uint8_t *header,size_t available) {
  if(available<24 || header[0]!=0xa5 || header[1]!=2 ||
     header[2]<1 || header[2]>6 || header[3]!=0)return 0;
  return uint8_t(24+6*header[2]);
}
inline size_t spoolCompletePrefix(const uint8_t *bytes,size_t length) {
  size_t at=0;
  while(length-at>=24) {
    const uint8_t n=spoolFrameSize(bytes+at,length-at);
    if(!n || length-at<n)break;
    at+=n;
  }
  return at;
}
inline bool spoolHex(char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}
inline bool spoolIdValid(const char *id){
  if(!id)return false;
  for(int i=0;i<12;i++){
    if(!id[i])return false;
    if(i==8){if(id[i]!='-')return false;}
    else if(!spoolHex(id[i]))return false;
  }
  return id[12]==0;
}
