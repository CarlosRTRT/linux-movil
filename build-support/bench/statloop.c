// Coste de stat() por llamada; se compila dentro de Ubuntu y se compara con PRoot y en modo rápido (docs/sin-proot.md)
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
int main(void) {
    struct stat st; struct timespec a, b; enum { N = 100000 };
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < N; i++) stat("/usr/bin/env", &st);
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("stat: %.0f ns por llamada\n", ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / N);
    return 0;
}
