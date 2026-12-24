#ifndef TANDEM_GAMEPLAY_H
#define TANDEM_GAMEPLAY_H
#include <stdbool.h>
#include <stdint.h>

/* The title menu can request another launch. The content of an already
   running game never changes. IDs are part of the local mailbox ABI. */
#ifndef TD_GAMEPLAY
#define TD_GAMEPLAY 0
#endif
enum { TD_ORIGINAL, TD_ARMOURY, TD_INFERNO, TD_GAMEPLAYS };

_Static_assert(TD_GAMEPLAY >= TD_ORIGINAL && TD_GAMEPLAY < TD_GAMEPLAYS, "unknown gameplay");

/* Only these destinations can start from a shared Original campaign. */
static inline bool td_accepts_original(unsigned gameplay) {
    return gameplay == TD_ARMOURY || gameplay == TD_INFERNO;
}

static inline const char *td_gameplay_name(unsigned i) {
    switch (i) {
        case TD_ORIGINAL:
            return "ORIGINAL";
        case TD_ARMOURY:
            return "AC6 ARMOURY";
        case TD_INFERNO:
            return "RUBICON'S INFERNO";
        default:
            return "OTHER CONTENT";
    }
}

#define TD_ARMOURY_GAME                                                   \
    {                                                                     \
        0xcb, 0x89, 0xc2, 0x2c, 0xd9, 0xa2, 0xf5, 0x69, 0xaa, 0xcc, 0xd8, \
        0xe7, 0x43, 0xee, 0xd3, 0xd8, 0x66, 0x39, 0x0e, 0xa8, 0x46, 0x0b, \
        0x25, 0xb1, 0x76, 0x7e, 0x8e, 0x9f, 0xea, 0x99, 0x29, 0x9c}
#define TD_ARMOURY_TABLES                                                 \
    {                                                                     \
        0x77, 0x7c, 0x70, 0x3c, 0xb3, 0xae, 0x22, 0xde, 0x1c, 0xc7, 0x09, \
        0x49, 0xdc, 0x67, 0x39, 0x3a, 0x56, 0xe6, 0x9d, 0x7c, 0x00, 0xec, \
        0x8c, 0xe4, 0xfc, 0x1b, 0xcf, 0x1d, 0xa4, 0xb5, 0x5c, 0x64}
#define TD_INFERNO_GAME                                                   \
    {                                                                     \
        0x35, 0x66, 0xac, 0x86, 0x3f, 0xb9, 0xea, 0xa4, 0xb1, 0x78, 0x29, \
        0x13, 0xbd, 0x8c, 0x54, 0x1a, 0x38, 0x5d, 0xd8, 0x3a, 0xcf, 0x33, \
        0xfb, 0x94, 0x85, 0x0f, 0xa2, 0x37, 0x98, 0x44, 0x48, 0x4c}
#define TD_INFERNO_TABLES                                                 \
    {                                                                     \
        0xb4, 0x85, 0xb3, 0x91, 0xb8, 0x6f, 0x73, 0xa9, 0x60, 0x04, 0xeb, \
        0x69, 0x18, 0xb2, 0x41, 0x15, 0x7d, 0x5b, 0x56, 0xfb, 0xcd, 0x95, \
        0x5c, 0x3f, 0x01, 0x45, 0xeb, 0x09, 0xcb, 0x2b, 0xce, 0x2e}

#if TD_GAMEPLAY == 1
#define TD_TITLE_EXT ".tarms"
#elif TD_GAMEPLAY == 2
#define TD_TITLE_EXT ".tfire"
#else
#define TD_TITLE_EXT ".tmenu"
#endif
#endif
