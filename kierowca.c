#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

static volatile sig_atomic_t g_pozar = 0;
static volatile sig_atomic_t g_zmiana_stanowisk = 0;

/* Handler alarmu pozarowego oraz powiadomienia o zmianie stanu stanowisk */
static void obsluga_sygnalu(int sig) {
    if (sig == SIGINT || sig == SIGQUIT) {
        g_pozar = 1;
    } else if (sig == SIGALRM) {
        g_zmiana_stanowisk = 1;
    }
}

/* Rejestracja sygnalow w procesie kierowcy bez SA_RESTART */
static void zarejestruj_sygnaly(void) {
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluga_sygnalu;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGINT)");
    }
    if (sigaction(SIGQUIT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGQUIT)");
    }
    if (sigaction(SIGALRM, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGALRM)");
    }
}

/* Sprawdzenie czy ogloszono alarm pozarowy */
static int czy_pozar(const ZasobyIPC *ipc) {
    return (g_pozar || ipc->stacja->alarm_pozarowy) ? 1 : 0;
}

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

/* Sprawdzenie czy stanowisko o indeksie idx (0..9) obsluguje dany pojazd i paliwo */
static int stanowisko_pasuje(int idx, const Kierowca *k) {
    if (k->paliwo == PALIWO_EV || k->typ_pojazdu == POJAZD_ELEKTRYCZNY) {
        return (idx >= LICZBA_DYSTRYBUTOROW && idx < LICZBA_STANOWISK);
    }
    if (k->typ_pojazdu == POJAZD_CIEZAROWY || k->typ_pojazdu == POJAZD_AUTOBUS) {
        return (idx == 7); /* Stanowisko 8: wylacznie ciezarowki i autobusy (B7/B10) */
    }
    if (k->paliwo == PALIWO_LPG) {
        return (idx == 6); /* Stanowisko 7: jedyne z LPG */
    }
    if (k->paliwo == PALIWO_E5 || k->paliwo == PALIWO_E10 ||
        k->paliwo == PALIWO_B7 || k->paliwo == PALIWO_B10) {
        return (idx >= 0 && idx <= 6); /* Stanowiska 1-7 dla aut osobowych */
    }
    return 0;
}

/* Wybor pasujacego otwartego stanowiska o najkrotszej kolejce */
static int wybierz_stanowisko(const StanStacji *stacja, const Kierowca *k) {
    int i;
    int najlepsze = -1;
    int min_obciazenie = 0;

    for (i = 0; i < LICZBA_STANOWISK; i++) {
        int obciazenie;
        if (!stanowisko_pasuje(i, k) || !stacja->stanowiska[i].otwarte) {
            continue;
        }
        obciazenie = stacja->stanowiska[i].dlugosc_kolejki +
                     stacja->stanowiska[i].zajete +
                     (stacja->stanowiska[i].licznik_zero ? 0 : 1);
        if (najlepsze == -1 || obciazenie < min_obciazenie) {
            najlepsze = i;
            min_obciazenie = obciazenie;
        }
    }

    return najlepsze;
}

/* Zajecie miejsca na parkingu z wyzszym priorytetem dla tankujacych przed zaplata */
static int parking_zajmij(ZasobyIPC *ipc, int priorytet) {
    int zajete;
    int sem_kolejki = priorytet ? SEM_PARKING_PRIO : SEM_PARKING_BISTRO;

    if (czy_pozar(ipc)) {
        return -1;
    }

    sem_opusc(ipc->sem_id, SEM_STAN);
    if (ipc->stacja->alarm_pozarowy) {
        sem_podnies(ipc->sem_id, SEM_STAN);
        return -1;
    }
    if (ipc->stacja->zajete_miejsca_parkingowe < MIEJSCA_PARKINGOWE &&
        (priorytet || ipc->stacja->czekajacy_parking_prio == 0)) {
        ipc->stacja->zajete_miejsca_parkingowe++;
        zajete = ipc->stacja->zajete_miejsca_parkingowe;
        sem_podnies(ipc->sem_id, SEM_STAN);
        return zajete;
    }

    if (priorytet) {
        ipc->stacja->czekajacy_parking_prio++;
    } else {
        ipc->stacja->czekajacy_parking_bistro++;
    }
    sem_podnies(ipc->sem_id, SEM_STAN);

    log_zdarzenie(ipc->sem_id, "KIEROWCA",
                  priorytet ? "Parking pelny - czekam z PRIORYTETEM (po tankowaniu)."
                            : "Parking pelny - czekam w kolejce bistro.");

    while (sem_opusc_przerywalny(ipc->sem_id, sem_kolejki) == -1) {
        if (czy_pozar(ipc)) {
            sem_opusc(ipc->sem_id, SEM_STAN);
            if (priorytet && ipc->stacja->czekajacy_parking_prio > 0) {
                ipc->stacja->czekajacy_parking_prio--;
            } else if (!priorytet && ipc->stacja->czekajacy_parking_bistro > 0) {
                ipc->stacja->czekajacy_parking_bistro--;
            }
            sem_podnies(ipc->sem_id, SEM_STAN);
            return -1;
        }
    }

    sem_opusc(ipc->sem_id, SEM_STAN);
    zajete = ipc->stacja->zajete_miejsca_parkingowe;
    sem_podnies(ipc->sem_id, SEM_STAN);
    return zajete;
}

/* Zwolnienie miejsca na parkingu z przekazaniem pierwszenstwa tankujacym */
static int parking_zwolnij(ZasobyIPC *ipc) {
    int zajete;

    sem_opusc(ipc->sem_id, SEM_STAN);
    if (ipc->stacja->czekajacy_parking_prio > 0) {
        ipc->stacja->czekajacy_parking_prio--;
        sem_podnies(ipc->sem_id, SEM_PARKING_PRIO);
    } else if (ipc->stacja->czekajacy_parking_bistro > 0) {
        ipc->stacja->czekajacy_parking_bistro--;
        sem_podnies(ipc->sem_id, SEM_PARKING_BISTRO);
    } else if (ipc->stacja->zajete_miejsca_parkingowe > 0) {
        ipc->stacja->zajete_miejsca_parkingowe--;
    }
    zajete = ipc->stacja->zajete_miejsca_parkingowe;
    sem_podnies(ipc->sem_id, SEM_STAN);
    return zajete;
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

/* Ustawienie sie do kasy, wyslanie zadania platnosci i odbior potwierdzenia (1=oplacono, 0=pozar) */
static int zaplac_w_kasie(ZasobyIPC *ipc, const Kierowca *k, int nr_stanowiska) {
    KomunikatPlatnosci zadanie;
    KomunikatPotwierdzenia potwierdzenie;
    ZmianaKas zmiana;
    int wybrana_kasa;
    int kolejka;

    if (czy_pozar(ipc)) {
        return 0;
    }

    sem_opusc(ipc->sem_id, SEM_STAN);
    if (ipc->stacja->alarm_pozarowy) {
        sem_podnies(ipc->sem_id, SEM_STAN);
        return 0;
    }
    wybrana_kasa = wybierz_kase(ipc->stacja, k->bistro);
    ipc->stacja->kasy[wybrana_kasa].dlugosc_kolejki++;
    kolejka = ipc->stacja->kasy[wybrana_kasa].dlugosc_kolejki;
    sem_podnies(ipc->sem_id, SEM_STAN);

    log_zdarzenie(ipc->sem_id, "KIEROWCA",
                  "Ustawiam sie do kasy %d (kolejka=%d, vip=%d, bistro=%d).",
                  wybrana_kasa + 1, kolejka, k->vip, k->bistro);

    /* Jesli kolejka przekroczyla 5 osob, otwieramy kolejna kase (max 3) */
    if (kolejka > 5 && ipc_skaluj_kasy(ipc, 1, 0, &zmiana) && zmiana.otwarta_kasa > 0) {
        log_zdarzenie(ipc->sem_id, "KIEROWCA",
                      "Kolejka > 5 osob - otwarto kase %d (K=%d, N=%d, godz=%02d:00).",
                      zmiana.otwarta_kasa, zmiana.suma_kolejek,
                      zmiana.czynne_kasy, zmiana.godzina);
    }

    memset(&zadanie, 0, sizeof(zadanie));
    zadanie.mtype = k->vip ? MSG_TYP_VIP : MSG_TYP_ZWYKLY;
    zadanie.pid_kierowcy = k->pid;
    zadanie.id_kasy = wybrana_kasa + 1;
    zadanie.nr_stanowiska = nr_stanowiska;
    zadanie.paliwo = k->paliwo;
    zadanie.vip = k->vip;
    zadanie.bistro = k->bistro;
    zadanie.tylko_zakupy = k->tylko_zakupy;

    while (msg_wyslij_przerywalny(ipc->msg_kasy_id[wybrana_kasa], &zadanie,
                                  sizeof(KomunikatPlatnosci) - sizeof(long)) == -1) {
        if (czy_pozar(ipc)) {
            sem_opusc(ipc->sem_id, SEM_STAN);
            if (ipc->stacja->kasy[wybrana_kasa].dlugosc_kolejki > 0) {
                ipc->stacja->kasy[wybrana_kasa].dlugosc_kolejki--;
            }
            sem_podnies(ipc->sem_id, SEM_STAN);
            return 0;
        }
    }

    while (msg_odbierz_przerywalny(ipc->msg_odp_id, &potwierdzenie,
                                   sizeof(KomunikatPotwierdzenia) - sizeof(long),
                                   (long)k->pid) == -1) {
        if (czy_pozar(ipc)) {
            return 0;
        }
    }

    log_zdarzenie(ipc->sem_id, "KIEROWCA",
                  "Oplacono w kasie %d (status=%d).",
                  potwierdzenie.id_kasy, potwierdzenie.status);
}

int main(void) {
    ZasobyIPC ipc;
    Kierowca k;
    int aktywni;
    int skala_ms;
    int obsluzony = 0;

    zarejestruj_sygnaly();
    srand((unsigned int)(time(NULL) ^ (getpid() * 31)));
    losuj_kierowce(&k);

    ipc_dolacz(&ipc);

    /* Oczekiwanie na wolne miejsce w ramach limitu max_kierowcow */
    while (sem_opusc_przerywalny(ipc.sem_id, SEM_WJAZD) == -1) {
        if (czy_pozar(&ipc)) {
            ipc_odlacz(&ipc);
            return 0;
        }
    }

    sem_opusc(ipc.sem_id, SEM_STAN);
    if (!ipc.stacja->stacja_otwarta || ipc.stacja->alarm_pozarowy || g_pozar) {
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
    } else if (k.tylko_zakupy) {
        int zajete_park = parking_zajmij(&ipc, 0);
        if (zajete_park == -1) {
            log_zdarzenie(ipc.sem_id, "KIEROWCA",
                          "ALARM POZAROWY - ewakuacja z kolejki na parking (bistro).");
        } else {
            log_zdarzenie(ipc.sem_id, "KIEROWCA",
                          "Zaparkowano (tylko bistro, zajete=%d/%d).",
                          zajete_park, MIEJSCA_PARKINGOWE);

            if (zaplac_w_kasie(&ipc, &k, -1)) {
                obsluzony = 1;
            } else {
                log_zdarzenie(ipc.sem_id, "KIEROWCA",
                              "ALARM POZAROWY - ewakuacja z pawilonu (bistro).");
            }

        zajete_park = parking_zwolnij(&ipc);
        log_zdarzenie(ipc.sem_id, "KIEROWCA",
                      "Wyjazd z parkingu (zajete=%d/%d) - opuszczenie stacji.",
                      zajete_park, MIEJSCA_PARKINGOWE);
        obsluzony = 1;
    } else {
        int nr_st;
        int kolejka_st;
        int licznik_byl_zero;
        int minuty_sym;
        int czas_ms;

        sem_opusc(ipc.sem_id, SEM_STAN);
        nr_st = wybierz_stanowisko(ipc.stacja, &k);
        if (nr_st != -1) {
            ipc.stacja->stanowiska[nr_st].dlugosc_kolejki++;
            kolejka_st = ipc.stacja->stanowiska[nr_st].dlugosc_kolejki;
        } else {
            kolejka_st = 0;
        }
        sem_podnies(ipc.sem_id, SEM_STAN);

        if (nr_st == -1) {
            log_zdarzenie(ipc.sem_id, "KIEROWCA",
                          "Brak otwartego stanowiska dla %s (%s) - wyjazd.",
                          nazwa_pojazdu(k.typ_pojazdu), nazwa_paliwa(k.paliwo));
        } else {
            log_zdarzenie(ipc.sem_id, "KIEROWCA",
                          "Kolejka do stanowiska %d (dlugosc=%d, %s/%s).",
                          nr_st + 1, kolejka_st,
                          nazwa_pojazdu(k.typ_pojazdu), nazwa_paliwa(k.paliwo));

            /* 1. Oczekiwanie na fizyczne zwolnienie stanowiska */
            sem_opusc(ipc.sem_id, SEM_MIEJSCE(nr_st));

            sem_opusc(ipc.sem_id, SEM_STAN);
            licznik_byl_zero = ipc.stacja->stanowiska[nr_st].licznik_zero;
            sem_podnies(ipc.sem_id, SEM_STAN);

            if (!licznik_byl_zero) {
                log_zdarzenie(ipc.sem_id, "KIEROWCA",
                              "Podjechano pod stanowisko %d - czekam na wyzerowanie licznika 0.00.",
                              nr_st + 1);
            }

            /* 2. Oczekiwanie na wyzerowanie licznika 0.00 przez kase */
            sem_opusc(ipc.sem_id, SEM_LICZNIK(nr_st));

            sem_opusc(ipc.sem_id, SEM_STAN);
            if (ipc.stacja->stanowiska[nr_st].dlugosc_kolejki > 0) {
                ipc.stacja->stanowiska[nr_st].dlugosc_kolejki--;
            }
            ipc.stacja->stanowiska[nr_st].zajete = 1;
            ipc.stacja->stanowiska[nr_st].licznik_zero = 0;
            ipc.stacja->stanowiska[nr_st].obecny_kierowca = k.pid;
            sem_podnies(ipc.sem_id, SEM_STAN);

            if (k.paliwo == PALIWO_EV) {
                minuty_sym = 40 + (rand() % 21); /* 40-60 min symulacyjnych */
            } else {
                minuty_sym = 3 + (rand() % 4);   /* 3-6 min symulacyjnych */
            }
            czas_ms = (minuty_sym * skala_ms + 9) / 10;

            log_zdarzenie(ipc.sem_id, "KIEROWCA",
                          "Start %s na stanowisku %d (licznik=0.00, czas=%d min sym.).",
                          (k.paliwo == PALIWO_EV) ? "ladowania EV" : "tankowania",
                          nr_st + 1, minuty_sym);

            spij_ms(czas_ms);

            if (k.zjazd_przed_zaplata) {
                int zajete_park;

                /* Zwolnienie fizycznego miejsca, ale licznik pozostaje zablokowany do zaplaty */
                sem_opusc(ipc.sem_id, SEM_STAN);
                ipc.stacja->stanowiska[nr_st].zajete = 0;
                ipc.stacja->stanowiska[nr_st].obecny_kierowca = 0;
                sem_podnies(ipc.sem_id, SEM_STAN);
                sem_podnies(ipc.sem_id, SEM_MIEJSCE(nr_st));

                log_zdarzenie(ipc.sem_id, "KIEROWCA",
                              "Zjazd ze stanowiska %d na parking przed zaplata (licznik zablokowany).",
                              nr_st + 1);

                zajete_park = parking_zajmij(&ipc, 1);
                log_zdarzenie(ipc.sem_id, "KIEROWCA",
                              "Zaparkowano przed zaplata (zajete=%d/%d).",
                              zajete_park, MIEJSCA_PARKINGOWE);

                zaplac_w_kasie(&ipc, &k, nr_st);

                zajete_park = parking_zwolnij(&ipc);
                log_zdarzenie(ipc.sem_id, "KIEROWCA",
                              "Wyjazd z parkingu (zajete=%d/%d) - opuszczenie stacji.",
                              zajete_park, MIEJSCA_PARKINGOWE);
            } else {
                if (zaplac_w_kasie(&ipc, &k, nr_st)) {
                    obsluzony = 1;
                } else {
                    log_zdarzenie(ipc.sem_id, "KIEROWCA",
                                  "ALARM POZAROWY - ewakuacja z pawilonu bez zaplaty.");
                }

                sem_opusc(ipc.sem_id, SEM_STAN);
                ipc.stacja->stanowiska[nr_st].zajete = 0;
                ipc.stacja->stanowiska[nr_st].obecny_kierowca = 0;
                sem_podnies(ipc.sem_id, SEM_STAN);
                sem_podnies(ipc.sem_id, SEM_MIEJSCE(nr_st));

                log_zdarzenie(ipc.sem_id, "KIEROWCA",
                              "Zwolniono stanowisko %d - wyjazd ze stacji.", nr_st + 1);
            }
        }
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
