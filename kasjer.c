#include <stdio.h>
#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

int main(int argc, char *argv[]) {
    ZasobyIPC ipc;
    int id_kasy = 1;
    int indeks;
    int czynna;
    int bistro;
    char rola[16];

    if (argc >= 2) {
        id_kasy = wczytaj_int(argv[1], 1, LICZBA_KAS, "id_kasy");
    }
    indeks = id_kasy - 1;
    snprintf(rola, sizeof(rola), "KASJER %d", id_kasy);

    ipc_dolacz(&ipc);

    sem_opusc(ipc.sem_id, SEM_STAN);
    ipc.stacja->kasy[indeks].pid_kasjera = getpid();
    czynna = ipc.stacja->kasy[indeks].czynna;
    bistro = ipc.stacja->kasy[indeks].strefa_bistro;
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, rola,
                  "Start stanowiska (czynna=%d, bistro=%d).", czynna, bistro);

    /* Miejsce na obsluge kolejki komunikatow i skalowanie kas */
    usleep(120000);

    log_zdarzenie(ipc.sem_id, rola, "Koniec pracy.");
    ipc_odlacz(&ipc);
    return 0;
}
