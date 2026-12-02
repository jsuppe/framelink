/* Core C API from an installed FrameLink: headers, link and load. */
#include <stdio.h>
#include <string.h>
#include "framelink.h"
#include "framelink_memory.h"
#include "framelink_session.h"
#include "framelink_shared_cpu.h"
#include "framelink_slots.h"

int main(void) {
    const char* s = flResultString(FL_DEVICE_LOST);
    if (!s || !*s) { fprintf(stderr, "flResultString returned nothing\n"); return 1; }
    printf("framelink FL_VERSION %d, FL_DEVICE_LOST = \"%s\"\n", FL_VERSION, s);
    return FL_VERSION == 6 ? 0 : 1;
}
