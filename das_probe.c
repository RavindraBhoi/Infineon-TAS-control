#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "das_api.h"

das_api_t *das = NULL;

int main(int argc, char **argv) {
    const char *host = (argc > 1) ? argv[1] : "localhost";
    unsigned err = DAS_NO_ERROR;

    das = das_api_load(DAS_API_VERSION_MAJOR, &err);
    if (!das || err != DAS_NO_ERROR) {
        fprintf(stderr, "das_api_load failed (err=0x%08x)\n", err);
        return 1;
    }

    printf("Loaded: %s (%s) v%u.%u (API v%u.%u)\n",
           das->name, das->manufacturer_name,
           das->version_major, das->version_minor,
           das->das_api_v_major, das->das_api_v_minor);

    das_client_info_t ci;
    memset(&ci, 0, sizeof(ci));
    snprintf(ci.name, sizeof(ci.name), "das_probe");
    snprintf(ci.manufacturer_name, sizeof(ci.manufacturer_name), "Local");
    ci.version_major = 1;
    ci.version_minor = 0;
    ci.das_api_v_major = DAS_API_VERSION_MAJOR;
    ci.das_api_v_minor = DAS_API_VERSION_MINOR;
    snprintf(ci.date, sizeof(ci.date), "%s", __DATE__);
    ci.process_id = (uint32_t)getpid();

    das->init(&ci, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "das->init failed (err=0x%08x)\n", err);
        return 1;
    }

    das_servers_on_host_list_t servers;
    memset(&servers, 0, sizeof(servers));
    das->get_das_servers(host, &servers, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "get_das_servers('%s') failed (err=0x%08x)\n", host, err);
        fprintf(stderr, "Make sure tas_server_console is running.\n");
        das->exit(1000, &err);
        return 1;
    }

    printf("Found %u server(s) on %s:\n", servers.n_das_servers, host);
    for (uint32_t i = 0; i < servers.n_das_servers; i++) {
        const das_server_info_t *si = &servers.si[i];
        printf("\n[%u] %s (%s) at %s:%s  v%u.%u  PID=%u\n",
               i, si->name, si->manufacturer_name,
               si->server_host_addr, si->server_host_port,
               si->version_major, si->version_minor, si->process_id);
        printf("    Ports: JTAG=%u USB=%u DUMMY=%u SIM=%u COM=%u\n",
               si->ports[DAS_PT_JTAG],
               si->ports[DAS_PT_USB],
               si->ports[DAS_PT_DUMMY_DEVICE],
               si->ports[DAS_PT_SIMULATOR],
               si->ports[DAS_PT_COM_PORT]);

        das_server_port_type_t ptype = DAS_PT_INVALID;
        if (si->ports[DAS_PT_JTAG] > 0) {
            ptype = DAS_PT_JTAG;
        } else if (si->ports[DAS_PT_USB] > 0) {
            ptype = DAS_PT_USB;
        }
        if (ptype == DAS_PT_INVALID) {
            continue;
        }

        unsigned port_err = DAS_NO_ERROR;
        das_port_t port = das->open_port(DAS_OPO_DEFAULT, si, &das_default_key, &port_err);
        if (!port || port_err != DAS_NO_ERROR) {
            printf("    open_port failed (err=0x%08x)\n", port_err);
            continue;
        }

        das->map_port(port, DAS_MPO_CTDO_NO_RST, ptype, 0, &port_err);
        if (port_err != DAS_NO_ERROR) {
            printf("    map_port failed (err=0x%08x)\n", port_err);
            das->close_port(port, &port_err);
            continue;
        }

        das_device_info_t dev;
        memset(&dev, 0, sizeof(dev));
        das->connect_to_device(port, 0, &dev, &port_err);
        if (port_err == DAS_NO_ERROR) {
            printf("    CONNECTED DEVICE: %s  (id0=0x%08x, id1=0x%08x)\n",
                   dev.name, dev.id.id0, dev.id.id1);
            das->disconnect_device(port, &port_err);
        } else {
            printf("    connect_to_device failed (err=0x%08x)\n", port_err);
        }

        das->close_port(port, &port_err);
    }

    das->exit(1000, &err);
    return 0;
}
