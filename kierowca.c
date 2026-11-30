#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "common.h"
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
    Kierowca k;

    srand((unsigned int)(time(NULL) ^ getpid()));
    losuj_kierowce(&k);

    printf("[KIEROWCA PID=%d] %s | paliwo=%s | vip=%d | bistro=%d | zakupy=%d | zjazd=%d\n",
           k.pid, nazwa_pojazdu(k.typ_pojazdu), nazwa_paliwa(k.paliwo),
           k.vip, k.bistro, k.tylko_zakupy, k.zjazd_przed_zaplata);
    fflush(stdout);

    if (k.paliwo == PALIWO_CNG_LNG || k.paliwo == PALIWO_H2) {
        printf("[KIEROWCA PID=%d] Paliwo %s niedostepne - opuszczam stacje.\n",
               k.pid, nazwa_paliwa(k.paliwo));
        return 0;
    }

    usleep(50000);
    return 0;
}
