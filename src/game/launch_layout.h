#ifndef TANDEM_LAUNCH_LAYOUT_H
#define TANDEM_LAUNCH_LAYOUT_H

/* Shared by the shot scanner and read-only local impact observations. */
enum {
    CAP_GROUPS = 1024,
    GROUP_BYTES = 0xba0,
    SHOT_BYTES = 0x1920,
    LAUNCH_SCAN = 48,
    LAUNCH_INSTANCE_TYPE = 0x37c2de8
};
#endif
