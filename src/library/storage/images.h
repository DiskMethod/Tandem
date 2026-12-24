#ifndef TANDEM_IMAGES_H
#define TANDEM_IMAGES_H
#include "library/storage/cold.h"

/* Only the account-local adapter deals in paths. No path comes from a
   Manager package, vote, campaign record or remote pilot. The host binds
   a previously verified account directory and supplies independent game
   journal/owner/idle evidence. No discovery of user folders here. */
#ifdef _WIN32
typedef wchar_t TsLocalChar;
#else
typedef char TsLocalChar;
#endif
typedef struct TsImages TsImages;
typedef bool (*TsSignalAt)(void *, uint32_t, TsSample *);

typedef struct {
    uint8_t owner[32];
    size_t primary_bytes, backup_bytes;
    TsSignalAt sample;
    void *context;
} TsLocation;

typedef enum { TSI_UNKNOWN, TSI_UNUSED, TSI_PRIMARY_ONLY, TSI_BOTH, TSI_INCOMPLETE } TsImageState;

TsImages *ts_images_open(const TsLocalChar *account_directory, const TsLocation *);
void ts_images_close(TsImages *);
/* Existence/shape alone do NOT mean a usable or owned AC6 save. */
TsImageState ts_images_state(const TsImages *, uint32_t);
bool ts_images_capture(const TsImages *, TsShelf *, TlPort *, const TsPlan *, TsClock, void *,
                       const uint8_t peer[32], const TsProof *later);
bool ts_images_prepare(const TsImages *, const TsCold *, PointID);
bool ts_images_verify(const TsImages *, const TsCold *, PointID, const TsVote *);
#endif
