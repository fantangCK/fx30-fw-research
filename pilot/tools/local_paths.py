"""Pilot private workspace. Importing creates nothing; results get exclusive runs."""
import argparse
from contextlib import contextmanager
from itertools import count
from pathlib import Path
import re
import stat
import tempfile

LOCAL_ROOT = Path(__file__).resolve().parents[1] / 'local'
CATEGORIES = ('firmware', 'analysis', 'modules', 'build', 'device', 'evidence',
              'logs', 'tools', 'archive', 'temp')
(FIRMWARE_DIR, ANALYSIS_DIR, MODULES_DIR, BUILD_DIR, DEVICE_DIR, EVIDENCE_DIR,
 LOGS_DIR, TOOLS_DIR, ARCHIVE_DIR, TEMP_DIR) = (LOCAL_ROOT / name for name in CATEGORIES)
MODULE_CATEGORIES = ('research', 'host', 'tests', 'fixtures', 'dependencies',
                     'results', 'packages', 'releases', 'lab')
BUILD_CATEGORIES = ('current', 'legacy', 'packages', 'dependencies', 'staging')


def component(value):
    if (not isinstance(value, str) or not re.fullmatch('[a-z][a-z0-9]*(?:_[a-z0-9]+)*', value)
            or re.fullmatch(r'con|prn|aux|nul|com[1-9]|lpt[1-9]|tmp\d*|test_(?:new|final\d*)', value)
            or re.search(r'(?:^|_)\d{8,}(?:_|$)|(?:^|_)[a-f0-9]{16,}$', value)):
        raise ValueError(f'Expected a descriptive lowercase snake_case name: {value!r}')
    suffix = value.rsplit('_', 1)[-1]
    if ('_' in value and re.fullmatch('[a-z0-9]{8}', suffix)
            and re.search('[0-9]', suffix) and re.search('[a-z]', suffix)
            and not re.fullmatch(r'[a-z]+[0-9]+', suffix)):
        raise ValueError(f'Random-looking name: {value!r}')
    return value


def is_link(path):
    try:
        info = path.lstat()
    except FileNotFoundError:
        return False
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, 'st_file_attributes', 0) &
                                              stat.FILE_ATTRIBUTE_REPARSE_POINT)


def checked(*parts, create=False):
    """Check every existing ancestor, including the root, before creating children."""
    if not parts or parts[0] not in CATEGORIES:
        raise ValueError('Expected a Pilot workspace category')
    names = [component(x) for x in parts]
    path = LOCAL_ROOT
    for name in [None, *names]:
        if name is not None:
            path /= name
        if is_link(path) or (path.exists() and not path.is_dir()):
            raise ValueError(f'Not an ordinary workspace directory: {path}')
        if create:
            path.mkdir(exist_ok=True)
            if is_link(path):
                raise ValueError(f'Workspace directory replaced: {path}')
    return path


def allocate_run(parent):
    """Atomically reserve a new run, never reuse a hole or a previous result."""
    parts = Path(parent).relative_to(LOCAL_ROOT).parts
    if len(parts) < 2:
        raise ValueError('Run needs a topic')
    parent = checked(*parts, create=True)
    last = max((int(m[1]) for p in parent.iterdir() if (m := re.fullmatch(r'run_(\d+)', p.name))), default=0)
    for i in count(last + 1):
        dest = parent / f'run_{i:03d}'
        try:
            dest.mkdir()
        except FileExistsError:
            continue
        return dest


def _model(model, version):
    version = str(version)
    if not re.fullmatch(r'\d+(?:\.\d+)?', version):
        raise ValueError('Expected firmware version such as 6.01')
    return component(model) + '_' + version.replace('.', '')


def firmware_dir(source, model, version):
    if source not in ('stock', 'device', 'manifests'):
        raise ValueError('Unknown firmware source')
    return checked('firmware', source, _model(model, version), create=True)


def analysis_dir(component, model, version):
    return checked('analysis', component, _model(model, version), create=True)


def module_dir(module, category):
    if category not in MODULE_CATEGORIES:
        raise ValueError('Unknown module category')
    return checked('modules', module, category, create=True)


def build_dir(category):
    if category not in BUILD_CATEGORIES:
        raise ValueError('Unknown build category')
    return checked('build', category, create=True)


def _device_run(category, module, version):
    if not re.fullmatch(r'v?\d+(?:[._]\d+)*', version):
        raise ValueError('Expected module version such as 0.5.7')
    version = 'v' + version.lstrip('v').replace('.', '_')
    return allocate_run(checked('device', category, module, version))


def backup_dir(module, version):
    return _device_run('backups', module, version)


def deployment_dir(module, version):
    return _device_run('deployment', module, version)


def log_dir(category):
    return checked('logs', category, create=True)


def experiment_dir(module, topic):
    return allocate_run(checked('modules', module, 'results', topic))


@contextmanager
def temporary_dir(module, purpose):
    prefix = component(purpose) + '_'
    parent = checked('temp', 'tests', module, create=True)
    with tempfile.TemporaryDirectory(dir=parent, prefix=prefix) as name:
        yield Path(name)


def archive_dir(category, module):
    return checked('archive', category, module, create=True)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('parts', nargs='+', help='category and snake_case components')
    group = cli.add_mutually_exclusive_group()
    group.add_argument('--mkdir', action='store_true')
    group.add_argument('--run', action='store_true', help='reserve a fresh run_NNN')
    args = cli.parse_args()
    try:
        path = checked(*args.parts, create=args.mkdir)
        print(allocate_run(path) if args.run else path)
    except (ValueError, OSError) as exc:
        cli.error(str(exc))


if __name__ == '__main__':
    main()
