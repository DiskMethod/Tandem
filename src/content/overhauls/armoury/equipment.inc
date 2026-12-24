/* Build-specific equipment identifiers and capabilities. */
enum { PA_EFFECT = 200001630, TD_BAY_OS = 18, UNARMED = 110000, UNARMED_VARIATION = 80000 };

static const TDCore td_cores[] = {
    {75000000, 12, 0, 0, 0},
    {75010000, 13, 3300, 170100000, 170100001},
    {75020000, 14, 0, 0, 0},
    {75030000, 15, 20000, 170300000, 170300001},
    /* Additional action and passive cores have no stock pulse gauge. */
    {70000000, 12, 0, 0, 0},
    {70000100, 12, 0, 0, 0},
    {70000200, 12, 0, 0, 0},
    {70000300, 12, 0, 0, 0},
    {70000400, 12, 0, 0, 0},
    {70000500, 12, 0, 0, 0},
    {70000600, 12, 0, 0, 0},
};
static const TDWall td_walls[] = {
    {15, 75020000, 7000},
    {10, 35310000, 10000},
    {11, 30310000, 10000},
};
static const int32_t td_inside[] = {299000, 299100, 299200, 299300, 299400, 299500};
static const int32_t td_guards[] = {25000000, 25000100, 25010000, 25010100,
                                    25010200, 25010300, 25020000};
