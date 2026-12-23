import unittest

from fake_player import FakeDevice, connect
from tide_fixture import CardTest, silent_flac

from tide import command
from tide.actions import action
from tide.catalogue import ACTIONS
from tide.kinds import NO, YES, YES_NO, Card, Field, Kind, Tick


class DefinitionTest(unittest.TestCase):
    def test_an_option_without_a_kind_or_a_drive_does_not_load(self):
        def no_kind(job, card: Card(), name=""):
            pass

        def no_drive(job, dry_run: Tick("Only show") = False):
            pass

        for function in (no_kind, no_drive):
            self.assertRaises(TypeError, action("T", "H", "A", "Run"), function)

    def test_a_kind_without_one_of_its_forms_does_not_load(self):
        class CommandOnly(Kind):
            add_argument = from_words = words = lambda self, *_: None

        class NoForm(Field):
            add_argument = from_words = words = lambda self, *_: None

        self.assertIsInstance(CommandOnly(), Kind)
        self.assertRaises(TypeError, NoForm)


class BothFormsTest(CardTest):
    def setUp(self):
        super().setUp()
        for folder in ("Rock", "DJ sets"):
            silent_flac(self.root / folder / "01.flac")
        self.card = self.root / "card"
        (self.card / ".rippl").mkdir(parents=True)
        for folder in ("Rock", "DJ sets"):
            (self.card / folder).mkdir()
        connect(self, FakeDevice())

    def drive_for(self, kind):
        return kind.from_words(str(self.card) if isinstance(kind, Card) else "")

    def test_every_change_on_a_form_is_a_command_that_means_the_same(self):
        for each in ACTIONS.values():
            drive = self.drive_for(each.kinds[each.drive])
            for turn in range(4):
                values = {each.drive: drive}
                for name, kind in each.fields.items():
                    form = kind.form(drive, each.defaults[name])
                    for place, row in enumerate(form.rows):
                        if (place + turn) % 2:
                            choices = row.allowed or range(len(form.options))
                            row.chosen = choices[(row.chosen + turn) % len(choices)]
                    values[name] = kind.from_form(form)
                words = each.words(values)[1:]
                with self.subTest(words=words):
                    read = command.values_from(each, command.parser().parse_args(words))
                    self.assertEqual(values, read)

    def test_an_untouched_form_asks_for_nothing(self):
        for each in ACTIONS.values():
            drive = self.drive_for(each.kinds[each.drive])
            values = {name: kind.from_form(kind.form(drive, each.defaults[name]))
                      for name, kind in each.fields.items()}
            place = [str(drive.root)] if isinstance(each.kinds[each.drive], Card) else []
            self.assertEqual(["tide", each.name, *place],
                             each.words({each.drive: drive} | values))

    def test_ticks_have_two_choices(self):
        form = Tick("Label").form(None, True)
        self.assertEqual((YES_NO, YES), (form.options, form.rows[0].chosen))
        form.rows[0].chosen = NO
        self.assertFalse(Tick("Label").from_form(form))


class CommandTest(CardTest):
    def test_a_command_without_its_drive_stops(self):
        for name in (name for name, each in ACTIONS.items()
                     if isinstance(each.kinds[each.drive], Card)):
            with self.assertRaises(SystemExit) as stopped:
                self.tide(name)
            self.assertEqual(2, stopped.exception.code)

    def test_a_folder_that_is_no_card_is_refused(self):
        code, _, said = self.tide("sync", self.root)
        self.assertEqual(2, code)
        self.assertIn("isn't the top of a card", said)
        self.assertEqual(2, self.tide("sync", self.root / "missing")[0])
        self.assertEqual([], list(self.root.iterdir()))

    def test_tables_line_up_with_wide_letters(self):
        self.assertEqual(["A   B", "日  1", "ab  2"],
                         command.table_lines(("A", "B"), [("日", "1"), ("ab", "2")]))


if __name__ == "__main__":
    unittest.main()
