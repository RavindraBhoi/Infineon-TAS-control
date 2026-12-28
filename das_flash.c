#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>

#include "das_api.h"

das_api_t *das = NULL;

/* TC397XE (TC39B) verified addresses from IfxFlash_cfg.h & IfxDmu_reg.h */
#define PFLASH_CACHED_START    0x80000000u
#define PFLASH_CACHED_END      0x80FFFFFFu
#define PFLASH_UNCACHED_START  0xA0000000u
#define PFLASH_UNCACHED_END    0xA0FFFFFFu
#define PFLASH_SIZE            0x01000000u /* 16 MB across PF0..PF5 */
#define PFLASH_SECTOR_SIZE     0x00004000u /* 16 KB logical sector */
#define PFLASH_PAGE_SIZE       32u         /* 32 bytes per PFlash page */

#define UCB_START              0xAF400000u
#define UCB_END                0xAF40FFFFu

#define FLASH_CMD_BASE         0xAF000000u
#define DMU_HF_STATUS_ADDR     0xF8040010u
#define DMU_HF_ERRSR_ADDR      0xF8040034u

#define MAX_SECTORS            (PFLASH_SIZE / PFLASH_SECTOR_SIZE)

/* --- Low-level DAS helpers --- */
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
    if (err != DAS_NO_ERROR || list.status != DAS_LS_OK || tx.status != DAS_TS_OK) {
        return -1;
    }
    return 0;
}

static int das_write32(das_port_t port, uint32_t addr, uint32_t val) {
    unsigned err = DAS_NO_ERROR;
    uint32_t buf = val;
    das_transaction_t tx = {0};
    tx.action = DAS_TRA_W | DAS_TRA_WORD32;
    tx.addr_map = 0;
    tx.n_bytes = 4;
    tx.address = addr;
    tx.data = &buf;

    das_list_t list = {0};
    list.control = DAS_LC_DEFAULT;
    list.n_items = 1;
    list.transaction = &tx;

    das->send_list(port, &list, &err);
    if (err != DAS_NO_ERROR) return -1;
    das->wait_list(port, DAS_DEFAULT_TIMEOUT, &list, &err);
    if (err != DAS_NO_ERROR || list.status != DAS_LS_OK || tx.status != DAS_TS_OK) {
        return -1;
    }
    return 0;
}

static int das_read_block(das_port_t port, uint32_t addr, uint8_t *buf, uint32_t len) {
    uint32_t off = 0;
    while (off < len) {
        uint32_t chunk = len - off;
        if (chunk > 256) chunk = 256;
        unsigned err = DAS_NO_ERROR;
        das_transaction_t tx = {0};
        tx.action = DAS_TRA_R | DAS_TRA_WORD32;
        tx.addr_map = 0;
        tx.n_bytes = (uint16_t)chunk;
        tx.address = addr + off;
        tx.data = buf + off;

        das_list_t list = {0};
        list.control = DAS_LC_DEFAULT;
        list.n_items = 1;
        list.transaction = &tx;

        das->send_list(port, &list, &err);
        if (err != DAS_NO_ERROR) return -1;
        das->wait_list(port, DAS_DEFAULT_TIMEOUT, &list, &err);
        if (err != DAS_NO_ERROR || list.status != DAS_LS_OK || tx.status != DAS_TS_OK) {
            return -1;
        }
        off += chunk;
    }
    return 0;
}

/* --- DMU Flash command helpers (matches IfxFlash.h) --- */
static int flash_wait_unbusy(das_port_t port) {
    for (int i = 0; i < 5000; i++) {
        uint32_t st = 0;
        if (das_read32(port, DMU_HF_STATUS_ADDR, &st) != 0) {
            fprintf(stderr, "ERROR: failed to read DMU_HF_STATUS\n");
            return -1;
        }
        if ((st & 0xFFu) == 0) {
            return 0;
        }
        usleep(1000);
    }
    fprintf(stderr, "ERROR: DMU busy timeout\n");
    return -1;
}

static int flash_clear_status(das_port_t port) {
    return das_write32(port, FLASH_CMD_BASE | 0x5554u, 0xFAu);
}

static int flash_reset_to_read(das_port_t port) {
    return das_write32(port, FLASH_CMD_BASE | 0x5554u, 0xF0u);
}

static int flash_check_err(das_port_t port, const char *ctx) {
    uint32_t errsr = 0;
    if (das_read32(port, DMU_HF_ERRSR_ADDR, &errsr) != 0) {
        fprintf(stderr, "ERROR: cannot read DMU_HF_ERRSR after %s\n", ctx);
        return -1;
    }
    if (errsr != 0) {
        fprintf(stderr, "ERROR: DMU_HF_ERRSR=0x%08x after %s\n", errsr, ctx);
        return -1;
    }
    return 0;
}

static int flash_erase_sector(das_port_t port, uint32_t sector_addr) {
    if (flash_clear_status(port) != 0) return -1;
    if (das_write32(port, FLASH_CMD_BASE | 0xAA50u, sector_addr) != 0) return -1;
    if (das_write32(port, FLASH_CMD_BASE | 0xAA58u, 1u) != 0) return -1;
    if (das_write32(port, FLASH_CMD_BASE | 0xAAA8u, 0x80u) != 0) return -1;
    if (das_write32(port, FLASH_CMD_BASE | 0xAAA8u, 0x50u) != 0) return -1;
    if (flash_wait_unbusy(port) != 0) return -1;
    return flash_check_err(port, "erase_sector");
}

static int flash_program_page(das_port_t port, uint32_t page_addr, const uint8_t data[PFLASH_PAGE_SIZE]) {
    if (flash_clear_status(port) != 0) return -1;
    /* Enter PFlash page mode */
    if (das_write32(port, FLASH_CMD_BASE | 0x5554u, 0x50u) != 0) return -1;
    /* Load 32 bytes as 4 x (wordL, wordU) */
    for (uint32_t i = 0; i < PFLASH_PAGE_SIZE; i += 8) {
        uint32_t wL = 0, wU = 0;
        memcpy(&wL, data + i, 4);
        memcpy(&wU, data + i + 4, 4);
        if (das_write32(port, FLASH_CMD_BASE | 0x55F0u, wL) != 0) return -1;
        if (das_write32(port, FLASH_CMD_BASE | 0x55F4u, wU) != 0) return -1;
    }
    /* Write page */
    if (das_write32(port, FLASH_CMD_BASE | 0xAA50u, page_addr) != 0) return -1;
    if (das_write32(port, FLASH_CMD_BASE | 0xAA58u, 0x00u) != 0) return -1;
    if (das_write32(port, FLASH_CMD_BASE | 0xAAA8u, 0xA0u) != 0) return -1;
    if (das_write32(port, FLASH_CMD_BASE | 0xAAA8u, 0xAAu) != 0) return -1;
    if (flash_wait_unbusy(port) != 0) return -1;
    return flash_check_err(port, "write_page");
}

/* --- Intel HEX parser into PFlash0..5 image buffer (skips UCB/BMHD for safety) --- */
static uint32_t normalize_pflash(uint32_t addr, bool *ok) {
    if (addr >= PFLASH_CACHED_START && addr <= PFLASH_CACHED_END) {
        *ok = true;
        return (addr - PFLASH_CACHED_START) + PFLASH_UNCACHED_START;
    }
    if (addr >= PFLASH_UNCACHED_START && addr <= PFLASH_UNCACHED_END) {
        *ok = true;
        return addr;
    }
    *ok = false;
    return addr;
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int hex_byte(const char *s) {
    int hi = hex_nibble(s[0]);
    int lo = hex_nibble(s[1]);
    if (hi < 0 || lo < 0) return -1;
    return (hi << 4) | lo;
}

static int load_ihex_pflash(const char *path, uint8_t *image, uint8_t *dirty_page, uint8_t *dirty_sector, uint32_t *total_bytes, uint32_t *skipped_ucb, uint32_t *min_addr, uint32_t *max_addr) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        perror("fopen");
        return -1;
    }

    char line[1024];
    uint32_t upper = 0;
    uint32_t line_no = 0;
    *total_bytes = 0;
    *skipped_ucb = 0;
    *min_addr = 0xFFFFFFFFu;
    *max_addr = 0;

    while (fgets(line, sizeof(line), fp)) {
        line_no++;
        if (line[0] != ':') continue;
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        if (len < 11) continue;

        int rec_len = hex_byte(line + 1);
        int addr_hi = hex_byte(line + 3);
        int addr_lo = hex_byte(line + 5);
        int rec_type = hex_byte(line + 7);
        if (rec_len < 0 || addr_hi < 0 || addr_lo < 0 || rec_type < 0) {
            fprintf(stderr, "Invalid HEX on line %u\n", line_no);
            fclose(fp);
            return -1;
        }

        uint32_t addr16 = ((uint32_t)addr_hi << 8) | (uint32_t)addr_lo;
        if (rec_type == 0x00) {
            for (int i = 0; i < rec_len; i++) {
                int b = hex_byte(line + 9 + i * 2);
                if (b < 0) {
                    fprintf(stderr, "Invalid data byte on line %u\n", line_no);
                    fclose(fp);
                    return -1;
                }
                uint32_t raw_addr = upper + addr16 + (uint32_t)i;
                if (raw_addr >= UCB_START && raw_addr <= UCB_END) {
                    (*skipped_ucb)++;
                    continue;
                }
                bool ok = false;
                uint32_t norm = normalize_pflash(raw_addr, &ok);
                if (!ok) {
                    fprintf(stderr, "SAFETY REFUSAL: address 0x%08x (line %u) is outside PFlash (0x80000000-0x80FFFFFF / 0xA0000000-0xA0FFFFFF)\n",
                            raw_addr, line_no);
                    fclose(fp);
                    return -1;
                }
                uint32_t off = norm - PFLASH_UNCACHED_START;
                image[off] = (uint8_t)b;
                dirty_page[off / PFLASH_PAGE_SIZE] = 1;
                dirty_sector[off / PFLASH_SECTOR_SIZE] = 1;
                (*total_bytes)++;
                if (norm < *min_addr) *min_addr = norm;
                if (norm > *max_addr) *max_addr = norm;
            }
        } else if (rec_type == 0x01) {
            break;
        } else if (rec_type == 0x04) {
            int hi = hex_byte(line + 9);
            int lo = hex_byte(line + 11);
            if (hi < 0 || lo < 0) { fclose(fp); return -1; }
            upper = (((uint32_t)hi << 8) | (uint32_t)lo) << 16;
        } else if (rec_type == 0x02) {
            int hi = hex_byte(line + 9);
            int lo = hex_byte(line + 11);
            if (hi < 0 || lo < 0) { fclose(fp); return -1; }
            upper = (((uint32_t)hi << 8) | (uint32_t)lo) << 4;
        }
    }

    fclose(fp);
    return 0;
}

int main(int argc, char **argv) {
    bool do_flash = false;
    bool do_reset = false;
    const char *hex_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--flash") == 0) {
            do_flash = true;
        } else if (strcmp(argv[i], "--dry-run") == 0) {
            do_flash = false;
        } else if (strcmp(argv[i], "--reset") == 0) {
            do_reset = true;
        } else {
            hex_path = argv[i];
        }
    }

    if (!hex_path) {
        fprintf(stderr, "Usage: %s [--dry-run | --flash] [--reset] <firmware.hex>\n", argv[0]);
        return 1;
    }

    uint32_t num_pages = PFLASH_SIZE / PFLASH_PAGE_SIZE;
    uint8_t *image = calloc(1, PFLASH_SIZE);
    uint8_t *dirty_page = calloc(1, num_pages);
    uint8_t *dirty_sector = calloc(1, MAX_SECTORS);
    if (!image || !dirty_page || !dirty_sector) {
        fprintf(stderr, "Out of memory\n");
        return 1;
    }
    /* Unprogrammed erased bytes on TC3xx PFlash read as 0x00 */
    uint32_t total_bytes = 0, skipped_ucb = 0, min_addr = 0, max_addr = 0;
    if (load_ihex_pflash(hex_path, image, dirty_page, dirty_sector, &total_bytes, &skipped_ucb, &min_addr, &max_addr) != 0) {
        free(image); free(dirty_page); free(dirty_sector);
        return 1;
    }

    uint32_t n_sectors = 0, n_pages = 0;
    for (uint32_t s = 0; s < MAX_SECTORS; s++) if (dirty_sector[s]) n_sectors++;
    for (uint32_t p = 0; p < num_pages; p++) if (dirty_page[p]) n_pages++;

    printf("Loaded HEX: %s\n", hex_path);
    printf("  Data bytes  : %u\n", total_bytes);
    printf("  Skipped UCB : %u (protected, never overwritten)\n", skipped_ucb);
    printf("  Range       : 0x%08x - 0x%08x (uncached PFlash0..5)\n", min_addr, max_addr);
    printf("  Sectors     : %u (16 KB each)\n", n_sectors);
    printf("  Pages       : %u (32 B each)\n", n_pages);
    for (uint32_t s = 0; s < MAX_SECTORS; s++) {
        if (dirty_sector[s]) {
            printf("    Sector %u: 0x%08x\n", s, PFLASH_UNCACHED_START + s * PFLASH_SECTOR_SIZE);
        }
    }

    if (!do_flash) {
        printf("\n[DRY RUN] Safety check passed. No flash operations performed.\n");
        printf("Re-run with --flash to erase, program, and verify PFlash.\n");
        free(image); free(dirty_page); free(dirty_sector);
        return 0;
    }

    /* Connect to TAS/DAS server */
    unsigned err = DAS_NO_ERROR;
    das = das_api_load(DAS_API_VERSION_MAJOR, &err);
    if (!das || err != DAS_NO_ERROR) {
        fprintf(stderr, "das_api_load failed (err=0x%08x)\n", err);
        free(image); free(dirty_page); free(dirty_sector);
        return 1;
    }

    das_client_info_t ci = {0};
    snprintf(ci.name, sizeof(ci.name), "das_flash");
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
        fprintf(stderr, "No TAS/DAS server found on localhost.\n");
        das->exit(1000, &err);
        free(image); free(dirty_page); free(dirty_sector);
        return 1;
    }

    das_port_t port = das->open_port(DAS_OPO_DEFAULT, &servers.si[0], &das_default_key, &err);
    if (!port || err != DAS_NO_ERROR) {
        fprintf(stderr, "open_port failed (err=0x%08x)\n", err);
        das->exit(1000, &err);
        free(image); free(dirty_page); free(dirty_sector);
        return 1;
    }

    das->map_port(port, DAS_MPO_DEFAULT, DAS_PT_JTAG, 0, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "map_port failed (err=0x%08x)\n", err);
        das->close_port(port, &err);
        das->exit(1000, &err);
        free(image); free(dirty_page); free(dirty_sector);
        return 1;
    }

    das_device_info_t dev = {0};
    das->connect_to_device(port, 0, &dev, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "connect_to_device failed (err=0x%08x)\n", err);
        das->close_port(port, &err);
        das->exit(1000, &err);
        free(image); free(dirty_page); free(dirty_sector);
        return 1;
    }
    printf("\nConnected: %s (id0=0x%08x)\n", dev.name, dev.id.id0);

    /* Halt device via RESET_AND_HALT so CPU isn't executing PFlash while erasing */
    das->init_device(port, &das_default_key, DAS_DIO_RESET_AND_HALT, &err);
    if (err != DAS_NO_ERROR) {
        fprintf(stderr, "init_device(RESET_AND_HALT) failed (err=0x%08x)\n", err);
        das->disconnect_device(port, &err);
        das->close_port(port, &err);
        das->exit(1000, &err);
        free(image); free(dirty_page); free(dirty_sector);
        return 1;
    }

    int rc = 0;
    /* 1. Erase sectors */
    for (uint32_t s = 0; s < MAX_SECTORS; s++) {
        if (!dirty_sector[s]) continue;
        uint32_t saddr = PFLASH_UNCACHED_START + s * PFLASH_SECTOR_SIZE;
        printf("Erasing sector %u (0x%08x)...\n", s, saddr);
        if (flash_erase_sector(port, saddr) != 0) {
            fprintf(stderr, "Erase failed at 0x%08x\n", saddr);
            rc = 1;
            goto cleanup;
        }
    }

    /* 2. Program pages */
    uint32_t done_pages = 0;
    for (uint32_t p = 0; p < num_pages; p++) {
        if (!dirty_page[p]) continue;
        uint32_t paddr = PFLASH_UNCACHED_START + p * PFLASH_PAGE_SIZE;
        if (flash_program_page(port, paddr, image + p * PFLASH_PAGE_SIZE) != 0) {
            fprintf(stderr, "Program failed at 0x%08x\n", paddr);
            rc = 1;
            goto cleanup;
        }
        done_pages++;
        if (done_pages % 64 == 0 || done_pages == n_pages) {
            printf("Programmed %u/%u pages...\n", done_pages, n_pages);
        }
    }

    /* 3. Reset to read mode & verify */
    flash_reset_to_read(port);
    printf("Verifying %u pages...\n", n_pages);
    uint8_t rb[PFLASH_PAGE_SIZE];
    for (uint32_t p = 0; p < num_pages; p++) {
        if (!dirty_page[p]) continue;
        uint32_t paddr = PFLASH_UNCACHED_START + p * PFLASH_PAGE_SIZE;
        if (das_read_block(port, paddr, rb, PFLASH_PAGE_SIZE) != 0) {
            fprintf(stderr, "Verify read failed at 0x%08x\n", paddr);
            rc = 1;
            goto cleanup;
        }
        if (memcmp(rb, image + p * PFLASH_PAGE_SIZE, PFLASH_PAGE_SIZE) != 0) {
            fprintf(stderr, "VERIFY MISMATCH at 0x%08x!\n", paddr);
            rc = 1;
            goto cleanup;
        }
    }
    printf("VERIFY: PASS (%u/%u pages matched)\n", n_pages, n_pages);

    if (do_reset) {
        printf("Resetting and starting CPU0...\n");
        das->init_device(port, &das_default_key, DAS_DIO_HARD_RESET, &err);
        /* Ensure CPU0 is un-halted (CPU0_DBGSR.HALT = 2b10 clears HALT) */
        das_write32(port, 0xF881FD00u, 0x00000004u);
    }

cleanup:
    flash_reset_to_read(port);
    das->disconnect_device(port, &err);
    das->close_port(port, &err);
    das->exit(1000, &err);
    free(image); free(dirty_page); free(dirty_sector);
    return rc;
}
