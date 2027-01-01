"""DLC that is already installed is not extracted again on every start."""
from pathlib import Path
import contextlib
import io
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import player_setup

LABEL = 'NEWSAKURADLC000'


class DlcSkipTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.dlc = player_setup.content_dir(self.root) / 'dlc'
        self.extracted = []

    def pkg(self, number, title='CUSA16429', magic=b'\x7fCNT'):
        path = self.root / f'{title}-{number}.pkg'
        path.write_bytes(magic.ljust(0x40, b'\0') + f'EP0177-{title}_00-{LABEL}{number}'.encode() + bytes(64))
        return path

    def installed(self, number):
        folder = self.dlc / f'{LABEL}{number}' / 'sce_sys'
        folder.mkdir(parents=True)
        (folder / 'param.sfo').write_bytes(b'x')

    def install(self, *pkgs):
        """Runs install_dlc with a stand-in extractor; returns what it installed."""
        def extract(root, pkg, directory, tool):
            self.extracted.append(pkg.name)
            (directory / 'sce_sys').mkdir(parents=True)
            (directory / 'sce_sys/param.sfo').write_bytes(b'x')
            self.label = pkg.read_bytes()[0x54:0x64].decode()

        window = mock.Mock(side_effect=lambda *a, **k: contextlib.nullcontext(lambda *a: None))
        with mock.patch.object(player_setup, '_extract', extract), \
             mock.patch.object(player_setup, 'dlc_progress', window), \
             mock.patch.object(player_setup, 'find_addons', lambda path: {self.label: path}), \
             mock.patch.object(player_setup, 'load_sfo', lambda path: {
                 'CONTENT_ID': f'EP0177-CUSA16429_00-{self.label}', 'CATEGORY': 'ac'}), \
             contextlib.redirect_stdout(io.StringIO()):
            result = player_setup.install_dlc(self.root, list(pkgs))
        self.windows = window.call_count
        return result

    def test_installed_dlc_is_skipped_without_a_window(self):
        self.installed(1)
        self.installed(2)
        self.assertEqual(self.install(self.pkg(1), self.pkg(2)), [])
        self.assertEqual((self.extracted, self.windows), ([], 0))

    def test_only_new_dlc_is_extracted_then_skipped(self):
        self.installed(1)
        first, second = self.pkg(1), self.pkg(2)
        self.assertEqual(self.install(first, second), [LABEL + '2'])
        self.assertEqual(self.extracted, [second.name])
        self.assertEqual(self.install(first, second), [])
        self.assertEqual(self.extracted, [second.name])

    def test_unfinished_folder_other_title_and_unknown_header_get_the_full_checks(self):
        (self.dlc / (LABEL + '1')).mkdir(parents=True)
        self.installed(2)
        for pkg in (self.pkg(1), self.pkg(2, title='CUSA00000'), self.pkg(2, magic=b'????')):
            self.assertIsNone(player_setup._installed_dlc(pkg, self.dlc))


if __name__ == '__main__':
    unittest.main()
