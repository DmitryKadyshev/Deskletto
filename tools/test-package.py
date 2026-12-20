#!/usr/bin/env python3
"""Exercise the actual release images, integrity checks, and flash command."""

import argparse
import hashlib
import importlib.util
import gzip
from graphlib import TopologicalSorter
import json
import math
import os
import runpy
import re
import shlex
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parent.parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--character", choices=("TESS",), default="TESS")
CHARACTER = parser.parse_args().character
BUILD = ROOT / "firmware/build"
FIRMWARE = ROOT / "dist/deskletto-firmware.zip"


def run_check(bundle, *extra, env=None):
    return subprocess.run(
        [sys.executable, str(bundle / "flash-device.py"), "--bundle", str(bundle), *extra],
        capture_output=True, text=True, env=env,
    )


def check_size_margin():
    """The app partition must keep 2% free: the packager refuses a firmware that leaves less."""
    spec = importlib.util.spec_from_file_location("package_firmware", ROOT / "tools/package-firmware.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    partition = module.app_partition_size(CHARACTER)
    assert partition == 0x300000
    limit = partition - math.ceil(partition * module.MIN_APP_FREE)
    assert module.check_app_margin(limit, partition) == partition - limit
    try:
        module.check_app_margin(limit + 1, partition)
    except ValueError as error:
        assert "at least 2% must stay free" in str(error)
    else:
        raise AssertionError("a firmware leaving under 2% of the app partition free was accepted")



def check_network_memory_profile():
    # Check the generated build, not defaults that an existing sdkconfig can ignore.
    config = dict(re.findall(r'^#define (CONFIG_\w+) (\d+)$',
                            (BUILD / 'config/sdkconfig.h').read_text(), re.M))
    expected = {
        'CONFIG_LWIP_TCP_MSS': 1440, 'CONFIG_LWIP_TCP_WND_DEFAULT': 5760,
        'CONFIG_LWIP_TCP_SND_BUF_DEFAULT': 8640, 'CONFIG_LWIP_TCP_OVERSIZE_MSS': 1, 'CONFIG_LWIP_TCP_RECVMBOX_SIZE': 12,
        'CONFIG_LWIP_TCP_QUEUE_OOSEQ': 1, 'CONFIG_LWIP_TCP_SACK_OUT': 1, 'CONFIG_LWIP_TCP_OOSEQ_MAX_PBUFS': 4,
        'CONFIG_LWIP_L2_TO_L3_COPY': 1, 'CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM': 4,
        'CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM': 4, 'CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER': 1,
        'CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER_NUM': 4,
    }
    for key, value in expected.items():
        assert config.get(key) == str(value), f'{CHARACTER}: unexpected generated {key}'
    for direction in ('RX', 'TX'):
        key = f'CONFIG_ESP_WIFI_AMPDU_{direction}_ENABLED'
        assert key not in config, f'{CHARACTER}: unexpected Wi-Fi aggregation'
    assert 'CONFIG_BT_ENABLED' not in config
    assert not any(key.startswith('CONFIG_ESP_WS_CLIENT_') for key in config)



def check_compiler_inputs():
    module = runpy.run_path(str(ROOT / 'tools/package-firmware.py'))
    cache = (BUILD / 'CMakeCache.txt').read_text()
    ninja = re.search(r'^CMAKE_MAKE_PROGRAM:FILEPATH=(.+)$', cache, re.M).group(1)
    cc = shutil.which('cc')
    cxx = shutil.which('c++')
    assert cc and cxx, 'C and C++ compilers are required for the Ninja dependency fixture'
    with tempfile.TemporaryDirectory(prefix='kubik-ninja-deps-') as temporary:
        build = Path(temporary)
        source = build / 'src'
        include = build / 'include'
        source.mkdir()
        include.mkdir()
        (include / 'shared header.h').write_text('static inline int shared_value(void) { return 41; }\n')
        (include / 'excluded header.h').write_text('static inline int excluded_value(void) { return 7; }\n')
        (source / 'selected.c').write_text('#include "shared header.h"\nint c_value(void) { return shared_value(); }\n')
        (source / 'selected.cpp').write_text('#include "shared header.h"\nint cpp_value() { return shared_value(); }\n')
        (source / 'excluded.c').write_text('#include "excluded header.h"\nint excluded(void) { return excluded_value(); }\n')
        (build / 'CMakeCache.txt').write_text(f'CMAKE_MAKE_PROGRAM:FILEPATH={ninja}\n')
        # This fixture has no system headers. An explicit empty sysroot avoids
        # Apple Clang adding the installed SDKSettings.json to its depfile.
        fixture_flags = f'-nostdinc -isysroot {shlex.quote(str(build))}'
        (build / 'build.ninja').write_text(
            'rule cc\n'
            f'  command = {shlex.quote(cc)} {fixture_flags} -MMD -MF $out.d -MT $out -I include -c $in -o $out\n'
            '  depfile = $out.d\n'
            '  deps = gcc\n'
            'rule cxx\n'
            f'  command = {shlex.quote(cxx)} {fixture_flags} -nostdinc++ -MMD -MF $out.d -MT $out -I include -c $in -o $out\n'
            '  depfile = $out.d\n'
            '  deps = gcc\n'
            'build selected-c.o: cc src/selected.c\n'
            'build selected-cpp.o: cxx src/selected.cpp\n'
            'build excluded.o: cc src/excluded.c\n'
        )
        subprocess.run([ninja, '-C', str(build), 'selected-c.o', 'selected-cpp.o', 'excluded.o'], check=True,
                       capture_output=True, text=True)
        selected_relative = [
            {'directory': str(build), 'file': str((source / 'selected.c').resolve()), 'output': 'selected-c.o'},
            {'directory': str(build), 'file': str((source / 'selected.cpp').resolve()), 'output': 'selected-cpp.o'},
        ]
        selected = [dict(entry) for entry in selected_relative]
        selected[1]['output'] = str((build / selected[1]['output']).resolve())
        expected = {
            (source / 'selected.c').resolve(),
            (source / 'selected.cpp').resolve(),
            (include / 'shared header.h').resolve(),
        }
        relative_actual = module['compiler_inputs'](build, selected_relative)
        mixed_actual = module['compiler_inputs'](build, selected)
        assert relative_actual == mixed_actual == expected, (relative_actual, mixed_actual, expected)
        assert (source / 'excluded.c').resolve() not in mixed_actual
        assert (include / 'excluded header.h').resolve() not in mixed_actual

        duplicate_alias = [dict(selected_relative[0]), dict(selected_relative[1])]
        duplicate_alias[1]['output'] = str((build / duplicate_alias[0]['output']).resolve())
        for invalid, label in (
            (duplicate_alias, 'absolute and relative aliases for one Ninja target were accepted'),
            ([dict(selected_relative[0], output=str(build.parent / 'outside.o'))],
             'an output outside the build directory was accepted'),
        ):
            try:
                module['compiler_inputs'](build, invalid)
            except ValueError:
                pass
            else:
                raise AssertionError(label)

        deps_log = build / '.ninja_deps'
        assert deps_log.is_file() and deps_log.stat().st_size > 0
        record = subprocess.run([ninja, '-C', str(build), '-t', 'deps', selected[0]['output']],
                                check=True, capture_output=True, text=True).stdout
        deps_mtime = re.search(r'deps mtime (\d+) \(VALID\)', record)
        assert deps_mtime, record
        output = build / selected[0]['output']
        output_stat = output.stat()
        try:
            stale_mtime = max(output_stat.st_mtime_ns, int(deps_mtime[1])) + 1_000_000_000
            os.utime(output, ns=(output_stat.st_atime_ns, stale_mtime))
            try:
                module['compiler_inputs'](build, selected)
            except ValueError:
                pass
            else:
                raise AssertionError('stale Ninja compiler dependencies were accepted')
        finally:
            os.utime(output, ns=(output_stat.st_atime_ns, output_stat.st_mtime_ns))

        deps_log.unlink()

        def rejects_invalid_log(message):
            try:
                module['compiler_inputs'](build, selected)
            except (OSError, ValueError, subprocess.CalledProcessError):
                return
            raise AssertionError(message)

        rejects_invalid_log('missing .ninja_deps was accepted')
        deps_log.write_bytes(b'not a Ninja dependency log')
        rejects_invalid_log('corrupt .ninja_deps was accepted')

        fake_ninja = build / 'failing-ninja'
        fake_ninja.write_text(
            '#!/usr/bin/env python3\n'
            'import sys\n'
            "sys.stderr.write('DIAGNOSTIC_START' + 'x' * 3000 + 'DIAGNOSTIC_END')\n"
            'sys.exit(2)\n'
        )
        fake_ninja.chmod(0o755)
        (build / 'CMakeCache.txt').write_text(f'CMAKE_MAKE_PROGRAM:FILEPATH={fake_ninja}\n')
        try:
            module['compiler_inputs'](build, selected)
        except ValueError as error:
            assert 'DIAGNOSTIC_START' in str(error)
            assert 'DIAGNOSTIC_END' not in str(error)
            assert len(str(error)) < 1400, 'Ninja failure diagnostics were not bounded'
        else:
            raise AssertionError('a failed Ninja dependency query was accepted')

    with tempfile.TemporaryDirectory(prefix='kubik-compile-commands-') as temporary:
        build = Path(temporary)
        description_path = BUILD / 'project_description.json'
        commands_path = BUILD / 'compile_commands.json'
        shutil.copyfile(description_path, build / description_path.name)
        commands = json.loads(commands_path.read_text())
        missing_source = (ROOT / 'firmware/main/main.c').resolve()
        assert any((Path(entry['directory']) / entry['file']).resolve() == missing_source for entry in commands)
        (build / commands_path.name).write_text(json.dumps([
            entry for entry in commands
            if (Path(entry['directory']) / entry['file']).resolve() != missing_source
        ]))
        try:
            module['build_inputs'](build)
        except ValueError as error:
            assert 'Missing firmware compile commands' in str(error), str(error)
        else:
            raise AssertionError('missing compile command for an owned source was accepted')
    print('package freshness: mixed relative/absolute Ninja outputs normalized; duplicate aliases, outside '
          'outputs, stale/missing/corrupt records, failed-query diagnostics and incomplete compile databases checked')


def check_freshness():
    module = runpy.run_path(str(ROOT / 'tools/package-firmware.py'))
    inputs = module['build_inputs'](BUILD)
    selected_sources = (
        ROOT / 'firmware/main/voice_local.c',
        ROOT / 'firmware/main/voice_capture.inc',
        ROOT / 'firmware/main/main.c',
        ROOT / 'firmware/main/standalone_mcp.c',
        ROOT / 'firmware/components/mcp/mcp_rpc.c',
        ROOT / 'firmware/components/mcp/CMakeLists.txt',
        ROOT / 'firmware/components/board/board.c',
        ROOT / 'firmware/components/character/face_mascot.c',
        ROOT / 'firmware/components/identity/profile.c',
        ROOT / 'firmware/components/character/character_frame.c',
        ROOT / 'firmware/components/storage/phrase_store.inc',
        ROOT / 'web/dashboard.js',
        ROOT / 'resources/locales/en.inc', ROOT / 'resources/locales/ru.inc',
        ROOT / 'firmware/main/link_usb.c',
    )
    removed = {'link.c', 'link_ws.c', 'link_tls.c', 'link_pin.c', 'link_discover.c', 'muse_backend.c'}
    assert not removed & {path.name for path in inputs}
    assert all(path in inputs for path in selected_sources), [path for path in selected_sources if path not in inputs]
    module['check_build_freshness'](BUILD)

    checks = [(ROOT / 'firmware/main' / name, False) for name in ('wake_model.cc', 'wake_probability.h')]
    checks.extend((path, True) for path in selected_sources)
    with tempfile.TemporaryDirectory(prefix='kubik-freshness-') as temporary:
        directory = Path(temporary)
        image = directory / 'deskletto.bin'
        baseline = directory / 'baseline.c'
        image.write_bytes(b'build image')
        baseline.write_bytes(b'baseline source')
        image_mtime = image.stat().st_mtime_ns
        baseline_stat = baseline.stat()
        os.utime(baseline, ns=(baseline_stat.st_atime_ns, image_mtime))

        for index, (path, stale) in enumerate(checks):
            candidate = directory / f'candidate-{index}.c'
            candidate.write_bytes(b'candidate source')
            candidate_stat = candidate.stat()
            os.utime(candidate, ns=(candidate_stat.st_atime_ns, image_mtime + 1_000_000_000))
            selected = path in inputs
            assert selected == stale, f'incorrect selected/excluded dependency for {CHARACTER}: {path}'
            fixture_inputs = {baseline, candidate} if selected else {baseline}
            try:
                module['check_input_freshness'](fixture_inputs, image)
            except ValueError as error:
                assert stale and 'sources changed after the build' in str(error), str(error)
            else:
                assert not stale, f'stale selected source accepted: {path}'

            os.utime(candidate, ns=(candidate_stat.st_atime_ns, image_mtime))
            module['check_input_freshness'](fixture_inputs, image)
    print('package freshness: real Ninja-selected inputs checked; temporary selected/excluded mtime fixtures reject only newer selected inputs')

def check_bridge_selection():
    spec = importlib.util.spec_from_file_location("flash_device", ROOT / "tools/flash-device.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    target = "/dev/cu.usbmodem101"
    command = f"node tools/usb-bridge/bridge.mjs --port {target} --server ws://localhost:18999"
    assert module.bridge_uses_port(command, target)
    assert not module.bridge_uses_port(command, "/dev/kubik-mock")
    assert not module.bridge_uses_port(command.replace(target, "/dev/cu.usbmodem102"), target)
    assert not module.bridge_uses_port(f"python script.py '{command}'", target)
    assert not module.bridge_uses_port("node --eval tools/usb-bridge/bridge.mjs --port " + target, target)
    assert not module.bridge_uses_port("node other.mjs 'unterminated", target)
    assert not module.bridge_uses_port("node other.mjs --port " + target, target)


def check_web_assets():
    compress = runpy.run_path(str(ROOT / 'tools/assets/compress-web.py'))['compress']
    image = (BUILD / 'deskletto.bin').read_bytes()
    for name in ('portal.html', 'portal.css', 'portal_tess.js'):
        source = (ROOT / 'web' / name).read_bytes()
        packed = (BUILD / 'esp-idf/network' / (name + '.gz')).read_bytes()
        assert gzip.decompress(packed) == source
        assert packed == compress(source) and packed[4:8] == bytes(4)
        assert image.count(packed) == 1 and source not in image
    print('web assets: exact reproducible gzip, one embedded copy, no plain duplicate')


def check_build_choice():
    project = (ROOT / 'firmware/CMakeLists.txt').read_text()
    component = (ROOT / 'firmware/main/CMakeLists.txt').read_text()
    choice = project[:project.index('include($ENV')]
    choice += component[:component.index('idf_component_register(')]
    with tempfile.TemporaryDirectory(prefix='kubik-choice-') as tmp:
        directory = Path(tmp)
        script = directory / 'choice.cmake'
        script.write_text(choice)

        def configure(*args):
            return subprocess.run(['cmake', *args, '-P', str(script)], cwd=directory,
                                  text=True, capture_output=True)

        for invalid in ('PLUSH', 'BOTH'):
            result = configure(f'-DKUBIK_CHARACTER={invalid}')
            assert result.returncode and 'only TESS' in result.stderr
        marker = directory / 'character.txt'
        assert not marker.exists()
        assert configure().returncode == 0
        assert configure('-DKUBIK_CHARACTER=TESS').returncode == 0
        assert marker.read_text().strip() == 'TESS'
        marker.write_text('PLUSH\n')
        assert 'separate build directory' in configure().stderr
        assert marker.read_text().strip() == 'PLUSH'


def check_voice_workspace(symbols):
    commands = json.loads((BUILD / 'compile_commands.json').read_text())
    parsers = [entry for entry in commands if Path(entry['file']).name == 'cJSON.c']
    assert len(parsers) == 1 and '-DCJSON_NESTING_LIMIT=16' in shlex.split(parsers[0]['command'])
    removed = {'app_voice.c', 'app_wake.c', 'auto_voice.c', 'link_mic.c', 'wake_model.cc'}
    for entry in commands:
        assert Path(entry['file']).name not in removed, entry['file']
        assert '-Dmalloc=kubik_wake_fft_alloc' not in entry['command']
        assert not any(lib in entry['file'] for lib in ('esp-tflite-micro', 'espressif__esp-sr/'))
    assert {'voice_key', 'voice_recording', 'voice_busy', 'voice_tick', 'audio_mic_gate'} <= symbols
    obsolete = {'kubik_wake_fft_alloc', 'app_wake_init', 'app_wake_listening', 'assets_init',
                'vad_create_with_param', 'app_voice_start_capture', 'assets_data',
                'audio_mic_set_duplex', 's_live_blocks', 'audio_mic_start_epoch'}
    assert not obsolete & symbols, obsolete & symbols


def check_component_symbols(nm):
    # Exercise actual archive references as well as the include graph in test-import.py.
    owners, references = {}, {}
    components = (ROOT / 'firmware/components').glob('*/CMakeLists.txt')
    for name in ['main', *(p.parent.name for p in components)]:
        archive = BUILD / 'esp-idf' / name / f'lib{name}.a'
        report = subprocess.check_output([nm, '-g', '--format=posix', str(archive)], text=True)
        references[name] = set()
        for row in report.splitlines():
            fields = row.split()
            if len(fields) < 2:
                continue
            symbol, kind = fields[:2]
            if kind == 'U':
                references[name].add(symbol)
            elif kind in {'T', 'D', 'B', 'R'}:
                owners[symbol] = name
    graph = {name: {owners[s] for s in refs if s in owners} - {name} for name, refs in references.items()}
    assert graph['main'] >= {'character', 'mcp', 'voice', 'storage', 'board'}, graph
    assert all('main' not in edges for edges in graph.values()), graph
    assert len(list(TopologicalSorter(graph).static_order())) == len(graph)


def check_character_symbols():
    cache = (BUILD / 'CMakeCache.txt').read_text()
    nm = re.search(r'^CMAKE_NM:FILEPATH=(.+)$', cache, re.M).group(1)
    check_component_symbols(nm)
    symbols = {line.split()[0] for line in subprocess.check_output(
        [nm, '--defined-only', '--format=posix', str(BUILD / 'deskletto.elf')], text=True).splitlines() if line.strip()}
    assert {'standalone_mcp_tick', 'mcp_rpc_process', 'app_usb_config', 'agent_command', 'agent_input'} <= symbols
    image = (BUILD / 'deskletto.bin').read_bytes()
    assert b'/probe/audio/' not in image and b'local-probe' not in image
    assert b'sd-fixture-5s' not in image
    assert not any(name.startswith(('link_ws_', 'esp_websocket_client_', 'muse_backend_', 'devkey_'))
                   or name == 'link_init' for name in symbols)
    # Native HTTPS TTS needs a full RX record even after the playback ring grows.
    assert {'tls_calloc', 'tls_free', 'tls_mem_speech', 'audio_tts_begin'} <= symbols
    check_voice_workspace(symbols)
    tess = {'tess_draw', 'tess_update', 'tess_sound_mix', 'tess_reset', 'character_frame', 'character_react', 'default_profile'}
    plush = {'face_plush_draw', 'body_update', 'assets_pcm', 'assets_sprites', 'sprite_init', 'scene_glass_begin'}
    required, absent = tess, plush
    assert required <= symbols, required - symbols
    assert not absent & symbols, absent & symbols
    print(f'{CHARACTER}: only the selected character renderer, motion and sound are linked')


def check_manifest_character(path, manifest):
    manifest_path = path / 'manifest.json'
    manifest_path.write_text(json.dumps(dict(manifest, name="Other")))
    result = run_check(path, "--check")
    assert result.returncode and "product name" in result.stderr
    for value in (None, '', 'Both', 'tess', 'Plush'):
        invalid = dict(manifest)
        if value is None: invalid.pop('character')
        else: invalid['character'] = value
        manifest_path.write_text(json.dumps(invalid))
        result = run_check(path, '--check')
        assert result.returncode != 0 and 'character' in result.stderr
    manifest_path.write_text(json.dumps(manifest))


def check_flash_inventory(path, manifest):
    expected = [(0, "bootloader.bin", "bootloader/bootloader.bin"),
                (0x8000, "partition-table.bin", "partition_table/partition-table.bin"),
                (0x20000, "deskletto.bin", "deskletto.bin")]
    parts = manifest["parts"]
    assert len(parts) == len(expected)
    assert {item.name for item in path.rglob("*.bin")} == {name for _, name, _ in expected}
    assert not list(path.rglob("*.tflite"))
    for part, (offset, name, source) in zip(parts, expected):
        data = (BUILD / source).read_bytes()
        assert (path / name).read_bytes() == data
        assert part == dict(offset=offset, file=name, size=len(data), sha256=hashlib.sha256(data).hexdigest())
    meta = path / "manifest.json"
    app = parts[-1]
    for invalid in [parts[:-1], parts + [dict(app, offset=0x320000)], [*parts[:2], parts[0]],
                    [*parts[:2], dict(app, offset=0x9000)], [*parts[:2], dict(app, offset=0x320000)]]:
        meta.write_text(json.dumps(dict(manifest, parts=invalid)))
        assert run_check(path, "--check").returncode != 0
    table = path / "partition-table.bin"
    original = table.read_bytes()
    oversized = original.ljust(0x1001, b"x")
    table.write_bytes(oversized)
    bad = dict(parts[1], size=len(oversized), sha256=hashlib.sha256(oversized).hexdigest())
    meta.write_text(json.dumps(dict(manifest, parts=[parts[0], bad, app])))
    result = run_check(path, "--check")
    assert result.returncode and "outside its partition" in result.stderr
    table.write_bytes(original)
    meta.write_text(json.dumps(manifest))


def main():
    check_network_memory_profile()
    check_size_margin()
    check_bridge_selection()
    check_web_assets()
    check_character_symbols()
    check_compiler_inputs()
    check_freshness()
    check_build_choice()
    subprocess.run([sys.executable, str(ROOT / "tools/package-firmware.py"), "--character", CHARACTER], check=True)
    with tempfile.TemporaryDirectory(prefix="kubik-bundle-test-") as temporary:
        path = Path(temporary)
        with zipfile.ZipFile(FIRMWARE) as release:
            release.extractall(path)
        manifest = json.loads((path / "manifest.json").read_text())
        assert manifest["name"] == "Deskletto"
        assert manifest["character"] == CHARACTER.title()
        check_manifest_character(path, manifest)
        check_flash_inventory(path, manifest)
        assert (path / "licenses/OFL-PT-Sans.txt").is_file()
        assert run_check(path, "--check").returncode == 0

        module = path / "esptool"
        module.mkdir()
        (module / "__init__.py").write_text("")
        (module / "__main__.py").write_text(
            "import json,os,sys\n"
            "open(os.environ['KUBIK_FLASH_ARGS'],'w').write(json.dumps(sys.argv[1:]))\n"
        )
        args_file = path / "flash-args.json"
        env = {**os.environ, "PYTHONPATH": str(path), "KUBIK_FLASH_ARGS": str(args_file)}
        flashed = run_check(path, "--port", "/dev/kubik-mock", env=env)
        assert flashed.returncode == 0, (flashed.stdout, flashed.stderr)
        assert "Запись завершена" in flashed.stdout and "PWR" in flashed.stdout
        args = json.loads(args_file.read_text())
        assert args[:args.index("write_flash")].count("/dev/kubik-mock") == 1
        for part in manifest["parts"]:
            expected = [hex(part["offset"]), str(path.resolve() / part["file"])]
            assert expected in [args[i:i + 2] for i in range(len(args) - 1)]

        (module / "__main__.py").write_text(
            "import sys\n"
            "print('Download mode detected; no sync reply', file=sys.stderr)\n"
            "raise SystemExit(2)\n"
        )
        no_sync = run_check(path, "--port", "/dev/kubik-mock", env=env)
        assert no_sync.returncode == 1
        assert "отключите USB-C" in no_sync.stderr and "PWR" in no_sync.stderr
        assert "Command '['" not in no_sync.stderr

        image = path / manifest["parts"][2]["file"]
        data = bytearray(image.read_bytes())
        data[-1] ^= 1
        image.write_bytes(data)
        failed = run_check(path, "--check")
        assert failed.returncode != 0 and "integrity check" in failed.stderr
        assert run_check(path, "--port", "/dev/kubik-mock", env=env).returncode != 0
    print("release: 2% app partition margin enforced, real images verified, mock flash layout exact, tampering rejected before write")


if __name__ == "__main__":
    main()
