CC = gcc
CFLAGS = -Wall -Wextra -std=gnu99

TARGETS = main kierownik kasjer kierowca

all: $(TARGETS)

utils.o: utils.c utils.h common.h
	$(CC) $(CFLAGS) -c utils.c -o utils.o

main: main.c utils.o common.h utils.h
	$(CC) $(CFLAGS) main.c utils.o -o main

kierownik: kierownik.c utils.o common.h utils.h
	$(CC) $(CFLAGS) kierownik.c utils.o -o kierownik

kasjer: kasjer.c utils.o common.h utils.h
	$(CC) $(CFLAGS) kasjer.c utils.o -o kasjer

kierowca: kierowca.c utils.o common.h utils.h
	$(CC) $(CFLAGS) kierowca.c utils.o -o kierowca

clean:
	rm -f $(TARGETS) *.o
