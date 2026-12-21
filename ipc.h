#ifndef IPC_H
#define IPC_H

#include <stddef.h>
#include "common.h"

/* Uchwyty zasobow IPC procesu */
typedef struct {
    int shm_id;
    int sem_id;
    int msg_kasy_id[LICZBA_KAS];
    int msg_odp_id;
    StanStacji *stacja;
} ZasobyIPC;

/* Tworzenie i usuwanie zasobow IPC */
void ipc_utworz(ZasobyIPC *ipc, int max_kierowcow);
void ipc_usun(ZasobyIPC *ipc);

/* Dolaczanie i odlaczanie zasobow IPC */
void ipc_dolacz(ZasobyIPC *ipc);
void ipc_odlacz(ZasobyIPC *ipc);

/* Operacje P i V na semaforach */
void sem_opusc(int sem_id, int nr_semafora);
int sem_opusc_przerywalny(int sem_id, int nr_semafora);
void sem_podnies(int sem_id, int nr_semafora);

/* Wynik oceny otwierania lub zamykania kas */
typedef struct {
    int otwarta_kasa;    /* Numer kasy 1..LICZBA_KAS lub 0 */
    int zamknieta_kasa;  /* Numer kasy 1..LICZBA_KAS lub 0 */
    int suma_kolejek;    /* Laczna liczba klientow K */
    int czynne_kasy;     /* Liczba czynnych kas N po zmianie */
    int godzina;         /* Bieżąca godzina symulacji */
} ZmianaKas;

/* Operacje na kolejkach komunikatow System V */
void msg_wyslij(int msg_id, const void *komunikat, size_t rozmiar_danych);
int msg_wyslij_przerywalny(int msg_id, const void *komunikat, size_t rozmiar_danych);
void msg_odbierz(int msg_id, void *komunikat, size_t rozmiar_danych, long typ);
int msg_odbierz_przerywalny(int msg_id, void *komunikat, size_t rozmiar_danych, long typ);

/* Dynamiczne otwieranie (>5 osob) i zamykanie (K/(N-1)<5) kas z uwzglednieniem godziny */
int ipc_skaluj_kasy(ZasobyIPC *ipc, int pozwol_otworzyc, int pozwol_zamknac, ZmianaKas *wynik);

#endif
