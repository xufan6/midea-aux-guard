"""Build the pure C++ logic on the host without ESP-IDF or hardware."""

import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


class FirmwareTests(unittest.TestCase):
    def test_guard_storage_and_network(self):
        self.compile_and_run("test_guard.cpp")

    def test_control_frames(self):
        self.compile_and_run("test_aux_control.cpp")

    def test_ac_activity(self):
        self.compile_and_run("test_activity.cpp")

    def test_named_profiles(self):
        self.compile_and_run("test_profiles.cpp")

    def test_setup_portal(self):
        self.compile_and_run("test_portal.cpp")

    def test_s3_update_policy(self):
        self.compile_and_run("test_update_policy.cpp", "-DCONFIG_IDF_TARGET_ESP32S3=1")

    def test_c3_update_policy(self):
        self.compile_and_run("test_update_policy.cpp", "-DCONFIG_IDF_TARGET_ESP32C3=1")

    def compile_and_run(self, filename, *extra_flags):
        root = Path(__file__).resolve().parents[1]
        compiler = os.environ.get("CXX", "c++")
        flags = ["-std=c++17", "-Wall", "-Wextra", "-Itests/stubs", "-Icomponents/midea_aux_guard"]
        if sys.platform == "darwin" and compiler == "c++":
            # Some Apple Command Line Tools packages only ship libc++ headers inside the SDK.
            sdk = subprocess.check_output(["xcrun", "--show-sdk-path"], text=True).strip()
            headers = Path(sdk) / "usr/include/c++/v1"
            if (headers / "array").is_file():
                flags.extend(["-nostdinc++", "-isystem", str(headers)])
        with TemporaryDirectory() as tmp:
            executable = Path(tmp) / "test"
            subprocess.run([compiler, *flags, *extra_flags, root / "tests" / filename, "-o", executable],
                           cwd=root, check=True)
            subprocess.run([executable], cwd=tmp, check=True)
