#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <time.h>
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static long n;
static void *work(void *a){ for(int i=0;i<200000;i++){ pthread_mutex_lock(&m); n++; pthread_mutex_unlock(&m); } usleep(30000); return a; }
int main(void){ pthread_t t[6]; struct timespec a,b; clock_gettime(CLOCK_MONOTONIC,&a);
  for(long i=0;i<6;i++) pthread_create(&t[i],0,work,(void*)i);
  long sum=0; for(int i=0;i<6;i++){ void*r; pthread_join(t[i],&r); sum+=(long)r; }
  clock_gettime(CLOCK_MONOTONIC,&b);
  printf("threads: counter=%ld (want 1200000) joined=%ld (want 15) in %ld ms\n",n,sum,(b.tv_sec-a.tv_sec)*1000+(b.tv_nsec-a.tv_nsec)/1000000); return n!=1200000; }
