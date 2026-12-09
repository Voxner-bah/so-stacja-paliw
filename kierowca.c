#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

/* Wybor czynnej kasy o najkrotszej kolejce (z uwzglednieniem strefy bistro) */
static int wybierz_kase(const StanStacji *stacja, int wymaga_bistro) {
    int i;
    int najlepsza = -1;

    if (wymaga_bistro) {
        for (i = 0; i < LICZBA_KAS; i++) {
            if (stacja->kasy[i].czynna && stacja->kasy[i].strefa_bistro) {
                if (najlepsza == -1 ||
                    stacja->kasy[i].dlugosc_kolejki < stacja->kasy[najlepsza].dlugosc_kolejki) {
                    najlepsza = i;
                }
            }
        }
        if (najlepsza != -1) {
            return najlepsza;
        }
    }

    for (i = 0; i < LICZBA_KAS; i++) {
        if (stacja->kasy[i].czynna) {
            if (najlepsza == -1 ||
                stacja->kasy[i].dlugosc_kolejki < stacja->kasy[najlepsza].dlugosc_kolejki) {
                najlepsza = i;
            }
        }
    }

    return (najlepsza != -1) ? najlepsza : 0;
}

int main(void) {
    ZasobyIPC ipc;
    Kierowca k;
    KomunikatPlatnosci zadanie;
    KomunikatPotwierdzenia potwierdzenie;
    int aktywni;
    int skala_ms;
    int wybrana_kasa;
    int kolejka;
    int obsluzony = 0;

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
        /* Tymczasowy czas pobytu przed implementacja dystrybutorow */
        usleep((useconds_t)(skala_ms * 300));

        sem_opusc(ipc.sem_id, SEM_STAN);
        wybrana_kasa = wybierz_kase(ipc.stacja, k.bistro);
        ipc.stacja->kasy[wybrana_kasa].dlugosc_kolejki++;
        kolejka = ipc.stacja->kasy[wybrana_kasa].dlugosc_kolejki;
        sem_podnies(ipc.sem_id, SEM_STAN);

        log_zdarzenie(ipc.sem_id, "KIEROWCA",
                      "Ustawiam sie do kasy %d (kolejka=%d, vip=%d, bistro=%d).",
                      wybrana_kasa + 1, kolejka, k.vip, k.bistro);

        memset(&zadanie, 0, sizeof(zadanie));
        zadanie.mtype = k.vip ? MSG_TYP_VIP : MSG_TYP_ZWYKLY;
        zadanie.pid_kierowcy = k.pid;
        zadanie.id_kasy = wybrana_kasa + 1;
        zadanie.nr_stanowiska = -1;
        zadanie.paliwo = k.paliwo;
        zadanie.vip = k.vip;
        zadanie.bistro = k.bistro;
        zadanie.tylko_zakupy = k.tylko_zakupy;

        msg_wyslij(ipc.msg_kasy_id[wybrana_kasa], &zadanie,
                   sizeof(KomunikatPlatnosci) - sizeof(long));

        msg_odbierz(ipc.msg_odp_id, &potwierdzenie,
                    sizeof(KomunikatPotwierdzenia) - sizeof(long), (long)k.pid);

        log_zdarzenie(ipc.sem_id, "KIEROWCA",
                      "Oplacono w kasie %d (status=%d) - wyjazd ze stacji.",
                      potwierdzenie.id_kasy, potwierdzenie.status);
        obsluzony = 1;
    }

    sem_opusc(ipc.sem_id, SEM_STAN);
    ipc.stacja->aktywni_kierowcy--;
    if (obsluzony) {
        ipc.stacja->obsluzeni_kierowcy++;
    }
    sem_podnies(ipc.sem_id, SEM_STAN);

    sem_podnies(ipc.sem_id, SEM_WJAZD);
    ipc_odlacz(&ipc);
    return 0;
}
