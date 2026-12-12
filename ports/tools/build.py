"""Build one isolated Steam x86 bundle. No game or install path is needed."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

PORTS = Path(__file__).resolve().parents[1]
SHARED = PORTS / 'win32'
CORE = SHARED / 'core/src'
CXX = '/nologo /std:c++latest /O2 /MT /EHsc /utf-8 /permissive- /Zc:__cplusplus /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DNDEBUG'.split()
LIBS = 'ole32.lib shell32.lib user32.lib version.lib shlwapi.lib'.split()


def pin(name, digest):
    if not re.fullmatch('[a-f0-9]{40}', digest):
        raise ValueError(f'Invalid {name} fingerprint')
    return f'inline constexpr char {name}_sha1[] = "{digest}";\n'


def sha1(path):
    return hashlib.sha1(path.read_bytes()).hexdigest()


def build(target, tmp, test):
    profile = PORTS / target
    br = target == 'black-reliquary'
    config = json.loads((PORTS / 'versions.json').read_text('utf-8'))[target]
    sdk = [SHARED / 'sdk/include']
    sources = sorted(CORE.rglob('*.cpp'))
    if br:
        sdk.append(profile / 'sdk/include')
        sources.append(profile / 'native/combat_abi.cpp')
    env = os.environ.copy()
    for name in ('CL', '_CL_', 'LINK', '_LINK_'):
        env.pop(name, None)

    def run(*args):
        subprocess.run(args, cwd=tmp, env=env, check=True)

    # Resolve tools before entering the temporary directory.
    cl = shutil.which('cl.exe')
    if not cl:
        raise SystemExit('Use an x86 Native Tools Command Prompt for Visual Studio.')
    clang = shutil.which('clang.exe')
    lld = shutil.which('ld.lld.exe')
    if not clang or not lld:
        raise SystemExit('Add clang.exe and ld.lld.exe from LLVM to PATH.')
    link = Path(cl).with_name('link.exe')
    flags = [*CXX, *(f'/I{d}' for d in [tmp, profile, *sdk])]
    if br:
        flags.append('/DDD_BR_OBSERVER')

    bundle = tmp / 'bundle'
    libs = bundle / ('BRCoreDev' if br else 'DDCore32')
    libs.mkdir(parents=True)
    plugin = libs / ('BRNativeTest.dll' if br else 'DDNativeTest.dll')
    core = libs / ('BRDDCore.dll' if br else 'DDCore.dll')
    loader = bundle / 'dbghelp.dll'
    print(f"Building {config['target']} {config['version']}", flush=True)

    # The C example is freestanding. A changed example requires rebuilding both DLLs.
    run(clang, '--target=i686-pc-windows-msvc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        '-ffreestanding', '-fno-builtin', *(f'-I{d}' for d in sdk), '-c', profile / 'native/native_probe.c', '-o', 'probe.obj')
    run(lld, '-flavor', 'link', '/machine:x86', '/nodefaultlib', '/brepro', '/dll', '/noentry',
        '/noimplib', f'/out:{plugin}', 'probe.obj')
    (tmp / 'runtime_pins.h').write_text('#pragma once\nnamespace dd_port {\n' + pin('game', config['exe_sha1'])
                                         + pin('plugin', sha1(plugin)) + '}\n', encoding='ascii')

    def dll(output, files, *extra):
        run(cl, *flags, '/MP4', '/c', *files)
        run(link, '/nologo', '/DLL', '/MACHINE:X86', '/INCREMENTAL:NO', '/Brepro', '/NODEFAULTLIB:uuid.lib',
            f'/OUT:{output}', f'/IMPLIB:{output.stem}.lib', *(f'{f.stem}.obj' for f in files), *LIBS, *extra)

    dll(core, sources)
    (tmp / 'core_pin.h').write_text('#pragma once\nnamespace dd_port {\n' + pin('core', sha1(core)) + '}\n', encoding='ascii')
    dll(loader, [SHARED / 'loader/dllmain.cpp'], f'/DEF:{SHARED / "loader/proxy.def"}')
    for digest, binary in [(config['exe_sha1'], core), (config['exe_sha1'], loader), (sha1(plugin), core),
                           (sha1(plugin), loader), (sha1(core), loader)]:
        if digest.encode('ascii') not in binary.read_bytes():
            raise RuntimeError(f'Missing version pin in {binary.name}')
    if test:
        def smoke(name, *extra):
            exe = tmp / f'{name}.exe'
            run(cl, *flags, '/W4', '/WX', *extra, profile / f'tests/{name}.cpp', f'/Fe:{exe}', '/link', '/MACHINE:X86')
            subprocess.run([exe], cwd=tmp, env=env, timeout=15, check=True)

        if br:
            smoke('combat_abi_smoke', f'/I{profile / "native"}', profile / 'native/combat_abi.cpp')
            smoke('flow_widths', f'/I{SHARED / "common"}', f'/I{CORE / "hook"}', CORE / 'hook/prologue.cpp')
        else:
            # Compile the production functions, not independent test copies.
            code = (CORE / 'events/system.cpp').read_text('utf-8')

            def function(signature):
                start = code.rindex('\n' + signature + '(') + 1
                return code[start:code.index('\n}', start) + 2] + '\n'

            (tmp / 'dd1_effect_abi.inc').write_text(function('__declspec(naked) void EffectApplyAdapter')
                                                    + function('__declspec(naked) void EffectApplyForward'), encoding='utf-8')
            (tmp / 'effect_snapshot_body.inc').write_text(function('void __fastcall EffectApplyDetour'), encoding='utf-8')
            smoke('effect_abi_smoke', '/wd4100')
            smoke('effect_snapshot_smoke')
    if set(f for f in bundle.rglob('*') if f.is_file()) != {core, plugin, loader}:
        raise RuntimeError('Unexpected build products')
    return bundle


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=('win32', 'black-reliquary'))
    parser.add_argument('--out', type=Path, required=True, help='a new directory, never an installation')
    parser.add_argument('--test', action='store_true', help='run standalone Win32 fixtures before copying the result')
    args = parser.parse_args()
    if args.out.exists():
        parser.error('output already exists; choose a new directory')
    with tempfile.TemporaryDirectory(prefix='dd-port-') as temp:
        bundle = build(args.target, Path(temp), args.test)
        shutil.copytree(bundle, args.out)
    print('OK: matched proxy, core and SDK example. Nothing installed.')


if __name__ == '__main__':
    main()
