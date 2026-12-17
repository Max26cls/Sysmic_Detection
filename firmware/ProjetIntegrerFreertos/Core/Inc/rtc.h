/* rtc.h : RTC externe BQ32000 sur I2C1 (adresse 0x68) */
#ifndef RTC_H
#define RTC_H

#include "main.h"

typedef struct {
	uint8_t  sec;    /* 0-59  */
	uint8_t  min;    /* 0-59  */
	uint8_t  heure;  /* 0-23  */
	uint8_t  jour;   /* 1-31  */
	uint8_t  mois;   /* 1-12  */
	uint16_t annee;  /* 2000-2099 */
} Heure_t;

#define RTC_OK      0
#define RTC_ERREUR  1

void    RTC_Init(void);                            /* crée le mutex I2C        */
uint8_t RTC_Lire(Heure_t *h);                      /* lit l'heure dans la RTC  */
uint8_t RTC_Ecrire(const Heure_t *h);              /* met l'heure dans la RTC  */
void    RTC_Horodatage(char *buf, uint32_t taille); /* "2026-12-17T14:35:00Z"  */

#endif
