#ifndef COMMON_H
#define COMMON_H

#include <sys/types.h>

#define LICZBA_DYSTRYBUTOROW 8
#define LICZBA_LADOWAREK 2
#define LICZBA_STANOWISK (LICZBA_DYSTRYBUTOROW + LICZBA_LADOWAREK)
#define MIEJSCA_PARKINGOWE 10
#define LICZBA_KAS 3
#define MAX_KIEROWCOW_DOMYSLNIE 100
#define SKALA_CZASU_DOMYSLNIE_MS 100

/* Sciezki plikow IPC i logow */
#define PLIK_KLUCZA_IPC "./stacja.key"
#define PLIK_LOGU "./symulacja.log"
#define IPC_PROJ_SHM 'M'
#define IPC_PROJ_SEM 'S'
#define IPC_PROJ_MSG_KASA_BAZA 'A'
#define IPC_PROJ_MSG_ODP 'R'
#define IPC_UPRAWNIENIA 0600

/* Typy komunikatow platnosci (nizsza wartosc = wyzszy priorytet w msgrcv) */
#define MSG_TYP_VIP    1L
#define MSG_TYP_ZWYKLY 2L
#define MSG_TYP_KONIEC 3L

/* Indeksy semaforow w zbiorze System V */
typedef enum {
    SEM_STAN = 0,                                           /* Muteks ochrony pamieci dzielonej */
    SEM_LOG,                                                /* Muteks zapisu do pliku logow */
    SEM_WJAZD,                                              /* Limit jednoczesnie obecnych kierowcow na stacji */
    SEM_PARKING_PRIO,                                       /* Kolejka na parking: priorytet dla tankujacych */
    SEM_PARKING_BISTRO,                                     /* Kolejka na parking: klienci tylko do bistro */
    SEM_MIEJSCE_BAZA,                                       /* Fizyczne miejsca stanowisk [0..LICZBA_STANOWISK-1] */
    SEM_LICZNIK_BAZA = SEM_MIEJSCE_BAZA + LICZBA_STANOWISK, /* Liczniki 0.00 stanowisk [0..LICZBA_STANOWISK-1] */
    SEM_LICZBA = SEM_LICZNIK_BAZA + LICZBA_STANOWISK
} IndeksSemafora;

#define SEM_MIEJSCE(i) (SEM_MIEJSCE_BAZA + (i))
#define SEM_LICZNIK(i) (SEM_LICZNIK_BAZA + (i))

/* Rodzaje paliw i napedow */
typedef enum {
    PALIWO_BRAK = 0,
    PALIWO_E5,
    PALIWO_E10,
    PALIWO_B7,
    PALIWO_B10,
    PALIWO_LPG,
    PALIWO_CNG_LNG,
    PALIWO_H2,
    PALIWO_EV
} RodzajPaliwa;

/* Typy pojazdow wjezdzajacych na stacje */
typedef enum {
    POJAZD_OSOBOWY = 0,
    POJAZD_CIEZAROWY,
    POJAZD_AUTOBUS,
    POJAZD_ELEKTRYCZNY
} TypPojazdu;

/* Stan pojedynczego dystrybutora lub ladowarki */
typedef struct {
    int id;
    int otwarte;
    int zajete;
    int licznik_zero;
    int dlugosc_kolejki;
    pid_t obecny_kierowca;
} Stanowisko;

/* Stan pojedynczej kasy w pawilonie */
typedef struct {
    int id;
    int czynna;
    int strefa_bistro;
    int dlugosc_kolejki;
    pid_t pid_kasjera;
} Kasa;

/* Dane pojedynczego kierowcy */
typedef struct {
    pid_t pid;
    TypPojazdu typ_pojazdu;
    RodzajPaliwa paliwo;
    int vip;
    int bistro;
    int tylko_zakupy;
    int zjazd_przed_zaplata;
} Kierowca;

/* Zadanie platnosci wysylane od kierowcy do wybranej kasy */
typedef struct {
    long mtype;
    pid_t pid_kierowcy;
    int id_kasy;
    int nr_stanowiska;
    RodzajPaliwa paliwo;
    int vip;
    int bistro;
    int tylko_zakupy;
} KomunikatPlatnosci;

/* Potwierdzenie zaplaty wysylane z kasy do kierowcy (mtype = pid_kierowcy) */
typedef struct {
    long mtype;
    int id_kasy;
    int status;
} KomunikatPotwierdzenia;

/* Glowna struktura stanu stacji */
typedef struct {
    Stanowisko stanowiska[LICZBA_STANOWISK];
    Kasa kasy[LICZBA_KAS];
    pid_t pid_main;
    pid_t pid_kierownika;
    pid_t pgid_symulacji;
    int zajete_miejsca_parkingowe;
    int czekajacy_parking_prio;
    int czekajacy_parking_bistro;
    int aktywni_kierowcy;
    int obsluzeni_kierowcy;
    int max_kierowcow;
    int czynne_kasy;
    int godzina_symulacji;
    int skala_czasu_ms;
    int stacja_otwarta;
    int alarm_pozarowy;
    int sygnal_stanowisko;
} StanStacji;

#endif
