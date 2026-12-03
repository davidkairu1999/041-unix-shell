"""Real process tests; every path and signalled process belongs to this test run."""
from __future__ import annotations

import os
from pathlib import Path
import pty
import resource
import select
import signal
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
SHELL = Path(os.environ.get("SHELL_BIN", ROOT / "build/p100sh")).resolve()
HELPER = Path(os.environ.get("HELPER_BIN", ROOT / "build/test_helper")).resolve()


def quote(value: str | Path) -> str:
    return '"' + str(value).replace("\\", "\\\\").replace('"', '\\"') + '"'


def limit_fds() -> None:
    resource.setrlimit(resource.RLIMIT_NOFILE, (32, 32))


def read_until(fd: int, expected: bytes, timeout: float = 5) -> bytes:
    deadline = time.monotonic() + timeout
    data = b""
    while expected not in data:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([fd], [], [], remaining)[0]:
            raise AssertionError(f"Timed out waiting for {expected!r}; received {data!r}")
        chunk = os.read(fd, 4096)
        if not chunk:
            raise AssertionError(f"EOF waiting for {expected!r}; received {data!r}")
        data += chunk
        if len(data) > 65536:
            raise AssertionError("Unexpected excessive child output")
    return data


class ShellIntegration(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="p100-shell-")
        self.addCleanup(self.temp.cleanup)
        self.scratch = Path(self.temp.name).resolve()
        self.helper = quote(HELPER)

    def run_script(self, source: str | bytes, **kwargs: object) -> subprocess.CompletedProcess[str]:
        script = self.scratch / "input.script"
        script.write_bytes(source.encode() if isinstance(source, str) else source)
        return subprocess.run(
            [str(SHELL), "--script", str(script)], cwd=self.scratch,
            capture_output=True, text=True, timeout=10, **kwargs,
        )

    def test_empty_script_eof(self) -> None:
        result = self.run_script("")
        self.assertEqual((result.returncode, result.stdout, result.stderr), (0, "", ""))

    def test_final_line_without_newline(self) -> None:
        result = self.run_script(f"{self.helper} emit final")
        self.assertEqual((result.returncode, result.stdout), (0, "final\n"))

    def test_quoted_arguments_and_literal_expansion_characters(self) -> None:
        result = self.run_script(f"{self.helper} args '' \"\" 'a b' a\\ b pre'fix' '$HOME' '`x`' '*'\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "[]\n[]\n[a b]\n[a b]\n[prefix]\n[$HOME]\n[`x`]\n[*]\n")

    def test_cd_pwd_parent_state(self) -> None:
        (self.scratch / "child").mkdir()
        result = self.run_script("pwd\ncd child\npwd\ncd ..\npwd\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.splitlines(), [str(self.scratch), str(self.scratch / "child"), str(self.scratch)])

    def test_failed_cd_preserves_directory(self) -> None:
        result = self.run_script("cd missing\npwd\n")
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout, f"{self.scratch}\n")
        self.assertTrue(result.stderr)

    def test_builtin_argument_validation(self) -> None:
        for command in ["cd", "cd one two", "pwd extra", "help extra", "exit -1", "exit 256", "exit x", "exit 1 2"]:
            with self.subTest(command=command):
                result = self.run_script(command + "\n")
                self.assertNotEqual(result.returncode, 0)
                self.assertTrue(result.stderr)

    def test_help(self) -> None:
        result = self.run_script("help\n")
        self.assertEqual(result.returncode, 0)
        for builtin in ["cd", "pwd", "exit", "help"]:
            self.assertIn(builtin, result.stdout)

    def test_exit_stops_input(self) -> None:
        result = self.run_script(f"exit 7\n{self.helper} emit forbidden\n")
        self.assertEqual((result.returncode, result.stdout), (7, ""))

    def test_exit_and_eof_preserve_last_status(self) -> None:
        for tail in ["", "exit\n"]:
            with self.subTest(tail=tail):
                result = self.run_script(f"{self.helper} exit 23\n" + tail)
                self.assertEqual(result.returncode, 23)

    def test_missing_executable(self) -> None:
        result = self.run_script("p100_owned_nonexistent_command_041\n")
        self.assertEqual(result.returncode, 127)
        self.assertTrue(result.stderr)

    def test_nonexecutable_fixture(self) -> None:
        fixture = self.scratch / "not-executable"
        fixture.write_text("owned synthetic file\n")
        fixture.chmod(0o600)
        result = self.run_script(quote(fixture) + "\n")
        self.assertEqual(result.returncode, 126)

    def test_child_signal_status(self) -> None:
        result = self.run_script(f"{self.helper} signal\n")
        self.assertEqual(result.returncode, 128 + signal.SIGTERM)

    def test_two_stage_pipeline(self) -> None:
        result = self.run_script(f"{self.helper} emit pipeline | /bin/cat\n")
        self.assertEqual((result.returncode, result.stdout), (0, "pipeline\n"))

    def test_maximum_pipeline(self) -> None:
        result = self.run_script(f"{self.helper} emit eight" + " | /bin/cat" * 7 + "\n")
        self.assertEqual((result.returncode, result.stdout), (0, "eight\n"))

    def test_pipe_capacity_output(self) -> None:
        result = self.run_script(f"{self.helper} flood | /bin/cat | /bin/cat\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "x" * 131072)

    def test_pipeline_uses_final_status(self) -> None:
        result = self.run_script(f"{self.helper} exit 8 | {self.helper} exit 3\n")
        self.assertEqual(result.returncode, 3)

    def test_missing_pipeline_stage_does_not_hang(self) -> None:
        for source, expected in [
            ("p100_owned_nonexistent_command_041 | /bin/cat", 0),
            (f"{self.helper} flood | p100_owned_nonexistent_command_041 | /bin/cat", 0),
            (f"{self.helper} flood | p100_owned_nonexistent_command_041", 127),
        ]:
            with self.subTest(source=source):
                result = self.run_script(source + "\n")
                self.assertEqual(result.returncode, expected, result.stderr)

    def test_builtin_pipeline_isolated_from_parent(self) -> None:
        (self.scratch / "child").mkdir()
        result = self.run_script("cd child | /bin/cat\npwd\n")
        self.assertEqual((result.returncode, result.stdout), (0, f"{self.scratch}\n"))

    def test_missing_input_pipeline_does_not_hang(self) -> None:
        result = self.run_script("/bin/cat < missing | /bin/cat\n")
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stderr)

    def test_input_and_exclusive_output(self) -> None:
        (self.scratch / "source file").write_text("synthetic contents\n")
        result = self.run_script('/bin/cat < "source file" > "target file"\n')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.scratch / "target file").read_bytes(), (self.scratch / "source file").read_bytes())

    def test_existing_output_is_preserved(self) -> None:
        target = self.scratch / "target"
        target.write_text("original\n")
        result = self.run_script(f"{self.helper} emit changed > target\n")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(target.read_text(), "original\n")

    def test_symlink_output_is_preserved(self) -> None:
        target = self.scratch / "target"
        target.write_text("original\n")
        link = self.scratch / "link"
        link.symlink_to(target)
        result = self.run_script(f"{self.helper} emit changed > link\n")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(target.read_text(), "original\n")
        self.assertTrue(link.is_symlink())

    def test_dangling_symlink_output_is_preserved(self) -> None:
        link = self.scratch / "link"
        link.symlink_to(self.scratch / "absent")
        result = self.run_script(f"{self.helper} emit changed > link\n")
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse((self.scratch / "absent").exists())
        self.assertTrue(link.is_symlink())

    def test_builtin_redirection_restores_stdout(self) -> None:
        result = self.run_script("pwd > saved\npwd\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, f"{self.scratch}\n")
        self.assertEqual((self.scratch / "saved").read_text(), f"{self.scratch}\n")

    def test_failed_redirection_restores_descriptors(self) -> None:
        result = self.run_script("pwd > missing/target\npwd\n")
        self.assertEqual((result.returncode, result.stdout), (0, f"{self.scratch}\n"))
        self.assertTrue(result.stderr)

    def test_syntax_errors_recover(self) -> None:
        for invalid in ["'broken", "pwd |", "pwd >", "pwd >> target", "pwd &", "pwd ; pwd", "pwd $HOME", "pwd `pwd`"]:
            with self.subTest(invalid=invalid):
                result = self.run_script(invalid + f"\n{self.helper} emit recovered\n")
                self.assertEqual((result.returncode, result.stdout), (0, "recovered\n"))
                self.assertTrue(result.stderr)

    def test_oversized_line_drains_before_recovery(self) -> None:
        result = self.run_script("a" * 8192 + f"\n{self.helper} emit recovered\n")
        self.assertEqual((result.returncode, result.stdout), (0, "recovered\n"))
        self.assertTrue(result.stderr)

    def test_embedded_nul_rejects_entire_line(self) -> None:
        result = self.run_script(f"{self.helper} emit forbidden".encode() + b"\x00ignored\n" + f"{self.helper} emit recovered\n".encode())
        self.assertEqual((result.returncode, result.stdout), (0, "recovered\n"))
        self.assertTrue(result.stderr)

    def test_repeated_pipelines_under_descriptor_limit(self) -> None:
        source = (f"{self.helper} emit x | /bin/cat\n" * 100) + f"{self.helper} fds\n"
        result = self.run_script(source, preexec_fn=limit_fds)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "x\n" * 100 + "clean\n")

    def test_child_has_no_script_or_pipe_descriptors(self) -> None:
        result = self.run_script(f"{self.helper} fds\n{self.helper} fds | /bin/cat\n")
        self.assertEqual((result.returncode, result.stdout), (0, "clean\nclean\n"))

    def test_command_mode(self) -> None:
        result = subprocess.run([str(SHELL), "-c", f"{self.helper} emit command"], cwd=self.scratch, capture_output=True, text=True, timeout=5)
        self.assertEqual((result.returncode, result.stdout), (0, "command\n"))

    def test_stdin_mode_has_no_prompt(self) -> None:
        result = subprocess.run([str(SHELL)], input=f"{self.helper} emit stdin\n", cwd=self.scratch, capture_output=True, text=True, timeout=5)
        self.assertEqual((result.returncode, result.stdout), (0, "stdin\n"))

    def test_invalid_cli_and_missing_script(self) -> None:
        for args in [["--unknown"], ["--script"], ["--script", str(self.scratch / "absent")]]:
            with self.subTest(args=args):
                result = subprocess.run([str(SHELL), *args], cwd=self.scratch, capture_output=True, text=True, timeout=5)
                self.assertNotEqual(result.returncode, 0)
                self.assertTrue(result.stderr)

    def test_interrupt_owned_foreground_child_and_continue(self) -> None:
        script = self.scratch / "signal.script"
        script.write_text(f"{self.helper} wait\n{self.helper} emit recovered\n")
        process = subprocess.Popen([str(SHELL), "--script", str(script)], cwd=self.scratch, stdout=subprocess.PIPE, stderr=subprocess.PIPE, start_new_session=True)
        try:
            assert process.stdout is not None
            read_until(process.stdout.fileno(), b"READY\n")
            os.killpg(process.pid, signal.SIGINT)
            stdout, stderr = process.communicate(timeout=5)
            self.assertEqual(process.returncode, 0, stderr)
            self.assertEqual(stdout, b"recovered\n")
        finally:
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGKILL)
            process.communicate(timeout=5)

    def test_interactive_prompt_and_idle_interrupt(self) -> None:
        master, slave = pty.openpty()
        process = subprocess.Popen([str(SHELL)], cwd=self.scratch, stdin=slave, stdout=slave, stderr=slave, start_new_session=True)
        os.close(slave)
        try:
            read_until(master, b"> ")
            os.killpg(process.pid, signal.SIGINT)
            read_until(master, b"> ")
            os.write(master, b"exit 0\n")
            self.assertEqual(process.wait(timeout=5), 0)
        finally:
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGKILL)
            process.wait(timeout=5)
            os.close(master)

    def test_parent_only_interrupt_relays_to_owned_child(self) -> None:
        script = self.scratch / "relay.script"
        script.write_text(f"{self.helper} wait\n{self.helper} emit relayed\n")
        process = subprocess.Popen([str(SHELL), "--script", str(script)], cwd=self.scratch, stdout=subprocess.PIPE, stderr=subprocess.PIPE, start_new_session=True)
        try:
            assert process.stdout is not None
            read_until(process.stdout.fileno(), b"READY\n")
            os.kill(process.pid, signal.SIGINT)
            stdout, stderr = process.communicate(timeout=5)
            self.assertEqual(process.returncode, 0, stderr)
            self.assertEqual(stdout, b"relayed\n")
        finally:
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGKILL)
            process.communicate(timeout=5)

    def test_repeated_group_interrupt_preserves_next_script_line(self) -> None:
        script = self.scratch / "repeat-signal.script"
        script.write_text(f"{self.helper} wait\n{self.helper} emit next-line\n")
        for attempt in range(20):
            with self.subTest(attempt=attempt):
                process = subprocess.Popen([str(SHELL), "--script", str(script)], cwd=self.scratch, stdout=subprocess.PIPE, stderr=subprocess.PIPE, start_new_session=True)
                try:
                    assert process.stdout is not None
                    read_until(process.stdout.fileno(), b"READY\n")
                    os.killpg(process.pid, signal.SIGINT)
                    stdout, stderr = process.communicate(timeout=5)
                    self.assertEqual(process.returncode, 0, stderr)
                    self.assertEqual(stdout, b"next-line\n")
                finally:
                    if process.poll() is None:
                        os.killpg(process.pid, signal.SIGKILL)
                    process.communicate(timeout=5)


if __name__ == "__main__":
    unittest.main()
