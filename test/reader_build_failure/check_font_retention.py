"""Compile and execute the production cache admission boundaries."""
from pathlib import Path
import subprocess
import sys
import tempfile
repo = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'policy.cpp'
    cpp.write_text('#include "activities/reader/ReaderFontCachePolicy.h"\n#include <cassert>\nint main() {\nusing readerfontcache::retainFontCaches;\nassert(retainFontCaches(true,65536,32768,2097152,1048576));\nassert(!retainFontCaches(false,65536,32768,2097152,1048576));\nassert(!retainFontCaches(true,65535,32768,2097152,1048576));\nassert(!retainFontCaches(true,65536,32767,2097152,1048576));\nassert(!retainFontCaches(true,65536,32768,2097151,1048576));\nassert(!retainFontCaches(true,65536,32768,2097152,1048575));\n}\n')
    binary = Path(tmp) / 'policy'
    subprocess.run([sys.argv[1], '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I'+str(repo/'src'), str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print('Font retention policy boundaries passed')
