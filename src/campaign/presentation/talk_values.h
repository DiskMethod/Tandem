#ifndef TANDEM_STORY_TALK_VALUES_H
#define TANDEM_STORY_TALK_VALUES_H

/* The query and command vectors do not use the same ABI. An argument
   typed as an object is released, never treated as an integer. */
typedef struct {
    int32_t value, unused, type, pad;
} TalkResult;

static uintptr_t talk_method(TandemRead read, uintptr_t image, uintptr_t args,
                             unsigned displacement) {
    uintptr_t table, method;
    if (!read || !GET(args, 0, table) || table < image + 0x3700000 || table >= image + 0x4cb0000
        || !GET(table, displacement, method) || method < image + 0x1000
        || method >= image + 0x3700000)
        return 0;
    return method;
}

#ifndef STORY_TEST
static void release_action(uintptr_t image, uintptr_t ptr) {
    if (ptr && ((int32_t (*)(uintptr_t))(image + 0x29235b0))(ptr + 8) == 1) {
        uintptr_t vtable;
        memcpy(&vtable, (const void *)ptr, sizeof vtable);
        void (*destroy)(uintptr_t);
        memcpy(&destroy, (const void *)vtable, sizeof destroy);
        destroy(ptr);
    }
}
#endif
static bool talk_integer(TandemRead read, uintptr_t image, uintptr_t args, unsigned index,
                         bool query, int32_t *value) {
    uintptr_t fn = talk_method(read, image, args, query ? 24 : 32);
    if (!fn)
        return false;
    if (query) {
        typedef TalkResult *(*Argument)(uintptr_t, TalkResult *, int32_t);
        TalkResult out = {0};
        if (((Argument)fn)(args, &out, (int32_t)index) != &out)
            return false;
        if (out.type == 3) {
#ifndef STORY_TEST
            uintptr_t object;
            memcpy(&object, &out, sizeof object);
            if (valid(object))
                release_action(image, object);
#endif
            return false;
        }
        if (out.type != 2)
            return false;
        *value = out.value;
    } else {
        typedef uintptr_t (*Argument)(uintptr_t, int32_t);
        uintptr_t p = ((Argument)fn)(args, (int32_t)index);
        int32_t type;
        if (!GET(p, 8, type) || type != 2 || !GET(p, 0, *value))
            return false;
    }
    return true;
}

static bool talk_args(TandemRead read, uintptr_t image, uintptr_t args, StoryTalkCall *call) {
    uintptr_t method = talk_method(read, image, args, call->query ? 16 : 24);
    if (!method)
        return false;
    int count = ((int32_t (*)(uintptr_t))method)(args);
    if (count < 1 || count > 32)
        return false;
    call->argc = (uint8_t)(count - 1);
    for (unsigned i = 0; i < call->argc && i < 4; i++)
        if (talk_integer(read, image, args, 1 + i, call->query != 0, &call->arg[i]))
            call->known |= (uint8_t)(1u << i);
    return true;
}

#endif
