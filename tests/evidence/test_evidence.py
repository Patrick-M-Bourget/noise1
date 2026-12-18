import hashlib
import json
import tempfile
import unittest
from pathlib import Path

import numpy as np

import evidence as e


class Evidence(unittest.TestCase):
    def test_render_and_reject_rehashed_controls(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            e.render(root, e.case())
            e.verify(root)
            manifest = root / 'manifest.json'
            original = manifest.read_bytes()
            wet = root / 'wet.wav'
            raw = wet.read_bytes()
            dry = (root / 'dry.wav').read_bytes()
            for bad in [dry, raw[:44] + bytes(len(raw)-44),
                        raw[:44] + np.frombuffer(raw[44:], '<f4').reshape(-1, 2)[:, ::-1].tobytes(),
                        raw[:44] + bytes(8) + raw[44:-8], raw[:-8], raw + b'x',
                        raw[:44] + np.float32(np.nan).tobytes() + raw[48:],
                        raw[:22] + bytes([1]) + raw[23:]]:
                with self.subTest(size=len(bad)):
                    wet.write_bytes(bad)
                    doc = json.loads(original)
                    doc['hashes']['wet.wav'] = hashlib.sha256(bad).hexdigest()
                    manifest.write_text(json.dumps(doc))
                    with self.assertRaises(ValueError):
                        e.verify(root)
            wet.write_bytes(raw)
            for k, v in [('profile', 'stale'), ('latency', '1024x'), ('authorization', ''),
                         ('flush', 1023), ('metrics', {}), ('rate', 48001)]:
                doc = json.loads(original)
                doc[k] = v
                manifest.write_text(json.dumps(doc))
                with self.assertRaises(ValueError):
                    e.verify(root)
            manifest.write_bytes(original + bytes(65537))
            with self.assertRaises(ValueError):
                e.verify(root)

    def test_stereo_and_boundaries(self):
        rate = 48000
        t = np.arange(rate)/rate
        silent = np.zeros_like(t)
        for seed, colour in zip(e.SEEDS, ("white", "pink", "white")):
            c = e.case(seed=seed, source=colour)
            (capture, s, b), gain = e.fixture(c)
            self.assertLessEqual(np.max(np.abs(s+b)), 10**(-3/20))
            rng = np.random.default_rng(seed)
            x = e.noise(rng, rate, colour)*.01
            x[0, :512] = 0
            x[0, [0, 511, -1]] = 1
            x[0, 512:1024] = 1e-40
            x[0, 1024:2048] = .2
            x[0, 2048:4096] = .5*(-1.)**np.arange(2048)
            x[0, 4096:8192] = np.clip(2*np.sin(2*np.pi*997*t[4096:8192]), -1, 1)
            x[0, 8192:] += .01*np.sin(2*np.pi*rate/8*t[8192:])
            for right in (x[0], -x[0], silent, x[1]):
                stereo = np.stack([x[0], right]).astype('<f4')
                audio = capture, stereo, np.zeros_like(stereo)
                y = e.invoke(c, audio)[0]
                ref = e.invoke(c, audio, probe=False, block=127)[0][0]
                self.assertLessEqual(np.max(abs(y[0]-ref)), 2e-5)
                self.assertLessEqual(e.rms(y[0]-y[1]-y[2]), 1e-5)
                if not right.any():
                    self.assertFalse(y[0, 1].any())
            capture[0, 10] = np.nan
            with self.assertRaises(ValueError):
                e.invoke(c, (capture, s, b))

    def test_sixty_second_recovery(self):
        c = e.case(mode="chain")
        capture = e.fixture(c)[0][0]
        a = np.zeros((2, 61*48000), dtype='<f4')
        a[:, -48000:] = .2*np.sin(2*np.pi*997*np.arange(48000)/48000)
        y = e.invoke(c, (capture, a, np.zeros_like(a)), probe=False)[0][0]
        self.assertFalse(y[:, :59*48000].any())
        self.assertGreater(e.rms(y[:, -24000:]), .09)

    def test_modes_match_uninstrumented_engine(self):
        for mode in e.MODES:
            with self.subTest(mode=mode):
                files, doc = e.run(e.case(mode=mode, quality=2, algorithm=1), True)
                self.assertLessEqual(doc["metrics"]["reconstruction"], 1e-5)
                self.assertLessEqual(doc["metrics"]["nullPeak"], 1e-6)
                self.assertEqual(files["dry.wav"], files["bypass.wav"])

    def test_studio_attacks_and_combined_tails(self):
        for rate, colour, alg in [(48000, 'pink', 0), (44100, 'pink', 1)]:
            rows = [e.row(e.case(rate, seed, colour, 10, 'denoise', 2, alg)) for seed in e.SEEDS]
            attacks = [abs(r[k]) for r in rows for k in ('attack1', 'attack2')]
            with self.subTest(rate=rate):
                self.assertLessEqual(np.percentile(attacks, 95), 2)
                self.assertGreaterEqual(np.median([r['pause'] for r in rows]), 3)
        for condition in ('soft', 'same'):
            rows = [e.row(e.case(192000, seed, 'pink', 20, 'chain', condition=condition)) for seed in e.SEEDS]
            with self.subTest(condition=condition):
                self.assertLessEqual(np.median([abs(r['tail']) for r in rows]), 2)
                self.assertGreater(np.median([r['overlap'] for r in rows]), 0)
                for region in ('pause', 'returnPause'):
                    self.assertGreaterEqual(np.median([r[region] for r in rows]), 3)
