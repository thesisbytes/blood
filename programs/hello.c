#include <stdio.h>
#include <stdlib.h>
#include <sys/utsname.h>
#include <math.h>
int main(int c,char**v){ struct utsname u; uname(&u); char*p=malloc(50<<20); for(int i=0;i<50<<20;i+=4096)p[i]=1; printf("hello from a Linux program! kernel=%s %s, args=%d, sqrt2=%.6f\n",u.sysname,u.release,c,sqrt(c+1.0)); return 7; }
