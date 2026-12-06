#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

int main(void) {
    ZasobyIPC ipc;
    int godzina;

    ipc_dolacz(&ipc);

    sem_opusc(ipc.sem_id, SEM_STAN);
    ipc.stacja->pid_kierownika = getpid();
    godzina = ipc.stacja->godzina_symulacji;
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, "KIEROWNIK",
                  "Zarejestrowano kierownika (godzina=%02d:00).", godzina);

    /* Miejsce na obsluge sterowania i sygnalow */
    usleep(120000);

    log_zdarzenie(ipc.sem_id, "KIEROWNIK", "Zakonczono zmiane.");
    ipc_odlacz(&ipc);
    return 0;
}
