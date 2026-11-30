#include "cpu.h"
#include <pthread.h>
#include <stdio.h>
#include <sys/mman.h>
_Thread_local int64_t x87_box[64]; _Thread_local uint32_t x87_box_n, eflags_id;
void guest_abort(CPU*c,uint32_t e,const char*w){} void rt_cpuid(CPU*c){} void rt_rdtsc(CPU*c){} void ret_mismatch(CPU*c,uint32_t e){} void dispatch(CPU*c,uint32_t t){}
#define D 0x20000000u
#define Fl 0x20100000u
enum{N=3000000};
static volatile int stop;
/* data word first, then flag, with the accessors the generated code uses; the reader reads flag, then data */
static void *w(void*p){ for(uint32_t i=1;i<=N;i++){ uint32_t k=(i&255)*256; wr32(D+k,i); __asm__ volatile(""); wr32(Fl,i);} stop=1; return 0; }
int main(){ mmap((void*)MEM_FIXED,(1ull<<32)+0x10000,3,MAP_PRIVATE|MAP_ANON|MAP_NORESERVE,-1,0);
 pthread_t t; long bad=0,seen=0; pthread_create(&t,0,w,0);
 while(!stop){ __asm__ volatile("":::"memory"); uint32_t f=rd32(Fl); __asm__ volatile("":::"memory"); uint32_t d=rd32(D+(f&255)*256); seen++; if(d<f) bad++; }
 pthread_join(t,0); printf("reads %ld, flag seen before its data: %ld\n",seen,bad); }
