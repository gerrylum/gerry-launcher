// The Wi-Fi networks the board remembers, the one used last first. Portable C.
#include "online.h"
#include <string.h>

int logins_find(const logins_t *l, const char *ssid)
{
    for (int i = 0; i < l->n; i++) if (!strcmp(l->login[i].ssid, ssid)) return i;
    return -1;
}
void logins_remove(logins_t *l, const char *ssid)
{
    int i = logins_find(l, ssid);
    if (i < 0) return;
    memmove(l->login + i, l->login + i + 1, (l->n - i - 1) * sizeof *l->login);
    memset(l->login + --l->n, 0, sizeof *l->login); // nothing of the password is left
}
bool logins_first(logins_t *l, const login_t *a) // true if that changed anything. The one not used for longest makes room
{
    if (l->n && !strcmp(l->login[0].ssid, a->ssid) && !strcmp(l->login[0].password, a->password)) return false;
    const login_t first = *a; // may lie in the list
    logins_remove(l, first.ssid);
    if (l->n == MAX_LOGINS) l->n--;
    memmove(l->login + 1, l->login, l->n * sizeof *l->login);
    l->login[0] = first;
    l->n++;
    return true;
}
bool logins_sound(const logins_t *l) // what was stored makes sense
{
    if (l->n < 0 || l->n > MAX_LOGINS) return false;
    for (int i = 0; i < l->n; i++) if (!l->login[i].ssid[0] || !memchr(l->login[i].ssid, 0, sizeof l->login[i].ssid) || !memchr(l->login[i].password, 0, sizeof l->login[i].password)) return false;
    return true;
}
