// clot.c: the thin crust under Blood. A tiny libc (what the Blood runtime asks for)
// plus hw_* hooks (what kernel.blood asks for). All policy lives in Blood.
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#define KBASE 0x600000000000ull   // physical address p is visible at KBASE+p
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline u64 rdtsc(void){ u32 a,d; __asm__ volatile("rdtsc":"=a"(a),"=d"(d)); return (u64)d<<32|a; }
static inline void wrmsr(u32 m,u64 v){ __asm__ volatile("wrmsr"::"c"(m),"a"((u32)v),"d"((u32)(v>>32))); }
static inline void cpuid(u32 l,u32*r){ __asm__ volatile("cpuid":"=a"(r[0]),"=b"(r[1]),"=c"(r[2]),"=d"(r[3]):"a"(l),"c"(0)); }

extern volatile u64 ticks;
extern u64 pml4[], pdpt[], fault_table[];
extern u8 _end[], __tdata_start[], __tdata_end[], __tls_size[], font_psf[], stack_top[];
extern void isr_timer(void), isr_ignore(void), isr_ignore2(void);
extern void (*__init_start[])(void), (*__init_end[])(void);
extern void kmain(void);
extern u64 kernel_fs; extern u64 enter_user(u64*); extern void syscall_entry(void);
static u64 img,img_len,can_run,fp_states,cmdline; static char cmdbuf[4096];   // fp_states: which FP state the CPU saves (x87, SSE, AVX)
extern const char *kblood_last_trap_msg(void);

_Thread_local _Alignas(64) char tls_pad[64] = {1};   // pins the TLS segment to 64-byte alignment
_Thread_local int errno_;
int *__errno_location(void){ return &errno_; }

// ---- memory and strings ----
void *memcpy(void *d,const void *s,size_t n){ void*r=d; __asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory"); return r; }
void *memset(void *d,int c,size_t n){ void*r=d; __asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory"); return r; }
void *memmove(void *d,const void *s,size_t n){ u8*a=d; const u8*b=s;
  if(a<=b||a>=b+n) return memcpy(d,s,n);
  while(n>=8) { n-=8; u64 w; __builtin_memcpy(&w,b+n,8); __builtin_memcpy(a+n,&w,8); __asm__ volatile("":::"memory"); }   // from the end, eight bytes at a time
  while(n--) { a[n]=b[n]; __asm__ volatile("":::"memory"); } return d; }
int memcmp(const void*a,const void*b,size_t n){ const u8*x=a,*y=b; for(;n--;x++,y++) if(*x!=*y) return *x-*y; return 0; }
int bcmp(const void*a,const void*b,size_t n){ return memcmp(a,b,n); }
void *memchr(const void*s,int c,size_t n){ const u8*p=s; for(;n--;p++) if(*p==(u8)c) return (void*)p; return 0; }
size_t strlen(const char*s){ size_t n=0; while(s[n]) { n++; __asm__ volatile(""); } return n; }

// ---- serial + kernel log (what the runtime prints when it traps) ----
static int have_serial; static char klog[2048]; static u64 klog_len;
// Serial output waits in a ring and goes out whenever the line can take it, so a terminal that has stopped
// reading holds up only whoever is writing to it, not the whole kernel.
static u8 ser_ring[65536]; static u32 ser_head, ser_tail;
static int vcon_on; static void vcon_out(void); static void vcon_take(void);
u64 hw_ser_room(void){ return 65535 - ((ser_head - ser_tail) & 0xFFFF); }
void hw_ser_drain(void){
  if(vcon_on){ vcon_out(); return; }
  if(!have_serial){ ser_tail=ser_head; return; }
  while(ser_tail!=ser_head && (inb(0x3FD)&0x20)){ for(int i=0;i<16 && ser_tail!=ser_head;i++){ outb(0x3F8,ser_ring[ser_tail&0xFFFF]); ser_tail++; } } }
u64 hw_ser_put(u64 b){ if(!have_serial&&!vcon_on) return 1; if(hw_ser_room()==0){ hw_ser_drain(); if(hw_ser_room()==0) return 0; }
  ser_ring[ser_head&0xFFFF]=(u8)b; ser_head++;
  // The virtio console is told once per buffer, not per byte: each telling leaves the machine. What is short of a
  // buffer goes out at the next hw_ser_drain, which every round of the scheduler and of the prompt does.
  if(!vcon_on || ((ser_head-ser_tail)&0xFFFF)>=2048) hw_ser_drain();
  return 1; }
// The trap path: what is waiting goes first if it can, then this byte, with a bounded wait.
static void ser(u8 c){ if(!have_serial) return; hw_ser_drain(); for(int i=0;i<100000&&!(inb(0x3FD)&0x20);i++); outb(0x3F8,c); }
static void sputs(const char*s){ while(*s) ser(*s++); }
static void shex(u64 v){ for(int i=60;i>=0;i-=4) ser("0123456789abcdef"[v>>i&15]); }
long write(int fd,const void*b,size_t n){ const char*p=b; (void)fd;
  for(size_t i=0;i<n;i++){ ser(p[i]); if(klog_len<sizeof klog) klog[klog_len++]=p[i]; } return n; }
static int vsn(char*o,size_t cap,const char*f,va_list ap){ size_t n=0;
#define P(c) do{ char c_=(c); if(n+1<cap) o[n]=c_; n++; }while(0)
  for(;*f;f++){ if(*f!='%'){ P(*f); continue; } f++;
    int zero=0,w=0,prec=-1,l=0; while(*f=='-'||*f=='0'||*f=='+'||*f==' '||*f=='#'){ if(*f=='0') zero=1; f++; }
    if(*f=='*'){ w=va_arg(ap,int); f++; } while(*f>='0'&&*f<='9') w=w*10+*f++-'0';
    if(*f=='.'){ f++; prec=0; if(*f=='*'){ prec=va_arg(ap,int); f++; } else while(*f>='0'&&*f<='9') prec=prec*10+*f++-'0'; }
    while(*f=='l'||*f=='z'||*f=='j'||*f=='h'){ if(*f!='h') l=1; f++; }
    if(*f=='s'){ const char*s=va_arg(ap,char*); if(!s) s="(null)"; for(int i=0;(prec<0||i<prec)&&s[i];i++) P(s[i]); }
    else if(*f=='c') P(va_arg(ap,int)); else if(*f=='%') P('%');
    else { u64 v; int neg=0,base=10; char t[24]; int k=0;
      if(*f=='d'||*f=='i'){ int64_t x=l?va_arg(ap,long):va_arg(ap,int); neg=x<0; v=neg?-(u64)x:(u64)x; }
      else { v=(l||*f=='p')?va_arg(ap,unsigned long):va_arg(ap,unsigned); if(*f!='u') base=16; }
      do t[k++]="0123456789abcdef"[v%base]; while(v/=base);
      if(neg) t[k++]='-'; for(int i=k;i<w;i++) P(zero?'0':' '); while(k) P(t[--k]); } }
  if(cap) o[n<cap?n:cap-1]=0; return n; }
int snprintf(char*o,size_t c,const char*f,...){ va_list a; va_start(a,f); int n=vsn(o,c,f,a); va_end(a); return n; }
static int vp(const char*f,va_list a){ char b[512]; int n=vsn(b,512,f,a); write(1,b,n<511?n:511); return n; }
int printf(const char*f,...){ va_list a; va_start(a,f); int n=vp(f,a); va_end(a); return n; }
int dprintf(int d,const char*f,...){ (void)d; va_list a; va_start(a,f); int n=vp(f,a); va_end(a); return n; }
int putchar(int c){ char b=c; write(1,&b,1); return c; }
int puts(const char*s){ write(1,s,strlen(s)); putchar('\n'); return 0; }
int fflush(void*f){ (void)f; return 0; }

// ---- heap: first fit, coalescing, 64-byte granules. Header sits just below the payload. ----
typedef struct blk { u64 size; struct blk*next; u64 used, pad[5]; } blk;   // 64 bytes
static blk *heap; static u64 heap_total, heap_used;
// `low[k]`: no free block of 2^k bytes or more lies before it, so a search starts there and not at the first of tens of
// thousands of names in use. Free neighbours that only together are big enough are found by a second look, from the start.
static blk *low[64]; static u64 heap_size, heap_mine;
static int cls(u64 n){ return 63-__builtin_clzll(n|1); }
static void lower(blk*b){ for(int k=0;k<=cls(b->size);k++) if(b<low[k]) low[k]=b; }
static void join(blk*b){ blk*x=b->next; b->size+=64+x->size; b->next=x->next; for(int k=0;k<64;k++) if(low[k]==x) low[k]=b; }
static void heap_init(u64 a,u64 e){ a=(a+63)&~63ull; e&=~63ull; heap=(blk*)a; heap->size=e-a-64; heap->next=0; heap->used=0; heap_total=heap_size=heap->size; for(int k=0;k<64;k++) low[k]=heap; }
static void cut(blk*b,u64 n){ if(b->size>=n+128){ blk*r=(blk*)((u8*)(b+1)+n); r->size=b->size-n-64; r->next=b->next; r->used=0; b->size=n; b->next=r; } }
int posix_memalign(void**out,size_t al,size_t n){ if(al<64) al=64; if(n>(1ull<<40)) return 12; n=n?(n+63)&~63ull:64;
  int k=cls(n);
  for(int again=0;again<2;again++) for(blk*b=again?heap:low[k],*first=0;b;b=b->next) if(!b->used){
    if(b->next&&!b->next->used){ while(b->next&&!b->next->used) join(b); lower(b); }
    if(!first&&!again&&cls(b->size)>=k) first=low[k]=b;
    u64 p=(u64)(b+1), q=(p+al-1)&~(al-1); if(q!=p&&q-p<128) q+=al;
    if(q-p+n>b->size) continue;
    if(q!=p){ cut(b,q-p-64); b=b->next; }
    cut(b,n); b->used=1; heap_used+=b->size; heap_mine+=b->size+64; *out=b+1; return 0; }
  return 12; }
void *malloc(size_t n){ void*p; if(posix_memalign(&p,64,n)){ errno_=12; return 0; } return p; }
void free(void*p){ if(p){ blk*b=(blk*)p-1; heap_used-=b->size; heap_mine-=b->size+64; b->used=0; lower(b); } }
void *calloc(size_t a,size_t b){ size_t n; if(__builtin_mul_overflow(a,b,&n)) return 0; void*p=malloc(n); if(p) memset(p,0,n); return p; }
void *realloc(void*p,size_t n){ if(!p) return malloc(n); blk*b=(blk*)p-1; if(b->size>=n) return p;
  void*q=malloc(n); if(q){ memcpy(q,p,b->size); free(p); } return q; }
// Pages: Blood's slab allocator maps big spans and trims the ends, so munmap must honor partial ranges.
static u64 pg_base,pg_n,pg_hint; static u8 *pg_map; static u16 *pg_refs;   // pg_refs: per page, how many address spaces hold it besides one (docs/fork.md)
static void pages_init(u64 a,u64 e){ pg_map=(u8*)((a+4095)&~4095ull); u64 n=(e-(u64)pg_map)/4097; pg_base=((u64)pg_map+n+4095)&~4095ull; pg_n=(e-pg_base)/4096; memset(pg_map,0,pg_n); }
// tag 1: the kernel's own pages and program memory. tag 2: file data, all freed at once after a kernel trap.
static void *pages(u64 k,u8 tag){ if(!k||k>pg_n) return 0;
  for(int pass=0;pass<2;pass++) for(u64 i=pass?0:pg_hint,run=0;i<pg_n;i++){ run=pg_map[i]?0:run+1;
    if(run==k){ u64 s=i+1-k; memset(pg_map+s,tag,k); pg_hint=i+1; heap_used+=k*4096; void*q=(void*)(pg_base+s*4096); memset(q,0,k*4096); return q; } }
  return 0; }
void hw_outl(u16 p,u32 v); u32 hw_inl(u16 p);
// ---- Starting afresh after a trap ----
// Nothing the trapped kernel had on its heap is needed by the next one, and after running out of memory there is no room
// to start beside it. So just before the first start a picture is taken of everything Blood and its runtime can have
// written: the runtime's own variables, the heap as far as it is in use (the thread block is in there), and which pages
// are taken. After a trap all of it is put back. What this file keeps for itself (the clock, the serial line, the
// console, the log of the trap) is not in the picture and carries on.
extern u8 __rt_data[], __rt_data_end[], __rt_bss[], __rt_bss_end[];
static u8 *snap_heap, *snap_map, *snap_rt, *snap_pg; static blk *snap_tail; static u64 snap_len, snap_end, snap_used, snap_mine, snap_pgs;
static void snap_take(void){
  blk*t=heap; while(t->next) t=t->next; if(t->used) return;   // the heap always ends in free room this early
  snap_tail=t; snap_len=(u64)t-(u64)heap; snap_end=(u64)(t+1)+t->size;
  u64 d=__rt_data_end-__rt_data, b=__rt_bss_end-__rt_bss;
  for(u64 i=0;i<pg_n;i++) if(pg_map[i]) snap_pgs++;
  snap_heap=pages((snap_len+4095)/4096+1,3); snap_rt=pages((d+b+4095)/4096+1,3); snap_map=pages((pg_n+4095)/4096+1,3); snap_pg=pages(snap_pgs+1,3);
  if(!snap_heap||!snap_rt||!snap_map||!snap_pg){ snap_heap=0; return; }
  memcpy(snap_heap,heap,snap_len); memcpy(snap_rt,__rt_data,d); memcpy(snap_rt+d,__rt_bss,b);
  for(u64 i=0,k=0;i<pg_n&&k<snap_pgs;i++) if(pg_map[i]&&pg_map[i]!=3) memcpy(snap_pg+4096*k++,(void*)(pg_base+i*4096),4096);
  memcpy(snap_map,pg_map,pg_n); snap_used=heap_used; snap_mine=heap_mine; }
// The network card and the keep drive still know pages of the old kernel, and a packet arriving now would be written into
// memory that is free again. So they are switched off first; the new kernel sets them up. Not the console (1003).
static void dma_off(void){
  for(u32 dev=0;dev<32;dev++){ hw_outl(0xCF8,0x80000000|dev<<11); u32 id=hw_inl(0xCFC); if(id!=0x10001AF4&&id!=0x10011AF4) continue;
    hw_outl(0xCF8,0x80000000|dev<<11|0x10); u32 bar=hw_inl(0xCFC); if(bar&1) outb((bar&0xFFFC)+0x12,0); } }
static void snap_back(void){
  if(!snap_heap) return;
  dma_off();
  u64 fl; __asm__ volatile("pushfq; pop %0; cli":"=r"(fl));
  // No program is left: its half of the address space goes first, its pages with everything else below.
  for(int i=0;i<192;i++) pml4[i]=0;
  __asm__ volatile("mov %%cr3,%%rax; mov %%rax,%%cr3":::"rax");
  u64 d=__rt_data_end-__rt_data, b=__rt_bss_end-__rt_bss;
  memcpy(heap,snap_heap,snap_len); snap_tail->size=snap_end-(u64)(snap_tail+1); snap_tail->next=0; snap_tail->used=0;
  for(int k=0;k<64;k++) low[k]=heap;
  memcpy(__rt_data,snap_rt,d); memcpy(__rt_bss,snap_rt+d,b);
  memcpy(pg_map,snap_map,pg_n); pg_hint=0; memset(pg_refs,0,pg_n*2);
  for(u64 i=0,k=0;i<pg_n&&k<snap_pgs;i++) if(pg_map[i]&&pg_map[i]!=3) memcpy((void*)(pg_base+i*4096),snap_pg+4096*k++,4096);
  heap_used=snap_used; heap_mine=snap_mine;
  if(fl&0x200) __asm__ volatile("sti"); }
void *mmap(void*a,size_t n,int p,int f,int d,long o){ (void)a;(void)p;(void)o; void*q=0;
  if((f&0x20)&&d<0&&!(f&0x10)) q=pages((n+4095)/4096,1);
  if(!q){ errno_=12; return (void*)-1; } return q; }
int munmap(void*p,size_t n){ u64 a=(u64)p; if(a<pg_base) return 0; for(u64 i=(a-pg_base)/4096,k=(n+4095)/4096;k--&&i<pg_n;i++) if(pg_map[i]){ pg_map[i]=0; heap_used-=4096; if(i<pg_hint) pg_hint=i; } return 0; }
int mprotect(void*p,size_t n,int f){ (void)p;(void)n;(void)f; return 0; }
int madvise(void*p,size_t n,int f){ if(f==4) memset(p,0,n); return 0; }

// ---- things an OS would do, for a program that IS the OS ----
char **environ=(char*[]){0};
static int nosys(void){ errno_=38; return -1; }
int open(const char*p,int f,...){ (void)p;(void)f; return nosys(); }
int close(int d){ (void)d; return 0; }
long read(int d,void*b,size_t n){ (void)d;(void)b;(void)n; return nosys(); }
int fstat(int d,void*s){ (void)d;(void)s; return nosys(); }
int fcntl(int d,int c,...){ (void)d;(void)c; return nosys(); }
long syscall(long n,...){ return n==202?0:n==186?1:nosys(); }     // futex, gettid
int uname(void*u){ memset(u,0,390); memcpy(u,"Linux",6); memcpy((char*)u+260,"x86_64",7); return 0; }   // Blood 0.0.30 asks for the machine (the fifth of six 65-letter names)
int getpid(void){ return 1; } int getppid(void){ return 0; } int getpagesize(void){ return 4096; }
unsigned long getauxval(unsigned long t){ return t==6?4096:0; }
long sysconf(int n){ return n==30?4096:1; }
int sched_yield(void){ return 0; }
int sigprocmask(int h,const void*s,void*o){ (void)h;(void)s; if(o) memset(o,0,128); return 0; }
int sigaction(int n,const void*a,void*o){ (void)n;(void)a; if(o) memset(o,0,152); return 0; }
int atexit(void(*f)(void)){ (void)f; return 0; }
int pthread_atfork(void*a,void*b,void*c){ (void)a;(void)b;(void)c; return 0; }
unsigned long pthread_self(void){ return 1; }
int pthread_key_create(unsigned*k,void(*d)(void*)){ static unsigned n; (void)d; *k=n++; return 0; }
int pthread_setspecific(unsigned k,const void*v){ (void)k;(void)v; return 0; }
void *dlsym(void*h,const char*n){ (void)h;(void)n; return 0; }
char *dlerror(void){ return "no dynamic linker down here"; }
static u64 tsc_hz=1000000000, tsc0; static int have_timer;
static u64 now_ns(void){ u64 d=rdtsc()-tsc0; return d/tsc_hz*1000000000u+d%tsc_hz*1000000000u/tsc_hz; }
int clock_gettime(int c,long*t){ (void)c; u64 n=now_ns(); t[0]=n/1000000000; t[1]=n%1000000000; return 0; }
int nanosleep(const long*t,long*r){ (void)r; u64 e=now_ns()+t[0]*1000000000ull+t[1]; while(now_ns()<e) __asm__ volatile("pause"); return 0; }
static void die(const char*s){ sputs(s); for(;;) __asm__ volatile("cli;hlt"); }
int raise(int s){ (void)s; die("\n[clot] raise()\n"); return 0; }
void _exit(int c){ (void)c; die("\n[clot] _exit()\n"); __builtin_unreachable(); }
void abort(void){ _exit(6); }

// ---- interrupts ----
static struct { u16 lo,sel; u8 ist,type; u16 mid; u32 hi,z; } __attribute__((packed)) idt[256];
static void gate(int n,u64 a,int ist){ idt[n].lo=a; idt[n].sel=8; idt[n].ist=ist; idt[n].type=0x8E; idt[n].mid=a>>16; idt[n].hi=a>>32; }
static u64 fb,fb_pitch,fb_w,fb_h,fb_type,fb_rgb;
void cpu_fault(u64 vec,u64 err,u64 rip,u64 cr2){
  sputs("\n[clot] CPU FAULT vec="); shex(vec); sputs(" err="); shex(err); sputs(" rip="); shex(rip); sputs(" cr2="); shex(cr2); ser('\n');
  if(fb_type==1) for(u64 y=0;y<fb_h;y++) for(u64 x=0;x<fb_w;x++) ((u32*)(fb+y*fb_pitch))[x]=0x550000u;
  else for(int i=0;i<2000;i++) ((u16*)(KBASE+0xB8000))[i]=0x4F20;
}
static void irq_init(void){
  for(int i=0;i<32;i++) gate(i,fault_table[i],2);
  for(int i=32;i<256;i++) gate(i,(u64)(i>=40&&i<48?isr_ignore2:isr_ignore),1);
  gate(32,(u64)isr_timer,1);
  struct { u16 l; u64 b; } __attribute__((packed)) r={sizeof idt-1,(u64)idt}; __asm__ volatile("lidt %0"::"m"(r));
  outb(0x20,0x11); outb(0xA0,0x11); outb(0x21,32); outb(0xA1,40); outb(0x21,4); outb(0xA1,2); outb(0x21,1); outb(0xA1,1);
  outb(0x21,0xFE); outb(0xA1,0xFF);                    // timer only; the keyboard is polled
  outb(0x43,0x34); outb(0x40,1193&255); outb(0x40,1193>>8);     // PIT at 1000 Hz
  __asm__ volatile("sti");
  // Measure the TSC against the PIT. Some new laptops gate the PIT off; then guess and never hlt.
  u64 t=ticks,g=rdtsc(); while(ticks==t&&rdtsc()-g<1000000000ull) __asm__ volatile("pause");
  if(ticks!=t){ have_timer=1; t=ticks; g=rdtsc(); while(ticks-t<100) __asm__ volatile("pause"); tsc_hz=(rdtsc()-g)*1193182/119300; }
  else { u32 r2[4]; cpuid(0,r2); if(r2[0]>=0x16){ cpuid(0x16,r2); if(r2[0]) tsc_hz=(u64)(r2[0]&0xFFFF)*1000000; } else tsc_hz=2000000000; }
  tsc0=rdtsc();
}

// ---- hooks for kernel.blood ----
static u64 restarts, soon; static char brand[49];   // soon: traps in a row that came within a minute of the kernel's start
void hw_outb(u16 p,u8 v){ outb(p,v); }
u8 hw_inb(u16 p){ return inb(p); }
void hw_outw(u16 p,u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
void hw_outl(u16 p,u32 v){ __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
u16 hw_inw(u16 p){ u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
u32 hw_inl(u16 p){ u32 v; __asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p)); return v; }

// ---- A virtio console, for output: whole buffers at a time instead of the serial port's single bytes.
// Legacy virtio over port I/O, polled. If the device is not there, or looks wrong, everything stays on the
// serial port. The trap path always uses serial.
//
// QEMU has two kinds of port on this device, and they treat a slow reader differently (hw/char/virtio-console.c,
// flush_buf): a `virtconsole` port says "done" and throws away what the reader could not take; a `virtserialport`
// keeps the buffer, remembers how far it got, and hands it back only when all of it is out. The second kind
// needs the multiport feature and its two control queues, and the port has to be announced ready and open.
// So: with multiport and a port 1 that is not a console, that port is used and nothing is lost; otherwise
// port 0, as before.
#define VQ_MAX 128
// The device reads these rings on its own: the compiler must not move a write past the one that announces it.
#define VBAR __asm__ volatile("":::"memory")
// Device queues: 0,1 port 0 in and out; 2,3 control in and out; 4,5 port 1 in and out.
static u16 vio, vqn[6], vseen[6]; static int vrxq, vtxq=1, vcon_keeps;
static u8 vring[6][3*4096] __attribute__((aligned(4096)));
static u8 vrx[8][256], vtx[8][2048], vtx_free[8], vcrx[8][16], vctx[8];
static u8 vin[1024]; static u32 vin_h, vin_t;
static u64 vphys(void*p){ return (u64)p-KBASE; }
static u8* vavail(int q){ return vring[q]+16*vqn[q]; }
static u8* vused(int q){ return vring[q]+4096; }
static void vdesc(int q,int i,void*buf,u32 len,u16 flags){ u8*d=vring[q]+i*16; *(u64*)d=vphys(buf); *(u32*)(d+8)=len; *(u16*)(d+12)=flags; *(u16*)(d+14)=0; }
static void vpost(int q,u16 id){ u8*a=vavail(q); u16 idx=*(u16*)(a+2); *(u16*)(a+4+(idx%vqn[q])*2)=id; VBAR; *(volatile u16*)(a+2)=idx+1; VBAR; }
// One control message to the device: which port, what about it, a value. Waits until it is taken, by the clock:
// with KVM a million rounds are under a millisecond, and a busy host answers later than that. Says if it was.
static int vctl(u32 port,u16 event,u16 value){
  *(u32*)vctx=port; *(u16*)(vctx+4)=event; *(u16*)(vctx+6)=value; vdesc(3,0,vctx,8,0); vpost(3,0); hw_outw(vio+0x10,3);
  u8*u=vused(3); u64 end=now_ns()+2000000000ull; while(vseen[3]==*(volatile u16*)(u+2)) if(now_ns()>end) return 0;
  VBAR; vseen[3]=*(volatile u16*)(u+2); return 1; }
// Control messages from the device: which ports exist (event 1), which are consoles (event 4).
static void vctl_read(u32*added,u32*consoles){ u8*u=vused(2); int any=0;
  while(vseen[2]!=*(volatile u16*)(u+2)){ VBAR; u8*e=u+4+(vseen[2]%vqn[2])*8; u32 id=*(u32*)e,len=*(u32*)(e+4);
    if(id<8){ if(len>=8){ u32 port=*(u32*)vcrx[id]; u16 ev=*(u16*)(vcrx[id]+4); if(port<32){ if(ev==1) *added|=1u<<port; if(ev==4) *consoles|=1u<<port; } }
      vdesc(2,id,vcrx[id],16,2); vpost(2,id); any=1; }
    vseen[2]++; }
  if(any) hw_outw(vio+0x10,2); }
static void vcon_init(void){
  for(u32 dev=0;dev<32;dev++){
    hw_outl(0xCF8,0x80000000|dev<<11); if(hw_inl(0xCFC)!=0x10031AF4) continue;
    hw_outl(0xCF8,0x80000000|dev<<11|0x10); u32 bar=hw_inl(0xCFC); if(!(bar&1)) continue;
    hw_outl(0xCF8,0x80000000|dev<<11|4); hw_outw(0xCFC,hw_inw(0xCFC)|0x405);
    vio=bar&0xFFFC; outb(vio+0x12,0); outb(vio+0x12,3);
    u32 multi=hw_inl(vio)&2; hw_outl(vio+4,multi);
    int nq=multi?6:2;
    for(int q=0;q<nq;q++){ hw_outw(vio+0xE,q); u16 n=hw_inw(vio+0xC);
      // Port 1's queues are missing when the device has one port only: then port 0 it is.
      if(q>=4 && (n<16||n>VQ_MAX)){ nq=4; break; }
      if(n<16||n>VQ_MAX){ outb(vio+0x12,0); return; }
      vqn[q]=n; for(u32 i=0;i<sizeof vring[q];i++) vring[q][i]=0; *(u16*)vavail(q)=1; vseen[q]=0; hw_outl(vio+8,(u32)(vphys(vring[q])>>12)); }
    outb(vio+0x12,7);
    vrxq=0; vtxq=1; vcon_keeps=0;
    if(multi){
      for(int i=0;i<8;i++){ vdesc(2,i,vcrx[i],16,2); vpost(2,i); } hw_outw(vio+0x10,2);
      u32 added=0,consoles=0;
      if(!vctl(0,0,1)){ outb(vio+0x12,0); return; }
      vctl_read(&added,&consoles);                       // we are ready: the device names its ports
      if(nq==6 && (added&2)){ vctl(1,3,1); vctl_read(&added,&consoles); } // port 1 is ready: the device says if it is a console
      if(nq==6 && (added&2) && !(consoles&2)){ vrxq=4; vtxq=5; vcon_keeps=1; vctl(1,6,1); }
      else if(!(added&1)){ outb(vio+0x12,0); return; }   // no port we know: serial
      else { vctl(0,3,1); vctl_read(&added,&consoles); vctl(0,6,1); }
    }
    for(int i=0;i<8;i++){ vdesc(vrxq,i,vrx[i],256,2); vpost(vrxq,i); vtx_free[i]=1; }
    hw_outw(vio+0x10,vrxq); vcon_on=1; return; } }
// Typing that arrived: into a small ring, and the buffers go back to the device. With no room for a whole buffer
// it stays with the device, and QEMU holds the rest of a long paste back, as the serial port does.
static void vcon_take(void){ u8*u=vused(vrxq); int any=0;
  while(vseen[vrxq]!=*(volatile u16*)(u+2) && ((vin_h-vin_t)&1023)<=1023-256){ VBAR; u8*e=u+4+(vseen[vrxq]%vqn[vrxq])*8; u32 id=*(u32*)e,len=*(u32*)(e+4);
    if(id<8){ if(len>256) len=256; for(u32 i=0;i<len;i++) if(((vin_h-vin_t)&1023)<1023){ vin[vin_h&1023]=vrx[id][i]; vin_h++; } vdesc(vrxq,id,vrx[id],256,2); vpost(vrxq,id); any=1; }
    vseen[vrxq]++; }
  if(any) hw_outw(vio+0x10,vrxq); }
// Output: whatever waits in the ring, as many buffers as the device has given back. A port that keeps its
// buffers until the reader has them gives none back while the reader is slow: then the ring fills, and
// programs writing to the console wait.
static void vcon_out(void){ u8*u=vused(vtxq);
  while(vseen[vtxq]!=*(volatile u16*)(u+2)){ VBAR; u32 id=*(u32*)(u+4+(vseen[vtxq]%vqn[vtxq])*8); if(id<8) vtx_free[id]=1; vseen[vtxq]++; }
  int any=0;
  while(ser_tail!=ser_head){ int f=-1; for(int i=0;i<8;i++) if(vtx_free[i]){ f=i; break; } if(f<0) break;
    u32 n=(ser_head-ser_tail)&0xFFFF; if(n>2048) n=2048; for(u32 i=0;i<n;i++) vtx[f][i]=ser_ring[(ser_tail+i)&0xFFFF];
    ser_tail+=n; vtx_free[f]=0; vdesc(vtxq,f,vtx[f],n,0); vpost(vtxq,f); any=1; }
  if(any) hw_outw(vio+0x10,vtxq); }
// One typed byte from either console, or all ones if there is none.
u64 hw_ser_get(void){
  if(vcon_on){ vcon_take(); if(vin_h!=vin_t){ u8 b=vin[vin_t&1023]; vin_t++; return b; } }
  if(have_serial&&(inb(0x3FD)&1)) return inb(0x3F8);
  return ~0ull; }
void hw_idle(void){ if(have_timer) __asm__ volatile("sti;hlt"); else __asm__ volatile("pause"); }
void hw_halt(void){ outb(0x604,0); __asm__ volatile("outw %0,%1"::"a"((u16)0x2000),"Nd"((u16)0x604)); for(;;) __asm__ volatile("cli;hlt"); }
void hw_reboot(void){ for(int i=0;i<100000&&(inb(0x64)&2);i++); outb(0x64,0xFE); outb(0xCF9,2); outb(0xCF9,6);
  struct { u16 l; u64 b; } __attribute__((packed)) z={0,0}; __asm__ volatile("lidt %0; int3"::"m"(z)); }
void hw_fault(void){ __asm__ volatile("ud2"); }
u64 hw_info(u32 k){ switch(k){
  case 0: return fb; case 1: return fb_pitch; case 2: return fb_w; case 3: return fb_h; case 4: return fb_type;
  case 5: return (u64)font_psf; case 6: return heap_total; case 7: return heap_used; case 8: return restarts;
  case 9: return (u64)klog; case 10: return klog_len; case 11: return (u64)brand; case 12: return now_ns()/1000000;
  case 13: return tsc_hz; case 14: return have_serial||vcon_on; case 15: return fb_rgb; case 16: klog_len=0; return 0;
  case 17: return img; case 18: return img_len; case 19: return (u64)pml4; case 20: return can_run; case 21: return fp_states; case 22: return cmdline; case 23: return vcon_on?1+vcon_keeps:0; case 24: return heap_size; case 25: return heap_mine; case 26: return now_ns()/1000; case 27: return soon; }
  return 0; }

static void map_high(u64 a){ a+=KBASE; static u64 pd[512] __attribute__((aligned(4096))), pt3[512] __attribute__((aligned(4096)));
  u64 i4=a>>39&511,i3=a>>30&511,*p3=i4!=192?pt3:pdpt; a-=KBASE; static u64 pd2[512] __attribute__((aligned(4096)));
  if(i4!=192) pml4[i4]=((u64)pt3-KBASE)|3;
  for(u64 i=0;i<512;i++){ pd[i]=((a&~0x3FFFFFFFull)+(i<<21))|0x83; pd2[i]=((a&~0x3FFFFFFFull)+0x40000000+(i<<21))|0x83; }
  p3[i3]=((u64)pd-KBASE)|3; if(i3<511) p3[i3+1]=((u64)pd2-KBASE)|3; __asm__ volatile("mov %%cr3,%%rax; mov %%rax,%%cr3":::"rax"); }

// ---- running Linux programs ----
static void user_init(void){ u32 r[4]; cpuid(1,r); pml4[0]=0;
  __asm__ volatile("mov %%cr3,%%rax; mov %%rax,%%cr3":::"rax");
  if(!(r[2]>>26&1)) return;                                   // no XSAVE: shell only
  __asm__ volatile("mov %%cr4,%%rax; or $0x40000,%%rax; mov %%rax,%%cr4":::"rax");
  u32 m=(r[2]>>28&1)?7:3; __asm__ volatile("xsetbv"::"c"(0),"a"(m),"d"(0)); fp_states=m;
  wrmsr(0xC0000081,(u64)8<<32); wrmsr(0xC0000082,(u64)syscall_entry); wrmsr(0xC0000084,0x44700); can_run=1; }
u64 hw_enter(u64 ctx){ return enter_user((u64*)ctx); }
u64 hw_pages(u64 n){ void*p=mmap(0,n*4096,3,0x22,-1,0); return p==(void*)-1?0:(u64)p; }
void hw_free(u64 p,u64 n){ munmap((void*)p,n*4096); }
// A page shared after fork: one more holder; how many besides one; one holder less, and the page freed with its last.
void hw_page_share(u64 p){ if(p>=pg_base&&(p-pg_base)/4096<pg_n&&pg_refs[(p-pg_base)/4096]<65535) pg_refs[(p-pg_base)/4096]++; }
u64 hw_page_users(u64 p){ return p>=pg_base&&(p-pg_base)/4096<pg_n?pg_refs[(p-pg_base)/4096]:0; }
void hw_page_drop(u64 p){ if(p<pg_base||(p-pg_base)/4096>=pg_n) return; u64 i=(p-pg_base)/4096; if(pg_refs[i]) pg_refs[i]--; else munmap((void*)p,4096); }
u64 hw_file_pages(u64 n){ return (u64)pages(n,2); }
// Makes a file's run of pages longer where it lies, if the pages after it are free. 1 if it did.
u64 hw_file_extend(u64 p,u64 have,u64 want){ if(p<pg_base||want<=have) return 0; u64 i=(p-pg_base)/4096; if(i+want>pg_n) return 0;
  for(u64 j=i+have;j<i+want;j++) if(pg_map[j]) return 0;
  memset(pg_map+i+have,2,want-have); heap_used+=(want-have)*4096; memset((void*)(p+have*4096),0,(want-have)*4096); return 1; }
void hw_reset_files(void){ for(u64 i=0;i<pg_n;i++) if(pg_map[i]==2){ pg_map[i]=0; heap_used-=4096; } pg_hint=0; }
// A checksum for the keep drive: fast, and chained through h so a file can be summed in pieces of whole words.
u64 hw_sum(u64 a,u64 n,u64 h){ u64*p=(u64*)a; for(u64 i=0;i<n/8;i++){ h=(h^p[i])*0x100000001B3ull; h^=h>>29; }
  u8*q=(u8*)a+(n&~7ull); for(u64 i=0;i<(n&7);i++) h=(h^q[i])*0x100000001B3ull; return h^(h>>32)^n; }
void hw_copy(u64 d,u64 s,u64 n){ memmove((void*)d,(void*)s,n); }
void hw_zero(u64 d,u64 n){ memset((void*)d,0,n); }
void hw_flush(u64 a){ if(a) __asm__ volatile("invlpg (%0)"::"r"(a)); else __asm__ volatile("mov %%cr3,%%rax; mov %%rax,%%cr3":::"rax"); }
u64 hw_random(void){ static u64 s=0x9E3779B97F4A7C15ull; u32 r[4]; cpuid(1,r); u64 v=0;    // RDRAND when the CPU has it
  if(r[2]>>30&1) for(int i=0;i<10;i++){ u8 ok; __asm__ volatile("rdrand %0; setc %1":"=r"(v),"=q"(ok)); if(ok) break; }
  s^=v^rdtsc(); s^=s<<13; s^=s>>7; s^=s<<17; return s; }

void boot_main(u32 mbp,u32 magic){
  outb(0x3FF,0x5A); have_serial=inb(0x3FF)==0x5A;
  if(have_serial){ outb(0x3F9,0); outb(0x3FB,0x80); outb(0x3F8,1); outb(0x3F9,0); outb(0x3FB,3); outb(0x3FA,0xC7); outb(0x3FC,3); }
  u8*mb=(u8*)(KBASE+mbp); u32 fl=*(u32*)mb;
  if(magic!=0x2BADB002) die("[clot] not started by a multiboot loader\n");
  // The loader's words are copied out of its memory before the heap can take that memory.
  if((fl&4)&&*(u32*)(mb+16)){ char*s=(char*)(KBASE+*(u32*)(mb+16)); int i=0; for(;i<4095&&s[i];i++) cmdbuf[i]=s[i]; cmdbuf[i]=0; cmdline=(u64)cmdbuf; }
  if(fl&(1<<12)){ fb=*(u64*)(mb+88); fb_pitch=*(u32*)(mb+96); fb_w=*(u32*)(mb+100); fb_h=*(u32*)(mb+104); fb_type=mb[109]==1&&mb[108]==32?1:mb[109]==2?2:3;
    fb_rgb=mb[110]|mb[112]<<8|mb[114]<<16; }
  if(!(fl&(1<<12))) { fb_type=2; }
  if(fb_type==2){ fb=KBASE+0xB8000; fb_pitch=160; fb_w=80; fb_h=25; }
  // Heap = largest usable range under 4 GiB, clear of the kernel and the loader's tables.
  u64 lo=(u64)_end-KBASE, bs=0,be=0;
  // GRUB or QEMU may hand us a disk image as a module.
  if(fl&8&&*(u32*)(mb+20)){ u32*m=(u32*)(KBASE+*(u32*)(mb+24)); img=KBASE+m[0]; img_len=m[1]-m[0];
    for(u32 i=0;i<*(u32*)(mb+20);i++) if(((m[i*4+1]+4095ull)&~4095ull)>lo) lo=(m[i*4+1]+4095ull)&~4095ull; }
  if(fl&64){ u32 l=*(u32*)(mb+44),a=*(u32*)(mb+48); if(a+l>lo&&a>=0x100000&&a<0xF0000000) lo=a+l; if(mbp+128>lo&&mbp<0xF0000000) lo=mbp+128;
    for(u32 o=0;o<l;){ u8*e=(u8*)(KBASE+a)+o; u64 b=*(u64*)(e+4),n=*(u64*)(e+12),x=b+n; if(*(u32*)(e+20)==1){ if(b<lo) b=lo; if(x>0x100000000ull) x=0x100000000ull; if(x>b&&x-b>be-bs){ bs=b; be=x; } } o+=*(u32*)e+4; } }
  else { bs=lo; be=0x100000+(u64)*(u32*)(mb+8)*1024; }
  if(be-bs<(16<<20)){ sputs("[clot] fl="); shex(fl); sputs(" lo="); shex(lo); sputs(" mmap="); shex(*(u32*)(mb+48)); sputs(" len="); shex(*(u32*)(mb+44)); sputs(" memupper="); shex(*(u32*)(mb+8)); sputs(" mods="); shex(*(u32*)(mb+20)); ser(10);
    if(fl&64){ u32 l=*(u32*)(mb+44),a=*(u32*)(mb+48); for(u32 o=0;o<l&&o<400;){ u8*e=(u8*)(KBASE+a)+o; shex(*(u32*)e); ser(32); shex(*(u64*)(e+4)); ser(32); shex(*(u64*)(e+12)); ser(32); shex(*(u32*)(e+20)); ser(10); o+=*(u32*)e+4; } } }
  if(be-bs<(16<<20)) die("[clot] not enough memory\n");
  if(fb_type==1){ if(fb+fb_pitch*fb_h>0x100000000ull) map_high(fb); fb+=KBASE; }
  bs+=KBASE; be+=KBASE;
  heap_init(bs,bs+(be-bs)/4); pages_init(bs+(be-bs)/4+4096,be); heap_total=heap->size+pg_n*4096;
  u64 sz=((u64)__tls_size+63)&~63ull; u8*t=calloc(1,sz+4096); memcpy(t,__tdata_start,__tdata_end-__tdata_start);
  *(u64*)(t+sz)=(u64)(t+sz); kernel_fs=(u64)(t+sz); wrmsr(0xC0000100,kernel_fs); user_init();
  u32 r[4]; cpuid(0x80000000,r); if(r[0]>=0x80000004) for(int i=0;i<3;i++) cpuid(0x80000002+i,(u32*)(brand+i*16));
  irq_init();
  for(void(**f)(void)=__init_start;f<__init_end;f++) if(*f) (*f)();
  // A Blood trap unwinds out of kmain and lands here. The kernel clots, and starts again.
  vcon_init();
  pg_refs=pages((pg_n*2+4095)/4096,3); if(!pg_refs) die("[clot] no memory for the page counts\n");
  snap_take();
  for(;;){ u64 began=now_ns(); kmain(); restarts++; if(now_ns()-began<60000000000ull) soon++; else soon=0; const char*m=kblood_last_trap_msg(); if(m) write(2,m,strlen(m)); sputs("[clot] kernel trapped, restarting\n"); if(restarts>1000) die("bled out\n"); snap_back(); }
}
