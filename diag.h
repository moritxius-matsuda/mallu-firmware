/* Service mode (hold SIDE 1 while switching on), see diag.c */
#ifndef DIAG_H
#define DIAG_H

#include <stdbool.h>

bool DIAG_Requested(void);   // SIDE 1 held right now
void DIAG_Run(void);         // never returns (EXIT restarts the radio)

#endif
