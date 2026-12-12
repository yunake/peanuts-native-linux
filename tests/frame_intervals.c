// Build with the patched dm/peanuts/peanuts_frametime.c and -DPEANUTS_LINUX.
#include "peanuts_frametime.h"
#include <assert.h>

int pnl_ft_since(uint64_t *cursor, uint32_t *us, int capacity, uint64_t *lost);

int main(void) {
    uint64_t cursor = 0, lost = 0, now = 0;
    uint32_t us[PN_FT_CAP];
    pn_ft_push(now);
    for (int i = 1; i <= 5; ++i) pn_ft_push(now += i * 1000);
    assert(pnl_ft_since(&cursor, us, 3, &lost) == 3);
    assert(lost == 2 && us[0] == 3 && us[2] == 5);
    assert(pnl_ft_since(&cursor, us, 3, &lost) == 0 && lost == 0);
    pn_ft_push(now += 2000000000ull);
    assert(pnl_ft_since(&cursor, us, 3, &lost) == 0);
    for (int i = 0; i < PN_FT_CAP + 2; ++i) pn_ft_push(now += 16000000);
    assert(pnl_ft_since(&cursor, us, PN_FT_CAP, &lost) == PN_FT_CAP);
    assert(lost == 2 && us[0] == 16000 && us[PN_FT_CAP - 1] == 16000);
    pn_ft_reset();
    pn_ft_push(0);
    pn_ft_push(17000000);
    assert(pnl_ft_since(&cursor, us, PN_FT_CAP, &lost) == 1 && us[0] == 17000);
}
