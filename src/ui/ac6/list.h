#ifndef TANDEM_AC6_LIST_H
#define TANDEM_AC6_LIST_H
#include "ui/ac6/retail.h"
#include "ui/ac6/profile.h"

/* This state belongs exclusively to CSMenuMan. A saved vector is an
   owning AC6 vector, NOT a byte-copy of its std::function objects. It
   travels as a unit and is never destroyed through our allocator. */
typedef struct {
    uintptr_t owner, action, predicate;
    uint64_t serial;
} AcPauseBack;

typedef struct {
    uintptr_t view, table;
    unsigned screen, entry, return_to;
    AcVector stock, original, child;
    uint64_t session, context, revision, layout, pending, deadline, accept_after;
    AcPauseBack back;
    unsigned keys[AC_ROWS];
    unsigned root[4], custom;
    uint64_t version;
    bool changing;
} AcMount;

static AcMount mounts[AC_SCREENS];
static uint64_t generation, sequence;
static _Atomic(unsigned) features;
static bool library_title;

static uint64_t unique(uint64_t *id) {
    if (!++*id)
        ++*id;
    return *id;
}

static AcMount *lookup(uintptr_t view) {
    if (view)
        for (unsigned i = 1; i < AC_SCREENS; i++)
            if (mounts[i].view == view)
                return &mounts[i];
    return NULL;
}

bool ac_parent(uintptr_t view, uintptr_t *begin, uintptr_t *end) {
    AcMount *menu_mount = lookup(view);
    if (!menu_mount || !menu_mount->child.begin || !bound(view, &menu_mount->child))
        return false;
    *begin = menu_mount->original.begin;
    *end = menu_mount->original.end;
    return true;
}

static void clear_session(AcMount *menu_mount) {
    menu_mount->back = (AcPauseBack){0};
    if (menu_mount->session) {
        uint64_t own = menu_mount->session;
        atomic_compare_exchange_strong(&ac_meter.owner, &own, 0);
    }
    menu_mount->pending = menu_mount->session = menu_mount->revision = menu_mount->layout =
        menu_mount->context = menu_mount->deadline = 0;
}

/* Never put an external allocation in AC6. The call that just took
   ownership of the new vector gives up ownership of the old one. */
static bool exchange_rows(AcMount *menu_mount, const AcVector *was, const AcVector *next) {
    uintptr_t at = menu_mount->view + LIST_DATA;
    if (!menu_mount->view || !matches(menu_mount->view, 0, menu_mount->table) || !next->begin
        || next->allocator != was->allocator || !game.writable(at, sizeof *was)
        || !bound(menu_mount->view, was))
        return false;
    memcpy((void *)at, next, sizeof *next);
    return true;
}

static bool unpage(AcMount *menu_mount, bool refresh) {
    clear_session(menu_mount);
    if (!menu_mount->child.begin)
        return true;
    menu_mount->changing = true;
    if (!exchange_rows(menu_mount, &menu_mount->child, &menu_mount->original)) {
        menu_mount->changing = false;
        atomic_fetch_add(&ac_meter.refused, 1);
        return false;
    }
    AcVector retired = menu_mount->child;
    menu_mount->child = (AcVector){0};
    if (refresh) {
        if (!bind_list(menu_mount->view, &menu_mount->original, menu_mount->return_to))
            atomic_fetch_add(&ac_meter.refused, 1);
        menu_mount->accept_after = game.clock() + 140;
    }
    game.release(&retired);
    menu_mount->changing = false;
    return true;
}

static void dispose_list(uintptr_t view) {
    AcMount *menu_mount = lookup(view);
    if (!menu_mount)
        return;
    /* Deleting a view never invokes a renderer. Even the abnormal
       destructor path hands a valid, game-allocated vector to AC6. */
    if (menu_mount->changing)
        return;
    bool parent = unpage(menu_mount, false);
    menu_mount->changing = true;
    if (parent && exchange_rows(menu_mount, &menu_mount->original, &menu_mount->stock)) {
        game.release(&menu_mount->original);
    } else {
        /* The view retained our active vector, or rebuilt it itself.
           Only the detached ones are our responsibility. */
        if (menu_mount->child.begin)
            game.release(&menu_mount->original);
        game.release(&menu_mount->stock);
    }
    *menu_mount = (AcMount){0};
}

static bool change_page(AcMount *menu_mount, const AcPage *page) {
    if (!page->count || page->count > AC_ROWS || page->focus >= page->count
        || !page->items[page->focus].key || menu_mount->session != page->owner || !page->revision
        || menu_mount->changing)
        return false;
    AcVector fresh = {.allocator = menu_mount->original.allocator};
    game.reserve(&fresh, page->count);
    for (unsigned i = 0; i < page->count; i++)
        if (!append(&fresh, &page->items[i])) {
            if (fresh.begin)
                game.release(&fresh);
            return false;
        }
    AcVector prior = menu_mount->child;
    unsigned focus = page->focus, selected;
    AcVector observed;
    bool knows = prior.begin && page->layout && menu_mount->layout
                 && (menu_mount->layout == page->layout || menu_mount->layout == page->prior_layout)
                 && vector_at(menu_mount->view, &observed, &selected) && same_vec(&observed, &prior)
                 && selected < rows(&prior) && selected < AC_ROWS;
    bool keep = knows && menu_mount->layout == page->layout && selected < page->count
                && page->items[selected].key
                && page->items[selected].key == menu_mount->keys[selected];
    if (keep)
        focus = selected;
    else if (knows && menu_mount->layout == page->prior_layout && page->follow[selected]) {
        unsigned moved = page->follow[selected] - 1u;
        if (moved < page->count && page->items[moved].key)
            focus = moved;
    }
    menu_mount->changing = true;
    if (!exchange_rows(menu_mount, prior.begin ? &prior : &menu_mount->original, &fresh)) {
        menu_mount->changing = false;
        game.release(&fresh);
        return false;
    }
    menu_mount->child = fresh;
    menu_mount->revision = page->revision;
    menu_mount->layout = page->layout;
    for (unsigned i = 0; i < AC_ROWS; i++)
        menu_mount->keys[i] = i < page->count ? page->items[i].key : 0;
    bool ok = bind_list(menu_mount->view, &fresh, focus);
    if (prior.begin)
        game.release(&prior);
    menu_mount->changing = false;
    if (!keep)
        menu_mount->accept_after = game.clock() + 140;
    if (ok)
        atomic_fetch_add(&ac_meter.pages, 1);
    return ok;
}

/* Rebuild from AC6's retained stock vector. Only its play actions are
   replaced. System, language, quit and extras keep their real closures. */
static bool title_commands(AcMount *menu_mount, const AcPage *page, unsigned cursor) {
    if (menu_mount->child.begin || menu_mount->session || menu_mount->changing || !page->count
        || page->count > 4 || !page->revision || page->focus >= page->count)
        return false;
    TandemRead read = game.read;
    unsigned n = rows(&menu_mount->stock), ids[4] = {0}, stock = 0, at = page->focus;
    AcVector built = {.allocator = menu_mount->stock.allocator};
    AcVector prior = menu_mount->original;
    menu_mount->changing = true;
    game.reserve(&built, n + page->count);
    bool ok = true;
    unsigned key = cursor < menu_mount->custom ? menu_mount->root[cursor] : 0;
    for (unsigned i = 0; i < page->count; i++) {
        ids[i] = page->items[i].key;
        if (!ids[i] || !append(&built, page->items + i)) {
            ok = false;
            break;
        }
        if (key && key == ids[i])
            at = i;
    }
    if (prior.begin && cursor >= menu_mount->custom)
        at = cursor - menu_mount->custom + page->count;
    for (unsigned i = 0; ok && i < n; i++) {
        uintptr_t row = menu_mount->stock.begin + i * ITEM_SIZE;
        uint32_t id;
        if (!GET(row, 0x10, id)) {
            ok = false;
            break;
        }
        if (id == 600010 || id == 600012) {
            stock++;
            continue;
        }
        game.push(&built, (const AcItem *)row);
    }
    ok = ok && stock && stock <= 2 && rows(&built) == n - stock + page->count && at < rows(&built);
    const AcVector *old = prior.begin ? &prior : &menu_mount->stock;
    if (!ok || !exchange_rows(menu_mount, old, &built)) {
        if (built.begin)
            game.release(&built);
        menu_mount->changing = false;
        return false;
    }
    menu_mount->original = built;
    if (!bind_list(menu_mount->view, &built, at) && exchange_rows(menu_mount, &built, old)) {
        menu_mount->original = prior;
        (void)bind_list(menu_mount->view, old, cursor);
        game.release(&built);
        menu_mount->changing = false;
        return false;
    }
    if (prior.begin)
        game.release(&prior);
    menu_mount->version = page->revision;
    menu_mount->custom = page->count;
    menu_mount->entry = at < menu_mount->custom ? at : page->focus;
    memcpy(menu_mount->root, ids, sizeof ids);
    menu_mount->changing = false;
    menu_mount->accept_after = game.clock() + 140;
    return true;
}

static bool mount(uintptr_t view, uintptr_t table, AcVector *v, unsigned cursor,
                  const AcFrame *frame, unsigned screen) {
    AcMount *menu_mount = &mounts[screen];
    if (menu_mount->view || !frame->entry.key || !game.writable(view + LIST_DATA, sizeof *v)
        || !matches(view, 0, table) || !bound(view, v))
        return false;
    if (screen == AC_TITLE && frame->library.count) {
        *menu_mount = (AcMount){.view = view, .screen = screen, .table = table, .stock = *v};
        if (!title_commands(menu_mount, &frame->library, cursor)) {
            *menu_mount = (AcMount){0};
            atomic_fetch_add(&ac_meter.refused, 1);
            return false;
        }
        atomic_fetch_add(&ac_meter.mounted[screen], 1);
        return true;
    }
    unsigned n = rows(v);
    /* CO-OP follows NEW GAME on both title variants, occupies the
       garage's dead separator when available, and precedes SYSTEM in
       campaign pause. Preserve stock selection, not the old number. */
    bool spacer = false;
    unsigned at = insert_position(game.read, v, screen, &spacer);
    if (at > n || (spacer && at == cursor))
        return false;
    menu_mount->view = view;
    menu_mount->screen = screen;
    menu_mount->table = table;
    menu_mount->entry = at;
    menu_mount->changing = true;
    menu_mount->stock = *v;
    menu_mount->original.allocator = v->allocator;
    game.reserve(&menu_mount->original, n + !spacer);
    bool made = true;
    for (unsigned i = 0; i <= n; i++) {
        if (i == at && !append(&menu_mount->original, &frame->entry)) {
            made = false;
            break;
        }
        if (i < n && (!spacer || i != at))
            game.push(&menu_mount->original, (const AcItem *)(v->begin + i * ITEM_SIZE));
    }
    if (!made || rows(&menu_mount->original) != n + !spacer
        || !exchange_rows(menu_mount, v, &menu_mount->original)) {
        game.release(&menu_mount->original);
        *menu_mount = (AcMount){0};
        atomic_fetch_add(&ac_meter.refused, 1);
        return false;
    }
    if (!bind_list(view, &menu_mount->original, cursor + (!spacer && at <= cursor))) {
        if (exchange_rows(menu_mount, &menu_mount->original, v)) {
            (void)bind_list(view, v, cursor);
            game.release(&menu_mount->original);
            *menu_mount = (AcMount){0};
        } else
            menu_mount->changing = false;
        atomic_fetch_add(&ac_meter.refused, 1);
        return false;
    }
    menu_mount->changing = false;
    if (screen == AC_GARAGE)
        atomic_store(&ac_meter.garage_at, game.clock());
    atomic_fetch_add(&ac_meter.mounted[screen], 1);
    return true;
}

static bool claim_list(AcMount *list, const AcFrame *frame, unsigned cursor, uint64_t now) {
    uint64_t zero = 0, id = unique(&generation);
    if (!atomic_compare_exchange_strong(&ac_meter.owner, &zero, id))
        return false;
    list->return_to = cursor;
    list->session = id;
    list->context = frame->context;
    atomic_store(&ac_meter.menu_at, now);
    return true;
}

/* An incoming save request can expose a review, never a vote. Only
   AC6's input-enabled, unmodified garage root can own that review.
   Return to the exact stock row that was focused before it opened. */
static void offer_save_review(AcMount *list, uint64_t now) {
    AcFrame frame;
    AcVector observed;
    unsigned cursor;
    if (now < list->accept_after || !ac_frame(&frame) || !frame.save_review || frame.suspended
        || frame.until <= now || !enabled(list->view) || !local_game()
        || !vector_at(list->view, &observed, &cursor) || !same_vec(&observed, &list->original)
        || !claim_list(list, &frame, cursor, now))
        return;
    AcRequest q = {.owner = list->session,
                   .context = list->context,
                   .screen = AC_GARAGE,
                   .when = now,
                   .gesture = AC_SAVE_REVIEW,
                   .serial = unique(&sequence),
                   .revision = frame.save_review};
    if (!ac_post(&q)) {
        clear_session(list);
        return;
    }
    list->pending = q.serial;
    list->deadline = now + 900;
}

/* Reattach only to the one pending, pilot-approved page from this
   launch. Never generate an input for Continue, New Game or a stock row. */
static void resume_page(AcMount *list, const AcFrame *frame, unsigned cursor, uint64_t now) {
    if (!frame->reopen || list->custom != 1 || list->root[0] != frame->reopen
        || list->version != frame->library.revision || now < list->accept_after || frame->page.count
        || !claim_list(list, frame, cursor, now))
        return;
    AcRequest q = {.owner = list->session,
                   .context = list->context,
                   .screen = AC_TITLE,
                   .when = now,
                   .gesture = AC_OPEN,
                   .serial = unique(&sequence),
                   .key = frame->reopen,
                   .revision = list->version};
    if (!ac_post(&q)) {
        clear_session(list);
        return;
    }
    list->pending = q.serial;
    list->deadline = now + 900;
}

static void list_tick(uintptr_t view, uint32_t rva) {
    if (!(atomic_load(&features) & AC_LISTS) || !view)
        return;
    uintptr_t table = game.base + rva;
    if (!matches(view, 0, table))
        return;
    uint64_t now = game.clock();
    AcMount *menu_mount = lookup(view);
    if (menu_mount && menu_mount->changing)
        return;
    if (menu_mount) {
        menu_mount->back = (AcPauseBack){0};
        if (menu_mount->table != table
            || !bound(view, menu_mount->child.begin ? &menu_mount->child : &menu_mount->original)) {
            /* External reconstruction: never install an old vector over
               a later owner's list. Dispose only our detached parent. */
            clear_session(menu_mount);
            if (menu_mount->child.begin)
                game.release(&menu_mount->original);
            game.release(&menu_mount->stock);
            *menu_mount = (AcMount){0};
            atomic_fetch_add(&ac_meter.refused, 1);
            return;
        }
        if (menu_mount->custom)
            atomic_store(&ac_meter.title_at, now);
        else if (menu_mount->screen == AC_GARAGE)
            atomic_store(&ac_meter.garage_at, now);
        if (!menu_mount->session && !menu_mount->child.begin) {
            if (menu_mount->screen == AC_GARAGE) {
                offer_save_review(menu_mount, now);
                return;
            }
            AcFrame next;
            AcVector check;
            unsigned cursor;
            if (menu_mount->custom && ac_frame(&next) && !next.suspended && now < next.until
                && (next.library.revision != menu_mount->version || next.reopen) && enabled(view)
                && local_game() && vector_at(view, &check, &cursor)
                && same_vec(&check, &menu_mount->original)) {
                if (next.library.revision != menu_mount->version)
                    (void)title_commands(menu_mount, &next.library, cursor);
                else
                    resume_page(menu_mount, &next, cursor, now);
            }
            return;
        }
        atomic_store(&ac_meter.menu_at, now);
        AcFrame frame;
        if (!ac_frame(&frame)) {
            if (now >= menu_mount->deadline)
                unpage(menu_mount, true);
            return;
        }
        if (frame.suspended || frame.until <= now || frame.context != menu_mount->context
            || !(frame.screens & (1u << menu_mount->screen)) || !local_game()
            || menu_mount->session != atomic_load(&ac_meter.owner)) {
            unpage(menu_mount, true);
            return;
        }
        if (menu_mount->pending && frame.ack != menu_mount->pending) {
            if (now >= menu_mount->deadline)
                unpage(menu_mount, true);
            return;
        }
        menu_mount->pending = 0;
        menu_mount->deadline = frame.until;
        if (frame.page.owner != menu_mount->session || !frame.page.count
            || (menu_mount->revision != frame.page.revision
                && !change_page(menu_mount, &frame.page)))
            unpage(menu_mount, true);
        else if (menu_mount->custom && menu_mount->child.begin && frame.profile.ticket)
            profile_step(view, &menu_mount->stock, frame.profile);
        return;
    }
    /* Most CS menu views are not ours. Avoid a per-frame vector walk
       and frame copy on unrelated resources. */
    TandemRead read = game.read;
    uintptr_t name;
    uint16_t label[20];
    if (!GET(view, VIEW_NAME, name) || !GET(name, 0, label)
        || !(resource(label, "01_070_CommandList") || resource(label, "01_GarageTopMenu")
             || resource(label, "01_MainMenu")))
        return;
    atomic_fetch_or(&ac_meter.seen, 1);
    AcVector vector;
    unsigned selected;
    if (!vector_at(view, &vector, &selected))
        return;
    atomic_fetch_or(&ac_meter.seen, 2);
    unsigned screen = classify(view, &vector);
    if (!screen)
        return;
    atomic_fetch_or(&ac_meter.seen, 4u << screen);
    AcFrame f;
    if (!enabled(view) || !ac_frame(&f) || now >= f.until || f.suspended
        || !(f.screens & (1u << screen)) || !local_game())
        return;
    mount(view, table, &vector, selected, &f, screen);
}

/* The top-level title action is deliberately ineligible. A child row uses its own eligibility
 * check. */
static bool child_back(uintptr_t view) {
    AcMount *menu_mount = lookup(view);
    return menu_mount && menu_mount->session && menu_mount->child.begin
           && bound(view, &menu_mount->child);
}

/* The same Back input can close a child list and its parent. Consume it only for the owning view.
 */
enum { PAUSE_PREDICATE = 0x3918378, PAUSE_CLOSE = 0xd86060 };

static bool pause_identity(AcPauseBack *token) {
    TandemRead read = game.read;
    uintptr_t manager, root;
    uint8_t reset;
    if (!GET(game.base, MENU_MANAGER, manager) || !GET(manager, 0x18, root)
        || !matches(root, 8, manager) || !GET(root, 0x140, reset) || reset
        || !GET(root, 0x68, token->action) || !valid(token->action)
        || !GET(root, 0x70, token->serial) || !token->serial || !GET(root, 0x180, token->predicate)
        || !matches(token->predicate, 0, game.base + PAUSE_PREDICATE))
        return false;
    token->owner = root;
    return true;
}

void ac_menu_end(void) {
    profile_poll();
    mounts[AC_PAUSE].back = (AcPauseBack){0};
}

static bool pause_duplicate(uintptr_t predicate) {
    AcMount *menu_mount = &mounts[AC_PAUSE];
    AcPauseBack was = menu_mount->back, now;
    ac_menu_end();
    return was.owner && was.predicate == predicate && menu_mount->session
           && menu_mount->session == atomic_load(&ac_meter.owner) && child_back(menu_mount->view)
           && pause_identity(&now) && now.owner == was.owner && now.predicate == predicate
           && now.action == was.action && now.serial == was.serial && local_game();
}

/* True means consume. Never translate a failed, stale or double press
   into a stock command at the same ordinal on a different page. */
static bool gesture(uintptr_t view, bool back) {
    AcMount *menu_mount = lookup(view);
    if (!menu_mount) {
        /* A press in the first frame (or a failed mount) cannot reach
           either stock play action before a campaign is selected. */
        if (back || !library_title || !local_game())
            return false;
        AcVector v;
        unsigned pos;
        uint32_t key;
        return vector_at(view, &v, &pos) && classify(view, &v) == AC_TITLE
               && field(game.read, v.begin + pos * ITEM_SIZE, 0x10, &key, sizeof key)
               && (key == 600010 || key == 600012);
    }
    if (menu_mount->changing)
        return true;
    bool inside = menu_mount->child.begin != 0;
    if (back && !inside && !menu_mount->session)
        return false;
    unsigned index = 0;
    AcVector vector;
    if (!vector_at(view, &vector, &index) || !matches(view, 0, menu_mount->table)
        || !same_vec(&vector, inside ? &menu_mount->child : &menu_mount->original))
        return inside || menu_mount->session;
    if (!inside && !menu_mount->session
        && (menu_mount->custom ? index >= menu_mount->custom : index != menu_mount->entry))
        return false;
    if (back && inside && menu_mount->screen == AC_PAUSE && menu_mount->session && enabled(view)) {
        AcPauseBack token;
        if (pause_identity(&token))
            menu_mount->back = token;
    }
    uint64_t now = game.clock();
    if (!enabled(view) || now < menu_mount->accept_after || menu_mount->pending
        || (inside && !back && (index >= AC_ROWS || !menu_mount->keys[index])))
        return true;
    AcFrame frame;
    if (!ac_frame(&frame) || frame.until <= now || frame.suspended || !local_game())
        return true;
    if (!inside) {
        if (menu_mount->custom) {
            if (index >= menu_mount->custom || menu_mount->version != frame.library.revision)
                return true;
            menu_mount->entry = index;
        }
        if (!claim_list(menu_mount, &frame, index, now))
            return true;
    }
    AcRequest q = {.owner = menu_mount->session,
                   .context = menu_mount->context,
                   .screen = menu_mount->screen,
                   .when = now,
                   .gesture = inside ? (back ? AC_BACK : AC_SELECT) : AC_OPEN,
                   .serial = unique(&sequence),
                   .key = inside && !back ? menu_mount->keys[index] : 0,
                   .revision = menu_mount->revision};
    if (!inside && menu_mount->custom) {
        q.key = menu_mount->root[index];
        q.revision = menu_mount->version;
    }
    if (!ac_post(&q)) {
        if (!inside)
            clear_session(menu_mount);
        atomic_fetch_add(&ac_meter.dropped, 1);
        return true;
    }
    if (!inside)
        atomic_fetch_add(&ac_meter.opened, 1);
    else if (back)
        atomic_fetch_add(&ac_meter.back, 1);
    else
        atomic_fetch_add(&ac_meter.submitted, 1);
    menu_mount->pending = q.serial;
    menu_mount->deadline = now + 900;
    return true;
}
#endif
