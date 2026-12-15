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

#endif /* INC_BROADCAST_H_ */
