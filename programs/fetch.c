// fetch HOST PORT [PATH]: looks the name up, connects, sends an HTTP GET, prints what came back.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/socket.h>

int main(int argc, char **argv) {
    if (argc < 3) { puts("usage: fetch HOST PORT [PATH]"); return 2; }
    struct addrinfo hint = {0}, *found; hint.ai_family = AF_INET; hint.ai_socktype = SOCK_STREAM;
    int e = getaddrinfo(argv[1], argv[2], &hint, &found);
    if (e) { printf("fetch: cannot find %s: %s\n", argv[1], gai_strerror(e)); return 1; }
    char ip[32]; inet_ntop(AF_INET, &((struct sockaddr_in *)found->ai_addr)->sin_addr, ip, sizeof ip);
    printf("fetch: %s is %s\n", argv[1], ip);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0 || connect(s, found->ai_addr, found->ai_addrlen)) { printf("fetch: connect failed, errno %d\n", errno); return 1; }
    char req[512]; int n = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", argc > 3 ? argv[3] : "/", argv[1]);
    if (send(s, req, n, 0) != n) { printf("fetch: send failed, errno %d\n", errno); return 1; }
    static char buf[65536]; long total = 0, body = 0, got; unsigned long sum = 0; char first[80] = {0}; int ends = 0;
    while ((got = recv(s, buf, sizeof buf, 0)) > 0) {
        if (!total) { int k = 0; while (k < got && k < 79 && buf[k] != '\r') { first[k] = buf[k]; k++; } }
        for (long i = 0; i < got; i++) {
            // The body starts after the first blank line. Sum it, so the test can compare with the real file.
            if (ends == 4) { sum = sum * 31 + (unsigned char)buf[i]; body++; }
            else if (buf[i] == (ends % 2 ? '\n' : '\r')) ends++; else ends = buf[i] == '\r';
        }
        total += got;
    }
    if (got < 0) { printf("fetch: recv failed, errno %d\n", errno); return 1; }
    printf("fetch: %s, body %ld bytes, sum %lx\n", first, body, sum); close(s); return 0;
}
