# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher and the in-game menu share one settings file without undoing each other."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "launcher"))
import launcher_host as host  # noqa: E402

GAME_INI = ("# ps4rt settings\nupscaler=fsr4\nsharpen=0\nsharpness=0.00\noutput_res=native\n"
            "display_mode=borderless\nrender_resolution=5120x1440\nshow_fps=1\nanisotropy=16\n"
            "outlines=2\nframerate=60\n")


class LauncherSettings(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        for name, value in (("ROOT", self.root), ("STATE", self.root / "launcher-state.json"),
                            ("LOG", self.root / "launcher.log")):
            patch = mock.patch.object(host, name, value)
            patch.start()
            self.addCleanup(patch.stop)
        self.ini = self.root / "out/CUSA16429/ps4rt.ini"

    def play(self, payload=None):
        game = self.root / "game"
        game.mkdir(exist_ok=True)
        with mock.patch.object(host.subprocess, "Popen") as popen:
            host.launch(host.update_state({"paths": {"game": str(game)}, **(payload or {})}))
        self.assertTrue(popen.called)
        return (self.root / "lancer-jeu.bat").read_text()

    def write(self, text=GAME_INI):
        self.ini.parent.mkdir(parents=True, exist_ok=True)
        self.ini.write_text(text)

    def test_play_keeps_everything_the_game_saved(self):
        self.write()
        bat = self.play()
        self.assertEqual(self.ini.read_text(), GAME_INI)
        self.assertNotIn("--upscaler", bat)
        self.assertNotIn("--output-resolution", bat)

    def test_launcher_change_touches_only_its_key(self):
        self.write()
        host.update_state({"settings": {"upscaler": "dlss"}})
        self.assertEqual(self.ini.read_text(), GAME_INI.replace("upscaler=fsr4", "upscaler=dlss"))

    def test_in_game_change_wins_over_the_saved_launcher_state(self):
        self.write()
        host.update_state({"settings": {"upscaler": "dlss"}})
        self.write(GAME_INI.replace("fsr4", "fsr3").replace("framerate=60", "framerate=30"))
        settings = host.load_state()["settings"]
        self.assertEqual((settings["upscaler"], settings["framerate"]), ("fsr3", 30))
        self.play()
        self.assertIn("upscaler=fsr3\n", self.ini.read_text())

    def test_page_shows_the_game_values(self):
        self.write()
        settings = host.load_state()["settings"]
        self.assertEqual(settings["outputRes"], 0)
        self.assertEqual(settings["displayMode"], "borderless")
        self.assertEqual(settings["outlines"], 2)
        self.assertIs(settings["sharpen"], False)

    def test_variable_frame_rates_are_kept(self):
        self.write(GAME_INI.replace("framerate=60", "framerate=120"))
        self.assertEqual(host.load_state()["settings"]["framerate"], 120)
        self.play()
        self.assertIn("framerate=120\n", self.ini.read_text())

    def test_ultrawide_output_is_kept(self):
        for size in ("3440x1440", "3840x1440", "5120x1440"):
            text = GAME_INI.replace("output_res=native", "output_res=" + size)
            self.write(text)
            self.play()
            self.assertEqual(self.ini.read_text(), text)

    def test_first_run_uses_launcher_choices(self):
        self.play({"settings": {"upscaler": "dlss", "outputRes": 3}})
        text = self.ini.read_text()
        self.assertIn("upscaler=dlss\n", text)
        self.assertIn("output_res=3840x2160\n", text)
        self.assertIn("display_mode=windowed\n", text)

    @unittest.skipUnless(sys.platform == "win32", "the console is Windows' cmd")
    def test_console_closes_with_the_game_and_stays_after_an_error(self):
        # The script Play writes, run with a stand-in for the game; Enter answers the pause.
        import subprocess
        text = self.play()
        command = next(line for line in text.splitlines() if line.startswith('"'))
        stand_in, bat = self.root / "stand_in.py", self.root / "run.bat"
        for code, stays in ((0, False), (21, True), (-1073741819, True)):
            stand_in.write_text(f"import os; os._exit({code})")
            bat.write_text(text.replace(command, f'"{sys.executable}" "{stand_in}"'))
            done = subprocess.run(["cmd.exe", "/c", str(bat)], input="\r\n", text=True,
                                  capture_output=True, timeout=20)
            self.assertEqual("Fin. Code" in done.stdout, stays, done.stdout)
            if stays:
                self.assertIn(str(code), done.stdout)


if __name__ == "__main__":
    unittest.main()
