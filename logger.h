#ifndef LOGGER_H
#define LOGGER_H

/* Wyzerowanie pliku logow na starcie symulacji */
void log_inicjalizuj(void);

/* Zsynchronizowany zapis wpisu do pliku logow i na terminal */
void log_zdarzenie(int sem_id, const char *rola, const char *format, ...);

#endif
