/*
 * broadcast.h
 *
 *  Created on: 7 déc. 2026
 *      Author: noefu
 *
 *  Étape 2 : message de présence envoyé en UDP broadcast avec l'API netconn.
 */

#ifndef INC_BROADCAST_H_
#define INC_BROADCAST_H_

/* Adresse de broadcast du réseau 192.168.1.0/28 et port imposé par l'énoncé */
#define BROADCAST_IP          "192.168.1.15"
#define BROADCAST_PORT        12345U

/* Période d'envoi du message de présence, en ms */
#define BROADCAST_PERIODE_MS  30000U

/* Taille max du message JSON */
#define BROADCAST_TAILLE_MAX  160U

/* Codes de retour */
#define BROADCAST_OK       0
#define BROADCAST_ERREUR  -1

/* Crée la connexion UDP. Une seule fois, quand LwIP est prêt. */
int Broadcast_Init(void);

/* Construit le JSON de présence et l'envoie en broadcast. */
int Broadcast_Envoyer(void);

/* ===================== Écoute des présences ===================== */
#include <stdint.h>
#include "lwip/ip_addr.h"

#define NB_NOEUDS_MAX      14       /* 14 IP possibles en /28              */
#define NOEUD_TIMEOUT_MS   90000    /* carte retirée après 1 min 30 muette */

/* Une case de la table des cartes détectées */
typedef struct
{
	ip4_addr_t ip;            /* IP de la carte                     */
	uint32_t   dernierTick;   /* heure (ms) de sa dernière présence */
	uint8_t    actif;         /* 1 = case utilisée                  */
} Noeud_t;

void Ecoute_Init(void);
int  Ecoute_Recevoir(ip4_addr_t *ip);   /* 1 = nouvelle carte, mise dans *ip   */
int  Table_Purger(ip4_addr_t *ip);      /* 1 = une carte retirée, mise dans *ip */
void Table_Vider(void);                 /* retire toutes les cartes             */

/* ===================== Serveur TCP ===================== */
#include "lwip/api.h"
void Serveur_Init(void);
struct netconn *Serveur_Attendre(void);   /* attend qu'une carte se connecte */
void Serveur_Repondre(struct netconn *client, uint32_t rmsMax, uint8_t alerte, uint8_t enMarche);

/* ===================== Client TCP ===================== */
int  Table_Copier(ip4_addr_t *ips, int max);   /* copie les IP de la table, retourne leur nombre */
int  Client_Demander(const ip4_addr_t *ip, uint32_t *rms, uint8_t *alerte);

#endif /* INC_BROADCAST_H_ */
