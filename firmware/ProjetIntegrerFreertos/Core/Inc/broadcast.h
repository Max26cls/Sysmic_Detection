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

#endif /* INC_BROADCAST_H_ */
