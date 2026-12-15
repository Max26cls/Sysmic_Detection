/*
 * broadcast.c
 *
 *  Created on: 7 déc. 2026
 *      Author: noefu
 *
 *  Bibliothèque d'envoi du message de présence (étape 1).
 *  Toutes les 30 s, la carte envoie un JSON en broadcast UDP
 *  pour signaler aux autres cartes du réseau qu'elle existe.
 */

/* ===================== Includes ===================== */

/* Notre propre en-tête : constantes (port, période, codes
   d'erreur) et prototypes des fonctions publiques.
   Il inclut aussi cmsis_os.h (mutex, ticks FreeRTOS). */
#include "broadcast.h"

/* Bibliothèque C standard d'entrées/sorties :
   on s'en sert pour snprintf(), qui écrit du texte formaté
   dans un tableau sans jamais déborder. */
#include <stdio.h>

/* Bibliothèque C standard pour la mémoire :
   on s'en sert pour memcpy(), qui copie le message
   dans le buffer réseau de LwIP. */
#include <string.h>

/* LwIP, module UDP : udp_new() crée la « prise » UDP (le PCB),
   udp_sendto() envoie un paquet à une adresse et un port. */
#include "lwip/udp.h"

/* LwIP, buffers réseau : un pbuf est la zone mémoire de LwIP
   qui contient un paquet. pbuf_alloc() en réserve un,
   pbuf_free() le libère. */
#include "lwip/pbuf.h"

/* LwIP, interface réseau : donne accès à la carte réseau
   (gnetif) pour lire l'IP, le masque et l'état du câble. */
#include "lwip/netif.h"

/* LwIP, adresses IPv4 : macros pour lire une adresse
   (ip4_addr4 = dernier octet) et la convertir en texte
   (ip4addr_ntoa_r). */
#include "lwip/ip4_addr.h"

/* ============ Variables externes et privées ============ */

/* Interface réseau créée par CubeMX dans lwip.c.
   « extern » dit : elle existe ailleurs, on l'utilise ici. */
extern struct netif gnetif;

/* « static » = visible seulement dans ce fichier.
   s_pcb   : la prise UDP, créée une seule fois.
   s_mutex : le mutex qui protège LwIP, donné par main.c. */
static struct udp_pcb *s_pcb   = NULL;
static osMutexId_t     s_mutex = NULL;

/* ================= Fonctions privées ================= */

/* Écrit l'heure au format ISO 8601 dans buf.
   Provisoire : c'est le temps écoulé depuis la mise sous
   tension, à partir du compteur de ticks FreeRTOS (1 tick = 1 ms).
   À l'étape 3, on la remplacera par l'heure RTC synchronisée
   en NTP. */
static void Broadcast_Horodatage(char *buf, size_t taille)
{
    uint32_t s = osKernelGetTickCount() / 1000U;  /* ms -> secondes */
    uint32_t j = s / 86400U;                       /* jours          */
    uint32_t h = (s / 3600U) % 24U;                /* heures         */
    uint32_t m = (s / 60U) % 60U;                  /* minutes        */
    s %= 60U;                                      /* secondes       */

    snprintf(buf, taille, "1970-01-%02luT%02lu:%02lu:%02luZ",
             (unsigned long)(j + 1U), (unsigned long)h,
             (unsigned long)m, (unsigned long)s);
}

/* Construit le message JSON de présence dans buf.
   Retourne la longueur du message, ou -1 s'il ne tient pas. */
static int Broadcast_ConstruireMessage(char *buf, size_t taille)
{
    const ip4_addr_t *ip = netif_ip4_addr(&gnetif); /* IP de la carte */
    char ipTexte[16];     /* "192.168.1.7" : 15 caractères max + '\0' */
    char horodatage[24];  /* "1970-01-01T00:00:00Z"                    */

    /* Convertit l'IP binaire en texte lisible */
    ip4addr_ntoa_r(ip, ipTexte, sizeof(ipTexte));
    Broadcast_Horodatage(horodatage, sizeof(horodatage));

    /* L'id vient du dernier octet de l'IP : 192.168.1.7 -> nucleo-07.
       Chaque carte a donc un id unique sans changer le code.
       Les \" sont des guillemets dans le texte JSON. */
    int n = snprintf(buf, taille,
        "{\"type\":\"presence\",\"id\":\"nucleo-%02u\","
        "\"ip\":\"%s\",\"timestamp\":\"%s\"}",
        (unsigned)ip4_addr4(ip), ipTexte, horodatage);

    /* snprintf renvoie la taille qu'il AURAIT voulu écrire :
       si elle dépasse le buffer, le message a été coupé. */
    if (n < 0 || (size_t)n >= taille) return -1;
    return n;
}

/* ================= Fonctions publiques ================= */

/* Crée la prise UDP. À appeler une seule fois,
   après MX_LWIP_Init(). */
int Broadcast_Init(osMutexId_t lwipMutex)
{
    s_mutex = lwipMutex;   /* on garde le mutex pour plus tard */

    /* LwIP n'est pas thread-safe : on le verrouille avant
       de l'utiliser, et on le rend juste après. */
    osMutexAcquire(s_mutex, osWaitForever);
    s_pcb = udp_new();
    if (s_pcb != NULL) {
        /* Autorise cette prise à envoyer en broadcast */
        ip_set_option(s_pcb, SOF_BROADCAST);
    }
    osMutexRelease(s_mutex);

    /* udp_new() renvoie NULL s'il n'y a plus de mémoire */
    return (s_pcb != NULL) ? BROADCAST_OK : BROADCAST_ERR_INIT;
}

/* Construit le JSON et l'envoie en broadcast.
   Retourne BROADCAST_OK ou un code d'erreur de broadcast.h. */
int Broadcast_Envoyer(void)
{
    char message[BROADCAST_TAILLE_MAX];  /* le JSON à envoyer */
    int resultat = BROADCAST_OK;

    /* Sécurité : Broadcast_Init() doit avoir été appelée */
    if (s_pcb == NULL || s_mutex == NULL) return BROADCAST_ERR_INIT;

    osMutexAcquire(s_mutex, osWaitForever);

    /* 1. Le câble Ethernet est-il branché ?
          Sinon on n'envoie rien et on le signale. */
    if (!netif_is_link_up(&gnetif)) {
        resultat = BROADCAST_ERR_LIEN;
    } else {
        /* 2. Construire le JSON */
        int len = Broadcast_ConstruireMessage(message, sizeof(message));
        if (len < 0) {
            resultat = BROADCAST_ERR_PBUF;
        } else {
            /* 3. Calculer l'adresse broadcast :
                  IP OU (NON masque)
                  192.168.1.7 | 0.0.0.15 = 192.168.1.15
                  On lit l'IP et le masque dans gnetif :
                  rien n'est écrit en dur. */
            ip_addr_t dest;
            uint32_t ip   = ip4_addr_get_u32(netif_ip4_addr(&gnetif));
            uint32_t mask = ip4_addr_get_u32(netif_ip4_netmask(&gnetif));
            ip_addr_set_ip4_u32(&dest, ip | ~mask);

            /* 4. Réserver un pbuf de la taille du message.
                  PBUF_TRANSPORT : LwIP garde de la place devant
                  pour ajouter les en-têtes UDP, IP et Ethernet.
                  PBUF_RAM : le pbuf est pris dans la RAM de LwIP. */
            struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)len, PBUF_RAM);
            if (p == NULL) {
                resultat = BROADCAST_ERR_PBUF;   /* plus de mémoire */
            } else {
                /* 5. Copier le JSON dans le pbuf, puis envoyer */
                memcpy(p->payload, message, (size_t)len);
                if (udp_sendto(s_pcb, p, &dest, BROADCAST_PORT) != ERR_OK) {
                    resultat = BROADCAST_ERR_ENVOI;
                }
                /* 6. Toujours libérer le pbuf, même en cas d'erreur,
                      sinon la mémoire de LwIP se remplit et
                      plus rien ne part au bout de quelques envois. */
                pbuf_free(p);
            }
        }
    }

    osMutexRelease(s_mutex);   /* on rend LwIP aux autres tâches */
    return resultat;
}

/* ===================== Écoute des présences ===================== */

static struct udp_pcb    *s_pcbEcoute  = NULL;  /* prise UDP qui reçoit    */
static osMessageQueueId_t s_queue      = NULL;  /* callback -> tâche       */
static osMutexId_t        s_tableMutex = NULL;  /* protège s_table         */
static Noeud_t            s_table[NB_NOEUDS_MAX];

/* Appelée par LwIP à chaque paquet reçu sur le port 12345.
   ATTENTION : elle tourne dans defaultTask, qui tient déjà lwipMutex.
   Donc : pas de mutex, pas de debug, pas d'attente. On copie, on met
   dans la queue, on libère le pbuf, c'est tout. */
static void Ecoute_Recevoir(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                            const ip_addr_t *addr, u16_t port)
{
    MessageListenning_t msg;
    u16_t n;

    (void)arg; (void)pcb; (void)port;   /* pas utilisés */
    if (p == NULL) return;

    if (addr != NULL && s_queue != NULL) {
        msg.ipSource = ip4_addr_get_u32(ip_2_ip4(addr));
        /* copie le JSON (même s'il est en plusieurs morceaux de pbuf) */
        n = pbuf_copy_partial(p, msg.texte, (u16_t)(LISTEN_TEXTE_MAX - 1U), 0U);
        msg.texte[n] = '\0';
        (void)osMessageQueuePut(s_queue, &msg, 0U, 0U);  /* timeout 0 */
    }
    pbuf_free(p);   /* TOUJOURS, sinon la mémoire de LwIP se remplit */
}

/* Lit la valeur de "id" dans le JSON : ..."id":"nucleo-07"... -> nucleo-07 */
static void Ecoute_LireId(const char *texte, char *id, size_t taille)
{
    const char *p = strstr(texte, "\"id\"");
    size_t i = 0U;

    id[0] = '\0';
    if (p == NULL) return;
    p = strchr(p + 4, ':');      /* le ':' après "id"           */
    if (p == NULL) return;
    p = strchr(p, '"');          /* le guillemet qui ouvre la valeur */
    if (p == NULL) return;
    p++;
    while (p[i] != '\0' && p[i] != '"' && i < (taille - 1U)) {
        id[i] = p[i];
        i++;
    }
    id[i] = '\0';
}

int Ecoute_Init(osMutexId_t lwipMutex, osMessageQueueId_t queue)
{
    if (lwipMutex == NULL || queue == NULL) return BROADCAST_ERR_INIT;
    s_queue = queue;

    if (s_tableMutex == NULL) {
        s_tableMutex = osMutexNew(NULL);
        if (s_tableMutex == NULL) return BROADCAST_ERR_INIT;
        memset(s_table, 0, sizeof(s_table));   /* table vide au départ */
    }

    osMutexAcquire(lwipMutex, osWaitForever);
    s_pcbEcoute = udp_new();
    if (s_pcbEcoute != NULL) {
        ip_set_option(s_pcbEcoute, SOF_BROADCAST);
        /* écoute sur toutes nos adresses, port 12345 */
        if (udp_bind(s_pcbEcoute, IP_ADDR_ANY, BROADCAST_PORT) == ERR_OK) {
            udp_recv(s_pcbEcoute, Ecoute_Recevoir, NULL);
        } else {
            udp_remove(s_pcbEcoute);
            s_pcbEcoute = NULL;
        }
    }
    osMutexRelease(lwipMutex);

    return (s_pcbEcoute != NULL) ? BROADCAST_OK : BROADCAST_ERR_INIT;
}

int Ecoute_TraiterMessage(const MessageListenning_t *msg, Noeud_t *noeud)
{
    char id[NOEUD_ID_MAX];
    int i;
    int trouve = -1;     /* case où est déjà cette IP */
    int libre  = -1;     /* première case libre       */
    int resultat;
    uint32_t maintenant = osKernelGetTickCount();

    if (msg == NULL || s_tableMutex == NULL) return BROADCAST_ERR_INIT;

    /* On ignore nos propres messages et tout ce qui n'est pas une présence */
    if (msg->ipSource == ip4_addr_get_u32(netif_ip4_addr(&gnetif))) return ECOUTE_IGNORE;
    if (strstr(msg->texte, "\"presence\"") == NULL) return ECOUTE_IGNORE;

    Ecoute_LireId(msg->texte, id, sizeof(id));

    osMutexAcquire(s_tableMutex, osWaitForever);

    for (i = 0; i < (int)NB_NOEUDS_MAX; i++) {
        if (s_table[i].actif && s_table[i].ip == msg->ipSource) { trouve = i; break; }
        if (!s_table[i].actif && libre < 0) libre = i;
    }

    if (trouve >= 0) {
        resultat = ECOUTE_MAJ;
    } else if (libre >= 0) {
        trouve = libre;
        s_table[trouve].ip    = msg->ipSource;
        s_table[trouve].actif = 1U;
        resultat = ECOUTE_NOUVEAU;
    } else {
        resultat = ECOUTE_ERR_PLEIN;
    }

    if (trouve >= 0) {
        s_table[trouve].dernierTick = maintenant;
        snprintf(s_table[trouve].id, NOEUD_ID_MAX, "%s", id);
        if (noeud != NULL) *noeud = s_table[trouve];
    }

    osMutexRelease(s_tableMutex);
    return resultat;
}

int Table_Purger(Noeud_t *retires, int max)
{
    int i, nb = 0;
    uint32_t maintenant = osKernelGetTickCount();

    if (s_tableMutex == NULL) return 0;

    osMutexAcquire(s_tableMutex, osWaitForever);
    for (i = 0; i < (int)NB_NOEUDS_MAX; i++) {
        /* soustraction en uint32_t : reste juste même si le compteur repart à 0 */
        if (s_table[i].actif && (maintenant - s_table[i].dernierTick) > NOEUD_TIMEOUT_MS) {
            s_table[i].actif = 0U;
            if (retires != NULL && nb < max) retires[nb] = s_table[i];
            nb++;
        }
    }
    osMutexRelease(s_tableMutex);
    return nb;
}

int Table_Copier(Noeud_t *dest, int max)
{
    int i, nb = 0;

    if (dest == NULL || s_tableMutex == NULL) return 0;

    osMutexAcquire(s_tableMutex, osWaitForever);
    for (i = 0; i < (int)NB_NOEUDS_MAX && nb < max; i++) {
        if (s_table[i].actif) dest[nb++] = s_table[i];
    }
    osMutexRelease(s_tableMutex);
    return nb;
}
