static const struct {
    uint32_t rva;
    uint64_t a, b;
} entries[] = {
    {0x745870, 0xf88300000190818bULL, 0x89067ec23b0474feULL},
    {0x74587e, 0xc300000190918906ULL, 0x2b37e938244c8d48ULL},
    {0x7458e0, 0x75010000036481f6ULL, 0x4400000190818b41ULL},
    {0x756d65, 0xfffe0000019083c7ULL, 0x000080838b48ffffULL},
    {0x9543b0, 0x5541544157565540ULL, 0x24ac8d4857415641ULL},
    {0x953330, 0x5541544157565540ULL, 0x24ac8d4857415641ULL},
    {0x7f1f40, 0x0f0000000238b980ULL, 0x44ccc3fffff54385ULL},
    {0x7f1490, 0x8348574156415640ULL, 0x0f1049100ff330ecULL},
    {0x954cb0, 0x5e0ff30442100ff3ULL, 0x580ff3038ec88705ULL},
    {0x952e70, 0x30ec814857dc8b4cULL, 0x402444c748000001ULL},
    {0x953230, 0x058d480213ef56e9ULL, 0xb80789480319501cULL},
    {0x954e10, 0x5518588948c48b48ULL, 0x5641554154415756ULL},
    {0x9556e0, 0x6c894810245c8948ULL, 0x8348564157561824ULL},
    {0x71d480, 0x5441575655c48b48ULL, 0x8d48574156415541ULL},
    {0x71ea20, 0x8d48565355dc8b4cULL, 0x0170ec814890246cULL},
    {0x71ce00, 0x50538bffe5ec87e9ULL, 0x4100000084838d4cULL},
    {0x952240, 0x45046722890d280fULL, 0x0f6609110ff2c033ULL},
    {0x71e940, 0x8b4870ec83485340ULL, 0xc433480468160305ULL},
    {0x70d7c0, 0x83485718245c8948ULL, 0x48502474290f60ecULL},
    {0xb2f520, 0x83485710245c8948ULL, 0x270a1f058b4850ecULL},
    {0xb2f5e0, 0x83485710245c8948ULL, 0x27095f058b4840ecULL},
    {0x17226f0, 0x480380d7a10d8b48ULL, 0x334502439202158dULL},
};

static bool matches(uintptr_t image, TandemRead read) {
    if (image != (uintptr_t)GetModuleHandleW(NULL))
        return false;
    for (unsigned i = 0; i < sizeof(entries) / sizeof(*entries); i++) {
        uint64_t code[2];
        if (!GET(image, entries[i].rva, code) || code[0] != entries[i].a || code[1] != entries[i].b)
            return false;
    }
    uintptr_t poll, apply;
    return GET(image, AC6_NETWORK_CONTROLLER + 0x50, poll) && poll == image + 0x71d480
           && GET(image, AC6_NETWORK_CONTROLLER + 0x1b8, apply) && apply == image + 0x71e940;
}
