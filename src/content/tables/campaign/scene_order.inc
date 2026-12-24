/* Clips AC6 can queue in this order in one sequence. A row describes
   precedence, NOT equivalence. Reused clips in other areas, alternate
   endings of a chain and separate visits to the same clip are unrelated. */
static const struct {
    uint16_t area;
    uint32_t before, after;
} scene_order[] = {
    {110, 10000020, 200000},   {110, 10000020, 200010},   {260, 50400040, 200011},
    {370, 10100010, 200000},   {490, 20300000, 200000},   {610, 41000030, 200000},
    {630, 41000070, 41000065}, {630, 41000065, 41000060}, {630, 41000070, 41000060},
    {640, 41100030, 200011},   {680, 3600050, 200011},    {750, 30000000, 200000},
    {780, 30000020, 200000},   {860, 41100040, 200010},
};
