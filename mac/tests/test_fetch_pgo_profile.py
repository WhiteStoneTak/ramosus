"""The PGO profile fetcher (mac/tools/fetch_pgo_profile.py), without the network."""
import base64
import gzip
import hashlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "mac/tools"))
import fetch_pgo_profile as pgo  # noqa: E402

NAME = "chrome-mac-arm-8154-1-abc-def.profdata"
BODY = b"profile bytes " * 1000


def fake_bucket(body=BODY, name=NAME, stored=None, encoding=None):
    """`stored` is what the bucket holds (and hashes); `body` what it serves."""
    stored = body if stored is None else stored
    seen = []

    def opener(url):
        seen.append(url)
        if "/storage/v1/" in url:
            meta = {
                "name": f"pgo_profiles/{name}",
                "size": str(len(stored)),
                "md5Hash": base64.b64encode(hashlib.md5(stored).digest()).decode(),
            }
            if encoding:
                meta["contentEncoding"] = encoding
            return io.BytesIO(json.dumps(meta).encode())
        return io.BytesIO(body)
    return opener, seen


class FetchPgoProfile(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.src = Path(self.dir.name)
        (self.src / "chrome/build/pgo_profiles").mkdir(parents=True)
        (self.src / "chrome/build/mac-arm.pgo.txt").write_text(NAME + "\n")
        self.keep = self.src / "chrome/build/pgo_profiles/chrome-linux-1.profdata"
        self.keep.write_bytes(b"linux")

    def tearDown(self):
        self.dir.cleanup()

    def test_name_comes_from_the_txt_file(self):
        self.assertEqual(pgo.profile_name(self.src, "mac-arm"), NAME)

    def test_odd_names_are_refused(self):
        (self.src / "chrome/build/mac-arm.pgo.txt").write_text("../evil.profdata")
        with self.assertRaises(ValueError):
            pgo.profile_name(self.src, "mac-arm")

    def test_urls_point_at_chromiums_public_bucket(self):
        self.assertEqual(
            pgo.media_url(NAME),
            f"https://storage.googleapis.com/chromium-optimization-profiles/pgo_profiles/{NAME}")
        self.assertIn("/b/chromium-optimization-profiles/o/pgo_profiles%2F", pgo.metadata_url(NAME))

    def test_download_is_checked_and_leaves_other_profiles(self):
        opener, seen = fake_bucket()
        meta = pgo.fetch_metadata(NAME, opener)
        dest = self.src / "chrome/build/pgo_profiles" / NAME
        pgo.download(NAME, dest, meta, opener)
        self.assertEqual(dest.read_bytes(), BODY)
        self.assertTrue(pgo.matches(dest, meta))
        self.assertEqual(self.keep.read_bytes(), b"linux")
        self.assertEqual(sorted(p.name for p in dest.parent.iterdir()),
                         sorted([NAME, NAME + ".md5", self.keep.name]))

    def test_gzip_stored_profile_is_checked_then_decompressed(self):
        packed = gzip.compress(BODY)
        opener, _ = fake_bucket(body=packed, encoding="gzip")
        meta = pgo.fetch_metadata(NAME, opener)
        self.assertTrue(meta["gzip"])
        dest = self.src / "chrome/build/pgo_profiles" / NAME
        pgo.download(NAME, dest, meta, opener)
        self.assertEqual(dest.read_bytes(), BODY)
        self.assertTrue(pgo.matches(dest, meta))

    def test_bucket_that_decompresses_on_the_way_is_refused(self):
        # The bucket hashes the gzip bytes; a server that inflates them sends
        # something else, which must not be taken for the profile.
        opener, _ = fake_bucket(body=BODY, stored=gzip.compress(BODY), encoding="gzip")
        meta = pgo.fetch_metadata(NAME, opener)
        dest = self.src / "chrome/build/pgo_profiles" / NAME
        with self.assertRaises(ValueError):
            pgo.download(NAME, dest, meta, opener)
        self.assertFalse(dest.exists())

    def test_requests_ask_for_the_stored_bytes(self):
        captured = {}

        class Response(io.BytesIO):
            pass

        def urlopen(request, timeout):
            captured.update(request.headers)
            return Response(b"{}")
        original = pgo.urllib.request.urlopen
        pgo.urllib.request.urlopen = urlopen
        try:
            pgo._open("https://example.invalid/x")
        finally:
            pgo.urllib.request.urlopen = original
        self.assertEqual(captured.get("Accept-encoding"), "gzip")

    def test_profile_sha1_in_the_name_is_checked(self):
        sha1 = hashlib.sha1(BODY).hexdigest()
        good = f"chrome-mac-arm-8154-1796161650-{sha1}-{'0' * 40}.profdata"
        self.assertEqual(pgo.content_sha1(good), sha1)
        dest = self.src / "chrome/build/pgo_profiles" / good
        opener, _ = fake_bucket(name=good)
        pgo.download(good, dest, pgo.fetch_metadata(good, opener), opener)
        self.assertEqual(dest.read_bytes(), BODY)

        bad = f"chrome-mac-arm-8154-1796161650-{'1' * 40}-{'0' * 40}.profdata"
        dest = self.src / "chrome/build/pgo_profiles" / bad
        opener, _ = fake_bucket(name=bad)
        with self.assertRaises(ValueError):
            pgo.download(bad, dest, pgo.fetch_metadata(bad, opener), opener)
        self.assertFalse(dest.exists())

    def test_corrupt_download_is_refused_and_not_kept(self):
        opener, _ = fake_bucket(body=BODY[:-1] + b"X", stored=BODY)
        meta = pgo.fetch_metadata(NAME, opener)
        dest = self.src / "chrome/build/pgo_profiles" / NAME
        with self.assertRaises(ValueError):
            pgo.download(NAME, dest, meta, opener)
        self.assertFalse(dest.exists())
        self.assertEqual(len(list(dest.parent.iterdir())), 1)  # only the Linux profile

    def test_metadata_for_another_object_is_refused(self):
        opener, _ = fake_bucket(name="chrome-mac-arm-other.profdata")
        with self.assertRaises(ValueError):
            pgo.fetch_metadata(NAME, opener)


if __name__ == "__main__":
    unittest.main()
