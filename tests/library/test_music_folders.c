#include "check.h"
#include "library/music_folders.h"

static void defaults_treat_unassigned_folders_as_music_and_skip_dotfiles(void)
{
    FolderRoles roles = folder_roles_defaults();
    CHECK(roles.music_all_other);
    CHECK_EQUAL(0u, roles.count);
    CHECK_EQUAL(FOLDER_ROLE_MUSIC, folder_roles_for_name(&roles, "Music"));
    CHECK_EQUAL(FOLDER_ROLE_MUSIC, folder_roles_for_name(&roles, "Jazz"));
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&roles, ".rippl"));
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&roles, ""));
}

static void turning_off_all_other_makes_unassigned_folders_off(void)
{
    FolderRoles roles = folder_roles_defaults();
    roles.music_all_other = false;
    CHECK(folder_roles_set(&roles, folder_roles_key("Audiobooks"), FOLDER_ROLE_AUDIOBOOKS));
    CHECK(folder_roles_set(&roles, folder_roles_key("Podcasts"), FOLDER_ROLE_PODCASTS));
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&roles, "Music"));
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&roles, "Jazz"));
    CHECK_EQUAL(FOLDER_ROLE_AUDIOBOOKS, folder_roles_for_name(&roles, "Audiobooks"));
    CHECK_EQUAL(FOLDER_ROLE_PODCASTS, folder_roles_for_name(&roles, "Podcasts"));
}

static void explicit_entries_override_defaults_case_insensitively(void)
{
    FolderRoles roles = folder_roles_defaults();
    uint64_t rock_key = folder_roles_key("Rock");
    CHECK(rock_key == folder_roles_key("rock"));
    CHECK(rock_key == folder_roles_key("ROCK"));
    CHECK(folder_roles_set(&roles, rock_key, FOLDER_ROLE_OFF));
    CHECK(folder_roles_set(&roles, folder_roles_key("Audiobooks"), FOLDER_ROLE_MUSIC));
    CHECK(folder_roles_set(&roles, folder_roles_key("Talks"), FOLDER_ROLE_PODCASTS));
    CHECK_EQUAL(3u, roles.count);
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&roles, "Rock"));
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&roles, "rock"));
    CHECK_EQUAL(FOLDER_ROLE_MUSIC, folder_roles_for_name(&roles, "Audiobooks"));
    CHECK_EQUAL(FOLDER_ROLE_PODCASTS, folder_roles_for_name(&roles, "talks"));

    bool has_entry = false;
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_get(&roles, rock_key, &has_entry));
    CHECK(has_entry);
    folder_roles_remove(&roles, rock_key);
    CHECK_EQUAL(2u, roles.count);
    CHECK_EQUAL(FOLDER_ROLE_MUSIC, folder_roles_for_name(&roles, "Rock"));
}

static void skipping_only_applies_to_root_folders(void)
{
    FolderRoles roles = folder_roles_defaults();
    CHECK(folder_roles_set(&roles, folder_roles_key("Spoken"), FOLDER_ROLE_OFF));
    CHECK(folder_roles_skips(&roles, "/", "Spoken"));
    CHECK(folder_roles_skips(&roles, "/", "spoken"));
    CHECK(!folder_roles_skips(&roles, "/", "Jazz"));
    CHECK(!folder_roles_skips(&roles, "/Spoken", "Spoken"));
    CHECK(!folder_roles_skips(&roles, "/Music", "Spoken"));
    CHECK(!folder_roles_skips(NULL, "/", "Spoken"));
}

static void role_media_types_map_cleanly(void)
{
    CHECK_EQUAL(MEDIA_MUSIC, folder_role_media_type(FOLDER_ROLE_MUSIC));
    CHECK_EQUAL(MEDIA_AUDIOBOOK, folder_role_media_type(FOLDER_ROLE_AUDIOBOOKS));
    CHECK_EQUAL(MEDIA_PODCAST, folder_role_media_type(FOLDER_ROLE_PODCASTS));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(defaults_treat_unassigned_folders_as_music_and_skip_dotfiles),
        TEST_CASE(turning_off_all_other_makes_unassigned_folders_off),
        TEST_CASE(explicit_entries_override_defaults_case_insensitively),
        TEST_CASE(skipping_only_applies_to_root_folders),
        TEST_CASE(role_media_types_map_cleanly),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
