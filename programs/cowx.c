// Round 18: fork without copying, harder. cowx MODE ...; same answers on Linux.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#define P 4096
#define N 400
static unsigned rs; static unsigned rn(void){ rs^=rs<<13; rs^=rs>>17; rs^=rs<<5; return rs; }
static unsigned long *pg[N]; static unsigned long ver[N]; static unsigned long stamp; static int pfd[2];
static unsigned long f(unsigned long v,int k){ return v? v*0x9E3779B97F4A7C15ul+k : 0; }
static int okp(int i){ for(int k=0;k<512;k+=7) if(pg[i][k]!=f(ver[i],k)) return 0; return 1; }
static void wr(int i){ ver[i]=((unsigned long)getpid()<<32)|++stamp; for(int k=0;k<512;k++) pg[i][k]=f(ver[i],k); }
static void wrk(int i){ static unsigned long b[512]; ver[i]=((unsigned long)getpid()<<32)|++stamp; for(int k=0;k<512;k++) b[k]=f(ver[i],k); if(write(pfd[1],b,P)!=P||read(pfd[0],pg[i],P)!=P) _exit(9); }
static int life(int depth,int steps){ int kids=0,bad=0,s; if(depth){ int q[2]; if(pipe(q)) _exit(8); pfd[0]=q[0]; pfd[1]=q[1]; }
 for(int r=0;r<steps;r++){ int i=rn()%N; switch(rn()%12){ case 0: case 1: case 2: wr(i); break; case 3: case 4: wrk(i); break; case 5: mprotect(pg[i],P,PROT_READ); if(!okp(i)) bad|=1; mprotect(pg[i],P,3); break; case 6: mprotect(pg[i],P,0); mprotect(pg[i],P,3); if(!okp(i)) bad|=2; break;
  case 7: madvise(pg[i],P,MADV_DONTNEED); ver[i]=0; break; case 8: { void*q=mremap(pg[i],P,2*P,MREMAP_MAYMOVE); if(q==MAP_FAILED){ bad|=4; break; } pg[i]=q; munmap((char*)q+P,P); if(!okp(i)) bad|=8; break; } case 9: if(!okp(i)) bad|=16; break;
  case 10: if(depth<4&&kids<3&&rn()%3==0){ fflush(stdout); unsigned sd=rn(); int k=fork(); if(!k){ rs=sd|1; _exit(life(depth+1,steps/2)); } if(k<0) bad|=32; else { kids++; if(rn()%2){ waitpid(k,&s,0); bad|=WIFEXITED(s)?WEXITSTATUS(s):128; kids--; } } } break; default: usleep(rn()%3?0:200); } }
 while(wait(&s)>0) bad|=WIFEXITED(s)?WEXITSTATUS(s):128; for(int i=0;i<N;i++) if(!okp(i)) bad|=64; return bad; }
static volatile int stop; static unsigned long pair[4][1024] __attribute__((aligned(4096)));
static void*wt(void*a){ long t=(long)a; for(unsigned long v=1;!stop;v++){ pair[t][0]=v; __asm__ volatile("":::"memory"); pair[t][512]=v; if(v%5000==0) sched_yield(); } return 0; }
static long ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1000+t.tv_nsec/1000000; }
static int hits; static void al(int s){ hits++; }
int main(int c,char**v){ setvbuf(stdout,0,_IONBF,0); char*m=c>1?v[1]:""; int s,a=c>2?atoi(v[2]):0;
 if(!strcmp(m,"tree")){ int bad=0; for(int z=a;z<a+(c>3?atoi(v[3]):5);z++){ rs=z*2654435761u|1; stamp=0; if(pipe(pfd)) return 1; for(int i=0;i<N;i++){ pg[i]=mmap(0,P,3,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); ver[i]=0; if(i%3) wr(i);} int b=life(0,3000); if(b) printf("seed %d bad %x\n",z,b); bad|=b; for(int i=0;i<N;i++) munmap(pg[i],P); close(pfd[0]); close(pfd[1]); } printf("TREE bad %x\n",bad); return 0; }
 if(!strcmp(m,"threads")){ struct sigaction sa={.sa_handler=al,.sa_flags=SA_RESTART}; sigaction(SIGALRM,&sa,0); ualarm(3000,3000); pthread_t t[4]; for(long i=0;i<4;i++) pthread_create(t+i,0,wt,(void*)i); int bad=0; for(int r=0;r<150;r++){ int k=fork(); if(!k){ unsigned long b[4]; int x=0; for(int i=0;i<4;i++){ b[i]=pair[i][0]; if(b[i]-pair[i][512]>1) x|=1; } usleep(1500); for(int i=0;i<4;i++){ if(pair[i][0]!=b[i]) x|=2; pair[i][0]=~0ul; } _exit(x); } if(k<0){ bad|=4; continue; } waitpid(k,&s,0); bad|=WIFEXITED(s)?WEXITSTATUS(s):128; } stop=1; for(int i=0;i<4;i++){ pthread_join(t[i],0); if(pair[i][0]!=pair[i][512]) bad|=8; } printf("THREADS bad %x alarms %s\n",bad,hits>10?"yes":"no"); return 0; }
 if(!strcmp(m,"holders")){ size_t n=20<<20; char*b=malloc(n); memset(b,7,n); int go[2],k,n2=0,bad=0; if(pipe(go)) return 1; for(;n2<a;n2++){ k=fork(); if(k<0) break; if(!k){ char x; close(go[1]); read(go[0],&x,1); for(size_t i=0;i<n;i+=P) if(b[i]!=7) _exit(1); for(int i=0;i<50;i++) b[(size_t)(n2*50+i)%(n/P)*P]=n2; for(int i=0;i<50;i++) if(b[(size_t)(n2*50+i)%(n/P)*P]!=(char)n2) _exit(2); _exit(0);} } close(go[0]); close(go[1]); while(wait(&s)>0) bad|=s; for(size_t i=0;i<n;i+=P) if(b[i]!=7) bad|=1; printf("HOLDERS %d bad %x\n",n2,bad); return 0; }
 if(!strcmp(m,"chain")){ size_t n=4<<20; char*b=malloc(n); memset(b,0,n); int d=0; pid_t top=getpid(); for(;d<a;d++){ int k=fork(); if(k<0){ printf("chain stopped at %d\n",d); _exit(1);} if(k){ waitpid(k,&s,0); int bad=s!=0; for(int i=0;i<1024;i++) if(b[i*P]!=(char)(i<d?i+1:0)) bad=1; if(getpid()==top) printf("CHAIN %d bad %d\n",a,bad); _exit(bad);} b[d*P]=d+1; } _exit(0); }
 if(!strcmp(m,"oom")){ size_t n=(size_t)a<<20; int died=0,ok=0,wrong=0; for(int r=0;r<3;r++){ char*b=mmap(0,n,3,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); memset(b,1,n); int k[4]; for(int i=0;i<4;i++) if(!(k[i]=fork())){ for(size_t j=0;j<n;j+=P) b[j]=i+2; for(size_t j=0;j<n;j+=P) if(b[j]!=i+2||b[j+1]!=1) _exit(1); usleep(300000); _exit(0);} for(int i=0;i<4;i++) if(k[i]>0){ waitpid(k[i],&s,0); if(WIFSIGNALED(s)) died++; else if(s) wrong++; else ok++; } for(size_t j=0;j<n;j+=P) if(b[j]!=1) wrong++; munmap(b,n);} printf("OOM whole %d, stopped %s, wrong %d\n",ok,died?"some":"none",wrong); return 0; }
 if(!strcmp(m,"atlimit")){ size_t n=12<<20; char*b=malloc(n); memset(b,1,n); int ok=0,died=0; for(int r=0;r<30;r++){ int k=fork(); if(!k){ usleep(r%3*1000); if(r&1) for(size_t j=0;j<n;j+=P) b[j]=2; _exit(0);} waitpid(k,&s,0); if(WIFSIGNALED(s)) died++; else if(!s) ok++; } int h=0; for(;h<20;h++){ int k=fork(); if(k<0) break; if(!k){ for(;;) pause(); } } size_t j=0; for(;j<n;j+=P) if(b[j]!=1) break; printf("ATLIMIT readers and helpers ok %d, writers stopped %d, sharers %d, mine whole %d\n",ok,died,h,j>=n); for(;;) pause(); }
 if(!strcmp(m,"logs")){ char l[1000]; memset(l,'L',999); l[999]='\n'; sleep(4); int d=open("/tmp/fill",O_CREAT|O_WRONLY,0644),d2=open("/tmp/fill2",O_CREAT|O_WRONLY,0644); static char z[1<<20]; while(write(d,z,sizeof z)>0); while(write(d2,z,4096)>0); int bad=0; for(int i=0;i<2500;i++) if(write(1,l,1000)!=1000) bad++; printf("LOGS full disk, lost writes %d\n",bad); for(;;) pause(); }
 if(!strcmp(m,"deep")){ char l[256],d1[1100],o[1100],q[1100]; memset(l,'n',240); l[240]=0; umask(0); sprintf(d1,"/tmp/%s",l); mkdir(d1,0777); strcat(d1,"/"); strcat(d1,l); mkdir(d1,0777); strcat(d1,"/"); strcat(d1,l); mkdir(d1,0777); if(!fork()){ setgid(1000); setuid(1000); long made=0,ren=0,e=0; for(;made<a;made++){ sprintf(o,"/tmp/%ld",made); int f=open(o,O_CREAT|O_WRONLY,0644); if(f<0) break; close(f);} for(;ren<made;ren++){ sprintf(o,"/tmp/%ld",ren); sprintf(q,"%s/%.230s%ld",d1,l,ren); if(rename(o,q)){ e=errno; break; } } printf("DEEP made %ld, longer %ld errno %ld\n",made,ren,e); _exit(0);} wait(&s); int f=open("/root/mine",O_CREAT|O_WRONLY,0644); printf("DEEP root may still make one: %s\n",f>=0?"yes":"NO"); return 0; }
 if(!strcmp(m,"hold")){ char*b=malloc(20<<20); memset(b,1,20<<20); for(int i=0;i<30;i++) if(!fork()){ setsid(); for(int j=0;j<50;j++) b[(i*50+j)*P]=2; for(;;) pause(); } usleep(100000); return 0; }
 if(!strcmp(m,"speed")){ size_t n=(size_t)a<<20; char*b=malloc(n); memset(b,1,n); long t=ms(); for(int i=0;i<300;i++){ int k=fork(); if(!k) _exit(0); waitpid(k,&s,0);} long x=ms()-t; t=ms(); for(int i=0;i<40;i++){ int k=fork(); if(!k) _exit(0); waitpid(k,&s,0); for(size_t j=0;j<n;j+=P) b[j]=i; } printf("SPEED %d MB: 300 forks %ld ms, 40 forks then write all %ld ms\n",a,x,ms()-t); return 0; }
 if(!strcmp(m,"names")){ mkdir("/tmp/n",0777); chmod("/tmp/n",0777); if(!fork()){ setgid(1000); setuid(1000); char o[1100],q[1100],l[256]; memset(l,'n',250); l[250]=0; long made=0,ren=0; for(;;made++){ sprintf(o,"/tmp/n/%ld",made); int d=open(o,O_CREAT|O_WRONLY,0644); if(d<0) break; close(d);} int e1=errno; for(long i=0;i<made;i++){ sprintf(o,"/tmp/n/%ld",i); sprintf(q,"/tmp/n/%.240s%ld",l,i); if(rename(o,q)) break; ren++; } printf("NAMES made %ld errno %d, longer %ld errno %d\n",made,e1,ren,errno); _exit(0);} wait(&s); int d=open("/tmp/rootfile",O_CREAT|O_WRONLY,0644); printf("root may still make one: %s errno %d\n",d>=0?"yes":"NO",d<0?errno:0); return 0; }
 return 2; }
