#pragma once
// Tests that pair sockets locally listen on loopback only. Listening on every
// interface (g_socket_listener_add_any_inet_port) gets no further traffic but
// makes Windows Defender Firewall ask whether to allow network access (seen in
// the decision 14 requalification for the relay and native producer tests).
#include <gio/gio.h>
static inline guint16 flTestLoopbackPort(GSocketListener* listener) {
    GInetAddress* address = g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4);
    GSocketAddress* bind = g_inet_socket_address_new(address, 0);
    g_object_unref(address);
    GSocketAddress* effective = nullptr;
    const gboolean ok = g_socket_listener_add_address(listener, bind, G_SOCKET_TYPE_STREAM,
                                                      G_SOCKET_PROTOCOL_TCP, nullptr, &effective, nullptr);
    g_object_unref(bind);
    guint16 port = 0;
    if (ok && effective) port = g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(effective));
    if (effective) g_object_unref(effective);
    return port;
}
