#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

/* Losowanie atrybutow kierowcy */
static void losuj_kierowce(Kierowca *k) {
    int los;

    k->pid = getpid();
    k->vip = (rand() % 1000 < 3) ? 1 : 0;
    k->tylko_zakupy = (rand() % 100 < 2) ? 1 : 0;

    if (k->tylko_zakupy) {
        k->typ_pojazdu = POJAZD_OSOBOWY;
        k->paliwo = PALIWO_BRAK;
        k->bistro = 1;
        k->zjazd_przed_zaplata = 0;
        return;
    }

    k->bistro = (rand() % 100 < 20) ? 1 : 0;
    k->zjazd_przed_zaplata = (rand() % 100 < 2) ? 1 : 0;

    los = rand() % 100;
    if (los < 12) {
        k->typ_pojazdu = POJAZD_CIEZAROWY;
        k->paliwo = (rand() % 2 == 0) ? PALIWO_B7 : PALIWO_B10;
    } else if (los < 20) {
        k->typ_pojazdu = POJAZD_AUTOBUS;
        k->paliwo = (rand() % 2 == 0) ? PALIWO_B7 : PALIWO_B10;
    } else if (los < 32) {
        k->typ_pojazdu = POJAZD_ELEKTRYCZNY;
        k->paliwo = PALIWO_EV;
    } else {
        RodzajPaliwa paliwa_osobowe[] = {
            PALIWO_E5, PALIWO_E10, PALIWO_B7, PALIWO_B10,
            PALIWO_LPG, PALIWO_CNG_LNG, PALIWO_H2
        };
        k->typ_pojazdu = POJAZD_OSOBOWY;
        k->paliwo = paliwa_osobowe[rand() % 7];
    }
}

int main(void) {
    ZasobyIPC ipc;
    Kierowca k;
    int aktywni;
    int skala_ms;

    srand((unsigned int)(time(NULL) ^ getpid()));
    losuj_kierowce(&k);

    ipc_dolacz(&ipc);

    /* Oczekiwanie na wolne miejsce w ramach limitu max_kierowcow */
    sem_opusc(ipc.sem_id, SEM_WJAZD);

    sem_opusc(ipc.sem_id, SEM_STAN);
    if (!ipc.stacja->stacja_otwarta || ipc.stacja->alarm_pozarowy) {
        sem_podnies(ipc.sem_id, SEM_STAN);
        sem_podnies(ipc.sem_id, SEM_WJAZD);
        ipc_odlacz(&ipc);
        return 0;
    }
    ipc.stacja->aktywni_kierowcy++;
    aktywni = ipc.stacja->aktywni_kierowcy;
    skala_ms = ipc.stacja->skala_czasu_ms;
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, "KIEROWCA",
                  "Wjazd: %s | paliwo=%s | vip=%d | bistro=%d | zakupy=%d | zjazd=%d (na stacji=%d)",
                  nazwa_pojazdu(k.typ_pojazdu), nazwa_paliwa(k.paliwo),
                  k.vip, k.bistro, k.tylko_zakupy, k.zjazd_przed_zaplata, aktywni);

    if (k.paliwo == PALIWO_CNG_LNG || k.paliwo == PALIWO_H2) {
        log_zdarzenie(ipc.sem_id, "KIEROWCA",
                      "Paliwo %s niedostepne - natychmiastowy wyjazd.", nazwa_paliwa(k.paliwo));
    } else {
        /* Tymczasowy czas pobytu przed implementacja dystrybutorow i kas */
        usleep((useconds_t)(skala_ms * 500));
    }

    sem_opusc(ipc.sem_id, SEM_STAN);
    ipc.stacja->aktywni_kierowcy--;
    ipc.stacja->obsluzeni_kierowcy++;
    sem_podnies(ipc.sem_id, SEM_STAN);

    sem_podnies(ipc.sem_id, SEM_WJAZD);
    ipc_odlacz(&ipc);
    return 0;
}
