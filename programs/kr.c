// Random work on four files in many pieces, for the keep drive (docs/pieces.md): writes, cuts, appends, shared mappings
// of every kind (a child's, filled by the kernel, made read-only, staying over saves), renames, removals, copies.
//   kr run DIR SEED STEPS     does it; "synced N": state N is on the drive
//   kr check DIR SEED STEPS   after a restart or a power cut: does it again in memory only, and says at which states
//                             the four files were as they are now. A save is all or nothing, so it must be one of them,
//                             and none older than the last "synced".
// Every call that changes a byte is one state. The same on Linux: `kr run /tmp/x 1 3000; kr check /tmp/x 1 3000`.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/sendfile.h>
#define MAX (7l<<20)
typedef unsigned long u; typedef unsigned char b;
static b *m[4]; static long sz[4]; static u h[4]; static int fd[4]; static u rs; static int real, hunt; static u want; static long state, hits, first=-1, last=-1; static const char *D; static b tmp[1<<20];
static u rnd(void){rs^=rs<<13;rs^=rs>>7;rs^=rs<<17;return rs;}
static u mix(long p,b v){u x=((u)p<<8|v)*0x9E3779B97F4A7C15ul;x^=x>>29;x*=0xBF58476D1CE4E5B9ul;return v?x^x>>32:0;}
static u all(void){u x=0;for(int i=0;i<4;i++)x=(x^(h[i]+sz[i]*0x1234567ul))*1099511628211ul+i;return x;}
static void st(void){state++;if(hunt&&all()==want){if(first<0)first=state;last=state;hits++;}}
static void set(int f,long p,const b*s,long n){if(n<=0)return;for(long i=0;i<n;i++){h[f]-=mix(p+i,m[f][p+i]);m[f][p+i]=s[i];h[f]+=mix(p+i,s[i]);}if(p+n>sz[f])sz[f]=p+n;}
static void cut(int f,long n){for(long i=n;i<sz[f];i++){h[f]-=mix(i,m[f][i]);m[f][i]=0;}sz[f]=n;}
static char*nm(int f){static char s[4][200];snprintf(s[f],200,"%s/f%d",D,f);return s[f];}
static void die(const char*w){printf("kr: %s failed at state %ld, errno %d\n",w,state,errno);exit(1);}
static void op(int f){fd[f]=open(nm(f),O_CREAT|O_RDWR,0644);if(fd[f]<0)die("open");}
static long pl(long s){u r=rnd();long n=(long)(r>>8)%41-20,a;if(r%8<3)a=(long)((r>>16)%700)*8192+n;else if(r%8<7)a=(long)(1+(r>>16)%3)*(2l<<20)+n*200;else a=(r>>16)%(s+1);return a<0?0:a;}
int main(int c,char**v){setvbuf(stdout,0,_IONBF,0);if(c<5)return 2;D=v[2];mkdir(D,0755);real=!strcmp(v[1],"run");rs=88172645463325252ul^(strtoul(v[3],0,10)*2654435761ul);long steps=atol(v[4]);
 for(int i=0;i<4;i++)m[i]=mmap(0,MAX+8192,3,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 if(!real){for(int i=0;i<4;i++){int f=open(nm(i),O_RDONLY);long n,p=0;if(f<0)continue;while((n=read(f,tmp,sizeof tmp))>0){for(long j=0;j<n;j++)h[i]+=mix(p+j,tmp[j]);p+=n;}sz[i]=p;close(f);}want=all();hunt=1;for(int i=0;i<4;i++){printf("f%d %ld ",i,sz[i]);h[i]=0;sz[i]=0;}state=-1;st();}
 else for(int i=0;i<4;i++){unlink(nm(i));op(i);}
 b*hm=0;int hf=-1;long ha=0,hl=0;
 for(long s=0;s<steps;s++){u r=rnd();int f=(r>>40)%4,g=(f+1+(r>>44)%3)%4,w=r%32;long a=pl(sz[f]),n=1+rnd()%(rnd()%4?600:300000);if(a+n>MAX){a%=6l<<20;if(a+n>MAX)n=MAX-a;}
  u pat=rnd();
  if(w<7){for(long i=0;i<n;i++)tmp[i]=(pat>>(i%7*8))+i;if(real&&pwrite(fd[f],tmp,n,a)!=n)die("write");set(f,a,tmp,n);st();}
  else if(w<10){if(w==9)a=(pat%3+1)*(2l<<20)*((pat>>9)%5?1:0);if(a>MAX)a=MAX;if(hf==f&&ha+hl>a){if(real)munmap(hm,hl);hf=-1;hm=0;}
   if(real&&ftruncate(fd[f],a))die("truncate");if(a<sz[f])cut(f,a);else sz[f]=a;st();}
  else if(w<12){for(long i=0;i<300;i++)tmp[i]=pat>>(i%8*8);n=n%300+1;if(sz[f]+n>MAX)continue;if(real){lseek(fd[f],0,SEEK_END);if(write(fd[f],tmp,n)!=n)die("append");}set(f,sz[f],tmp,n);st();}
  else if(w<18){ // through a mapping: gone at once, a child's, a thread of none, read-only afterwards, or filled by the kernel
   if(sz[f]<16384)continue;a=(a%sz[f])&~4095l;if(a+8192>sz[f])a=(sz[f]&~4095l)-8192;long o=pat%8000,k=1+(pat>>20)%64;for(long i=0;i<k;i++)tmp[i]=(pat>>32)+i*3;
   if(real){if(w==14){pid_t q=fork();if(!q){b*x=mmap(0,8192,3,MAP_SHARED,fd[f],a);memcpy(x+o,tmp,k);_exit(0);}waitpid(q,0,0);}
    else if(w==15){int q[2];if(pipe(q))die("pipe");b*x=mmap(0,8192,3,MAP_SHARED,fd[f],a);if(write(q[1],tmp,k)!=k||read(q[0],x+o,k)!=k)die("pipe into mapping");close(q[0]);close(q[1]);munmap(x,8192);}
    else if(w==16){b*x=mmap(0,8192,3,MAP_SHARED,fd[f],a);memcpy(x+o,tmp,k);mprotect(x+4096,4096,1);mprotect(x,4096,0);fsync(fd[g]);munmap(x,8192);}
    else if(w==17){b*x=mmap(0,8192,3,MAP_SHARED,fd[f],a);memcpy(x+o,tmp,k);mmap(x,8192,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);munmap(x,8192);}
    else{b*x=mmap(0,8192,3,MAP_SHARED,fd[f],a);if(x==MAP_FAILED)die("mmap");memcpy(x+o,tmp,k);munmap(x,8192);}}
   set(f,a+o,tmp,k);st();}
  else if(w<22){ // a mapping that stays
   if(!hm&&hf<0){if(sz[f]<65536)continue;hl=4096*(1+pat%15);ha=(a%sz[f])&~4095l;if(ha+hl>sz[f])ha=(sz[f]&~4095l)-hl;hf=f;if(real){hm=mmap(0,hl,3,MAP_SHARED,fd[f],ha);if(hm==MAP_FAILED)die("mmap");}}
   else{long o=pat%(hl-64),k=1+(pat>>20)%64;for(long i=0;i<k;i++)tmp[i]=(pat>>32)^i;if(real){memcpy(hm+o,tmp,k); /* what forgets a page's entry while the mapping stays */ int t=(pat>>53)%5;if(t==0)mprotect(hm,hl,3);else if(t==1){mprotect(hm,hl,1);mprotect(hm,hl,3);}else if(t==2)madvise(hm,hl,MADV_DONTNEED);}if(hf>=0&&hf<4){set(hf,ha+o,tmp,k);st();}if(!((pat>>50)%4)){if(real)munmap(hm,hl);hm=0;hf=-1;}}}
  else if(w==22){if(pat%2)continue; /* f takes g's place; f is new and empty */
   if(real){close(fd[g]);if(rename(nm(f),nm(g)))die("rename");}
   if(hf==g)hf=9;else if(hf==f)hf=g;cut(g,0);set(g,0,m[f],sz[f]);cut(f,0);st();if(real){fd[g]=fd[f];op(f);}}
  else if(w==23){if(pat%4)continue;if(real){unlink(nm(f));close(fd[f]);op(f);}if(hf==f)hf=9;cut(f,0);st();}
  else if(w<26){ // the kernel copies from one to the other
   if(!sz[g])continue;long o=pat%sz[g];if(n>sz[g]-o)n=sz[g]-o;if(a>sz[f]+100000)a=sz[f];if(a+n>MAX)continue;if(real){lseek(fd[f],a,SEEK_SET);off_t x=o;long d=0;while(d<n){long y=copy_file_range(fd[g],&x,fd[f],0,n-d,0);if(y<=0)y=sendfile(fd[f],fd[g],&x,n-d);if(y<=0){y=pread(fd[g],tmp,n-d,x);if(y>0)y=write(fd[f],tmp,y);x+=y;}if(y<=0)die("copy");d+=y;}}
   set(f,a,m[g]+o,n);st();}
  else if(w==26){if(a+n<=sz[f]||a+n>MAX)continue;if(real&&posix_fallocate(fd[f],a,n))die("fallocate");sz[f]=a+n;st();}
  else if(w==27&&pat%3==0){ // written over with O_TRUNC by a program of its own (the same inode)
   if(hf==f){if(real)munmap(hm,hl);hm=0;hf=-1;}if(real){int q=open(nm(f),O_WRONLY|O_TRUNC);if(q<0)die("trunc");close(q);}cut(f,0);st();}
  else if(w>27){if(real){int e;if(w==28)e=fsync(fd[f]);else if(w==29){sync();e=0;}else if(hm)e=msync(hm,hl,MS_SYNC);else e=fdatasync(fd[g]);if(e)printf("no sync %ld errno %d\n",state,errno);else if(w!=29)printf("synced %ld\n",state);}}
 }
 if(real){int e=fsync(fd[0]);printf("%s %ld\nkr: done %ld\n",e?"no sync":"synced",state,state);}
 else printf("kr: %ld states, the files match %ld to %ld (%ld)\n",state,first,last,hits);
}
