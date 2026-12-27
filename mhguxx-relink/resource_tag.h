/* Hunter Wardrobe resource suffix shared with Anime Toon. */
#ifndef HW_RESOURCE_TAG_H
#define HW_RESOURCE_TAG_H
static inline unsigned hw_resource_id(const char *name, size_t *length) {
    size_t end = *length, start = end;
    while (start && name[start-1] != '_') --start;
    if (!start || end-start < 5 || name[start] != 'H') return 0;
    char kind = name[start+1];
    unsigned base = kind == 'W' ? 10 : kind == 'X' ? 36 : 0;
    if (!base || (base == 10 && end-start != 5)) return 0;
    unsigned id = 0;
    for (size_t i = start+2; i < end; i++) {
        unsigned c = (unsigned char)name[i];
        unsigned digit = c >= 'A' && c <= 'Z' ? c-'A'+10 : c-'0';
        if (digit >= base || id > (UINT32_MAX-digit)/base) return 0;
        id = id*base+digit;
    }
    if (id) *length = start-1;
    return id;
}
#endif
