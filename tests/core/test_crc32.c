#include <stdint.h>

#include "check.h"
#include "core/crc32.h"

static void standard_check_vector_matches_ieee(void)
{
    static const char DIGITS[] = "123456789";
    CHECK_EQUAL(UINT32_C(0xCBF43926), crc32_ieee(DIGITS, 9));
}

static void empty_and_known_buffers_match_zlib(void)
{
    static const uint8_t HEADER[8] = {'R', 'P', 'L', 'B', 1, 0, 0, 0};
    static const uint8_t ZEROS[64] = {0};
    CHECK_EQUAL(UINT32_C(0x00000000), crc32_ieee(HEADER, 0));
    CHECK_EQUAL(UINT32_C(0xB3E1643E), crc32_ieee(HEADER, sizeof HEADER));
    CHECK_EQUAL(UINT32_C(0x758D6336), crc32_ieee(ZEROS, sizeof ZEROS));
}

static void incremental_updates_match_single_pass(void)
{
    static const char DIGITS[] = "123456789";
    uint32_t crc = 0;
    crc = crc32_update(crc, DIGITS, 4);
    crc = crc32_update(crc, DIGITS + 4, 5);
    CHECK_EQUAL(UINT32_C(0xCBF43926), crc);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(standard_check_vector_matches_ieee),
        TEST_CASE(empty_and_known_buffers_match_zlib),
        TEST_CASE(incremental_updates_match_single_pass),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
