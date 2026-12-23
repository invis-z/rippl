#include "gfx/font_pack.h"
#include "core/bytes.h"

enum {
    FACE_UNKNOWN = 0,
    FACE_READY = 1,
    FACE_MISSING = 2,
    MAX_CODEPOINT = 0xFFFF,
    FOUR_BIT_LEVELS = 0,
    TWO_BIT_LEVELS = 2,
    FOUR_BIT_PER_BYTE = 2,
    TWO_BIT_PER_BYTE = 4,
    TAG_LEVELS_SHIFT = 8,
    TAG_NOT_IN_FACE = 0x8000,
    SLOTS_PER_PAGE = 16,
    NO_SLOT = 0xFFFF,
    BUCKETS = 256
};

typedef enum PageKind {
    PAGE_FREE,
    PAGE_SMALL,
    PAGE_MEDIUM,
    PAGE_LARGE,
    PAGE_KINDS
} PageKind;

static const uint8_t MAGIC[4] = {'R', 'G', 'L', 'F'};

typedef struct PackFace {
    uint8_t state;
    uint16_t directory_count;
    uint16_t directory_first;
    uint32_t glyph_count;
    uint32_t index_offset;
} PackFace;

typedef struct Slot {
    uint16_t tag;
    uint16_t next;
    uint16_t used;
    Glyph glyph;
} Slot;

typedef struct Page {
    uint8_t kind;
    uint16_t used;
} Page;

static const uint16_t SLOT_BYTES[PAGE_KINDS] = {0, 100, 160, FONT_PACK_PAGE_BYTES};
static const uint8_t PAGE_SLOTS[PAGE_KINDS] = {0, 10, 6, 1};

_Static_assert(sizeof(Slot) == 16, "a slot's head leaves room for ten small glyphs a page");
_Static_assert(sizeof(Slot) + FONT_PACK_MAX_BITMAP <= FONT_PACK_PAGE_BYTES,
               "the largest glyph fits in a page");

static FontPackReader pack_reader;
static PackFace faces[FONT_PACK_FACES];
static uint8_t directories[2 * FONT_PACK_DIRECTORY_SECTORS];
static uint32_t directories_used;
static uint8_t entries[FONT_PACK_ENTRIES_PER_SECTOR * FONT_PACK_ENTRY_BYTES];
static uint8_t *pages_base;
static uint32_t first_page;
static uint32_t end_page;
static Page pages[FONT_PACK_MAX_PAGES];
static uint16_t buckets[BUCKETS];
static uint16_t frame;
static bool was_full;

static Slot *slot_at(uint32_t page, uint32_t index)
{
    return (Slot *)(void *)(pages_base + page * FONT_PACK_PAGE_BYTES +
                            index * SLOT_BYTES[pages[page].kind]);
}

static Slot *slot_of(uint16_t number)
{
    return slot_at(number / SLOTS_PER_PAGE, number % SLOTS_PER_PAGE);
}

static uint16_t age_of(uint16_t used)
{
    return (uint16_t)(frame - used);
}

static uint16_t *bucket_of(uint32_t codepoint, uint32_t tag)
{
    uint32_t mixed = (codepoint ^ (tag & 0xFFu) << 11) * 2654435761u;
    return &buckets[mixed >> 24];
}

static void link_slot(uint16_t number, Slot *slot)
{
    uint16_t *bucket = bucket_of(slot->glyph.codepoint, slot->tag);
    slot->next = *bucket;
    *bucket = number;
}

static void unlink_slot(uint16_t number, Slot *slot)
{
    uint16_t *link = bucket_of(slot->glyph.codepoint, slot->tag);
    while (*link != NO_SLOT && *link != number) {
        link = &slot_of(*link)->next;
    }
    if (*link == number) {
        *link = slot->next;
    }
    slot->tag = 0;
}

static void link_all(void)
{
    for (uint32_t bucket = 0; bucket < BUCKETS; bucket++) {
        buckets[bucket] = NO_SLOT;
    }
    for (uint32_t page = first_page; page < end_page; page++) {
        for (uint32_t index = 0; index < PAGE_SLOTS[pages[page].kind]; index++) {
            Slot *slot = slot_at(page, index);
            if (slot->tag != 0) {
                link_slot((uint16_t)(page * SLOTS_PER_PAGE + index), slot);
            }
        }
    }
}

static void clear_page(uint32_t page, PageKind kind)
{
    pages[page] = (Page){.kind = (uint8_t)kind, .used = frame};
    for (uint32_t index = 0; index < PAGE_SLOTS[kind]; index++) {
        slot_at(page, index)->tag = 0;
    }
}

static uint32_t coldest_page(void)
{
    uint32_t coldest = first_page;
    for (uint32_t page = first_page; page < end_page; page++) {
        if (pages[page].kind == PAGE_FREE) {
            return page;
        }
        if (age_of(pages[page].used) > age_of(pages[coldest].used)) {
            coldest = page;
        }
    }
    return coldest;
}

static void save_page(uint32_t page)
{
    if (pages[page].kind == PAGE_FREE || first_page == end_page) {
        return;
    }
    uint32_t target = coldest_page();
    if (pages[target].kind == PAGE_FREE || age_of(pages[target].used) > age_of(pages[page].used)) {
        __builtin_memcpy(pages_base + target * FONT_PACK_PAGE_BYTES,
                         pages_base + page * FONT_PACK_PAGE_BYTES, FONT_PACK_PAGE_BYTES);
        pages[target] = pages[page];
    }
}

void font_pack_use_pages(void *base, uint32_t first, uint32_t end)
{
    end = end < FONT_PACK_MAX_PAGES ? end : FONT_PACK_MAX_PAGES;
    first = first < end ? first : end;
    if (base != pages_base) {
        pages_base = base;
        first_page = first;
        end_page = end;
        font_pack_forget();
        return;
    }
    if (first == first_page && end == end_page) {
        return;
    }
    uint32_t old_first = first_page;
    uint32_t old_end = end_page;
    first_page = first;
    end_page = end;
    for (uint32_t page = old_first; page < old_end; page++) {
        if (page < first || page >= end) {
            save_page(page);
            pages[page].kind = PAGE_FREE;
        }
    }
    link_all();
}

void font_pack_attach(FontPackReader reader)
{
    pack_reader = reader;
    font_pack_forget();
}

void font_pack_detach(void)
{
    font_pack_attach((FontPackReader){0});
}

void font_pack_forget(void)
{
    for (uint32_t face = 0; face < FONT_PACK_FACES; face++) {
        faces[face].state = FACE_UNKNOWN;
    }
    directories_used = 0;
    for (uint32_t page = 0; page < FONT_PACK_MAX_PAGES; page++) {
        pages[page].kind = PAGE_FREE;
    }
    link_all();
}

void font_pack_next_frame(void)
{
    frame++;
}

bool font_pack_was_full(void)
{
    bool full = was_full;
    was_full = false;
    return full;
}

static bool read_face(uint32_t face, uint32_t offset, void *buffer, uint32_t length)
{
    return pack_reader.read(pack_reader.context, face, offset, buffer, length);
}

static bool open_face(uint32_t index, PackFace *face)
{
    uint8_t header[FONT_PACK_HEADER_BYTES];
    if (!read_face(index, 0, header, sizeof header)) {
        return false;
    }
    for (int byte = 0; byte < 4; byte++) {
        if (header[byte] != MAGIC[byte]) {
            return false;
        }
    }
    uint32_t count = bytes_get32(header + 8);
    uint32_t sectors = (count + FONT_PACK_ENTRIES_PER_SECTOR - 1) / FONT_PACK_ENTRIES_PER_SECTOR;
    if (header[4] != FONT_PACK_VERSION || header[5] != FONT_PACK_ENTRY_BYTES ||
        bytes_get16(header + 6) != FONT_PACK_ENTRIES_PER_SECTOR || count == 0 ||
        sectors > FONT_PACK_DIRECTORY_SECTORS - directories_used) {
        return false;
    }
    face->glyph_count = count;
    face->directory_count = (uint16_t)sectors;
    face->directory_first = (uint16_t)directories_used;
    face->index_offset = bytes_get32(header + 16);
    if (!read_face(index, bytes_get32(header + 12), directories + 2 * directories_used,
                   2 * sectors)) {
        return false;
    }
    directories_used += sectors;
    return true;
}

static PackFace *ready_face(uint32_t index)
{
    PackFace *face = &faces[index];
    if (face->state == FACE_UNKNOWN) {
        face->state = open_face(index, face) ? FACE_READY : FACE_MISSING;
    }
    return face->state == FACE_READY ? face : NULL;
}

static int index_sector(const PackFace *face, uint32_t codepoint)
{
    const uint8_t *directory = directories + 2 * (uint32_t)face->directory_first;
    int low = 0;
    int high = (int)face->directory_count - 1;
    int found = -1;
    while (low <= high) {
        int middle = low + (high - low) / 2;
        if (bytes_get16(directory + 2 * middle) <= codepoint) {
            found = middle;
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return found;
}

static const uint8_t *find_entry(uint32_t index, const PackFace *face, uint32_t codepoint)
{
    int sector = index_sector(face, codepoint);
    if (sector < 0) {
        return NULL;
    }
    uint32_t first = (uint32_t)sector * FONT_PACK_ENTRIES_PER_SECTOR;
    uint32_t count = face->glyph_count - first < FONT_PACK_ENTRIES_PER_SECTOR
                         ? face->glyph_count - first
                         : FONT_PACK_ENTRIES_PER_SECTOR;
    uint32_t offset = face->index_offset + (uint32_t)sector * FONT_PACK_SECTOR_BYTES;
    if (!read_face(index, offset, entries, count * FONT_PACK_ENTRY_BYTES)) {
        return NULL;
    }
    int low = 0;
    int high = (int)count - 1;
    while (low <= high) {
        int middle = low + (high - low) / 2;
        const uint8_t *entry = entries + middle * FONT_PACK_ENTRY_BYTES;
        uint32_t found = bytes_get16(entry);
        if (found == codepoint) {
            return entry;
        }
        if (found < codepoint) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return NULL;
}

typedef struct Coldest {
    uint32_t page;
    uint32_t slot;
    int32_t age;
} Coldest;

static Coldest coldest_slot(PageKind kind)
{
    Coldest coldest = {.age = -1};
    for (uint32_t page = first_page; page < end_page; page++) {
        for (uint32_t index = 0; pages[page].kind == kind && index < PAGE_SLOTS[kind]; index++) {
            const Slot *slot = slot_at(page, index);
            int32_t age = slot->tag == 0 ? INT32_MAX : age_of(slot->used);
            if (age > coldest.age) {
                coldest = (Coldest){page, index, age};
            }
        }
    }
    return coldest;
}

static void empty_page(uint32_t page, PageKind kind)
{
    for (uint32_t index = 0; index < PAGE_SLOTS[pages[page].kind]; index++) {
        Slot *slot = slot_at(page, index);
        if (slot->tag != 0) {
            unlink_slot((uint16_t)(page * SLOTS_PER_PAGE + index), slot);
        }
    }
    clear_page(page, kind);
}

static Slot *take_slot(PageKind kind, uint16_t *number)
{
    if (first_page == end_page) {
        return NULL;
    }
    Coldest own = coldest_slot(kind);
    if (own.age != INT32_MAX) {
        uint32_t page = coldest_page();
        bool free = pages[page].kind == PAGE_FREE;
        was_full |= !free;
        if (free || own.age < 0 || (int32_t)age_of(pages[page].used) > own.age) {
            empty_page(page, kind);
            own = (Coldest){page, 0, INT32_MAX};
        }
    }
    Slot *slot = slot_at(own.page, own.slot);
    *number = (uint16_t)(own.page * SLOTS_PER_PAGE + own.slot);
    if (slot->tag != 0) {
        unlink_slot(*number, slot);
    }
    return slot;
}

static PageKind kind_for(uint32_t bytes)
{
    return bytes + sizeof(Slot) <= SLOT_BYTES[PAGE_SMALL]    ? PAGE_SMALL
           : bytes + sizeof(Slot) <= SLOT_BYTES[PAGE_MEDIUM] ? PAGE_MEDIUM
                                                             : PAGE_LARGE;
}

static bool load_bitmap(uint32_t face, const uint8_t *entry, uint32_t bytes, Slot *slot)
{
    return bytes == 0 || read_face(face, bytes_get32(entry + 8), slot + 1, bytes);
}

static const Glyph *load_glyph(uint32_t index, uint32_t codepoint, uint8_t levels, uint16_t tag)
{
    const PackFace *face = ready_face(index);
    const uint8_t *entry = face != NULL ? find_entry(index, face, codepoint) : NULL;
    uint32_t bytes = 0;
    Glyph glyph = {.codepoint = (uint16_t)codepoint};
    if (entry != NULL && entry[7] == levels) {
        uint32_t per_byte = levels == TWO_BIT_LEVELS ? TWO_BIT_PER_BYTE : FOUR_BIT_PER_BYTE;
        bytes = ((uint32_t)entry[2] * entry[3] + per_byte - 1) / per_byte;
        glyph.width = entry[2];
        glyph.height = entry[3];
        glyph.left = (int8_t)entry[4];
        glyph.top = (int8_t)entry[5];
        glyph.advance = entry[6];
    }
    bool held = entry != NULL && entry[7] == levels && bytes <= FONT_PACK_MAX_BITMAP;
    uint16_t number = NO_SLOT;
    Slot *slot = take_slot(kind_for(held ? bytes : 0), &number);
    if (slot == NULL) {
        return NULL;
    }
    held = held && load_bitmap(index, entry, bytes, slot);
    *slot = (Slot){.tag = (uint16_t)(tag | (held ? 0 : TAG_NOT_IN_FACE)), .used = frame};
    slot->glyph = glyph;
    link_slot(number, slot);
    pages[number / SLOTS_PER_PAGE].used = frame;
    return held ? &slot->glyph : NULL;
}

const Glyph *font_pack_find_levels(uint32_t face, uint32_t codepoint, uint8_t levels)
{
    if (pack_reader.read == NULL || face >= FONT_PACK_FACES || codepoint > MAX_CODEPOINT) {
        return NULL;
    }
    uint16_t tag = (uint16_t)((uint32_t)levels << TAG_LEVELS_SHIFT | (face + 1));
    uint16_t number = *bucket_of(codepoint, tag);
    while (number != NO_SLOT) {
        Slot *slot = slot_of(number);
        if (slot->glyph.codepoint == codepoint && (slot->tag & ~TAG_NOT_IN_FACE) == tag) {
            slot->used = frame;
            pages[number / SLOTS_PER_PAGE].used = frame;
            return (slot->tag & TAG_NOT_IN_FACE) == 0 ? &slot->glyph : NULL;
        }
        number = slot->next;
    }
    return load_glyph(face, codepoint, levels, tag);
}

const Glyph *font_pack_find(uint32_t face, uint32_t codepoint)
{
    return font_pack_find_levels(face, codepoint, FOUR_BIT_LEVELS);
}

const uint8_t *font_pack_bitmap(const Glyph *glyph)
{
    const uint8_t *address = (const uint8_t *)glyph;
    if (pages_base == NULL || address < pages_base + first_page * FONT_PACK_PAGE_BYTES ||
        address >= pages_base + end_page * FONT_PACK_PAGE_BYTES) {
        return NULL;
    }
    return (const uint8_t *)(glyph + 1);
}
