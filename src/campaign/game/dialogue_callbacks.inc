/* Pair a story dialogue with its own local answer. */
/* AC6 owns the in-mission question and each pilot's answer. Keep the local dialog logically open
 * until both pilots choose the same option. Disagreement requires fresh consent. Never submit a
 * peer's answer. */
#include "campaign/presentation/talk_values.h"
typedef TalkResult *(*StoryQuery)(uintptr_t, TalkResult *, uintptr_t);
#include "campaign/progress/outcome.h"
#include "campaign/presentation/talk.h"
#include "campaign/interactions/prompt_reader.h"
#undef STORY_CALLER

static bool dialog_source(TandemRead read, uintptr_t image, uint64_t token, uintptr_t owner) {
    uint64_t attempt = atomic_load(&bridge.outcome) >> 8;
    const Area *area = bridge_area(token);
    return attempt && area && area->choice && area == story_map((uint16_t)attempt)
           && callback_now() < atomic_load(&bridge.outcome_until)
           && mission_source(read, image, (uint16_t)attempt, owner, true);
}

static bool dialog_call(const StoryTalkCall *call) {
    return call->query
           && (call->code == 22
                   ? !call->argc
                   : call->code == 58 && call->argc == 1 && call->known == 1 && !call->arg[0]);
}

/* 3 is a local observation only: AC6 closed an observed dialog before
   publishing a usable response. Never serialize it as either answer. */
static bool answer_unknown(uint64_t token, uint64_t answer) {
    return answer == ((token << 2) | 3);
}

static void coordinate_dialog(uint64_t token, int query, TalkResult *result, int choice) {
    if (!token || result->type != 2 || callback_now() >= atomic_load(&bridge.expires)
        || atomic_load(&bridge.taken) == token)
        return;
    /* A short link gap revokes remote effects, NOT this pilot's already
       open decision. Only retain a known local prompt on the exact same
       attempt. A listening-only callback cannot start a new decision. */
    bool open = atomic_load(&bridge.dialog) == token,
         asked = atomic_load(&bridge.question) == token;
    if (atomic_load(&bridge.active) != token
        && ((!open && !asked) || atomic_load(&bridge.listening) != token))
        return;
    uint64_t release = atomic_load(&bridge.release);
    bool agreed = (release >> 2) == token && (release & 3) > 0 && (release & 3) <= 2;
    if (query == 58) {
        if (result->value == 1) {
            atomic_store(&bridge.dialog, token);
        } else if (!result->value && asked && !open) {
            /* The prompt command ran here but the menu has never been
               observed open. Its previous result is not this choice. */
            result->value = 1;
        } else if (!result->value && open && !agreed) {
            uint64_t current = atomic_load(&bridge.answer);
            if (!current || answer_unknown(token, current)) {
                unsigned value = choice == 1 || choice == 2 ? (unsigned)choice : 3;
                atomic_compare_exchange_strong(&bridge.answer, &current, (token << 2) | value);
            }
            /* After capturing the response the native field can clear
               while AC6 repeats f58. That is not a second vote. */
            if ((atomic_load(&bridge.answer) >> 2) == token)
                result->value = 1;
        }
    } else if (query == 22 && agreed && open) {
        result->value = (int32_t)(release & 3);
        atomic_store(&bridge.taken, token);
        atomic_store(&bridge.dialog, 0);
    }
}

static TalkResult *story_predicate(uintptr_t owner, TalkResult *out, uintptr_t args) {
    uintptr_t image = atomic_load(&bridge.image);
    StoryQuery original = (StoryQuery)(image + 0x1799fe0);
    DoorQuery parent = door_query;
    door_query = (DoorQuery){.owner = owner};
    TalkResult *result = original(owner, out, args);
    bool retired = door_query.retired;
    door_query = parent;
    if (retired)
        return result; /* no second press after the gate opened */
    uint64_t token;
    if (result != out || !result || result->type != 2)
        return result;
    bool active = bridge_alive(&token);
    /* A native failure can retire the co-op seat before its callbacks
       finish. Observe only the current, already admitted local receipt. */
    uint64_t attempt = atomic_load(&bridge.outcome) >> 8;
    int query = -1;
    if (attempt && result_candidate(result->value)
        && callback_now() < atomic_load(&bridge.outcome_until) && is_node(owner, 0x3b82e10)) {
        TandemRead read = atomic_load(&bridge.read);
        uintptr_t method = talk_method(read, image, args, 8);
        if (method) {
            query = ((int32_t (*)(uintptr_t))method)(args);
            inspect_result(read, image, attempt, owner, args, query, result->value);
            if (!active && query == 312 && result->value == 1)
                milestone_read(read, image, owner, args, 0, NULL, result);
        }
    }
    if (!active) {
        if (result->value == 1 && atomic_load(&bridge.radio.node.scope)
            && is_node(owner, 0x3b82e10)) {
            TandemRead read = atomic_load(&bridge.read);
            uintptr_t method = talk_method(read, image, args, 8);
            if (!method || ((int32_t (*)(uintptr_t))method)(args) == 57)
                radio_retire();
        }
        token = atomic_load(&bridge.listening);
        if (!token
            || (token != atomic_load(&bridge.dialog) && token != atomic_load(&bridge.question))
            || callback_now() >= atomic_load(&bridge.expires))
            return result;
    }
    const Area *area = bridge_area(token);
    if (!area || !is_node(owner, 0x3b82e10))
        return result;
    TandemRead read = atomic_load(&bridge.read);
    if (query < 0) {
        uintptr_t method = talk_method(read, image, args, 8);
        if (!method)
            return result;
        query = ((int32_t (*)(uintptr_t))method)(args);
    }
    if (active && query == 57 && (unsigned)result->value <= 1
        && atomic_load(&bridge.radio.node.scope)) {
        radio_read(read, image, owner, args, token, area, result);
        return result;
    }
    if (active && query == 312 && (unsigned)result->value <= 1) {
        milestone_read(read, image, owner, args, token, area, result);
        return result;
    }
    if (active && (query == 56 || query == 325 || query == 332) && (unsigned)result->value <= 1) {
        StoryTalkCall call = {
            .query = 1, .code = (uint32_t)query, .positive = (uint8_t)result->value};
        uintptr_t target = talk_source(read, image, area, owner, &call);
        if (target && talk_args(read, image, args, &call)) {
            unsigned choice =
                share_talk_input(read, image, area, token, target, &call, callback_now());
            if (choice != TALK_KEEP)
                result->value = choice == TALK_ACCEPT;
        }
        return result;
    }
    StoryTalkCall call = {.query = 1, .code = (uint32_t)query};
    if ((query != 58 && query != 22) || !dialog_source(read, image, token, owner)
        || !talk_args(read, image, args, &call) || !dialog_call(&call))
        return result;
    int32_t answer = 0;
    uint64_t captured = atomic_load(&bridge.answer);
    if (query == 58 && !result->value && atomic_load(&bridge.dialog) == token
        && (!captured || answer_unknown(token, captured))) {
        uintptr_t p, q;
        if (!GET(image, STORY_DIALOG, p) || !GET(p, 0x18, q) || !GET(q, 0x1b4, answer))
            answer = 0;
    }
    coordinate_dialog(token, query, result, answer);
    return result;
}
