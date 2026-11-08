import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import compile_train_glb as compiler

class GlbCompilerTests(unittest.TestCase):
    def test_rejects_truncation(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/'bad.glb'; path.write_bytes(b'glTF')
            with self.assertRaises(ValueError): compiler.load_glb(path)

    def test_accessor_bounds_and_stride(self):
        doc={'bufferViews':[{'byteOffset':0,'byteLength':16,'byteStride':8}],
             'accessors':[{'bufferView':0,'componentType':5126,'type':'SCALAR','count':2}]}
        data=compiler.struct.pack('<4f',1,9,2,9)
        self.assertEqual(compiler.accessor(doc,data,0),[(1.0,),(2.0,)])
        doc['accessors'][0]['count']=3
        with self.assertRaises(ValueError): compiler.accessor(doc,data,0)

if __name__=='__main__': unittest.main()
