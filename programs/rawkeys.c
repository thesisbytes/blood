// Puts the terminal in raw mode, as a full-screen program does, and reads keys until Enter.
// Prints what arrived, with escape bytes shown as ^[, so a test can see that nothing was eaten on the way.
#include <stdio.h>
#include <unistd.h>
#include <termios.h>

int main(void) {
    struct termios was, raw; tcgetattr(0, &was); raw = was; cfmakeraw(&raw); tcsetattr(0, TCSANOW, &raw);
    static unsigned char got[8192]; int n = 0; unsigned char c;
    write(1, "rawkeys: ready\r\n", 16);
    while (n < (int)sizeof got && read(0, &c, 1) == 1 && c != '\r') got[n++] = c;
    tcsetattr(0, TCSANOW, &was);
    printf("rawkeys: %d bytes: ", n);
    for (int i = 0; i < n; i++) { if (got[i] == 27) printf("^["); else putchar(got[i]); }
    printf("\n"); return 0;
}
