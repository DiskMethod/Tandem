#ifndef TANDEM_FIELD_H
#define TANDEM_FIELD_H
#include "runtime/context.h"
#include "network/flow.h"

enum { TC_FIELD = 7 };

bool field_install(uintptr_t image, TandemRead read);
void field_tick(const Campaign *campaign);
bool field_receive(const Campaign *campaign, const TcHead *header, const void *data);
unsigned field_pickups(const Campaign *campaign);
#endif
