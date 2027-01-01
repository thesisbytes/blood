// Shared mappings of files, and everything a program can do wrong with them. The answers are the same on Linux.
//   maps             runs the checks
//   maps sync HOW    writes version after version through a mapping; prints "maps: synced N" after each fsync, msync or sync
//   maps check       what is in that file now: "maps: has LOW to HIGH"
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/uio.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#define P 4096
static int n,bad; static void T(const char*w,int ok){ n++; if(!ok){ bad++; printf("maps: WRONG %s (errno %d)\n",w,errno);} }
static int mk(const char*p,int pages,int c){ int f=open(p,O_RDWR|O_CREAT|O_TRUNC,0644); char b[P]; memset(b,c,P); for(int i=0;i<pages;i++) write(f,b,P); return f; }
static char*M(int f,int pages,int prot){ return mmap(0,pages*P,prot,MAP_SHARED,f,0); }
#define RW (PROT_READ|PROT_WRITE)
static int dies(void(*g)(void*),void*a){ int c=fork(); if(!c){ signal(SIGSEGV,SIG_DFL); signal(SIGBUS,SIG_DFL); g(a); _exit(0);} int s; waitpid(c,&s,0); return WIFSIGNALED(s)?WTERMSIG(s):0; }
static void poke(void*a){ *(volatile char*)a=1; } static void peek(void*a){ volatile char c=*(volatile char*)a; (void)c; }
#define N (40*P)
static int keep(int c,char**v){ int f=open("/root/mapped",O_RDWR|O_CREAT,0644);
 if(c>2){ ftruncate(f,N); unsigned*m=mmap(0,N,RW,MAP_SHARED,f,0); for(unsigned k=m[0]+1;;k++){ for(int i=0;i<N/4;i++) m[i]=k; int r=v[2][0]=='f'?fsync(f):v[2][0]=='m'?msync(m,N,MS_SYNC):(sync(),0); if(r){ puts("maps: sync failed"); return 1; } printf("maps: synced %u\n",k); usleep(4000); } }
 static unsigned b[N/4]; int r=read(f,b,N); unsigned lo=~0u,hi=0; for(int i=0;i<r/4;i++){ if(b[i]<lo) lo=b[i]; if(b[i]>hi) hi=b[i]; } printf("maps: has %u to %u\n",r>0?lo:0,hi); return 0; }
int main(int c0,char**v0){ setvbuf(stdout,0,_IONBF,0); if(c0>1) return keep(c0,v0); chdir("/tmp"); struct stat st; char b[P*2]; 
 int f=mk("m1",4,'a'); close(f);
 f=open("m1",O_RDONLY); errno=0; T("read-only file, writable map",M(f,1,RW)==MAP_FAILED&&errno==EACCES); char*r=M(f,1,PROT_READ); T("read-only map",r!=MAP_FAILED&&r[0]=='a'); errno=0; T("then mprotect to write",mprotect(r,P,RW)==-1&&errno==EACCES); close(f);
 f=open("m1",O_WRONLY); errno=0; T("write-only file",M(f,1,RW)==MAP_FAILED&&errno==EACCES); close(f);
 f=open("m1",O_RDWR);
 errno=0; T("offset not on a page",mmap(0,P,RW,MAP_SHARED,f,123)==MAP_FAILED&&errno==EINVAL);
 for(int i=0;i<4;i++){ unsigned long o[]={0x7ffffffffffff000ul,0xfffffffffffff000ul,0xffffffff80000000ul,1ul<<50}; char*m=(char*)syscall(9,0,P,RW,MAP_SHARED,f,o[i]); if(m!=MAP_FAILED){ int s=dies(peek,m); T("a far offset is not readable",s==SIGBUS||s==SIGSEGV); munmap(m,P);} else n++; }
 { char*m=(char*)syscall(9,0,2*P,RW,MAP_SHARED,f,0x7fffffffffffe000ul); if(m!=MAP_FAILED){ T("far, two pages",dies(peek,m+P)!=0); munmap(m,2*P);} }
 char*m=M(f,4,RW); T("map",m!=MAP_FAILED); m[5]='X'; pread(f,b,8,0); T("a write shows in the file",b[5]=='X'); pwrite(f,"YY",2,P); T("and back",m[P]=='Y');
 { int g=open("/tmp/maps.spare",O_CREAT|O_RDWR|O_TRUNC,0644); char k[4096]={0}; for(int i=0;i<17;i++) write(g,k,P); char*q=mmap(0,64*P,RW,MAP_SHARED,g,0);   // written bit by bit: the file holds room to spare
   T("past the end of a file with room to spare: SIGBUS",dies(peek,q+16*P)==0&&dies(peek,q+17*P)==SIGBUS&&dies(poke,q+17*P)==SIGBUS); munmap(q,64*P); close(g); unlink("/tmp/maps.spare"); }
 { char*q=mmap(0,8*P,RW,MAP_SHARED,f,0); T("past the end: SIGBUS",dies(peek,q+5*P)==SIGBUS); T("past the end, writing: SIGBUS",dies(poke,q+4*P)==SIGBUS); ftruncate(f,6*P); T("there once it grew",q[5*P]==0); q[5*P]='Z'; pread(f,b,1,5*P); T("same bytes",b[0]=='Z'); T("old map still right",m[5]=='X'); m[6]='W'; pread(f,b,8,0); T("old map still writes to it",b[6]=='W');
   ftruncate(f,0); int s1=dies(peek,q),s2=dies(poke,m); T("emptied: gone",s1&&s2); errno=0; T("emptied: EFAULT for the kernel",write(1,q,16)==-1&&errno==EFAULT); int pp[2]; pipe(pp); write(pp[1],"hi",2); errno=0; T("emptied: EFAULT for read",read(pp[0],q,2)==-1&&errno==EFAULT); close(pp[0]); close(pp[1]);
   memset(b,'n',P); for(int i=0;i<4;i++) write(f,b,P); lseek(f,0,0); pwrite(f,b,P,0); T("filled again",q[0]=='n'&&m[3*P]=='n'); munmap(q,8*P); }
 // another process's view when this one moves the file
 { int go[2],back[2]; pipe(go); pipe(back); int c=fork(); if(!c){ char x; for(int i=0;i<40;i++){ read(go[0],&x,1); char y=m[0]==x&&m[P]==x?'k':'b'; m[2*P]=x; write(back[1],&y,1);} _exit(0);} int ok=1; for(int i=0;i<40;i++){ char x='A'+i%26,y; if(i%2) ftruncate(f,0); memset(b,x,sizeof b); pwrite(f,b,2*P,0); ftruncate(f,(4+i*7)*P); int junk=mk("m2",20,'j'); write(go[1],&x,1); read(back[0],&y,1); pread(f,b,1,2*P); ok&=y=='k'&&b[0]==x; lseek(junk,0,0); for(int k=0;k<20;k++){ read(junk,b,P); for(int z=0;z<P;z++) ok&=b[z]=='j'; } close(junk); } waitpid(c,0,0); T("another process sees a file that moves, and no other file is touched",ok); }
 // gone from the folder and closed, still mapped
 { int g=mk("m3",3,'g'); char*q=M(g,3,RW); close(g); unlink("m3"); int j=mk("m4",300,'j'); int ok=1; for(int i=0;i<3*P;i++) ok&=q[i]=='g'; memset(q,'Q',3*P); lseek(j,0,0); for(int k=0;k<300;k++){ read(j,b,P); for(int z=0;z<P;z+=7) ok&=b[z]=='j'; } T("unlinked and closed: its own pages until unmapped",ok); munmap(q,3*P); close(j); unlink("m4"); }
 // the kernel reads from a mapping of the file it makes grow
 { int g=mk("m5",2,'1'); char*q=M(g,2,RW); memset(q+P,'2',P); struct iovec v[6]; for(int i=0;i<6;i++){ v[i].iov_base=q+(i%2)*P; v[i].iov_len=P; } lseek(g,0,SEEK_END); T("writev of itself",writev(g,v,6)==6*P); int ok=1; for(int k=0;k<8;k++){ pread(g,b,P,k*P); for(int z=0;z<P;z++) ok&=b[z]==(k%2?'2':'1'); } T("writev of itself: bytes",ok); 
   T("read into itself",pread(g,q,P,P)==P&&q[0]=='2'&&q[P-1]=='2'); ftruncate(g,2*P); struct iovec w[2]={{q,P},{q+P,P}}; T("readv into itself",preadv(g,w,2,0)==2*P); fstat(g,(struct stat*)q); T("fstat into the file itself",((struct stat*)q)->st_size==2*P); close(g); munmap(q,2*P); }
 { int g=mk("m6",4,'p'); char*q=M(g,4,RW); munmap(q+P,P); T("hole",dies(peek,q+P)&&q[0]=='p'&&q[2*P]=='p'); T("mprotect",!mprotect(q+2*P,P,PROT_READ)&&dies(poke,q+2*P)&&q[2*P]=='p'); char*a=mmap(q,P,RW,MAP_PRIVATE|MAP_FIXED|MAP_ANONYMOUS,-1,0); T("mapped over",a==q&&a[0]==0); a[0]='!'; pread(g,b,1,0); T("the file keeps its own",b[0]=='p'); char*pv=mmap(0,P,RW,MAP_PRIVATE,g,3*P); pv[0]='v'; pread(g,b,1,3*P); T("a private map stays private",b[0]=='p'&&q[3*P]=='p'); close(g); }
 { errno=0; int d=open("/tmp",O_RDONLY); T("a folder",M(d,1,PROT_READ)==MAP_FAILED); close(d); int c=fork(); if(!c){ setgid(1000); setuid(1000); int p=open("/etc/passwd",O_RDONLY),ok=1; if(p>=0){ char*q=M(p,1,RW); ok=q==MAP_FAILED; q=M(p,1,PROT_READ); if(q!=MAP_FAILED) ok&=mprotect(q,P,RW)==-1||dies(poke,q)==0; } int z=open("/tmp/m1",O_RDWR); ok&=z<0; z=open("/tmp/m1",O_RDONLY); ok&=z>=0&&M(z,1,RW)==MAP_FAILED; _exit(!ok);} int s; waitpid(c,&s,0); T("a user and root's files",s==0); }
 { int g=mk("m7",1,'s'); char*q=M(g,1,RW); int c=fork(); if(!c){ for(int i=0;i<1000;i++) __sync_fetch_and_add((int*)(q+64),1); _exit(0);} for(int i=0;i<1000;i++) __sync_fetch_and_add((int*)(q+64),1); waitpid(c,0,0); int v; pread(g,&v,4,64); int w; memset(&w,'s',4); T("counting together",v==w+2000); }
 printf("maps: %d of %d right\n",n-bad,n);
 return 0; }
