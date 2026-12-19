// fat32.c
#include "fat32.h"

static uint8_t sec[512];

// Все обращения к диску идут через интерфейс blockdev_t:
// FAT32 не знает, ATA под ним или другой драйвер.
static int rd(struct fat32_fs* fs, uint32_t lba, void* buf)
{
    return fs->dev->read(fs->dev, lba, 1, buf);
}

static int wr(struct fat32_fs* fs, uint32_t lba, const void* buf)
{
    return fs->dev->write(fs->dev, lba, 1, buf);
}

static uint32_t fat_get(struct fat32_fs* fs, uint32_t cl)
{
    uint32_t off = cl * 4;
    uint32_t lba = fs->fat_lba + off / 512;
    uint32_t boff = off % 512;
    if (rd(fs, lba, sec) != 0) return 0xFFFFFFFF;
    return *(uint32_t*)(sec + boff) & 0x0FFFFFFF;
}

static int fat_set(struct fat32_fs* fs, uint32_t cl, uint32_t val)
{
    uint32_t off = cl * 4;
    uint32_t fat_sector = off / 512;
    uint32_t boff = off % 512;
    for (uint32_t copy = 0; copy < fs->fat_count; ++copy) {
        uint32_t lba = fs->fat_lba + copy * fs->sectors_per_fat + fat_sector;
        if (rd(fs, lba, sec) != 0) return -1;
        *(uint32_t*)(sec + boff) =
            (*(uint32_t*)(sec + boff) & 0xF0000000) | (val & 0x0FFFFFFF);
        if (wr(fs, lba, sec) != 0) return -1;
    }
    return 0;
}

static uint32_t alloc_cluster(struct fat32_fs* fs)
{
    for (uint32_t c = 2; c < fs->total_clusters + 2; c++) {
        uint32_t value = fat_get(fs, c);
        if (value == 0xFFFFFFFF) return 0;
        if (value == 0 && fat_set(fs, c, 0x0FFFFFFF) == 0) return c;
    }
    return 0;
}

static uint32_t cluster_to_lba(struct fat32_fs* fs, uint32_t cl)
{
    return fs->data_lba + (cl - 2) * fs->sectors_per_cluster;
}

int fat32_mount(struct fat32_fs* fs, blockdev_t* dev, uint32_t part_lba)
{
    if (!fs || !dev || !dev->read) return -1;
    fs->mounted = 0;
    fs->dev = dev;
    fs->part_lba = part_lba;
    if (rd(fs, part_lba, sec) != 0) return -1;

    uint16_t bps = *(uint16_t*)(sec + 11);
    uint8_t spc = sec[13];
    uint16_t reserved = *(uint16_t*)(sec + 14);
    uint8_t fats = sec[16];
    uint16_t total16 = *(uint16_t*)(sec + 19);
    uint32_t total32 = *(uint32_t*)(sec + 32);
    uint16_t fat16 = *(uint16_t*)(sec + 22);
    uint32_t fat_size = *(uint32_t*)(sec + 36);
    uint32_t root = *(uint32_t*)(sec + 44) & 0x0FFFFFFF;
    uint32_t total = total16 ? total16 : total32;

    if (bps != 512 || sec[510] != 0x55 || sec[511] != 0xAA) return -1;
    if (!spc || spc > 128 || (spc & (spc - 1)) != 0) return -1;
    if (!reserved || !fats || fats > 2 || !fat_size || fat16 != 0 || !total)
        return -1;
    if (part_lba > dev->sectors || total > dev->sectors - part_lba) return -1;
    if (reserved + (uint32_t)fats * fat_size >= total) return -1;

    uint32_t clusters = (total - reserved - (uint32_t)fats * fat_size) / spc;
    if (clusters == 0 || root < 2 || root >= clusters + 2) return -1;

    fs->sectors_per_cluster = spc;
    fs->fat_lba = part_lba + reserved;
    fs->data_lba = fs->fat_lba + (uint32_t)fats * fat_size;
    fs->root_cluster = root;
    fs->total_clusters = clusters;
    fs->sectors_per_fat = fat_size;
    fs->total_sectors = total;
    fs->fat_count = fats;
    fs->mounted = 1;
    return 0;
}

static int is_fat32_partition(uint8_t type)
{
    return type == 0x0B || type == 0x0C || type == 0x1B || type == 0x1C;
}

int fat32_mount_disk(struct fat32_fs* fs, blockdev_t* dev, uint32_t* part_lba)
{
    if (!fs || !dev || !part_lba || !dev->read) return -1;

    // First support a FAT32 superfloppy (BPB directly at LBA 0).
    if (fat32_mount(fs, dev, 0) == 0) {
        *part_lba = 0;
        return 0;
    }

    // Then scan the four primary MBR partition entries.
    if (rd(fs, 0, sec) == 0 && sec[510] == 0x55 && sec[511] == 0xAA) {
        uint8_t types[4];
        uint32_t starts[4];
        for (int i = 0; i < 4; ++i) {
            uint8_t* entry = sec + 446 + i * 16;
            types[i] = entry[4];
            starts[i] = *(uint32_t*)(entry + 8);
        }
        for (int i = 0; i < 4; ++i) {
            if (!is_fat32_partition(types[i]) || !starts[i]) continue;
            if (fat32_mount(fs, dev, starts[i]) == 0) {
                *part_lba = starts[i];
                return 0;
            }
        }
    }

    // Compatibility with the OS image, whose FAT32 volume starts at LBA 2048
    // but deliberately has no MBR partition table entry.
    if (dev->sectors > 2048 && fat32_mount(fs, dev, 2048) == 0) {
        *part_lba = 2048;
        return 0;
    }
    fs->mounted = 0;
    return -1;
}

// FAT uses uppercase 8.3 names; compare both base name and extension.
static void name_to_83(const char* src, uint8_t out[11]);

static int name_eq(const uint8_t* ent, const char* name)
{
    uint8_t expected[11];
    name_to_83(name, expected);
    for (int i = 0; i < 11; ++i) {
        uint8_t c = ent[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c != expected[i]) return 0;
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

int fat32_list(struct fat32_fs* fs, char names[][12], int max, uint32_t* sizes)
{
    if (!fs || !fs->mounted || !names || !sizes || max <= 0) return -1;
    int n = 0;
    uint32_t cl = fs->root_cluster;
    uint32_t walked = 0;
    while (cl >= 2 && cl < 0x0FFFFFF8 && cl < fs->total_clusters + 2 &&
           n < max && walked++ <= fs->total_clusters) {
        uint32_t base = cluster_to_lba(fs, cl);
        for (uint32_t s = 0; s < fs->sectors_per_cluster && n < max; s++) {
            if (rd(fs, base + s, sec) != 0) return -1;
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
        uint32_t next = fat_get(fs, cl);
        if (next == 0xFFFFFFFF) return -1;
        cl = next;
    }
    return n;
}

int fat32_read_file_at(struct fat32_fs* fs, const char* name,
                       uint32_t offset, void* buf, uint32_t max)
{
    if (!fs || !fs->mounted || !name || !buf) return -1;
    uint32_t cl = fs->root_cluster;
    uint32_t walked = 0;
    while (cl >= 2 && cl < 0x0FFFFFF8 && cl < fs->total_clusters + 2 &&
           walked++ <= fs->total_clusters) {
        uint32_t base = cluster_to_lba(fs, cl);
        for (uint32_t s = 0; s < fs->sectors_per_cluster; s++) {
            if (rd(fs, base + s, sec) != 0) return -1;
            for (int e = 0; e < 16; e++) {
                uint8_t* ent = sec + e * 32;
                if (ent[0] == 0x00) return -1;
                if (ent[0] == 0xE5 || (ent[11] & 0x18)) continue;
                if (!name_eq(ent, name)) continue;
                uint32_t size = *(uint32_t*)(ent + 28);
                if (offset >= size) return 0;
                uint32_t avail = size - offset;
                if (avail > max) avail = max;
                uint32_t start = ((uint32_t)*(uint16_t*)(ent + 20) << 16) |
                                 *(uint16_t*)(ent + 26);
                uint32_t done = 0, skip = offset, c = start;
                uint8_t* p = (uint8_t*)buf;
                while (c >= 2 && c < 0x0FFFFFF8 && done < avail &&
                       c < fs->total_clusters + 2) {
                    uint32_t lb = cluster_to_lba(fs, c);
                    for (uint32_t ss = 0;
                         ss < fs->sectors_per_cluster && done < avail; ++ss) {
                        if (skip >= 512) { skip -= 512; continue; }
                        if (rd(fs, lb + ss, sec) != 0) return -1;
                        uint32_t chunk = 512 - skip;
                        if (chunk > avail - done) chunk = avail - done;
                        for (uint32_t i = 0; i < chunk; ++i)
                            p[done + i] = sec[skip + i];
                        done += chunk;
                        skip = 0;
                    }
                    if (done >= avail) break;
                    uint32_t next = fat_get(fs, c);
                    if (next == 0xFFFFFFFF) return -1;
                    c = next;
                }
                return done == avail ? (int)done : -1;
            }
        }
        uint32_t next = fat_get(fs, cl);
        if (next == 0xFFFFFFFF) return -1;
        cl = next;
    }
    return -1;
}

int fat32_read_file(struct fat32_fs* fs, const char* name, void* buf, uint32_t max)
{
    return fat32_read_file_at(fs, name, 0, buf, max);
}

int fat32_open(struct fat32_fs* fs, const char* name, struct fat32_file* file)
{
    if (!fs || !fs->mounted || !name || !file) return -1;
    uint32_t cl = fs->root_cluster;
    uint32_t walked = 0;
    while (cl >= 2 && cl < 0x0FFFFFF8 && cl < fs->total_clusters + 2 &&
           walked++ <= fs->total_clusters) {
        uint32_t base = cluster_to_lba(fs, cl);
        for (uint32_t s = 0; s < fs->sectors_per_cluster; s++) {
            if (rd(fs, base + s, sec) != 0) return -1;
            for (int e = 0; e < 16; e++) {
                uint8_t* ent = sec + e * 32;
                if (ent[0] == 0x00) return -1;
                if (ent[0] == 0xE5 || (ent[11] & 0x18)) continue;
                if (!name_eq(ent, name)) continue;
                file->fs = fs;
                file->cluster = ((uint32_t)*(uint16_t*)(ent + 20) << 16) |
                                *(uint16_t*)(ent + 26);
                file->sector = 0;
                file->sector_byte = 0;
                file->remaining = *(uint32_t*)(ent + 28);
                file->walked = 0;
                return 0;
            }
        }
        uint32_t next = fat_get(fs, cl);
        if (next == 0xFFFFFFFF) return -1;
        cl = next;
    }
    return -1;
}

int fat32_read(struct fat32_file* file, void* buf, uint32_t max)
{
    if (!file || !file->fs || !buf) return -1;
    uint32_t done = 0;
    uint8_t* out = (uint8_t*)buf;
    while (done < max && file->remaining) {
        if (file->sector >= file->fs->sectors_per_cluster) {
            uint32_t next = fat_get(file->fs, file->cluster);
            if (next == 0xFFFFFFFF || next < 2 ||
                next >= 0x0FFFFFF8) return -1;
            file->cluster = next;
            file->sector = 0;
            if (++file->walked > file->fs->total_clusters) return -1;
        }
        uint32_t lba = cluster_to_lba(file->fs, file->cluster) + file->sector;
        if (rd(file->fs, lba, sec) != 0) return -1;
        uint32_t available = 512 - file->sector_byte;
        uint32_t chunk = available;
        if (chunk > file->remaining) chunk = file->remaining;
        if (chunk > max - done) chunk = max - done;
        for (uint32_t i = 0; i < chunk; ++i)
            out[done + i] = sec[file->sector_byte + i];
        done += chunk;
        file->remaining -= chunk;
        file->sector_byte += chunk;
        if (file->sector_byte >= 512) {
            file->sector_byte = 0;
            ++file->sector;
        }
    }
    return (int)done;
}

static int valid_name_83(const char* name)
{
    if (!name || !*name) return 0;
    uint32_t base = 0, ext = 0;
    int in_ext = 0;
    for (; *name; ++name) {
        char c = *name;
        if (c == '.') {
            if (in_ext || base == 0) return 0;
            in_ext = 1;
            continue;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
        if (in_ext) {
            if (++ext > 3) return 0;
        } else if (++base > 8) {
            return 0;
        }
    }
    return base > 0 && (!in_ext || ext > 0);
}

int fat32_create_file(struct fat32_fs* fs, const char* name,
                      const void* buf, uint32_t len)
{
    if (!fs || !fs->mounted || !fs->dev->write || !valid_name_83(name) ||
        (!buf && len)) return -1;

    uint8_t short_name[11];
    name_to_83(name, short_name);
    uint32_t dir_lba = 0, dir_off = 0;
    uint32_t cl = fs->root_cluster;
    uint32_t walked = 0;
    int found = 0;
    int end_of_directory = 0;

    // Remember deleted slots, but continue scanning for a duplicate name.
    while (cl >= 2 && cl < 0x0FFFFFF8 && cl < fs->total_clusters + 2 &&
           walked++ <= fs->total_clusters && !end_of_directory) {
        uint32_t base = cluster_to_lba(fs, cl);
        for (uint32_t s = 0; s < fs->sectors_per_cluster && !end_of_directory; ++s) {
            if (rd(fs, base + s, sec) != 0) return -1;
            for (int e = 0; e < 16; ++e) {
                uint8_t* ent = sec + e * 32;
                if (ent[0] == 0x00) {
                    if (!found) {
                        dir_lba = base + s;
                        dir_off = (uint32_t)e * 32;
                        found = 1;
                    }
                    end_of_directory = 1;
                    break;
                }
                if (ent[0] == 0xE5) {
                    if (!found) {
                        dir_lba = base + s;
                        dir_off = (uint32_t)e * 32;
                        found = 1;
                    }
                    continue;
                }
                if (!(ent[11] & 0x18) && name_eq(ent, name)) return -1;
            }
        }
        if (!end_of_directory) {
            uint32_t next = fat_get(fs, cl);
            if (next == 0xFFFFFFFF) return -1;
            cl = next;
        }
    }
    if (!found) return -1;

    uint32_t cluster_bytes = fs->sectors_per_cluster * 512;
    uint32_t need = len ? (len + cluster_bytes - 1) / cluster_bytes : 0;
    if (need > fs->total_clusters) return -1;
    uint32_t first = 0, prev = 0;
    for (uint32_t i = 0; i < need; ++i) {
        uint32_t allocated = alloc_cluster(fs);
        if (!allocated) return -1;
        if (!first) first = allocated;
        if (prev && fat_set(fs, prev, allocated) != 0) return -1;
        prev = allocated;
    }

    const uint8_t* src = (const uint8_t*)buf;
    uint32_t done = 0, data_cluster = first;
    while (done < len && data_cluster >= 2 &&
           data_cluster < fs->total_clusters + 2) {
        uint32_t base = cluster_to_lba(fs, data_cluster);
        for (uint32_t s = 0; s < fs->sectors_per_cluster && done < len; ++s) {
            for (uint32_t i = 0; i < 512; ++i)
                sec[i] = (done < len) ? src[done++] : 0;
            if (wr(fs, base + s, sec) != 0) return -1;
        }
        if (done < len) {
            data_cluster = fat_get(fs, data_cluster);
            if (data_cluster == 0xFFFFFFFF) return -1;
        }
    }
    if (done != len) return -1;

    uint8_t entry[32] = {0};
    for (int i = 0; i < 11; ++i) entry[i] = short_name[i];
    entry[11] = 0x20;
    *(uint16_t*)(entry + 26) = (uint16_t)first;
    *(uint16_t*)(entry + 20) = (uint16_t)(first >> 16);
    *(uint32_t*)(entry + 28) = len;

    if (rd(fs, dir_lba, sec) != 0) return -1;
    for (int i = 0; i < 32; ++i) sec[dir_off + i] = entry[i];
    return wr(fs, dir_lba, sec);
}