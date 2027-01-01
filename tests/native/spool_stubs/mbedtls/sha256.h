#pragma once
#include <stddef.h>
#include <stdint.h>
struct mbedtls_sha256_context {uint32_t state;};
inline void mbedtls_sha256_init(mbedtls_sha256_context *x){x->state=2166136261u;}
inline int mbedtls_sha256_starts(mbedtls_sha256_context *x,int){x->state=2166136261u;return 0;}
inline int mbedtls_sha256_update(mbedtls_sha256_context *x,const uint8_t *p,size_t n){while(n--){x->state^=*p++;x->state*=16777619u;}return 0;}
inline int mbedtls_sha256_finish(mbedtls_sha256_context *x,uint8_t out[32]){
 for(int i=0;i<32;i++)out[i]=uint8_t(x->state>>((i%4)*8));return 0;
}
inline void mbedtls_sha256_free(mbedtls_sha256_context *){}
