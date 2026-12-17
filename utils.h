#ifndef UTILS_H
#define UTILS_H

#include <signal.h>
#include "common.h"

/* Obsluga bledu funkcji systemowej z uzyciem errno i perror */
void blad_systemowy(const char *komunikat);

/* Walidacja i konwersja liczby calkowitej z zakresu [min, max] */
int wczytaj_int(const char *tekst, int min, int max, const char *nazwa_parametru);

/* Sprawdzenie limitu procesow uzytkownika (RLIMIT_NPROC) */
void sprawdz_limit_procesow(int planowane_procesy);

/* Opoznienie w milisekundach odporne na EINTR */
void spij_ms(int ms);

/* Opoznienie przerywane gdy ustawiona zostanie flaga (np. alarm pozarowy) */
int spij_ms_przerywalne(int ms, const volatile sig_atomic_t *flaga_przerwania);

/* Nazwy tekstowe do logow i diagnostyki */
const char *nazwa_paliwa(RodzajPaliwa p);
const char *nazwa_pojazdu(TypPojazdu t);

#endif
