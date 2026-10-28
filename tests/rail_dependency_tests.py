"""Exercise the dependency guard and audit the actual production closure."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from check_rail_dependencies import audit


class RailDependencies(unittest.TestCase):
    def test_production_closure(self):
        result = audit(Path(__file__).resolve().parents[1])
        self.assertEqual(result["errors"], [])
        self.assertIn("engine/transport/road_pedestrian_access.h", result["closure"])
        self.assertIn("engine/rail/rail_network.h", result["closure"])

    def test_transitive_forbidden_and_cycles(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "engine/rail").mkdir(parents=True)
            (root / "engine/graphics").mkdir()
            (root / "engine/rail/a.h").write_text('#include "b.h"\n')
            (root / "engine/rail/b.h").write_text('#include "a.h"\n#include "engine/graphics/render.h"\n')
            (root / "engine/graphics/render.h").write_text("")
            result = audit(root, ("engine/rail/a.h",))
            self.assertEqual(result["errors"], [{"reason": "forbidden layer", "chain": [
                "engine/rail/a.h", "engine/rail/b.h", "engine/graphics/render.h"]}])
            (root / "engine/rail/b.h").write_text('#include "a.h"\n')
            self.assertEqual(audit(root, ("engine/rail/a.h",))["status"], "PASS")
            (root / "engine/rail/b.h").write_text('#include <vector>\n#include <engine/graphics/render.h>\n')
            self.assertEqual(audit(root, ("engine/rail/a.h",))["errors"][0]["reason"], "forbidden layer")

    def test_missing_include_fails_closed(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "a.h").write_text('#include "missing.h"\n')
            self.assertEqual(audit(root, ("a.h",))["status"], "FAIL")


if __name__ == "__main__":
    unittest.main()
