/*
 * broadcast.c
 *
 *  Created on: 7 déc. 2026
 *      Author: noefu
 *
 *  Étape 2 : toutes les 30 s, la carte envoie un JSON en UDP broadcast
 *  pour signaler aux autres cartes qu'elle existe.
 *  On utilise l'API netconn de LwIP : elle est faite pour être appelée
 *  depuis une tâche FreeRTOS, sans mutex (LwIP tourne dans sa propre tâche).
 */

#include "broadcast.h"
#include <stdio.h>        /* snprintf */
#include <string.h>       /* memcpy   */
#include "cmsis_os.h"     /* xTaskGetTickCount */
#include "lwip/api.h"     /* netconn_xxx, netbuf_xxx */
#include "lwip/netif.h"   /* gnetif : IP de la carte */

/* Interface réseau créée par CubeMX dans lwip.c */
extern struct netif gnetif;

/* La connexion UDP, créée une seule fois par Broadcast_Init() */
static struct netconn *s_conn = NULL;

/* ================= Fonctions privées ================= */

/* Heure au format ISO 8601. Provisoire : temps écoulé depuis le démarrage
   (1 tick = 1 ms). À l'étape 3 on utilisera l'heure RTC/NTP. */
static void Broadcast_Horodatage(char *buf, size_t taille)
{
  uint32_t s = xTaskGetTickCount() / 1000U;   /* ms -> secondes */
  uint32_t j = s / 86400U;                     /* jours          */
  uint32_t h = (s / 3600U) % 24U;              /* heures         */
  uint32_t m = (s / 60U) % 60U;                /* minutes        */
  s %= 60U;                                    /* secondes       */

  snprintf(buf, taille, "1970-01-%02luT%02lu:%02lu:%02luZ",
           (unsigned long)(j + 1U), (unsigned long)h,
           (unsigned long)m, (unsigned long)s);
}

/* Construit le JSON de présence dans buf.
   Retourne sa longueur, ou -1 s'il ne tient pas dans buf. */
static int Broadcast_ConstruireMessage(char *buf, size_t taille)
{
  const ip4_addr_t *ip = netif_ip4_addr(&gnetif);
  char ipTexte[16];      /* "192.168.1.7" */
  char horodatage[24];   /* "1970-01-01T00:00:00Z" */

  ip4addr_ntoa_r(ip, ipTexte, sizeof(ipTexte));
  Broadcast_Horodatage(horodatage, sizeof(horodatage));

  /* id = dernier octet de l'IP : 192.168.1.7 -> nucleo-07 */
  int n = snprintf(buf, taille,
      "{\"type\":\"presence\",\"id\":\"nucleo-%02u\","
      "\"ip\":\"%s\",\"timestamp\":\"%s\"}",
      (unsigned)ip4_addr4(ip), ipTexte, horodatage);

  if (n < 0 || (size_t)n >= taille) return -1;
  return n;
}

/* ================= Fonctions publiques ================= */

int Broadcast_Init(void)
{
  s_conn = netconn_new(NETCONN_UDP);   /* crée la « prise » UDP */
  if (s_conn == NULL) return BROADCAST_ERREUR;
  return BROADCAST_OK;
}

int Broadcast_Envoyer(void)
{
  char      texte[BROADCAST_TAILLE_MAX];
  ip_addr_t dest;
  struct netbuf *nb;
  void     *zone;
  err_t     err;
  int       n;

  if (s_conn == NULL) return BROADCAST_ERREUR;

  /* 1. Fabrique le texte JSON */
  n = Broadcast_ConstruireMessage(texte, sizeof(texte));
  if (n < 0) return BROADCAST_ERREUR;

  /* 2. Met le texte dans un netbuf (le « colis » réseau de netconn) */
  nb = netbuf_new();
  if (nb == NULL) return BROADCAST_ERREUR;

  zone = netbuf_alloc(nb, (u16_t)n);   /* réserve n octets dans le colis */
  if (zone == NULL)
  {
    netbuf_delete(nb);
    return BROADCAST_ERREUR;
  }
  memcpy(zone, texte, (size_t)n);

  /* 3. Envoie à 192.168.1.15:12345 (tout le réseau) */
  ipaddr_aton(BROADCAST_IP, &dest);
  err = netconn_sendto(s_conn, nb, &dest, BROADCAST_PORT);

  /* 4. Libère toujours le colis, que l'envoi ait marché ou non */
  netbuf_delete(nb);

  return (err == ERR_OK) ? BROADCAST_OK : BROADCAST_ERREUR;
}
