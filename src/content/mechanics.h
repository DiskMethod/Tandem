/* Mission-specific behavior, matched on top of ordinary co-op rules. */
#ifndef TANDEM_CONTENT_MECHANICS_H
#define TANDEM_CONTENT_MECHANICS_H
#include <stdint.h>
#include <stddef.h>
#include "content/gameplay.h"
#include <stdbool.h>

enum { TD_OBSERVERS = 64 };

typedef struct {
    uint16_t slot, entity, index;
    uint64_t key;
} TDObserver;

typedef struct {
    uint16_t mission, area, event, radius, count;
    int32_t warning, predicate, icon;
    const TDObserver *observers;
} TDDetector;

typedef struct {
    uint16_t mission, owner, target, modes;
} TDLink;

typedef struct {
    uint16_t mission, area, subject;
    uint64_t sites[3];
} TDEncounter;

#define TD_INITIAL_CONTRACT 2010u
#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/observers.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/observers.inc"
#else
static const TDObserver td_observers_0[] = {
    {0, 630, 1466, UINT64_C(0x66aea448dc07cab5)},  {1, 631, 1465, UINT64_C(0x63bb7748e2ab35af)},
    {2, 632, 1464, UINT64_C(0x5e9832493f0d523d)},  {3, 633, 1463, UINT64_C(0x5e051d494104fe5b)},
    {4, 634, 1462, UINT64_C(0x8deb3a48f96184a2)},  {5, 635, 1461, UINT64_C(0x8f580148fe513b7e)},
    {6, 636, 1460, UINT64_C(0x8c24d849046b0daa)},  {7, 637, 1459, UINT64_C(0x83919f48fedbe0c6)},
    {8, 638, 1458, UINT64_C(0x3d77c0489e8f03d8)},  {9, 639, 1457, UINT64_C(0x36a4954842069c7f)},
    {10, 640, 1456, UINT64_C(0x91b17b48eb7b49a4)}, {11, 641, 1423, UINT64_C(0xeb737042f8526352)},
    {12, 642, 1455, UINT64_C(0x911e4448f2df8c05)}, {13, 643, 1454, UINT64_C(0x67047348c5382271)},
    {14, 644, 1453, UINT64_C(0x60316848c2bc8028)}, {15, 645, 1452, UINT64_C(0x5f4e2148c45736b7)},
    {16, 646, 1451, UINT64_C(0x5c6ae848ca62b95f)}, {17, 647, 1450, UINT64_C(0xecf63342e5673092)},
    {18, 648, 1421, UINT64_C(0xbc8686493566ea82)}, {19, 649, 1449, UINT64_C(0xea131c42ec202a9c)},
    {20, 650, 1448, UINT64_C(0xcb6fde42c75ee897)}, {21, 651, 1447, UINT64_C(0xc84cda4939f541d4)},
    {22, 652, 1467, UINT64_C(0x8c8d7642ccb49bf2)}, {23, 653, 1446, UINT64_C(0x16d2f0430ca6bff6)},
    {24, 654, 1445, UINT64_C(0xf5dfc242de6b1655)}, {25, 655, 1444, UINT64_C(0xf6fca742e31578da)},
    {26, 656, 1443, UINT64_C(0xf4195e42e96065d8)}, {27, 657, 1424, UINT64_C(0x8e26ad491a95d1f0)},
    {28, 658, 1442, UINT64_C(0xc61f9e21660aec4d)}, {29, 659, 1441, UINT64_C(0xbf3c4521630e86df)},
    {30, 660, 1440, UINT64_C(0x20894d4302f7361b)}, {31, 661, 1439, UINT64_C(0x1fa604431164d25d)},
    {32, 662, 1438, UINT64_C(0xf3dc3121911c6e16)}, {33, 663, 1437, UINT64_C(0xeaf918218c00ba81)},
    {34, 664, 1436, UINT64_C(0xca15ef215e8d86fb)}, {35, 665, 1422, UINT64_C(0xbf69ab4934d685b4)},
    {36, 666, 1469, UINT64_C(0xb493ea4355cc8f03)}, {37, 667, 1470, UINT64_C(0xb73701434ec97ae5)},
    {38, 668, 1435, UINT64_C(0xc9429b2166b403e6)}, {39, 669, 1434, UINT64_C(0xe3139a4378935cf1)},
    {40, 670, 1433, UINT64_C(0xd9e0724372597b8b)}, {41, 671, 1468, UINT64_C(0x8b80a142c236c65f)},
    {42, 672, 1432, UINT64_C(0xd90d4f4374f97f3f)}, {43, 673, 1431, UINT64_C(0xd85a3e437d9c19db)},
    {44, 674, 1430, UINT64_C(0xe8606542f7c463ef)}, {45, 675, 1429, UINT64_C(0x8bbd2242c0a44c8b)},
    {46, 676, 1428, UINT64_C(0x8299e942bafbdfd3)}, {47, 677, 1425, UINT64_C(0x90f9c2491423cff2)},
};
#endif
static const TDDetector td_detectors[] = {
    {2170, 460, 2800, 500, 48, 2170200, 2170029, 2010140, td_observers_0}, {0}};
static const TDLink td_links[] = {{2080, 201, 2520, 4}, {2080, 201, 2540, 3}, {0}};
static const TDEncounter td_encounters[] = {
    {3230,
     680,
     800,
     {UINT64_C(0x07ffffffffffffff), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000)}},
    {7930,
     1090,
     800,
     {UINT64_C(0xffffffffffffffff), UINT64_C(0x03fffffffffffc3f), UINT64_C(0x00000003fffffffc)}},
    {0}};

static inline bool td_measured_pad(uint32_t m) {
    (void)m;
    return m == 2010u;
}

static inline const TDDetector *td_detector(uint32_t m) {
    for (const TDDetector *r = td_detectors; r->mission; ++r)
        if (r->mission == m)
            return r;
    return NULL;
}

static inline const TDLink *td_link(uint32_t m, uint32_t target) {
    for (const TDLink *r = td_links; r->mission; ++r)
        if (r->mission == m && (!target || r->target == target))
            return r;
    return NULL;
}

static inline const TDEncounter *td_encounter(uint32_t m) {
    for (const TDEncounter *r = td_encounters; r->mission; ++r)
        if (r->mission == m)
            return r;
    return NULL;
}

static inline bool td_permits(const TDEncounter *e, unsigned area, unsigned i) {
    return e && e->area == area && i < 192 && ((e->sites[i / 64] >> (i % 64)) & 1u);
}
#endif
