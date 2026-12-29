// Time zones to choose by hand, west to east. Portable C.
#include "online.h"
#include <stddef.h>

enum { SAME, AMERICA, EUROPE, AUSTRALIA, ZEALAND }; // who moves the clock in summer, and when
static const struct { uint8_t id; const char *name; int16_t min; uint8_t rule; } Z[] = { // the id is what gets stored: never change one, new ones take the next number
    { 1, "Honolulu", -600, SAME }, { 2, "Anchorage", -540, AMERICA }, { 3, "Los Angeles", -480, AMERICA }, { 4, "Denver", -420, AMERICA }, { 5, "Phoenix", -420, SAME },
    { 6, "Chicago", -360, AMERICA }, { 7, "Mexico City", -360, SAME }, { 8, "New York", -300, AMERICA }, { 9, "Bogota, Lima", -300, SAME }, { 10, "Halifax", -240, AMERICA },
    { 11, "St. John\2s", -210, AMERICA }, { 12, "Sao Paulo", -180, SAME }, { 13, "UTC, Reykjavik", 0, SAME }, { 14, "London, Lisbon", 0, EUROPE }, { 15, "Paris, Berlin", 60, EUROPE },
    { 16, "Lagos", 60, SAME }, { 17, "Athens, Helsinki", 120, EUROPE }, { 18, "Johannesburg", 120, SAME }, { 19, "Istanbul, Nairobi", 180, SAME }, { 20, "Dubai", 240, SAME },
    { 21, "Karachi", 300, SAME }, { 22, "Delhi, Mumbai", 330, SAME }, { 23, "Kathmandu", 345, SAME }, { 24, "Dhaka", 360, SAME }, { 25, "Bangkok, Jakarta", 420, SAME },
    { 26, "Singapore, Beijing", 480, SAME }, { 27, "Perth", 480, SAME }, { 28, "Tokyo, Seoul", 540, SAME }, { 29, "Adelaide", 570, AUSTRALIA }, { 30, "Brisbane", 600, SAME },
    { 31, "Sydney, Melbourne", 600, AUSTRALIA }, { 32, "Auckland", 720, ZEALAND } };
#define N ((int)(sizeof Z / sizeof *Z))

static long days(int y, int m, int d) // since 1970
{
    y -= m <= 2;
    long e = y / 400, a = y - e * 400, b = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return e * 146097 + a * 365 + a / 4 - a / 100 + b - 719468;
}
static long sunday(int y, int m, int from) { long d = days(y, m, from); return d + (3 - d % 7 + 7) % 7; } // the first one on or after that day. Day 0 was a Thursday
int zone_count(void) { return N; }
int zone_id(int i) { return Z[i].id; }
static int find(int id) { for (int i = 0; i < N; i++) if (Z[i].id == id) return i; return -1; }
const char *zone_name(int id) { int i = find(id); return i < 0 ? "Automatic" : Z[i].name; }
int zone_offset(int id, int64_t utc) // seconds to add to UTC at that moment
{
    int i = find(id);
    if (i < 0) return 0;
    const int std = Z[i].min * 60;
    int64_t local = utc + std;
    int y = 1970 + (int)(local / 31556952);
    while (days(y + 1, 1, 1) * 86400LL <= local) y++;
    while (days(y, 1, 1) * 86400LL > local) y--;
    int64_t on, off; // both in standard local time
    switch (Z[i].rule) {
    case AMERICA: on = sunday(y, 3, 8) * 86400LL + 7200; off = sunday(y, 11, 1) * 86400LL + 3600; break;
    case EUROPE: on = sunday(y, 3, 25) * 86400LL + 3600 + std; off = sunday(y, 10, 25) * 86400LL + 3600 + std; break;
    case AUSTRALIA: on = sunday(y, 10, 1) * 86400LL + 7200; off = sunday(y, 4, 1) * 86400LL + 7200; break;
    case ZEALAND: on = sunday(y, 9, 24) * 86400LL + 7200; off = sunday(y, 4, 1) * 86400LL + 7200; break;
    default: return std;
    }
    bool summer = on < off ? local >= on && local < off : local >= on || local < off;
    return std + (summer ? 3600 : 0);
}
