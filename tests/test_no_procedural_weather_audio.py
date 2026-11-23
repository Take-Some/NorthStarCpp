"""Ensure synthetic weather noise cannot re-enter the NorthStar runtime."""
from pathlib import Path
import unittest

ROOT=Path(__file__).resolve().parents[1]
API=ROOT/"engine/northstarcpp/modules/api/include/northstarcpp"
EDITOR=ROOT/"engine/northstarcpp/modules/editor"
SDK=ROOT/"engine/northstarcpp/resources/sharedAssets/api/sky/weather_audio.js"

class RemovedProceduralWeatherAudio(unittest.TestCase):
    def test_legacy_generator_deleted(self):
        self.assertFalse((API/"environment_weather_audio.hpp").exists())

    def test_no_legacy_runtime_references(self):
        for rel in ("window_app_internal.hpp",
                    "window_app_state.hpp",
                    "window_runtime_frame_loop.inc"):
            data=(EDITOR/rel).read_text("utf8")
            self.assertNotIn("EnvironmentWeatherAudio",data,rel)
            self.assertNotIn("environment_weather_audio_",data,rel)
            self.assertNotIn("synthesize_thunder(",data,rel)

    def test_recorded_audio_is_the_only_weather_owner(self):
        js=SDK.read_text("utf8")
        self.assertIn("Sky.state()",js)
        self.assertIn("Audio.playVoice(",js)
        self.assertIn("audio/weather/weather.nac",js)
        self.assertNotIn("synthesize(",js)
        self.assertNotIn("Math.random(",js)
        self.assertIn("recordedOnly:true,proceduralNoise:false",js)

    def test_underwater_dsp_is_not_removed(self):
        frame=(EDITOR/"window_runtime_frame_loop.inc").read_text("utf8")
        self.assertIn("script_voice_audio->set_underwater(",frame)
        test=(ROOT/"tests/audio_environment_mixer_smoke.cpp").read_text("utf8")
        self.assertIn("water.set_underwater(1.f)",test)
        self.assertNotIn("EnvironmentWeatherAudio",test)

if __name__=="__main__":
    unittest.main()
