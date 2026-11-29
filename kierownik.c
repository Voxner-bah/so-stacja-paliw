#include <stdio.h>
#include <unistd.h>
#include "common.h"
#include "utils.h"

int main(void) {
    printf("[KIEROWNIK PID=%d PPID=%d] Start procesu kierownika.\n", getpid(), getppid());
    fflush(stdout);

    /* TODO obsluga sterowania i sygnaluw */
    usleep(100000);

    printf("[KIEROWNIK PID=%d] Koniec pracy.\n", getpid());
    return 0;
}
