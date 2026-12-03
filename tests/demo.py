"""Produce a real reproducible demonstration using only owned temporary files."""
from pathlib import Path
import subprocess
import tempfile

from test_integration import HELPER, SHELL, quote

with tempfile.TemporaryDirectory(prefix="p100-demo-") as directory:
    scratch = Path(directory).resolve()
    script = scratch / "demo.script"
    script.write_text(
        f"{quote(HELPER)} emit 'hello systems' | /bin/cat > greeting.txt\n"
        "/bin/cat < greeting.txt\n"
        f"{quote(HELPER)} emit forbidden > greeting.txt\n"
        "/bin/cat < greeting.txt\n"
        "help\nexit 0\n"
    )
    print("$ p100sh --script <owned-scratch>/demo.script")
    print("# Pipeline, exclusive output, input redirection, no-clobber preservation, help")
    result = subprocess.run([str(SHELL), "--script", str(script)], cwd=scratch, capture_output=True, text=True, timeout=10)
    print(result.stdout, end="")
    if result.stderr:
        print("stderr:")
        print(result.stderr, end="")
    print(f"exit status: {result.returncode}")
    print(f"preserved output: {(scratch / 'greeting.txt').read_text().strip()}")
    if result.returncode != 0:
        raise SystemExit(result.returncode)
