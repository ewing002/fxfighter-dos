#ifndef WDSTACK_H
#define WDSTACK_H
#include <stdio.h>
/* az őrszem segédje: a főszál hívási láncának kiírása fagyáskor (Windows x64) */
void wd_stack_init(void);      /* a főszálból hívandó */
void wd_stack_dump(FILE *f);   /* a figyelő szálból: megállítja a főszálat, kiírja a vermét, továbbengedi */
#endif
