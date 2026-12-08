"""Exercise the actual launcher_setup_log function in an isolated native executable.

No ROM, renderer or game window required. CMake and a C++17 compiler are required.
Tests run in temporary folders, never against the player's logs.
"""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent


def main():
    source = (ROOT / 'full_runtime/launcher.cpp').read_text(encoding='utf-8')
    start = source.index('static void setup_log(bool console) {')
    end = source.index('\nbool launcher_restart(', start)
    harness = r'''
#include <filesystem>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace fs = std::filesystem;
fs::path launcher_data_dir() { return fs::current_path(); }
static std::string adopted_log;
bool launcher_managed() { const char* v = getenv("RECOMPLAUNCHER"); return v && std::string(v) == "1"; }
std::string launcher_utf8(const fs::path& p) { return p.string(); }
''' + source[start:end] + r'''
int main() {
    launcher_setup_log(false);
    fprintf(stderr, "CURRENT RUN\n");
}
'''
    with tempfile.TemporaryDirectory(prefix='hangtime-log-') as tmp:
        root = Path(tmp)
        (root / 'test.cpp').write_text(harness, encoding='utf-8')
        (root / 'CMakeLists.txt').write_text(
            'cmake_minimum_required(VERSION 3.20)\nproject(log_test LANGUAGES CXX)\n'
            'add_executable(log_test test.cpp)\n'
            'target_compile_features(log_test PRIVATE cxx_std_17)\n')
        subprocess.run(['cmake', '-S', str(root), '-B', str(root / 'build')], check=True)
        subprocess.run(['cmake', '--build', str(root / 'build'), '--config', 'Release'], check=True)
        exe = next((root / 'build').rglob('log_test.exe' if os.name == 'nt' else 'log_test'))
        work = root / 'logs'
        work.mkdir()
        log, prev = work / 'hangtime.log', work / 'hangtime.prev.log'

        def run():
            subprocess.run([str(exe)], cwd=work, stderr=subprocess.DEVNULL, check=True)

        run()
        assert log.read_text() == 'CURRENT RUN\n' and not prev.exists()
        log.write_text('CRASH EVIDENCE\n')
        run()
        assert prev.read_text() == 'CRASH EVIDENCE\n'
        log.write_text('SECOND RUN\n')
        run()
        assert prev.read_text() == 'SECOND RUN\n', 'must replace the older backup'
        prev.unlink()
        prev.mkdir()  # force rotation to fail without relying on user permissions
        log.write_text('KEEP ON FAILURE\n')
        run()
        assert log.read_text().startswith('KEEP ON FAILURE\n')
        assert 'appending this run' in log.read_text() and log.read_text().endswith('CURRENT RUN\n')
        before = log.read_bytes()
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, check=True)
        assert result.stderr.replace(b'\r\n', b'\n') == b'CURRENT RUN\n'
        assert log.read_bytes() == before, 'redirected stderr must leave player logs alone'
        # Started by RecompLauncher (RECOMPLAUNCHER=1): the log file even when stderr is captured.
        prev.rmdir()  # rotation works again
        managed = dict(os.environ, RECOMPLAUNCHER='1')
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, check=True, env=managed)
        assert result.stderr == b'', 'RecompLauncher run must not write to the captured stderr'
        assert log.read_text() == 'CURRENT RUN\n', 'RecompLauncher run must write hangtime.log'
        assert prev.read_bytes() == before, 'and keep the previous log'
    print('PASS: first start, rotation, backup replacement, failed rotation, redirected stderr, RecompLauncher run')


if __name__ == '__main__':
    main()
