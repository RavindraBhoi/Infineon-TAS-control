#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include "das_api.h"

das_api_t *das = NULL;

static int das_read32(das_port_t port, uint32_t addr, uint32_t *out) {
    unsigned err = DAS_NO_ERROR;
    das_transaction_t tx = {0};
    tx.action = DAS_TRA_R | DAS_TRA_WORD32;
    tx.addr_map = 0;
    tx.n_bytes = 4;
    tx.address = addr;
    tx.data = out;

    das_list_t list = {0};
    list.control = DAS_LC_DEFAULT;
    list.n_items = 1;
    list.transaction = &tx;

    das->send_list(port, &list, &err);
    if (err != DAS_NO_ERROR) return -1;
    das->wait_list(port, DAS_DEFAULT_TIMEOUT, &list, &err);
    return (err == DAS_NO_ERROR && list.status == DAS_LS_OK && tx.status == DAS_TS_OK) ? 0 : -1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <addr1> [addr2 ...]\n", argv[0]);
        return 1;
    }
    unsigned err = DAS_NO_ERROR;
    das = das_api_load(DAS_API_VERSION_MAJOR, &err);
    if (!das || err != DAS_NO_ERROR) return 1;

    das_client_info_t ci = {0};
    snprintf(ci.name, sizeof(ci.name), "das_read");
    snprintf(ci.manufacturer_name, sizeof(ci.manufacturer_name), "Local");
    ci.version_major = 1;
    ci.das_api_v_major = DAS_API_VERSION_MAJOR;
    ci.das_api_v_minor = DAS_API_VERSION_MINOR;
    snprintf(ci.date, sizeof(ci.date), "%s", __DATE__);
    ci.process_id = (uint32_t)getpid();
    das->init(&ci, &err);

    das_servers_on_host_list_t servers = {0};
    das->get_das_servers("localhost", &servers, &err);
    if (err != DAS_NO_ERROR || servers.n_das_servers == 0) {
        fprintf(stderr, "No TAS/DAS server found.\n");
        das->exit(1000, &err);
        return 1;
    }
    das_port_t port = das->open_port(DAS_OPO_DEFAULT, &servers.si[0], &das_default_key, &err);
    das->map_port(port, DAS_MPO_CTDO_NO_RST, DAS_PT_JTAG, 0, &err);
    das_device_info_t dev = {0};
    das->connect_to_device(port, 0, &dev, &err);
    das->init_device(port, &das_default_key, DAS_DIO_HOT_ATTACH, &err);

    for (int i = 1; i < argc; i++) {
        uint32_t addr = (uint32_t)strtoul(argv[i], NULL, 0);
        uint32_t val = 0;
        if (das_read32(port, addr, &val) == 0) {
            printf("0x%08x = 0x%08x\n", addr, val);
        } else {
            printf("0x%08x = READ_ERROR\n", addr);
        }
    }

    das->disconnect_device(port, &err);
    das->close_port(port, &err);
    das->exit(1000, &err);
    return 0;
}
