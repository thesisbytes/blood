// Prints forever. Ctrl-C must still stop it, even though it spends nearly all its time inside the kernel.
#include <unistd.h>
int main(void) { static char line[65536]; for (int i = 0; i < 65536; i++) line[i] = i % 64 == 63 ? '\n' : 'y'; for (;;) write(1, line, sizeof line); }
