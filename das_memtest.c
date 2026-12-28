#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "das_api.h"

das_api_t *das = NULL;

static int das_read32(das_port_t port, uint32_t addr, uint32_t *out) {
    unsigned err = DAS_NO_ERROR;
    das_transaction_t tx;
    memset(&tx, 0, sizeof(tx));
    tx.action = DAS_TRA_R | DAS_TRA_WORD32;
    tx.addr_map = 0;
    tx.n_bytes = 4;
    tx.address = addr;
    tx.data = out;

    das_list_t list;
    memset(&list, 0, sizeof(list));
    list.control = DAS_LC_DEFAULT;
    list.n_items = 1;
    list.transaction = &tx;

    das->send_list(port, &list, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "send_list(R 0x%08x) failed: err=0x%08x\n", addr, err);
        return -1;
    }
    das->wait_list(port, DAS_DEFAULT_TIMEOUT, &list, &err);
    if (err != DAS_NO_ERROR || list.status != DAS_LS_OK || tx.status != DAS_TS_OK) {
        fprintf(stderr, "wait_list(R 0x%08x) failed: err=0x%08x status=0x%x tx=0x%x tx_err=0x%x\n",
                addr, err, list.status, tx.status, tx.error);
        return -1;
    }
    return 0;
}

static int das_write32(das_port_t port, uint32_t addr, uint32_t value) {
    unsigned err = DAS_NO_ERROR;
    uint32_t buf = value;
    das_transaction_t tx;
    memset(&tx, 0, sizeof(tx));
    tx.action = DAS_TRA_W | DAS_TRA_WORD32;
    tx.addr_map = 0;
    tx.n_bytes = 4;
    tx.address = addr;
    tx.data = &buf;

    das_list_t list;
    memset(&list, 0, sizeof(list));
    list.control = DAS_LC_DEFAULT;
    list.n_items = 1;
    list.transaction = &tx;

    das->send_list(port, &list, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "send_list(W 0x%08x) failed: err=0x%08x\n", addr, err);
        return -1;
    }
    das->wait_list(port, DAS_DEFAULT_TIMEOUT, &list, &err);
    if (err != DAS_NO_ERROR || list.status != DAS_LS_OK || tx.status != DAS_TS_OK) {
        fprintf(stderr, "wait_list(W 0x%08x) failed: err=0x%08x status=0x%x tx=0x%x tx_err=0x%x\n",
                addr, err, list.status, tx.status, tx.error);
        return -1;
    }
    return 0;
}

int main(int argc, char **argv) {
    uint32_t test_addr = 0x70001000u; /* CPU0 DSPR0 (safe RAM test) */
    uint32_t test_pat = 0xA55A1234u;
    if (argc > 1) {
        test_addr = (uint32_t)strtoul(argv[1], NULL, 0);
    }

    unsigned err = DAS_NO_ERROR;
    das = das_api_load(DAS_API_VERSION_MAJOR, &err);
    if (!das || err != DAS_NO_ERROR) {
        fprintf(stderr, "das_api_load failed (err=0x%08x)\n", err);
        return 1;
    }

    das_client_info_t ci;
    memset(&ci, 0, sizeof(ci));
    snprintf(ci.name, sizeof(ci.name), "das_memtest");
    snprintf(ci.manufacturer_name, sizeof(ci.manufacturer_name), "Local");
    ci.version_major = 1;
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
    das->get_das_servers("localhost", &servers, &err);
    if (err != DAS_NO_ERROR || servers.n_das_servers == 0) {
        fprintf(stderr, "No TAS/DAS server found on localhost (err=0x%08x)\n", err);
        das->exit(1000, &err);
        return 1;
    }

    das_port_t port = das->open_port(DAS_OPO_DEFAULT, &servers.si[0], &das_default_key, &err);
    if (!port || err != DAS_NO_ERROR) {
        fprintf(stderr, "open_port failed (err=0x%08x)\n", err);
        das->exit(1000, &err);
        return 1;
    }

    das->map_port(port, DAS_MPO_CTDO_NO_RST, DAS_PT_JTAG, 0, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "map_port failed (err=0x%08x)\n", err);
        das->close_port(port, &err);
        das->exit(1000, &err);
        return 1;
    }

    das_device_info_t dev;
    memset(&dev, 0, sizeof(dev));
    das->connect_to_device(port, 0, &dev, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "connect_to_device failed (err=0x%08x)\n", err);
        das->close_port(port, &err);
        das->exit(1000, &err);
        return 1;
    }
    printf("Connected: %s (id0=0x%08x)\n", dev.name, dev.id.id0);

    das->init_device(port, &das_default_key, DAS_DIO_HOT_ATTACH, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "init_device(HOT_ATTACH) failed (err=0x%08x)\n", err);
        das->disconnect_device(port, &err);
        das->close_port(port, &err);
        das->exit(1000, &err);
        return 1;
    }

    /* 1. Read-only check: SCU_CHIPID @ 0xF0036140 */
    uint32_t chipid = 0;
    if (das_read32(port, 0xF0036140u, &chipid) == 0) {
        printf("READ SCU_CHIPID (0xF0036140) = 0x%08x  [OK]\n", chipid);
    }

    /* 2. Safe RAM R/W test with restore */
    uint32_t orig = 0, verify = 0;
    int ok = 0;
    if (das_read32(port, test_addr, &orig) == 0) {
        printf("READ  @ 0x%08x orig   = 0x%08x\n", test_addr, orig);
        if (das_write32(port, test_addr, test_pat) == 0 &&
            das_read32(port, test_addr, &verify) == 0) {
            printf("WRITE @ 0x%08x pat    = 0x%08x\n", test_addr, test_pat);
            printf("READ  @ 0x%08x verify = 0x%08x  [%s]\n",
                   test_addr, verify, (verify == test_pat) ? "PASS" : "FAIL");
            ok = (verify == test_pat);
            das_write32(port, test_addr, orig);
            printf("RESTORE @ 0x%08x        = 0x%08x\n", test_addr, orig);
        }
    }

    das->disconnect_device(port, &err);
    das->close_port(port, &err);
    das->exit(1000, &err);
    return ok ? 0 : 1;
}
