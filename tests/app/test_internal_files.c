#include "check.h"
#include "fake_hal.h"
#include "hal/storage.h"
#include "internal_files.h"

#include <string.h>

static const uint8_t SMALL[] = "small";
static uint8_t big[1200];

static void install(void)
{
    fake_hal_reset();
    memset(big, 0x5A, sizeof big);
    fake_hal_add_internal_file("languages/de.bin", big, sizeof big);
    fake_hal_add_internal_file("themes/Night Owl.rippltheme", SMALL, sizeof SMALL);
}

static void files_are_listed_in_order(void)
{
    install();
    InternalFile file = {0};
    CHECK(internal_files_next(&file));
    CHECK(strcmp("languages/de.bin", file.name) == 0);
    CHECK_EQUAL(sizeof big, file.size);
    CHECK(internal_files_next(&file));
    CHECK(strcmp("themes/Night Owl.rippltheme", file.name) == 0);
    CHECK(!internal_files_next(&file));
}

static void a_found_file_can_be_read(void)
{
    install();
    InternalFile file;
    char text[sizeof SMALL];
    CHECK(internal_files_find("themes/Night Owl.rippltheme", &file));
    CHECK(hal_internal_read(file.offset, text, sizeof text));
    CHECK(strcmp("small", text) == 0);
    CHECK(!internal_files_find("themes/Night", &file));
}

static void links_are_no_files_and_name_their_file(void)
{
    install();
    fake_hal_add_internal_link("themes/de/Nachteule.rippltheme", "themes/Night Owl.rippltheme");
    fake_hal_add_internal_link("themes/fr/Hibou.rippltheme", "themes/Night Owl.rippltheme");
    InternalFile file = {0};
    char target[INTERNAL_FILE_NAME_CAPACITY];
    CHECK(internal_files_next(&file) && internal_files_next(&file));
    CHECK(internal_files_next_link(&file, target));
    CHECK(strcmp("themes/de/Nachteule.rippltheme", file.name) == 0);
    CHECK(strcmp("themes/Night Owl.rippltheme", target) == 0);
    CHECK(internal_files_next_link(&file, target));
    CHECK(strcmp("themes/fr/Hibou.rippltheme", file.name) == 0);
    CHECK(!internal_files_next_link(&file, target));
    CHECK(!internal_files_find("themes/fr/Hibou.rippltheme", &file));
}

static void an_empty_or_cut_store_lists_nothing(void)
{
    InternalFile file = {0};
    fake_hal_reset();
    CHECK(!internal_files_next(&file));
    file = (InternalFile){.next = UINT32_MAX - 600};
    CHECK(!internal_files_next(&file));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(files_are_listed_in_order),
        TEST_CASE(a_found_file_can_be_read),
        TEST_CASE(links_are_no_files_and_name_their_file),
        TEST_CASE(an_empty_or_cut_store_lists_nothing),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
