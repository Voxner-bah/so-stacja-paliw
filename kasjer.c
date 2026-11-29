#include <stdio.h>
#include <unistd.h>
#include "common.h"
#include "utils.h"

int main(int argc, char *argv[]) {
    int id_kasy = 1;
    int bistro;

    if (argc >= 2) {
        id_kasy = wczytaj_int(argv[1], 1, LICZBA_KAS, "id_kasy");
    }

    bistro = (id_kasy == 1) ? 1 : 0;

    printf("[KASJER %d PID=%d PPID=%d] Start procesu (strefa bistro=%d).\n",
           id_kasy, getpid(), getppid(), bistro);
    fflush(stdout);

    /* TODO: petle obslugi kolejki komunikatow i skalowanie kas */
    usleep(100000);

    printf("[KASJER %d PID=%d] Koniec pracy.\n", id_kasy, getpid());
    return 0;
}
