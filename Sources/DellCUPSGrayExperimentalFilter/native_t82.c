/* SPDX-License-Identifier: MIT
 * Clean-room T.82 diagnostic encoder. This is deliberately a line-for-line
 * translation of app/scripts/clean-room-t82-minimal.mjs' arithmetic path. */
#include "native_t82.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
typedef struct { uint8_t *p; size_t n, cap; } V;
static int put(V *v,uint8_t x){if(v->n==v->cap){size_t c=v->cap?v->cap*2:4096;uint8_t*p=realloc(v->p,c);if(!p)return 0;v->p=p;v->cap=c;}v->p[v->n++]=x;return 1;}
static const uint32_t QE[]={0x5a1d,0x2586,0x1114,0x080b,0x03d8,0x01da,0x00e5,0x006f,0x0036,0x001a,0x000d,0x0006,0x0003,0x0001,0x5a7f,0x3f25,0x2cf2,0x207c,0x17b9,0x1182,0x0cef,0x09a1,0x072f,0x055c,0x0406,0x0303,0x0240,0x01b1,0x0144,0x00f5,0x00b7,0x008a,0x0068,0x004e,0x003b,0x002c,0x5ae1,0x484c,0x3a0d,0x2ef1,0x261f,0x1f33,0x19a8,0x1518,0x1177,0x0e74,0x0bfb,0x09f8,0x0861,0x0706,0x05cd,0x04de,0x040f,0x0363,0x02d4,0x025c,0x01f8,0x01a4,0x0160,0x0125,0x00f6,0x00cb,0x00ab,0x008f,0x5b12,0x4d04,0x412c,0x37d8,0x2fe8,0x293c,0x2379,0x1edf,0x1aa9,0x174e,0x1424,0x119c,0x0f6b,0x0d51,0x0bb6,0x0a40,0x5832,0x4d1c,0x438e,0x3bdd,0x34ee,0x2eae,0x299a,0x2516,0x5570,0x4ca9,0x44d9,0x3e22,0x3824,0x32b4,0x2e17,0x56a8,0x4f46,0x47e5,0x41cf,0x3c3d,0x375e,0x5231,0x4c0f,0x4639,0x415e,0x5627,0x50e7,0x4b85,0x5597,0x504f,0x5a10,0x5522,0x59eb};
static const uint8_t NL[]={1,14,16,18,20,23,25,28,30,33,35,9,10,12,15,36,38,39,40,42,43,45,46,48,49,51,52,54,56,57,59,60,62,63,32,33,37,64,65,67,68,69,70,72,73,74,75,77,78,79,48,50,50,51,52,53,54,55,56,57,58,59,61,61,65,80,81,82,83,84,86,87,87,72,72,74,74,75,77,77,80,88,89,90,91,92,93,86,88,95,96,97,99,99,93,95,101,102,103,104,99,105,106,107,103,105,108,109,110,111,110,112,112};
static const uint8_t NM[]={1,2,3,4,5,6,7,8,9,10,11,12,13,13,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,9,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,32,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,48,81,82,83,84,85,86,87,71,89,90,91,92,93,94,86,96,97,98,99,100,93,102,103,104,99,106,107,103,109,107,111,109,111};
/* Keep the transcription auditable: the JavaScript Set is the same ten states. */
static int sw(unsigned s){return s==0||s==14||s==36||s==64||s==80||s==88||s==95||s==105||s==110||s==112;}
typedef struct {uint32_t a;uint64_t c;int ct,buffer,sc;unsigned x,y,cx;uint8_t st[4096],mps[4096];V*o;} Q;
static int byteout(Q*q){uint64_t t=q->c/0x80000;const char*tr=getenv("DELL_T82_TRACE");if(tr)fprintf(stderr,"BYTEOUT y=%u x=%u cx=%u A=%u C=%llu CT=%d S=%u MPS=%u BUFFER=%d SC=%d out=%zu t=%llu\n",q->y,q->x,q->cx,q->a,(unsigned long long)q->c,q->ct,q->st[q->cx],q->mps[q->cx],q->buffer,q->sc,q->o->n,(unsigned long long)t);if(t>255){if(q->buffer>=0&&!put(q->o,(uint8_t)(q->buffer+1)))return 0;for(int i=0;i<q->sc;i++)if(!put(q->o,0))return 0;q->sc=0;q->buffer=(int)(t&255);}else if(t==255)q->sc++;else{if(q->buffer>=0&&!put(q->o,(uint8_t)q->buffer))return 0;for(int i=0;i<q->sc;i++)if(!put(q->o,255))return 0;q->sc=0;q->buffer=(int)t;}q->c%=0x80000;q->ct=8;return 1;}
static int renorm(Q*q){while(q->a<0x8000){q->a*=2;q->c*=2;if(--q->ct==0&&!byteout(q))return 0;}return 1;}
static int finish(Q*q,size_t start){const char*tr=getenv("DELL_T82_TRACE");if(tr)fprintf(stderr,"FLUSH y=%u x=%u A=%u C=%llu CT=%d BUFFER=%d SC=%d out=%zu start=%zu\n",q->y,q->x,q->a,(unsigned long long)q->c,q->ct,q->buffer,q->sc,q->o->n,start);uint64_t t=((q->a-1+q->c)/0x10000)*0x10000;q->c=t<q->c?t+0x8000:t;q->c<<=q->ct;if(q->c>0x7ffffff){if(q->buffer>=0&&!put(q->o,(uint8_t)(q->buffer+1)))return 0;if(q->c&0x7fff800)for(int i=0;i<q->sc;i++)if(!put(q->o,0))return 0;}else{if(q->buffer>=0&&!put(q->o,(uint8_t)q->buffer))return 0;for(int i=0;i<q->sc;i++)if(!put(q->o,255))return 0;}if(q->c&0x7fff800){if(!put(q->o,(q->c/0x80000)&255))return 0;if(q->c&0x7f800)if(!put(q->o,(q->c/0x800)&255))return 0;}while(q->o->n>start&&q->o->p[q->o->n-1]==0)q->o->n--;return 1;}
int dell_t82_encode_10240(const uint8_t*b,size_t len,unsigned w,unsigned h,uint8_t**out,size_t*olen){
 size_t bpl=(w+7u)/8u;
 if(!b||!out||!olen||!w||!h||w>10240||h>6828||len!=bpl*h)return 0;
 V raw={0},dst={0}; Q q={.a=0x10000,.ct=11,.buffer=-1,.o=&raw};
 size_t starts[54]={0},ends[54]={0}; unsigned stripes=(h+127)/128, stripe=0;
 for(unsigned y=0;y<h;y++){
  if(y&&y%128==0){if(!finish(&q,raw.n))goto bad;ends[stripe]=raw.n;stripe++;starts[stripe]=raw.n;q.a=0x10000;q.c=0;q.ct=11;q.buffer=-1;q.sc=0;memset(q.st,0,sizeof q.st);memset(q.mps,0,sizeof q.mps);}
  for(unsigned x=0;x<w;x++){
   unsigned stripe_y=y/128*128,cx=0;
   for(int d=-3;d<=2;d++){int xx=(int)x+d;unsigned v=(y>stripe_y&&xx>=0&&xx<(int)w)?((b[(size_t)(y-1)*bpl+(unsigned)xx/8]>>(7-(xx&7)))&1):0;cx=(cx<<1)|v;}
   for(int d=-4;d<=-1;d++){int xx=(int)x+d;unsigned v=xx>=0?((b[(size_t)y*bpl+(unsigned)xx/8]>>(7-(xx&7)))&1):0;cx=(cx<<1)|v;}
   q.x=x;q.y=y;q.cx=cx;unsigned s=q.st[cx],pix=(b[(size_t)y*bpl+x/8]>>(7-(x&7)))&1,qe=QE[s];q.a-=qe;
   if(pix==q.mps[cx]){if(q.a<0x8000){if(q.a<qe){q.c+=q.a;q.a=qe;}q.st[cx]=NM[s];if(!renorm(&q))goto bad;}}
   else {if(q.a>=qe){q.c+=q.a;q.a=qe;}if(sw(s))q.mps[cx]^=1;q.st[cx]=NL[s];if(!renorm(&q))goto bad;}
  }
 }
 if(!finish(&q,raw.n))goto bad; ends[stripe]=raw.n;
 uint8_t bih[20]={0,0,1,0,0,0,40,0,0,0,0,0,0,0,0,128,0,0,0,64};bih[4]=w>>24;bih[5]=w>>16;bih[6]=w>>8;bih[7]=w;bih[8]=h>>24;bih[9]=h>>16;bih[10]=h>>8;bih[11]=h;
 for(int i=0;i<20;i++)if(!put(&dst,bih[i]))goto bad;
 for(unsigned j=0;j<stripes;j++){for(size_t i=starts[j];i<ends[j];i++){if(!put(&dst,raw.p[i]))goto bad;if(raw.p[i]==255&&!put(&dst,0))goto bad;}if(!put(&dst,255)||!put(&dst,3))goto bad;}
 free(raw.p);*out=dst.p;*olen=dst.n;return 1;
bad:free(raw.p);free(dst.p);return 0;
}
