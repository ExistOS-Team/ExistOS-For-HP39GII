#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SYSBIN_MAGIC0       UINT32_C(0xEF5AE0EF)
#define SYSBIN_MAGIC1       UINT32_C(0xFECDAFDE)
#define SYSBIN_HEADER_SIZE  16u
#define SYSBIN_HASH_OFFSET  12L
#define SYSHASH_INIT        UINT32_C(0x5a5a1234)

static uint32_t read_le32(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/*
 * Parse a single `nm -n` symbol table line: "<hex_addr> <type> <symbol>".
 * Supports arbitrarily long symbol names without fixed-size buffers.
 * Returns 1 if the line matches a valid entry (with 32-bit hex address,
 * single-character type, and non-empty symbol name), or 0 for non-matching
 * lines (such as undefined symbols like "         U sym" or blank lines).
 */
static int parse_sym_line(const char *line, size_t len, uint32_t *addr_out, char *type_out) {
    size_t pos = 0;

    while (pos < len && (line[pos] == ' ' || line[pos] == '\t')) {
        pos++;
    }

    size_t addr_start = pos;
    uint32_t addr = 0;
    while (pos < len) {
        unsigned char c = (unsigned char)line[pos];
        uint32_t digit;
        if (c >= '0' && c <= '9') {
            digit = (uint32_t)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (uint32_t)(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = (uint32_t)(c - 'A' + 10);
        } else {
            break;
        }
        if (pos - addr_start >= 8u) {
            return 0;
        }
        addr = (addr << 4) | digit;
        pos++;
    }
    if (pos == addr_start) {
        return 0;
    }

    if (pos >= len || (line[pos] != ' ' && line[pos] != '\t')) {
        return 0;
    }
    while (pos < len && (line[pos] == ' ' || line[pos] == '\t')) {
        pos++;
    }

    if (pos >= len || line[pos] == ' ' || line[pos] == '\t' ||
        line[pos] == '\r' || line[pos] == '\0') {
        return 0;
    }
    char type = line[pos++];

    if (pos >= len || (line[pos] != ' ' && line[pos] != '\t')) {
        return 0;
    }
    while (pos < len && (line[pos] == ' ' || line[pos] == '\t')) {
        pos++;
    }

    if (pos >= len || line[pos] == '\r' || line[pos] == '\0') {
        return 0;
    }

    *addr_out = addr;
    *type_out = type;
    return 1;
}

static uint32_t calc_sys_sym_hash(const char *buf, size_t len) {
    uint32_t hash = SYSHASH_INIT;
    const char *p = buf;
    const char *end = buf + len;

    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        size_t line_len = (nl != NULL) ? (size_t)(nl - p) : (size_t)(end - p);

        if (line_len > 0u && p[line_len - 1u] == '\r') {
            line_len--;
        }

        uint32_t addr = 0;
        char type = '\0';
        if (parse_sym_line(p, line_len, &addr, &type)) {
            if (type >= 'A' && type <= 'Z') {
                hash ^= addr;
                hash ^= hash << 16;
            }
        }

        if (nl == NULL) {
            break;
        }
        p = nl + 1;
    }

    return hash;
}

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s <sys_symtab.txt> <ExistOS.sys>\n",
            (prog != NULL && prog[0] != '\0') ? prog : "sysigner");
}

int main(int argc, char **argv) {
    if (argc != 3) {
        usage(argc > 0 ? argv[0] : NULL);
        return EXIT_FAILURE;
    }

    const char *path_symtab = argv[1];
    const char *path_sysbin = argv[2];

    FILE *f_symtab = NULL;
    FILE *f_sysbin = NULL;
    char *buf_symtab = NULL;
    int ret = EXIT_FAILURE;

    f_symtab = fopen(path_symtab, "rb");
    if (f_symtab == NULL) {
        fprintf(stderr, "Failed to open symtab '%s': %s\n", path_symtab, strerror(errno));
        goto cleanup;
    }

    if (fseek(f_symtab, 0, SEEK_END) != 0) {
        fprintf(stderr, "Failed to seek symtab '%s': %s\n", path_symtab, strerror(errno));
        goto cleanup;
    }
    long symtab_len_long = ftell(f_symtab);
    if (symtab_len_long < 0) {
        fprintf(stderr, "Failed to determine size of symtab '%s': %s\n", path_symtab, strerror(errno));
        goto cleanup;
    }
    if (fseek(f_symtab, 0, SEEK_SET) != 0) {
        fprintf(stderr, "Failed to rewind symtab '%s': %s\n", path_symtab, strerror(errno));
        goto cleanup;
    }

    if ((uintmax_t)symtab_len_long >= (uintmax_t)SIZE_MAX) {
        fprintf(stderr, "Symtab '%s' is too large\n", path_symtab);
        goto cleanup;
    }
    size_t sz_symtab = (size_t)symtab_len_long;

    buf_symtab = (char *)malloc(sz_symtab + 1u);
    if (buf_symtab == NULL) {
        fprintf(stderr, "Failed to allocate %zu bytes for symtab\n", sz_symtab + 1u);
        goto cleanup;
    }

    if (sz_symtab > 0u) {
        size_t nread = fread(buf_symtab, 1u, sz_symtab, f_symtab);
        if (nread != sz_symtab) {
            fprintf(stderr, "Failed to read symtab '%s' (read %zu of %zu bytes)\n",
                    path_symtab, nread, sz_symtab);
            goto cleanup;
        }
    }
    buf_symtab[sz_symtab] = '\0';

    if (fclose(f_symtab) != 0) {
        f_symtab = NULL;
        fprintf(stderr, "Failed to close symtab '%s': %s\n", path_symtab, strerror(errno));
        goto cleanup;
    }
    f_symtab = NULL;

    f_sysbin = fopen(path_sysbin, "rb+");
    if (f_sysbin == NULL) {
        fprintf(stderr, "Failed to open sysbin '%s': %s\n", path_sysbin, strerror(errno));
        goto cleanup;
    }

    if (fseek(f_sysbin, 0, SEEK_END) != 0) {
        fprintf(stderr, "Failed to seek sysbin '%s': %s\n", path_sysbin, strerror(errno));
        goto cleanup;
    }
    long sysbin_len_long = ftell(f_sysbin);
    if (sysbin_len_long < 0) {
        fprintf(stderr, "Failed to determine size of sysbin '%s': %s\n", path_sysbin, strerror(errno));
        goto cleanup;
    }
    if ((uintmax_t)sysbin_len_long < (uintmax_t)SYSBIN_HEADER_SIZE) {
        fprintf(stderr, "Error: SysBIN '%s' too small (%ld bytes, need at least %u)\n",
                path_sysbin, sysbin_len_long, SYSBIN_HEADER_SIZE);
        goto cleanup;
    }
    if (fseek(f_sysbin, 0, SEEK_SET) != 0) {
        fprintf(stderr, "Failed to rewind sysbin '%s': %s\n", path_sysbin, strerror(errno));
        goto cleanup;
    }

    uint8_t header[SYSBIN_HEADER_SIZE];
    size_t hdr_read = fread(header, 1u, sizeof(header), f_sysbin);
    if (hdr_read != sizeof(header)) {
        fprintf(stderr, "Failed to read SysBIN header from '%s' (read %zu of %zu bytes)\n",
                path_sysbin, hdr_read, sizeof(header));
        goto cleanup;
    }

    if (read_le32(&header[0]) != SYSBIN_MAGIC0 ||
        read_le32(&header[4]) != SYSBIN_MAGIC1) {
        fprintf(stderr, "Error SysBIN Format!\n");
        goto cleanup;
    }

    uint32_t hash = calc_sys_sym_hash(buf_symtab, sz_symtab);
    printf("System Symbol Hash:%08" PRIx32 "\n", hash);

    uint8_t hash_bytes[4];
    write_le32(hash_bytes, hash);

    if (fseek(f_sysbin, SYSBIN_HASH_OFFSET, SEEK_SET) != 0) {
        fprintf(stderr, "Failed to seek sysbin '%s' to hash offset: %s\n",
                path_sysbin, strerror(errno));
        goto cleanup;
    }
    size_t written = fwrite(hash_bytes, 1u, sizeof(hash_bytes), f_sysbin);
    if (written != sizeof(hash_bytes)) {
        fprintf(stderr, "Failed to write hash to sysbin '%s' (wrote %zu of %zu bytes)\n",
                path_sysbin, written, sizeof(hash_bytes));
        goto cleanup;
    }
    if (fflush(f_sysbin) != 0) {
        fprintf(stderr, "Failed to flush sysbin '%s': %s\n", path_sysbin, strerror(errno));
        goto cleanup;
    }

    if (fclose(f_sysbin) != 0) {
        f_sysbin = NULL;
        fprintf(stderr, "Failed to close sysbin '%s': %s\n", path_sysbin, strerror(errno));
        goto cleanup;
    }
    f_sysbin = NULL;

    ret = EXIT_SUCCESS;

cleanup:
    if (f_sysbin != NULL) {
        (void)fclose(f_sysbin);
    }
    if (f_symtab != NULL) {
        (void)fclose(f_symtab);
    }
    free(buf_symtab);
    return ret;
}
