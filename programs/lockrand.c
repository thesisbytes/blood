// File locks against the clock: three processes lock, unlock and ask at random, and every answer goes into one number,
// which must be the same as on Linux. Also: holders and waiters killed, a wait that gives up, and too many locks.
//   lockrand SEED STEPS [FROM TO: show those]   |   lockrand many | kill | alarm
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/file.h>
#include <sys/wait.h>
static unsigned long S; static unsigned R(void){ S^=S<<13; S^=S>>7; S^=S<<17; return S>>11; }
struct op{int what,file,num,type,wh; long st,len;}; struct ans{int r,e,t;};
static const char*nm[2]={"/tmp/la","/tmp/lb"};
static long ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1000+t.tv_nsec/1000000; }
static void kid(int in,int out){ int f[2][3]; for(int i=0;i<2;i++){ f[i][0]=open(nm[i],O_RDWR); f[i][1]=open(nm[i],O_RDONLY); f[i][2]=dup(f[i][0]); }
 struct op o; while(read(in,&o,sizeof o)==sizeof o){ struct ans a={0,0,-1}; int fd=f[o.file][o.num]; struct flock l={.l_type=o.type,.l_whence=o.wh,.l_start=o.st,.l_len=o.len}; errno=0;
  if(o.what<5) a.r=fcntl(fd,F_SETLK,&l); else if(o.what<7){ a.r=fcntl(fd,F_GETLK,&l); a.t=a.r?-1:l.l_type==F_UNLCK; } else if(o.what<10) a.r=fcntl(fd,F_OFD_SETLK,&l); else if(o.what<11){ a.r=fcntl(fd,F_OFD_GETLK,&l); a.t=a.r?-1:l.l_type==F_UNLCK; }
  else if(o.what<14) a.r=flock(fd,(o.type==0?LOCK_SH:o.type==1?LOCK_EX:LOCK_UN)|LOCK_NB); else if(o.what<15) a.r=lseek(fd,(o.st&63),SEEK_SET); else { close(fd); f[o.file][o.num]=o.num==1?open(nm[o.file],O_RDONLY):o.num==0?open(nm[o.file],O_RDWR):dup(f[o.file][0]); }
  a.e=a.r<0?errno:0; write(out,&a,sizeof a); } _exit(0); }
int main(int c,char**v){ if(c<2){ puts("usage: lockrand SEED STEPS | many | kill | alarm"); return 2; } setvbuf(stdout,0,_IONBF,0); for(int i=0;i<2;i++){ int f=open(nm[i],O_CREAT|O_RDWR|O_TRUNC,0666); write(f,"0123456789012345678901234567890123456789",40); close(f);} 
 struct flock w={.l_type=F_WRLCK}; int f=open(nm[0],O_RDWR);
 if(!strcmp(v[1],"many")){ long t=ms(); int n=0; for(;n<100000;n++){ struct flock l={.l_type=n%2?F_RDLCK:F_WRLCK,.l_start=n*2,.l_len=1}; if(fcntl(f,F_SETLK,&l)){ printf("stopped at %d errno %d\n",n,errno); break; } if(n%1000==0&&ms()-t>20000) break; } printf("%d locks in %ld ms\n",n,ms()-t); int k=fork(); if(!k){ struct flock l={.l_type=F_WRLCK,.l_start=1000000,.l_len=1}; printf("another: %d\n",fcntl(f,F_SETLK,&l)); _exit(0);} wait(0); t=ms(); close(f); printf("closed in %ld ms\n",ms()-t); return 0; }
 if(!strcmp(v[1],"kill")){ int ok=1; for(int i=0;i<30;i++){ int a=fork(); if(!a){ int g=open(nm[0],O_RDWR); fcntl(g,F_SETLK,&w); flock(g,LOCK_EX); struct flock o=w; int h=open(nm[1],O_RDWR); fcntl(h,F_OFD_SETLK,&o); pause(); } usleep(8000); int b=fork(); if(!b){ int g=open(nm[0],O_RDWR); i%2?fcntl(g,F_SETLKW,&w):flock(g,LOCK_EX); _exit(7);} usleep(8000); int x,y; if(i%3==0){ kill(b,9); waitpid(b,&x,0); ok&=WIFSIGNALED(x); b=fork(); if(!b){ int g=open(nm[0],O_RDWR); flock(g,LOCK_EX); fcntl(g,F_SETLKW,&w); _exit(7);} usleep(4000);} ok&=waitpid(b,&y,WNOHANG)==0; kill(a,9); waitpid(a,&x,0); waitpid(b,&y,0); ok&=WIFEXITED(y)&&WEXITSTATUS(y)==7; struct flock o=w; int h=open(nm[1],O_RDWR); ok&=fcntl(h,F_OFD_SETLK,&o)==0; close(h);} printf("kill: %s\n",ok?"good":"WRONG"); return 0; }
 if(!strcmp(v[1],"alarm")){ // A holds la, waits for lb with a timeout, gives up; then B, holding lb, may wait for la: no deadlock
   int p[2],q[2]; pipe(p); pipe(q); int wrong=0; for(int i=0;i<10;i++){ int b=fork(); if(!b){ int g=open(nm[1],O_RDWR),h=open(nm[0],O_RDWR); char x; fcntl(g,F_SETLK,&w); write(p[1],"x",1); read(q[0],&x,1); errno=0; int r=fcntl(h,F_SETLKW,&w); _exit(r?errno:0);} char x; int g=open(nm[1],O_RDWR); fcntl(f,F_SETLK,&w); read(p[0],&x,1); void hnd(int s){} struct sigaction sa={.sa_handler=hnd}; sigaction(SIGALRM,&sa,0); ualarm(30000,0); errno=0; int r=fcntl(g,F_SETLKW,&w); if(r!=-1||errno!=EINTR) wrong|=1; write(q[1],"x",1); usleep(30000); struct flock u={.l_type=F_UNLCK}; fcntl(f,F_SETLK,&u); int s; waitpid(b,&s,0); if(s) { wrong|=2; } close(g);} printf("alarm: %s %d\n",wrong?"WRONG":"good",wrong); return 0; }
 S=atol(v[1])*2654435761ul+88172645463325252ul; int N=atoi(v[2]),A=c>3?atoi(v[3]):-1,B=c>4?atoi(v[4]):-1; int in[3],out[3]; for(int i=0;i<3;i++){ int a[2],b[2]; pipe(a); pipe(b); if(!fork()){ for(int j=0;j<i;j++){ close(in[j]); close(out[j]); } close(a[1]); close(b[0]); kid(a[0],b[1]); } close(a[0]); close(b[1]); in[i]=a[1]; out[i]=b[0]; }
 unsigned long h=1469598103934665603ul; for(int i=1;i<=N;i++){ struct op o; int k=R()%3; o.what=R()%16; if(o.what==15&&R()%3) o.what=0; o.file=R()%2; o.num=R()%3; o.type=R()%3; o.wh=R()%3; o.st=(long)(R()%60)-(o.wh?25:R()%8==0?3:0); o.len=R()%5==0?0:(long)(R()%30)-(R()%4==0?15:0); int z=R()%200; if(z==0) o.st=1l<<(R()%64); if(z==1) o.len=1l<<(R()%64); if(z==2) o.st=-1l<<(R()%64); if(z==3) o.len=-1l<<(R()%64);
  struct ans a; write(in[k],&o,sizeof o); read(out[k],&a,sizeof a); int q[3]={a.r,a.e,a.t}; for(int j=0;j<3;j++) h=(h^(unsigned)q[j])*1099511628211ul; if(i>=A&&i<=B) printf("%d p%d what%d f%d n%d t%d wh%d %ld+%ld => %d e%d free%d\n",i,k,o.what,o.file,o.num,o.type,o.wh,o.st,o.len,a.r,a.e,a.t); if(A<0&&i%500==0) printf("%d %016lx\n",i,h); } return 0; }
