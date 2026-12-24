#ifndef TANDEM_TEST_LOADING_H
#define TANDEM_TEST_LOADING_H

static void load_layer(unsigned side, const char *name) {
    Fixture *f = rigs + side;
    ptr(f->manager, 0xa0, f->active_menu[0]);
    ptr(f->active_menu[0], 8, f->active_menu[1]);
    ptr(f->active_menu[1], 0, f->active_menu[0]);
    ptr(f->active_menu[1], 16, f->active_menu[0]);
    ptr(f->active_menu[1], 0x28, f->panel_name[0]);
    for (unsigned j = 0; j <= strlen(name); j++)
        f->panel_name[0][j] = (uint8_t)name[j];
}

#endif
