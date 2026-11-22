"""Portable regression coverage for the release asset/certificate boundaries."""
import copy
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import runtime_assets as inventory
import verify_bc7_textures as bc7
import compile_lod_assets as lod
import compile_bc7_textures as compiler


def dds(width=4, mips=3):
    header = [0] * 37
    for index, value in {0: 0x20534444, 1: 124, 3: width, 4: width, 7: mips,
                         19: 32, 21: 0x30315844, 32: 99, 33: 3, 35: 1}.items():
        header[index] = value
    length = 0
    for _ in range(mips):
        length += ((width + 3) // 4) ** 2 * 16
        width = max(1, width // 2)
    return struct.pack('<37I', *header) + bytes(length)


class PipelineTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def put(self, relative, data=b'fixture'):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def test_dds_rejects_missing_corrupt_truncated_and_extra_mips(self):
        path = self.put('image.dds', dds())
        bc7.validate_dds(path, 4, 4, 3)
        for bad in (dds()[:-1], dds()+b'X', dds()[:100], b'LFS pointer', dds(8,4)):
            path.write_bytes(bad)
            with self.assertRaises(ValueError): bc7.validate_dds(path, 4, 4, 3)
        for index in (0,1,3,4,7,19,21,32,33,34,35):
            bad = bytearray(dds())
            struct.pack_into('<I', bad, index*4, 12345)
            path.write_bytes(bad)
            with self.assertRaises(ValueError): bc7.validate_dds(path, 4, 4, 3)
        path.unlink()
        with self.assertRaises(OSError): bc7.validate_dds(path, 4, 4, 3)

    def test_every_building_and_road_slice_required(self):
        self.put('assets/textures/buildings/textures.manifest', b'texture|1|one|one.png|BaseColor|Metroplex|test|project\n')
        self.put('assets/textures/bc7/buildings/0.dds', dds(512,10))
        for index in range(29): self.put(f'assets/textures/bc7/roads/{index}.dds', dds(1024,11))
        self.assertEqual(bc7.verify(self.root), ([],30))
        (self.root/'assets/textures/bc7/roads/28.dds').unlink()
        self.assertEqual(len(bc7.verify(self.root)[0]), 1)
        self.put('assets/textures/buildings/textures.manifest', b'texture|1|one|one.png|BaseColor|Metroplex|test|project\ntexture|1|duplicate|two.png|BaseColor|Metroplex|test|project\n')
        with self.assertRaises(ValueError): bc7.verify(self.root)

    def test_inventory_contains_ui_and_excludes_synthesis_runtime(self):
        paths = {p.as_posix() for p in inventory.required_files()}
        self.assertIn('web_ui/title-background.png', paths)
        for name in ('Inter-Variable.ttf', 'NotoSansJP-Variable.ttf',
                     'OFL-Inter.txt', 'OFL-NotoSansJP.txt'):
            self.assertIn('web_ui/fonts/' + name, paths)
        self.assertIn('rml_construction/construction.rml', paths)
        self.assertTrue(any(p.startswith('web_ui/portraits/') for p in paths))
        self.assertTrue(any(p.startswith('rml_construction/thumbnails/') for p in paths))
        self.assertIn('assets/audio/rail/voice_approach.wav', paths)
        self.assertIn('assets/projects/utilities/mega_solar.massetproj', paths)
        self.assertFalse(any(p.startswith('assets/voicevox/') for p in paths))
        self.assertFalse(any(p.endswith('.prompt.txt') for p in paths))
        package_paths = {p.as_posix() for p in inventory.required_files(package_only=True)}
        self.assertIn('assets/projects/utilities/mega_solar.massetproj', package_paths)
        self.assertFalse(any(p.startswith('assets/projects/buildings/') for p in package_paths))
        self.assertFalse(any(p.startswith('assets/published/') for p in package_paths))

    def test_full_inventory_package_includes_all_ui_files(self):
        staged=self.root/'staged';package=self.root/'package'
        required=inventory.required_files()
        for path in required: self.put(Path('staged')/path)
        self.put('staged/assets/voicevox/old.dll')
        inventory.copy_runtime(staged,package)
        self.assertEqual(inventory.verify(package),[])
        self.assertEqual(set(p.relative_to(package) for p in package.rglob('*') if p.is_file()),set(required))
        for missing in ('web_ui/fonts/Inter-Variable.ttf','web_ui/fonts/NotoSansJP-Variable.ttf',
                        'web_ui/title-background.png','rml_construction/construction.rml',
                        next(p.as_posix() for p in required if p.as_posix().startswith('web_ui/portraits/'))):
            (package/missing).unlink()
        self.assertEqual(len(inventory.verify(package)),5)

    def test_converter_repairs_corrupt_cache_even_with_matching_source_stamp(self):
        converter=self.put('texconv.exe')
        self.put('assets_source/textures/buildings/textures.manifest',b'texture|1|one|one.png|BaseColor|Metroplex|test|project\n')
        self.put('assets_source/textures/buildings/one.png')
        names=[f'road{i}.png' for i in range(29)]
        for name in names:self.put('assets_source/textures/roads/'+name)
        self.put('engine/graphics/dx12/dx12_renderer_textures.cpp',
                 ('const std::array<std::filesystem::path, 29> paths{'+
                  ','.join('texture_root / "'+name+'"' for name in names)+'};').encode())
        self.put('engine/graphics/road_art_contract.h',b'')
        calls=[]
        def convert(args,**kwargs):
            calls.append(args)
            width=int(args[args.index('-w')+1])
            target=Path(args[args.index('-o')+1])/Path(args[-1]).with_suffix('.dds').name
            target.write_bytes(dds(width,width.bit_length()))
        output=self.root/'bc7'
        with mock.patch.object(compiler,'SHA256',compiler.hashlib.sha256(converter.read_bytes()).hexdigest()), \
             mock.patch.object(compiler.subprocess,'run',side_effect=convert):
            compiler.compile_textures(self.root,output,converter)
            self.assertEqual(len(calls),30)
            compiler.compile_textures(self.root,output,converter)
            self.assertEqual(len(calls),30)
            (output/'roads/25.dds').write_bytes(b'truncated')
            compiler.compile_textures(self.root,output,converter)
            self.assertEqual(len(calls),31)
            bc7.validate_dds(output/'roads/25.dds',1024,1024,11)

    def fixture_inventory(self):
        entries = [dict(group='test',source='art',destination='assets/art',kind='tree'),
                   dict(group='test',source='@GENERATED@',destination='web_ui/app.js',kind='file')]
        self.put('scripts/runtime_assets.json', json.dumps(dict(schema=1,entries=entries)).encode())
        self.put('art/one.png')
        self.put('art/one.prompt.txt')

    def test_package_copies_contract_and_rejects_pointers(self):
        self.fixture_inventory()
        self.put('staged/assets/art/one.png')
        self.put('staged/assets/art/one.prompt.txt')
        self.put('staged/web_ui/app.js')
        self.put('staged/assets/voicevox/stale.dll')
        package = self.root/'package'
        inventory.copy_runtime(self.root/'staged',package,self.root)
        self.assertEqual(inventory.verify(package,self.root), [])
        self.assertFalse((package/'assets/voicevox').exists())
        self.assertFalse((package/'assets/art/one.prompt.txt').exists())
        self.put('package/assets/art/one.png',inventory.LFS_POINTER+b'\n')
        self.assertIn('unresolved Git LFS',inventory.verify(package,self.root)[0])
        (package/'web_ui/app.js').unlink()
        self.assertTrue(any('missing' in failure for failure in inventory.verify(package,self.root)))

    def test_cmake_incremental_staging_and_generated_file_preservation(self):
        self.fixture_inventory()
        self.put('generated.js')
        cmake = os.environ.get('CMAKE_COMMAND','cmake')
        self.put('CMakeLists.txt',f'''cmake_minimum_required(VERSION 3.25)
project(StageTest NONE)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${{CMAKE_BINARY_DIR}}/bin")
set(GENERATED "${{CMAKE_SOURCE_DIR}}/generated.js")
include("{(ROOT/'cmake/MetroplexRuntimeAssets.cmake').as_posix()}")
metroplex_stage_group(stage test)
'''.encode())
        def run(*args):
            subprocess.run([cmake,*args],check=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
        run('-G','Ninja','-S',str(self.root),'-B',str(self.root/'build'))
        run('--build',str(self.root/'build'),'--target','stage')
        output = self.root/'build/bin/assets/art/one.png'
        before=output.stat().st_mtime_ns
        run('--build',str(self.root/'build'),'--target','stage')
        self.assertEqual(before,output.stat().st_mtime_ns)
        # Certification may replace a staged manifest: unchanged inputs must not reset it.
        output.write_bytes(b'certified generated content')
        run('--build',str(self.root/'build'),'--target','stage')
        self.assertEqual(output.read_bytes(),b'certified generated content')
        source=self.put('art/one.png',b'updated source')
        # File systems/build tools may use whole seconds for dependency comparison.
        os.utime(output,(1,1))
        run('--build',str(self.root/'build'),'--target','stage')
        self.assertEqual(output.read_bytes(),source.read_bytes())
        self.put('art/two.png')
        run('--build',str(self.root/'build'),'--target','stage')
        self.assertTrue((output.parent/'two.png').is_file())
        output.unlink()
        run('--build',str(self.root/'build'),'--target','stage')
        self.assertTrue(output.is_file())

    def test_lod_release_receipt_invalidated_by_dependency_changes(self):
        build=self.root/'build';binary=build/'bin';destination=build/'cache'
        artifact=self.put('build/cache/data/test.mesh')
        comparisons=math.prod(len(lod.POLICY[k]) for k in ('scales','yaw','pitch','hour','projection','culling','fade_distance','phases'))
        report=dict(fingerprint='identity',accepted=False,variant='exact',comparisons=comparisons,
                    results=[{} for _ in range(comparisons)],artifacts={'data/test.mesh':lod.sha(artifact)})
        for path in lod.installed_files(binary,report):
            path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b'tested')
        receipt=dict(fingerprint='identity',accepted=False,
                     installed={str(p.relative_to(binary)):lod.sha(p) for p in lod.installed_files(binary,report)})
        lod.write_json(build/'lod-publication.json',receipt)
        lod.verify_publication(build,binary,destination,report,'identity')
        self.assertFalse(lod.cache_valid(destination,report,'new executable'))
        incomplete=copy.deepcopy(report);incomplete['results'].pop()
        self.assertFalse(lod.cache_valid(destination,incomplete,'identity'))
        (binary/'metroplex.exe').write_bytes(b'new executable')
        with self.assertRaises(ValueError): lod.verify_publication(build,binary,destination,report,'identity')
        (binary/'metroplex.exe').write_bytes(b'tested')
        self.put('build/bin/assets/lod/bicycle.proof')
        with self.assertRaises(ValueError): lod.verify_publication(build,binary,destination,report,'identity')
        artifact.write_bytes(b'damaged')
        self.assertFalse(lod.cache_valid(destination,report,'identity'))

    def test_accepted_lod_requires_unchanged_published_mesh_and_proof(self):
        build=self.root/'build';binary=build/'bin';destination=build/'cache'
        artifact=self.put('build/cache/data/test.mesh')
        count=math.prod(len(lod.POLICY[k]) for k in ('scales','yaw','pitch','hour','projection','culling','fade_distance','phases'))
        report=dict(fingerprint='identity',accepted=True,variant='exact',comparisons=count,
                    results=[{} for _ in range(count)],artifacts={'data/test.mesh':lod.sha(artifact)})
        for path in lod.installed_files(binary,report):
            path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b'tested')
        lod.write_json(build/'lod-publication.json',dict(fingerprint='identity',accepted=True,
            installed={str(p.relative_to(binary)):lod.sha(p) for p in lod.installed_files(binary,report)}))
        lod.verify_publication(build,binary,destination,report,'identity')
        for name in ('bicycle.mesh','bicycle.proof'):
            path=binary/'assets/lod'/name
            path.write_bytes(b'damaged')
            with self.assertRaises(ValueError):lod.verify_publication(build,binary,destination,report,'identity')
            path.write_bytes(b'tested')

    def test_verify_only_failure_does_not_write_or_remove_proof(self):
        proof=self.put('build/bin/assets/lod/bicycle.proof',b'keep for runtime rejection')
        result=subprocess.run([sys.executable,str(ROOT/'scripts/compile_lod_assets.py'),
                               '--build-dir',str(self.root/'build'),'--verify-only'],capture_output=True)
        self.assertNotEqual(result.returncode,0)
        self.assertEqual(proof.read_bytes(),b'keep for runtime rejection')
        self.assertFalse((self.root/'build/lod-acceptance.json').exists())


if __name__=='__main__': unittest.main()
