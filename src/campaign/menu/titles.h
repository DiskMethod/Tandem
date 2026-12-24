#ifndef TANDEM_STORY_TITLES_H
#define TANDEM_STORY_TITLES_H

/* Get localized mission names from the active language, group 60. Use the mission ID as the key and
 * validate the local range before reading it. */
enum { STORY_MESSAGES = 0x4e256d8, STORY_TITLES = 60, TITLE_BYTES = 160 };

typedef struct {
    uint32_t format, size, wide, ranges, entries, encoding;
    uintptr_t offsets;
} TitleBook;

typedef struct {
    uint32_t start, low, high, zero;
} TitleRange;

typedef struct {
    char title[TITLE_BYTES];
    uint16_t id;
    uint64_t observed;
    bool found;
} TitleCache;

static bool title_text(uint16_t *input, size_t length, char out[TITLE_BYTES]) {
    size_t wrote = 0;
    bool space = false;
    for (size_t i = 0; i < length; i++) {
        uint32_t u = input[i];
        if (!u) {
            out[wrote] = 0;
            return wrote != 0;
        }
        if (u == ' ' || u == '\n' || u == '\r' || u == '\t' || u == 0x3000) {
            space = wrote != 0;
            continue;
        }
        if (u < 0x20 || (u >= 0x7f && u < 0xa0) || u == 0xfffe || u == 0xffff
            || (u >= 0xdc00 && u <= 0xdfff))
            return false;
        if (u >= 0xd800 && u <= 0xdbff) {
            if (++i >= length || input[i] < 0xdc00 || input[i] > 0xdfff)
                return false;
            u = 0x10000 + ((u - 0xd800) << 10) + (input[i] - 0xdc00);
        }
        unsigned bytes = u < 0x80 ? 1 : u < 0x800 ? 2 : u < 0x10000 ? 3 : 4;
        if (wrote + space + bytes >= TITLE_BYTES - 6)
            return false;
        if (space) {
            out[wrote++] = ' ';
            space = false;
        }
        if (bytes == 1)
            out[wrote++] = (char)u;
        else {
            out[wrote++] = (char)((bytes == 2   ? 0xc0
                                   : bytes == 3 ? 0xe0
                                                : 0xf0)
                                  | (u >> (6 * (bytes - 1))));
            for (unsigned j = bytes - 1; j > 0; j--)
                out[wrote++] = (char)(0x80 | ((u >> (6 * (j - 1))) & 63));
        }
    }
    return false;
}

static bool title_root(TandemRead read, uintptr_t image, uintptr_t *table) {
    uintptr_t repo, groups, bank;
    uint32_t count, limit;
    return read && GET(image, STORY_MESSAGES, repo) && GET(repo, 0x10, count) && count
           && count <= 512 && GET(repo, 0x14, limit) && limit > STORY_TITLES && limit <= 16384
           && GET(repo, 8, groups) && GET(groups, 0, bank) && GET(bank, 8 * STORY_TITLES, *table)
           && valid(*table) && !(*table & 7);
}

static bool mission_title(TandemRead read, uintptr_t image, uint16_t id, char out[TITLE_BYTES]) {
    const Contract *row = contract(id);
    uintptr_t table, again;
    TitleBook b, verify;
    if (!row || !title_root(read, image, &table) || !GET(table, 0, b) || b.size < 56
        || b.size > 16777216 || !b.ranges || b.ranges > 4096 || !b.entries || b.entries > 65536
        || !valid(b.offsets) || b.offsets < table + 40u + 16u * b.ranges
        || b.offsets + 8u * b.entries > table + b.size)
        return false;
    uint32_t lo = 0, hi = b.ranges;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        TitleRange r;
        if (!GET(table, 40u + mid * 16u, r) || r.high < r.low || r.start >= b.entries
            || r.high - r.low >= b.entries - r.start)
            return false;
        if (id < r.low) {
            hi = mid;
            continue;
        }
        if (id > r.high) {
            lo = mid + 1;
            continue;
        }
        uint64_t rel, check;
        uint32_t slot = 8u * (r.start + id - r.low);
        if (!GET(b.offsets, slot, rel) || !rel || rel & 1 || rel >= b.size
            || table + rel < b.offsets + 8u * b.entries)
            return false;
        uint16_t text[128];
        size_t bytes = b.size - rel;
        if (bytes > sizeof text)
            bytes = sizeof text;
        char decoded[TITLE_BYTES] = {0};
        if (!field(read, table, (size_t)rel, text, bytes) || !title_text(text, bytes / 2, decoded)
            || !GET(b.offsets, slot, check) || check != rel || !GET(table, 0, verify)
            || memcmp(&b, &verify, sizeof b) || !title_root(read, image, &again) || again != table)
            return false;
        if (row->alt)
            strcat(decoded, " (ALT)");
        memcpy(out, decoded, sizeof decoded);
        return true;
    }
    return false;
}
#endif
