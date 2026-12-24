#include "ui/ac6/channel.h"
#include <string.h>

static uint32_t decode(const unsigned char **at) {
    const unsigned char *s = *at;
    unsigned c = *s++;
    *at = s;
    if (c < 128)
        return c;
    if (c < 0xc2 || c > 0xf4)
        return 0xfffd;
    unsigned n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    uint32_t p = c & (0x7fu >> (n + 1));
    for (unsigned i = 0; i < n; i++) {
        if ((*s & 0xc0) != 0x80)
            return 0xfffd;
        p = p * 64 + (*s++ & 63);
    }
    *at = s;
    if ((n == 2 && p < 2048) || (n == 3 && p < 65536) || p > 0x10ffff
        || (p >= 0xd800 && p <= 0xdfff) || (p & 65535) >= 0xfffe)
        return 0xfffd;
    return p;
}

void ac_text(uint16_t *dst, size_t capacity, const char *utf8) {
    if (!dst || !capacity)
        return;
    memset(dst, 0, capacity * sizeof *dst);
    if (!utf8)
        return;
    const unsigned char *s = (const unsigned char *)utf8;
    size_t n = 0;
    bool space = false;
    while (*s) {
        uint32_t c = decode(&s);
        if (c <= 32 || (c >= 127 && c <= 160) || c == 0x3000 || c == 0x2028 || c == 0x2029) {
            space = n != 0;
            continue;
        }
        if ((c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069) || c == 0xfeff
            || (c >= 0x200b && c <= 0x200f) || c == 0x61c)
            continue;
        if (c == '<')
            c = '(';
        else if (c == '>')
            c = ')';
        if (n + (unsigned)space + (c >= 65536 ? 2 : 1) >= capacity) {
            if (capacity > 1) {
                if (n + 1 >= capacity && n) {
                    --n;
                    if (n && dst[n] >= 0xdc00 && dst[n] <= 0xdfff)
                        --n;
                }
                dst[n++] = 0x2026;
                dst[n] = 0;
            }
            return;
        }
        if (space) {
            dst[n++] = ' ';
            space = false;
        }
        if (c >= 65536) {
            c -= 65536;
            dst[n++] = (uint16_t)(0xd800 + (c >> 10));
            c = 0xdc00 + (c & 1023);
        }
        dst[n++] = (uint16_t)c;
    }
}

static bool command(AcCommand *item, unsigned key, const char *label, const char *help) {
    ac_text(item->label, AC_LABEL, label);
    ac_text(item->help, AC_HELP, help);
    item->key = key;
    item->expandable = false;
    return item->label[0] != 0;
}

bool ac_add(AcPage *page, unsigned key, const char *label, const char *help) {
    if (!page || page->count >= AC_ROWS || page->focus >= AC_ROWS)
        return false;
    for (unsigned i = 0; key && i < page->count; i++)
        if (page->items[i].key == key)
            return false;
    if (!command(&page->items[page->count], key, label, help))
        return false;
    if (key && !page->items[page->focus].key)
        page->focus = page->count;
    page->count++;
    return true;
}

bool ac_group(AcPage *page, unsigned key, const char *label, const char *help) {
    if (!key || !ac_add(page, key, label, help))
        return false;
    page->items[page->count - 1].expandable = true;
    return true;
}

bool ac_register(AcFrame *frame, unsigned screens, const char *label, const char *help) {
    if (!frame || frame->screens || !screens || (screens & ~((1u << AC_SCREENS) - 2u))
        || !command(&frame->entry, 1, label, help))
        return false;
    frame->screens = screens;
    frame->entry.expandable = true;
    return true;
}

void ac_notify(AcFrame *frame, const char *line) {
    if (frame) {
        frame->notice_key = 0;
        ac_text(frame->notice, AC_LINE, line);
    }
}

/* The name and the numeric suffix have separate budgets: a long Steam
   name must never displace the AP warning. Zero max means no reading. */
static void pilot_text(uint16_t *out, const char *name, unsigned percent, bool rear) {
    size_t off = 0;
    if (rear) {
        ac_text(out, AC_LABEL, "REAR:");
        off = 5;
        out[off++] = ' ';
    }
    ac_text(out + off, rear ? 10 : 16, name);
    if (!out[off])
        ac_text(out + off, 8, "Pilot");
    if (percent > 100)
        return;
    while (out[off])
        off++;
    const char *prefix = "  AP: ";
    while (*prefix)
        out[off++] = (unsigned char)*prefix++;
    if (percent == 100)
        out[off++] = '1';
    if (percent >= 10)
        out[off++] = (uint16_t)('0' + percent / 10 % 10);
    out[off++] = (uint16_t)('0' + percent % 10);
    out[off++] = '%';
    out[off] = 0;
}

bool ac_ally(AcFrame *frame, const char *name, unsigned meters, unsigned ap, unsigned maximum,
             bool automatic, uint64_t until) {
    if (!frame)
        return false;
    frame->ally = (AcAlly){0};
    if (!until || meters > 250000 || frame->suspended)
        return false;
    unsigned percent = 101;
    if (maximum && ap <= maximum)
        percent = (unsigned)(((uint64_t)ap * 100 + maximum - 1) / maximum);
    pilot_text(frame->ally.name, name, percent, false);
    pilot_text(frame->ally.behind, name, percent, true);
    frame->ally.shorten = automatic && percent > 25 && percent <= 100;
    frame->ally.meters = meters;
    frame->ally.until = until;
    return true;
}

AcCounters ac_meter;
static atomic_flag busy = ATOMIC_FLAG_INIT;
static AcFrame display;
static AcRequest pending;

static bool take(void) {
    return !atomic_flag_test_and_set_explicit(&busy, memory_order_acquire);
}

static void give(void) {
    atomic_flag_clear_explicit(&busy, memory_order_release);
}

bool ac_publish(const AcFrame *frame) {
    if (!frame || !frame->context || frame->library.count > 4 || frame->page.count > AC_ROWS
        || (frame->page.count
            && (!frame->page.owner || !frame->page.revision
                || frame->page.focus >= frame->page.count
                || !frame->page.items[frame->page.focus].key)))
        return false;
    if (!take())
        return false;
    display = *frame;
    give();
    return true;
}

bool ac_frame(AcFrame *frame) {
    if (!frame || !take())
        return false;
    *frame = display;
    give();
    return frame->context != 0;
}

bool ac_prompt_active(uint64_t key, uint64_t now) {
    if (!key || !take())
        return false;
    bool active = display.context && !display.suspended && display.prompt == key
                  && display.notice_key && display.notice[0] && now < display.until
                  && !atomic_load(&ac_meter.owner);
    give();
    return active;
}

bool ac_contact_sample(AcAlly *ally, uint64_t *context) {
    if (!ally || !context || !take())
        return false;
    *context = display.context;
    *ally = display.ally;
    if (display.suspended || !*context || ally->until > display.until)
        ally->until = 0;
    give();
    return true;
}

bool ac_post(const AcRequest *input) {
    if (!input || !input->serial || !input->owner || !take())
        return false;
    bool ok = !pending.serial && input->owner == atomic_load(&ac_meter.owner) && !display.suspended
              && display.context == input->context && input->when < display.until
              && input->screen > 0 && input->screen < AC_SCREENS
              && (display.screens & (1u << input->screen));
    if (ok && input->gesture == AC_OPEN && input->screen == AC_TITLE && display.library.count) {
        ok = false;
        for (unsigned i = 0; i < display.library.count; i++)
            if (input->revision == display.library.revision && input->key
                && input->key == display.library.items[i].key)
                ok = true;
    }
    if (ok && input->gesture == AC_SAVE_REVIEW) {
        ok = input->screen == AC_GARAGE && !input->key && input->revision
             && input->revision == display.save_review && !display.page.count;
    } else if (ok && input->gesture != AC_OPEN) {
        const AcPage *page = &display.page;
        ok = page->owner == input->owner && page->revision == input->revision;
        if (ok && input->gesture != AC_BACK) {
            ok = false;
            for (unsigned i = 0; i < page->count; i++)
                if (input->key && page->items[i].key == input->key && input->gesture == AC_SELECT)
                    ok = true;
        }
    }
    if (ok)
        pending = *input;
    give();
    return ok;
}

bool ac_receive(AcRequest *out, AcFeedback *fb) {
    if (!out || !fb || !take())
        return false;
    *out = pending;
    pending = (AcRequest){0};
    give();
    *fb = (AcFeedback){0};
    for (unsigned i = 1; i < AC_SCREENS; i++)
        fb->mounted[i] = atomic_load(&ac_meter.mounted[i]);
#define SAMPLE(k) fb->k = atomic_load(&ac_meter.k)
    SAMPLE(owner);
    SAMPLE(menu_at);
    SAMPLE(toast_at);
    SAMPLE(accepted_notice);
    SAMPLE(opened);
    SAMPLE(submitted);
    SAMPLE(back);
    SAMPLE(pages);
    SAMPLE(dropped);
    SAMPLE(refused);
    SAMPLE(toasts);
    SAMPLE(yielded);
    SAMPLE(seen);
    SAMPLE(contact_at);
    SAMPLE(contacts);
    SAMPLE(directions);
    SAMPLE(occupied);
    SAMPLE(contact_slot);
    SAMPLE(watching);
    SAMPLE(title_at);
    SAMPLE(garage_at);
    SAMPLE(activation);
    SAMPLE(foyers);
#undef SAMPLE
    return true;
}
