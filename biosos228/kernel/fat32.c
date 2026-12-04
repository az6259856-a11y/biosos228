// fat32.c
#include "fat32.h"
int ata_read(uint32_t lba, uint8_t count, void* buf);
int ata_write(uint32_t lba, uint8_t count, const void* buf);

static uint8_t sec[512];

static uint32_t fat_get(struct fat32_fs* fs, uint32_t cl)
{
    uint32_t off  = cl * 4;
    uint32_t lba  = fs->fat_lba + off / 512;
    uint32_t boff = off % 512;
    ata_read(lba, 1, sec);
    return *(uint32_t*)(sec + boff) & 0x0FFFFFFF;
}

static void fat_set(struct fat32_fs* fs, uint32_t cl, uint32_t val)
{
    uint32_t off  = cl * 4;
    uint32_t lba  = fs->fat_lba + off / 512;
    uint32_t boff = off % 512;
    ata_read(lba, 1, sec);
    *(uint32_t*)(sec + boff) = (*(uint32_t*)(sec + boff) & 0xF0000000) | (val & 0x0FFFFFFF);
    ata_write(lba, 1, sec);
}

static uint32_t alloc_cluster(struct fat32_fs* fs)
{
    for (uint32_t c = 2; c < fs->total_clusters + 2; c++) {
        if (fat_get(fs, c) == 0) { fat_set(fs, c, 0x0FFFFFFF); return c; }
    }
    return 0;
}

static uint32_t cluster_to_lba(struct fat32_fs* fs, uint32_t cl)
{
    return fs->data_lba + (cl - 2) * fs->sectors_per_cluster;
}

int fat32_mount(struct fat32_fs* fs, uint32_t part_lba)
{
    fs->part_lba = part_lba;
    ata_read(part_lba, 1, sec);
    uint16_t bps = *(uint16_t*)(sec + 11);
    uint8_t  spc = *(uint8_t*)(sec + 13);
    uint16_t rsv = *(uint16_t*)(sec + 14);
    uint8_t  nfat = *(uint8_t*)(sec + 16);
    uint32_t spf = *(uint32_t*)(sec + 36);
    uint32_t root = *(uint32_t*)(sec + 44);
    uint32_t tot = *(uint32_t*)(sec + 32);
    if (bps != 512) return -1;
    fs->sectors_per_cluster = spc;
    fs->fat_lba  = part_lba + rsv;
    fs->data_lba = fs->fat_lba + nfat * spf;
    fs->root_cluster = root;
    fs->total_clusters = (tot - rsv - nfat * spf) / spc;
    return (root < 2) ? -1 : 0;
}

// Сравнение 8.3 имени (без учёта регистра, пробелы в конце — заполнители)
static int name_eq(const uint8_t* ent, const char* name)
{
    char a[12] = {0};
    for (int i = 0; i < 11; i++) {
        if (ent[i] == ' ') break;
        a[i] = ent[i];
    }
    for (int i = 0; name[i] && i < 8; i++) {
        char c = name[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c == '.') break;
        if (a[i] != c) return 0;
    }
    return 1;
}

static void name_to_83(const char* src, uint8_t out[11])
{
    for (int i = 0; i < 11; i++) out[i] = ' ';
    int i = 0, ext = 0;
    while (*src && *src != '.' && i < 8) {
        char c = *src++;
        if (c >= 'a' && c <= 'z') c -= 32;
        out[i++] = c;
    }
    while (*src && *src != '.') src++;
    if (*src == '.') {
        src++;
        while (*src && ext < 3) {
            char c = *src++;
            if (c >= 'a' && c <= 'z') c -= 32;
            out[8 + ext++] = c;
        }
    }
}

// Итерация по корневой директории
static uint32_t root_dir_lba(struct fat32_fs* fs, uint32_t* cl_out, uint32_t* idx_out)
{ return 0; }

int fat32_list(struct fat32_fs* fs, char names[][12], int max, uint32_t* sizes)
{
    int n = 0;
    uint32_t cl = fs->root_cluster;
    while (cl >= 2 && cl < 0x0FFFFFF8 && n < max) {
        uint32_t base = cluster_to_lba(fs, cl);
        for (uint32_t s = 0; s < fs->sectors_per_cluster && n < max; s++) {
            ata_read(base + s, 1, sec);
            for (int e = 0; e < 16 && n < max; e++) {
                uint8_t* ent = sec + e * 32;
                if (ent[0] == 0x00) return n;
                if (ent[0] == 0xE5) continue;
                if (ent[11] & 0x08) continue;  // volume label
                if (ent[11] & 0x10) continue;  // subdir — пока пропускаем
                int j = 0;
                for (int k = 0; k < 8 && ent[k] != ' '; k++) names[n][j++] = ent[k];
                if (ent[8] != ' ') {
                    names[n][j++] = '.';
                    for (int k = 8; k < 11 && ent[k] != ' '; k++) names[n][j++] = ent[k];
                }
                names[n][j] = 0;
                sizes[n] = *(uint32_t*)(ent + 28);
                n++;
            }
        }
        cl = fat_get(fs, cl);
    }
    return n;
}

int fat32_read_file(struct fat32_fs* fs, const char* name, void* buf, uint32_t max)
{
    uint32_t cl = fs->root_cluster;
    while (cl >= 2 && cl < 0x0FFFFFF8) {
        uint32_t base = cluster_to_lba(fs, cl);
        for (uint32_t s = 0; s < fs->sectors_per_cluster; s++) {
            ata_read(base + s, 1, sec);
            for (int e = 0; e < 16; e++) {
                uint8_t* ent = sec + e * 32;
                if (ent[0] == 0x00) return -1;
                if (ent[0] == 0xE5 || (ent[11] & 0x18)) continue;
                if (!name_eq(ent, name)) continue;
                uint32_t size = *(uint32_t*)(ent + 28);
                uint32_t start = ((uint32_t)*(uint16_t*)(ent + 20) << 16) | *(uint16_t*)(ent + 26);
                if (size > max) size = max;
                uint32_t done = 0;
                uint32_t c = start;
                uint8_t* p = (uint8_t*)buf;
                while (c >= 2 && c < 0x0FFFFFF8 && done < size) {
                    uint32_t lb = cluster_to_lba(fs, c);
                    for (uint32_t ss = 0; ss < fs->sectors_per_cluster && done < size; ss++) {
                        ata_read(lb + ss, 1, sec);
                        uint32_t chunk = 512;
                        if (chunk > size - done) chunk = size - done;
                        for (uint32_t i = 0; i < chunk; i++) p[done + i] = sec[i];
                        done += chunk;
                    }
                    c = fat_get(fs, c);
                }
                return done;
            }
        }
        cl = fat_get(fs, cl);
    }
    return -1;
}

int fat32_create_file(struct fat32_fs* fs, const char* name, const void* buf, uint32_t len)
{
    // 1. Найти свободный слот в корневой директории
    uint32_t cl = fs->root_cluster;
    uint32_t dir_lba = 0, dir_off = 0;
    int found = 0;
    while (cl >= 2 && cl < 0x0FFFFFF8 && !found) {
        uint32_t base = cluster_to_lba(fs, cl);
        for (uint32_t s = 0; s < fs->sectors_per_cluster && !found; s++) {
            ata_read(base + s, 1, sec);
            for (int e = 0; e < 16; e++) {
                uint8_t* ent = sec + e * 32;
                if (ent[0] == 0x00 || ent[0] == 0xE5) {
                    dir_lba = base + s;
                    dir_off = e * 32;
                    found = 1;
                    break;
                }
            }
        }
        if (!found) cl = fat_get(fs, cl);
    }
    if (!found) return -1;

    // 2. Выделить кластер(ы) под данные
    uint32_t need = (len + fs->sectors_per_cluster * 512 - 1) / (fs->sectors_per_cluster * 512);
    if (need == 0) need = 1;
    uint32_t first = 0, prev = 0;
    for (uint32_t i = 0; i < need; i++) {
        uint32_t c = alloc_cluster(fs);
        if (!c) return -1;
        if (!first) first = c;
        if (prev) fat_set(fs, prev, c);
        prev = c;
    }

    // 3. Записать данные
    const uint8_t* src = (const uint8_t*)buf;
    uint32_t done = 0, c = first;
    while (c >= 2 && done < len) {
        uint32_t lb = cluster_to_lba(fs, c);
        for (uint32_t s = 0; s < fs->sectors_per_cluster && done < len; s++) {
            for (int i = 0; i < 512; i++)
                sec[i] = (done < len) ? src[done++] : 0;
            ata_write(lb + s, 1, sec);
        }
        c = fat_get(fs, c);
    }

    // 4. Записать директорию
    uint8_t ent[32] = {0};
    name_to_83(name, ent);
    ent[11] = 0x20;
    *(uint16_t*)(ent + 26) = first & 0xFFFF;
    *(uint16_t*)(ent + 20) = (first >> 16) & 0xFFFF;
    *(uint32_t*)(ent + 28) = len;

    ata_read(dir_lba, 1, sec);
    for (int i = 0; i < 32; i++) sec[dir_off + i] = ent[i];
    ata_write(dir_lba, 1, sec);
    return 0;
}