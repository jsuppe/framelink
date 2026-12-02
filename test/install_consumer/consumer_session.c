/* Session library from an installed FrameLink: headers, link and load. */
#include <stdio.h>
#include "framelink_session_transport.h"

int main(void) {
    gboolean (*peer_closed)(FlGstSession*, guint) = fl_gst_session_peer_closed;
    if (!peer_closed) return 1;
    printf("framelink_gst_session linked (FL_VERSION %d)\n", FL_VERSION);
    return 0;
}
