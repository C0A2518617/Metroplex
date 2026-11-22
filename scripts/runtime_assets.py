"""Shared runtime inventory for CMake staging, packaging and release checks.

Source trees define required file names; generated files are explicit entries.
Stale development assets outside this inventory (notably VOICEVOX) never ship.
"""
import argparse
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]
LFS_POINTER = b'version https://git-lfs.github.com/spec/v1'


def entries(root=ROOT, package_only=False):
    manifest = json.loads((root / 'scripts/runtime_assets.json').read_text(encoding='utf-8'))
    if manifest['schema'] != 1:
        raise ValueError('unsupported runtime asset inventory')
    result = manifest['entries']
    if package_only:
        result = [item for item in result if item.get('package', True)]
    return result


def required_files(root=ROOT, package_only=False):
    result = set()
    for item in entries(root, package_only=package_only):
        destination = Path(item['destination'])
        if item['kind'] == 'tree':
            source = root / item['source']
            if not source.is_dir():
                raise ValueError(f'missing inventory source tree: {source}')
            result.update(destination / path.relative_to(source)
                          for path in source.rglob('*') if path.is_file()
                          and not path.name.endswith('.prompt.txt'))
        else:
            result.add(destination)
    return sorted(result)


def verify(runtime, root=ROOT, package_only=False):
    failures = []
    for relative in required_files(root, package_only=package_only):
        path = runtime / relative
        if not path.is_file():
            failures.append(f'missing runtime asset: {relative.as_posix()}')
        else:
            with path.open('rb') as stream:
                if stream.read(len(LFS_POINTER)) == LFS_POINTER:
                    failures.append(f'unresolved Git LFS pointer: {relative.as_posix()}')
    if (runtime / 'assets/voicevox').exists():
        failures.append('development synthesis runtime must not ship: assets/voicevox')
    if package_only:
        for item in entries(root, package_only=False):
            if not item.get('package', True) and (runtime / item['destination']).exists():
                failures.append(f"postponed/development asset must not ship: {item['destination']}")
    return failures


def copy_runtime(staged, destination, root=ROOT, package_only=False):
    # The caller owns a fresh package destination. Never mutate the build tree.
    for item in entries(root, package_only=package_only):
        relative = Path(item['destination'])
        source, target = staged / relative, destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        if item['kind'] == 'tree':
            shutil.copytree(source, target, dirs_exist_ok=True,
                            ignore=shutil.ignore_patterns('*.prompt.txt'))
        else:
            shutil.copy2(source, target)
    # LOD is generated/certified separately; absence means source geometry.
    if (staged / 'assets/lod').is_dir():
        shutil.copytree(staged / 'assets/lod', destination / 'assets/lod', dirs_exist_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', type=Path, required=True)
    parser.add_argument('--copy-to', type=Path)
    parser.add_argument('--package', action='store_true',
                        help='exclude postponed/development entries marked package=false')
    args = parser.parse_args()
    package_only = bool(args.package or args.copy_to)
    target = args.runtime
    if args.copy_to:
        copy_runtime(args.runtime, args.copy_to, package_only=package_only)
        target = args.copy_to
    failures = verify(target, package_only=package_only)
    if failures:
        print('\n'.join(failures))
        return 1
    print(f'Runtime inventory: {len(required_files(package_only=package_only))} required files verified')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
