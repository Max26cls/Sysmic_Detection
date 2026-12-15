/*
 * broadcast.h
 *
 *  Created on: 7 déc. 2026
 *      Author: noefu
 */

#ifndef INC_BROADCAST_H_
#define INC_BROADCAST_H_

#include "cmsis_os.h"   /* pour osMutexId_t */

/* Port UDP imposé par l'énoncé */
#define BROADCAST_PORT        12345U

/* Période d'envoi du message de présence, en ms */
#define BROADCAST_PERIODE_MS  30000U

/* Taille max du message JSON */
#define BROADCAST_TAILLE_MAX  160U

/* Codes de retour */
#define BROADCAST_OK           0
#define BROADCAST_ERR_LIEN    -1   /* câble Ethernet débranché     */
#define BROADCAST_ERR_PBUF    -2   /* pas de mémoire pour le pbuf  */
#define BROADCAST_ERR_ENVOI   -3   /* udp_sendto a échoué          */
#define BROADCAST_ERR_INIT    -4   /* Broadcast_Init pas appelé    */

/* Crée le PCB UDP. À appeler une fois, après MX_LWIP_Init().
   lwipMutex : le mutex qui protège tous les appels à LwIP. */
int Broadcast_Init(osMutexId_t lwipMutex);

/* Construit le JSON de présence et l'envoie en broadcast.
   Retourne BROADCAST_OK ou un code d'erreur ci-dessus. */
int Broadcast_Envoyer(void);

/* ===================== Écoute des présences ===================== */
#include <stdint.h>

#define LISTEN_TEXTE_MAX        128U    /* taille max du JSON reçu          */
#define NOEUD_ID_MAX            16U     /* "nucleo-07" + '\0'               */
#define NB_NOEUDS_MAX           14U     /* 14 IP utilisables en /28         */
#define NOEUD_TIMEOUT_MS        90000U  /* retiré après 1 min 30 sans présence */
#define LISTEN_QUEUE_TIMEOUT_MS 1000U   /* la tâche se réveille au moins 1x/s */

/* Codes de retour de Ecoute_TraiterMessage */
#define ECOUTE_IGNORE      1    /* pas une présence, ou c'est nous */
#define ECOUTE_NOUVEAU     2    /* nouvelle carte ajoutée          */
#define ECOUTE_MAJ         3    /* carte déjà connue, mise à jour  */
#define ECOUTE_ERR_PLEIN  -5    /* table pleine                    */

/* Ce que le callback UDP met dans la queue */
typedef struct
{
  uint32_t ipSource;                 /* IP de la carte qui a envoyé */
  char     texte[LISTEN_TEXTE_MAX];  /* le JSON reçu                */
} MessageListenning_t;

/* Une case de la table des cartes détectées */
typedef struct
{
  uint32_t ip;
  char     id[NOEUD_ID_MAX];
  uint32_t dernierTick;   /* heure (ms) de la dernière présence reçue */
  uint8_t  actif;         /* 1 = case utilisée                        */
} Noeud_t;

/* Crée la prise UDP d'écoute (port 12345). Une fois, après MX_LWIP_Init(). */
int Ecoute_Init(osMutexId_t lwipMutex, osMessageQueueId_t queue);

/* Traite un message sorti de la queue. Si la carte est ajoutée ou mise à jour,
   une copie est mise dans *noeud. Retourne un code ECOUTE_xxx. */
int Ecoute_TraiterMessage(const MessageListenning_t *msg, Noeud_t *noeud);

/* Retire les cartes muettes depuis NOEUD_TIMEOUT_MS. Copie les cartes
   retirées dans retires (max cases). Retourne combien ont été retirées. */
int Table_Purger(Noeud_t *retires, int max);

/* Copie les cartes présentes dans dest (pour l'étape 2). Retourne leur nombre. */
int Table_Copier(Noeud_t *dest, int max);

#endif /* INC_BROADCAST_H_ */
