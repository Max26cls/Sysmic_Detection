/* =====================================================================
 * rtc.c : pilote de la RTC externe BQ32000 (Texas Instruments)
 *
 *  - Bus      : I2C1 (PB8 = SCL, PB9 = SDA), configuré dans le .ioc
 *  - Adresse  : 0x68 (7 bits)
 *  - Registres utilisés (tous codés en BCD) :
 *      0x00 secondes   (bit 7 = STOP : 1 = horloge arrêtée)
 *      0x01 minutes    (bit 7 = OF   : 1 = l'oscillateur s'est arrêté)
 *      0x02 heures     (bits 7-6 = siècle, non utilisés)
 *      0x03 jour de la semaine (1-7, non utilisé)
 *      0x04 date (1-31), 0x05 mois (1-12), 0x06 année (00-99)
 *
 *  La RTC garde l'heure grâce à sa pile, même carte éteinte.
 *  Plusieurs tâches peuvent lire l'heure (broadcast, serveur, FRAM...)
 *  -> chaque accès I2C est protégé par un mutex (comme la table des IP).
 * ===================================================================== */
#include "rtc.h"
#include "cmsis_os.h"
#include <stdio.h>

/* Handle de l'I2C1 : déclaré et initialisé par CubeMX dans main.c */
extern I2C_HandleTypeDef hi2c1;

/* La HAL veut l'adresse 7 bits décalée d'un cran à gauche
   (le bit 0 sert à indiquer lecture/écriture) : 0x68 -> 0xD0 */
#define RTC_ADRESSE  (0x68 << 1)
#define RTC_REG_SEC  0x00          /* 1er registre : on lit/écrit les 7 à la suite */

/* Mutex qui protège le bus I2C : une seule tâche à la fois parle à la RTC */
static SemaphoreHandle_t s_i2cMutex = NULL;

/* ---------------------------------------------------------------------
 * Conversions BCD <-> décimal
 * En BCD, chaque chiffre décimal occupe 4 bits :
 *   59 s'écrit 0x59 -> dizaines dans les 4 bits de poids fort (5),
 *                      unités   dans les 4 bits de poids faible (9).
 * --------------------------------------------------------------------- */
static uint8_t BcdVersDec(uint8_t b)
{
	return (uint8_t)((b >> 4) * 10U + (b & 0x0FU));   /* 0x59 -> 5*10 + 9 = 59 */
}

static uint8_t DecVersBcd(uint8_t d)
{
	return (uint8_t)(((d / 10U) << 4) | (d % 10U));   /* 59 -> (5<<4) | 9 = 0x59 */
}

/* ---------------------------------------------------------------------
 * RTC_Init : crée le mutex I2C.
 * À appeler une seule fois dans main(), AVANT le démarrage des tâches
 * (USER CODE BEGIN 2).
 * --------------------------------------------------------------------- */
void RTC_Init(void)
{
	s_i2cMutex = xSemaphoreCreateMutex();
}

/* ---------------------------------------------------------------------
 * RTC_Lire : lit l'heure dans la RTC et la range dans *h.
 * Retourne RTC_OK, ou RTC_ERREUR si la RTC ne répond pas.
 * --------------------------------------------------------------------- */
uint8_t RTC_Lire(Heure_t *h)
{
	uint8_t r[7];              /* les 7 registres 0x00 à 0x06 */
	HAL_StatusTypeDef st;

	/* Lecture des 7 registres en une seule transaction I2C
	   (la RTC avance toute seule d'un registre à l'autre) */
	xSemaphoreTake(s_i2cMutex, portMAX_DELAY);       /* on prend le bus */
	st = HAL_I2C_Mem_Read(&hi2c1, RTC_ADRESSE, RTC_REG_SEC,
	                      I2C_MEMADD_SIZE_8BIT, r, 7, 100);  /* timeout 100 ms */
	xSemaphoreGive(s_i2cMutex);                      /* on le rend */

	if (st != HAL_OK) return RTC_ERREUR;

	/* On masque les bits qui ne font pas partie de la valeur,
	   puis on convertit le BCD en décimal */
	h->sec   = BcdVersDec(r[0] & 0x7F);   /* enlève le bit STOP        */
	h->min   = BcdVersDec(r[1] & 0x7F);   /* enlève le bit OF          */
	h->heure = BcdVersDec(r[2] & 0x3F);   /* enlève les bits de siècle */
	                                       /* r[3] = jour semaine : ignoré */
	h->jour  = BcdVersDec(r[4] & 0x3F);
	h->mois  = BcdVersDec(r[5] & 0x1F);
	h->annee = 2000U + BcdVersDec(r[6]);  /* la RTC ne stocke que 00-99 */
	return RTC_OK;
}

/* ---------------------------------------------------------------------
 * RTC_Ecrire : met l'heure *h dans la RTC (sera utilisé avec le NTP).
 * Retourne RTC_OK, ou RTC_ERREUR si la RTC ne répond pas.
 * --------------------------------------------------------------------- */
uint8_t RTC_Ecrire(const Heure_t *h)
{
	uint8_t r[7];
	HAL_StatusTypeDef st;

	/* Conversion décimal -> BCD, registre par registre */
	r[0] = DecVersBcd(h->sec);           /* bit STOP à 0 : l'horloge tourne    */
	r[1] = DecVersBcd(h->min);           /* bit OF à 0 : on efface le défaut   */
	r[2] = DecVersBcd(h->heure);         /* format 24 h                        */
	r[3] = 1;                            /* jour de la semaine : pas utilisé   */
	r[4] = DecVersBcd(h->jour);
	r[5] = DecVersBcd(h->mois);
	r[6] = DecVersBcd((uint8_t)(h->annee - 2000U));   /* 2026 -> 26 -> 0x26 */

	/* Écriture des 7 registres en une seule transaction I2C */
	xSemaphoreTake(s_i2cMutex, portMAX_DELAY);
	st = HAL_I2C_Mem_Write(&hi2c1, RTC_ADRESSE, RTC_REG_SEC,
	                       I2C_MEMADD_SIZE_8BIT, r, 7, 100);
	xSemaphoreGive(s_i2cMutex);

	return (st == HAL_OK) ? RTC_OK : RTC_ERREUR;
}

/* ---------------------------------------------------------------------
 * RTC_Horodatage : écrit l'heure au format des JSON du projet
 *                  (ISO 8601, UTC) : "2026-12-17T14:35:00Z"
 * buf doit faire au moins 21 caractères (24 conseillé).
 * --------------------------------------------------------------------- */
void RTC_Horodatage(char *buf, uint32_t taille)
{
	Heure_t h;

	if (RTC_Lire(&h) != RTC_OK)
	{
		/* RTC absente ou débranchée : heure "zéro" pour rester lisible */
		snprintf(buf, taille, "1970-01-01T00:00:00Z");
		return;
	}
	snprintf(buf, taille, "%04u-%02u-%02uT%02u:%02u:%02uZ",
			h.annee, h.mois, h.jour, h.heure, h.min, h.sec);
}
