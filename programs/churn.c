// folders' lists: churn half|mid N rounds, or churn rand SEED STEPS (the number must be Linux's)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
static double now(void){struct timespec t;clock_gettime(1,&t);return t.tv_sec+t.tv_nsec/1e9;}
static char n[64],m[64];static void mk(int i){snprintf(n,64,"f%d",i);close(open(n,O_CREAT|O_WRONLY,0644));}static void rm(int i){snprintf(n,64,"f%d",i);unlink(n);}
static long count(const char*d,unsigned long*x){DIR*q=opendir(d);struct dirent*e;long c=0;*x=0;while(q&&(e=readdir(q)))if(e->d_name[0]!='.'){unsigned long h=5381;for(char*s=e->d_name;*s;s++)h=h*33+*s;*x+=h*h;c++;}if(q)closedir(q);return c;}
int main(int c,char**v){setvbuf(stdout,0,_IONBF,0);printf("start\n");mkdir("/tmp/ch",0755);chdir("/tmp/ch");unsigned long x;
 if(!strcmp(v[1],"rand")){unsigned long s=88172645463325252ul^(atol(v[2])*2654435761ul),h=1469598103934665603ul;long N=atol(v[3]);char*D[3]={"a","b","c"};int kind;for(int i=0;i<3;i++)mkdir(D[i],0755);
  for(long i=0;i<N;i++){if(i%700==0)kind=i/700%5;s^=s<<13;s^=s>>7;s^=s<<17;int k=(s>>8)%400,d=(s>>20)%3,e=(s>>24)%3,w=(s>>28)%10,r=0;if(kind==1)k=i%400;if(kind==2)k=399-i%400;if(kind==3)w=i%400<200?0:5;snprintf(n,64,"%s/%d",D[d],k);snprintf(m,64,"%s/%d",D[e],(int)((s>>34)%400));
   if(w<4){int f=open(n,O_CREAT|O_EXCL|O_WRONLY,0644);r=f<0?-errno:1;if(f>=0)close(f);}else if(w<7)r=unlink(n)?-errno:1;else if(w<9)r=rename(n,m)?-errno:1;else r=link(n,m)?-errno:1;
   h=(h^(unsigned long)r)*1099511628211ul;if(i%16==0||i>N-50)for(int j=0;j<3;j++){h=(h^(unsigned long)count(D[j],&x))*1099511628211ul;h=(h^x)*1099511628211ul;}}
  for(int j=0;j<3;j++){for(int k=0;k<400;k++){snprintf(n,64,"%s/%d",D[j],k);unlink(n);}if(rmdir(D[j]))perror("rmdir");}chdir("/");rmdir("/tmp/ch");printf("RAND %s %ld %016lx\n",v[2],N,h);return 0;}
 int N=atoi(v[2]),R=atoi(v[3]);for(int i=0;i<N;i++)mk(i);printf("CHURN %s %d:",v[1],N);
 for(int r=0;r<R;r++){double t=now();if(!strcmp(v[1],"half"))for(int i=0;i<N;i+=2)rm(i);else for(int i=N/4;i<N*3/4;i++)rm(i);double a=now()-t;t=now();if(!strcmp(v[1],"half"))for(int i=0;i<N;i+=2)mk(i);else for(int i=N/4;i<N*3/4;i++)mk(i);printf(" -%.2f +%.2f",a,now()-t);}
 long k=count(".",&x);double t=now();for(int i=0;i<N;i++)rm(i);printf(" all gone %.2f, listed %ld\n",now()-t,k);chdir("/");rmdir("/tmp/ch");}
