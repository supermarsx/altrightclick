from pathlib import Path
import tempfile
import unittest
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from check_coverage import measure


class Meter(unittest.TestCase):
    def run_fixture(self, entries):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp)
            (path/"src").mkdir()
            (path/"src/a.cpp").touch()
            (path/"src/b.cpp").touch()
            report=path/"report.xml"
            rows = ""
            for file, line, hits in entries:
                rows += f'<class filename="{file}"><lines><line number="{line}" hits="{hits}"/></lines></class>'
            report.write_text("<coverage>"+rows+"</coverage>")
            return measure(report,path)

    def test_partial_cannot_pass(self):
        with self.assertRaisesRegex(ValueError, "b.cpp"):
            self.run_fixture([("src/a.cpp",1,1)])

    def test_union_and_scope(self):
        self.assertEqual(self.run_fixture([("src/a.cpp",1,0),("src/a.cpp",1,1),
                                         ("src/b.cpp",2,0),("tests/app.cpp",3,1),
                                         ("src/icon_gen.cpp",3,1)]),(1,2))
