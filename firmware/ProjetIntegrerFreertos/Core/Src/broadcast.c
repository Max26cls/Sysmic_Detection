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
#include <stdlib.h>       /* strtoul */

/* Interface réseau créée par CubeMX dans lwip.c */
extern struct netif gnetif;

/* La connexion UDP, créée une seule fois par Broadcast_Init() */
static struct netconn *s_conn = NULL;
static struct netconn *s_connServeur = NULL;   /* serveur TCP port 12345 */

/* Écoute : connexion UDP sur le port 12345 et table des cartes détectées */
static struct netconn *s_connEcoute = NULL;
static Noeud_t         s_table[NB_NOEUDS_MAX];
static SemaphoreHandle_t s_tableMutex = NULL;   /* table écrite par listenTask, lue par clientTask */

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

/* ===================== Écoute des présences ===================== */

void Ecoute_Init(void)
{
	s_tableMutex = xSemaphoreCreateMutex();
	s_connEcoute = netconn_new(NETCONN_UDP);
	netconn_bind(s_connEcoute, IP_ADDR_ANY, BROADCAST_PORT);   /* reçoit aussi le .15    */
	netconn_set_recvtimeout(s_connEcoute, 1000);              /* rend la main après 1 s */
}

int Ecoute_Recevoir(ip4_addr_t *ip)
{
	struct netbuf *nb;
	int libre = -1;

	/* 1. Attend un message (1 s max) et garde l'IP de l'expéditeur */
	if (netconn_recv(s_connEcoute, &nb) != ERR_OK) return 0;
	ip4_addr_copy(*ip, *ip_2_ip4(netbuf_fromaddr(nb)));
	netbuf_delete(nb);

	/* 2. Ignore nos propres messages */
	if (ip4_addr_cmp(ip, netif_ip4_addr(&gnetif))) return 0;

	/* 3. Carte déjà connue : on met son heure à jour */
	xSemaphoreTake(s_tableMutex, portMAX_DELAY);
	for (int i = 0; i < NB_NOEUDS_MAX; i++)
	{
		if (s_table[i].actif && ip4_addr_cmp(&s_table[i].ip, ip))
		{
			s_table[i].dernierTick = xTaskGetTickCount();
			xSemaphoreGive(s_tableMutex);
			return 0;
		}
		if (!s_table[i].actif && libre < 0) libre = i;   /* 1re case vide */
	}

	/* 4. Nouvelle carte : on la range dans la 1re case vide */
	if (libre >= 0)
	{
		s_table[libre].ip = *ip;
		s_table[libre].dernierTick = xTaskGetTickCount();
		s_table[libre].actif = 1;
	}
	xSemaphoreGive(s_tableMutex);
	return (libre >= 0);
}

int Table_Purger(ip4_addr_t *ip)
{
	xSemaphoreTake(s_tableMutex, portMAX_DELAY);
	for (int i = 0; i < NB_NOEUDS_MAX; i++)
	{
		if (s_table[i].actif && (xTaskGetTickCount() - s_table[i].dernierTick) >= NOEUD_TIMEOUT_MS)
		{
			*ip = s_table[i].ip;    /* on rend l'IP retirée pour l'afficher */
			s_table[i].actif = 0;   /* muette depuis 1 min 30 : la case redevient libre */
			xSemaphoreGive(s_tableMutex);
			return 1;
		}
	}
	xSemaphoreGive(s_tableMutex);
	return 0;
}

void Table_Vider(void)
{
	xSemaphoreTake(s_tableMutex, portMAX_DELAY);
	for (int i = 0; i < NB_NOEUDS_MAX; i++)
	{
		s_table[i].actif = 0;   /* toutes les cases redeviennent libres */
	}
	xSemaphoreGive(s_tableMutex);
}

/* ===================== Serveur TCP ===================== */

void Serveur_Init(void)
{
	s_connServeur = netconn_new(NETCONN_TCP);
	netconn_bind(s_connServeur, IP_ADDR_ANY, BROADCAST_PORT);   /* port 12345 en TCP */
	netconn_listen(s_connServeur);                              /* attend des clients */
}

struct netconn *Serveur_Attendre(void)
{
	struct netconn *client = NULL;
	netconn_accept(s_connServeur, &client);   /* la tâche dort jusqu'à une connexion */
	return client;
}

void Serveur_Repondre(struct netconn *client, uint32_t rmsMax, uint8_t alerte, uint8_t enMarche)
{
	char json[160];
	char horodatage[24];
	int  n;

	/* En marche : on envoie le JSON "data". En pause : on n'envoie rien */
	if (enMarche)
	{
		Broadcast_Horodatage(horodatage, sizeof(horodatage));
		n = snprintf(json, sizeof(json),
				"{\"type\":\"data\",\"id\":\"nucleo-%02u\",\"timestamp\":\"%s\","
				"\"acceleration\":{\"Norme RMS\":%lu},\"status\":\"%s\"}",
				(unsigned)ip4_addr4(netif_ip4_addr(&gnetif)), horodatage,
				(unsigned long)rmsMax, alerte ? "alerte" : "normal");
		netconn_write(client, json, n, NETCONN_COPY);
	}

	/* Dans les deux cas, on raccroche */
	netconn_close(client);
	netconn_delete(client);
}

/* ===================== Client TCP ===================== */

int Table_Copier(ip4_addr_t *ips, int max)
{
	int n = 0;

	if (s_tableMutex == NULL) return 0;   /* écoute pas encore démarrée */

	xSemaphoreTake(s_tableMutex, portMAX_DELAY);
	for (int i = 0; i < NB_NOEUDS_MAX && n < max; i++)
	{
		if (s_table[i].actif) ips[n++] = s_table[i].ip;
	}
	xSemaphoreGive(s_tableMutex);
	return n;
}

int Client_Demander(const ip4_addr_t *ip, uint32_t *rms, uint8_t *alerte)
{
	struct netconn *conn;
	struct netbuf  *nb;
	ip_addr_t       dest;
	char            texte[BROADCAST_TAILLE_MAX];
	size_t          lu = 0;
	err_t           err;
	const char     *p;

	/* 1. Connexion TCP au serveur de l'autre carte (port 12345) */
	conn = netconn_new(NETCONN_TCP);
	netconn_set_recvtimeout(conn, 2000);   /* n'attend pas la réponse plus de 2 s */
	ip_addr_copy_from_ip4(dest, *ip);
	err = netconn_connect(conn, &dest, BROADCAST_PORT);

	/* 2. Lit tout ce que le serveur envoie, jusqu'à ce qu'il raccroche */
	while (err == ERR_OK && netconn_recv(conn, &nb) == ERR_OK)
	{
		lu += netbuf_copy(nb, texte + lu, sizeof(texte) - 1U - lu);
		netbuf_delete(nb);
	}
	texte[lu] = '\0';
	netconn_close(conn);
	netconn_delete(conn);

	/* 3. Rien reçu (carte absente ou en pause) */
	if (lu == 0U) return BROADCAST_ERREUR;

	/* 4. Lit le nombre après "Norme RMS": et le statut */
	p = strstr(texte, "\"Norme RMS\"");
	if (p == NULL) return BROADCAST_ERREUR;
	*rms = (uint32_t)strtoul(strchr(p, ':') + 1, NULL, 10);
	*alerte = (strstr(texte, "\"alerte\"") != NULL) ? 1U : 0U;
	return BROADCAST_OK;
}
