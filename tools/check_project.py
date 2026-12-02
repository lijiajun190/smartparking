"""Run reproducible host tests and optional firmware builds, without flashing devices."""
from __future__ import annotations
import argparse
from datetime import datetime, timezone, timedelta
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent.parent


def executable(name, explicit=None, candidates=()):
    if explicit:
        path = Path(explicit)
        if path.is_file():
            return str(path.resolve())
        raise FileNotFoundError(f"Specified {name} was not found: {path}")
    found = shutil.which(name)
    if found:
        return found
    for path in candidates:
        if Path(path).is_file():
            return str(Path(path).resolve())
    raise FileNotFoundError(f"{name} was not found; use the matching tool-path option")


class Checks:
    def __init__(self, output, mode):
        self.output = output.resolve()
        self.output.mkdir(parents=True, exist_ok=False)
        self.report = {"schema": 1, "mode": mode, "started_utc": datetime.now(timezone.utc).isoformat(),
                       "status": "running", "flashed_devices": False, "stages": [], "artifacts": []}
        self.save()

    def save(self):
        (self.output / "summary.json").write_text(json.dumps(self.report, indent=2) + "\n", encoding="utf-8")
        lines = ["# Software check report", "", f"Status: {self.report['status']}", "", "No device was flashed.", "",
                 "| Stage | Result | Seconds | C groups | Python tests |", "|---|---|---:|---:|---:|"]
        for item in self.report["stages"]:
            lines.append(f"| {item['name']} | {item['status']} | {item['seconds']:.1f} | {item.get('c_groups', 0)} | {item.get('python_tests', 0)} |")
        if self.report.get("error"):
            lines += ["", "Failure: " + self.report["error"]]
        lines += ["", "Test/build logs are in this directory. Firmware SHA-256 values and tool paths are in summary.json."]
        (self.output / "summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")

    def stage(self, name, command, env=None, c_test=False):
        log = self.output / f"{len(self.report['stages']) + 1:02d}_{name}.log"
        print(f"Running {name}", flush=True)
        started = time.monotonic()
        with log.open("w", encoding="utf-8") as stream:
            stream.write(subprocess.list2cmdline([str(x) for x in command]) + "\n\n")
            stream.flush()
            result = subprocess.run([str(x) for x in command], cwd=ROOT, env=env, stdout=stream, stderr=subprocess.STDOUT)
        text = log.read_text(encoding="utf-8", errors="replace")
        warnings = bool(re.search(r"\bwarning:", text, re.I))
        passed = result.returncode == 0 and not (c_test and warnings)
        item = {"name": name, "status": "passed" if passed else "failed", "exit_code": result.returncode,
                "seconds": round(time.monotonic() - started, 3), "log": log.name}
        if c_test:
            item["c_groups"] = len(re.findall(r"^PASS\s", text, re.M))
        count = re.search(r"^Ran (\d+) tests? in", text, re.M)
        if count:
            item["python_tests"] = int(count[1])
        self.report["stages"].append(item)
        self.save()
        if not passed:
            print("\n".join(text.splitlines()[-20:]), flush=True)
            raise RuntimeError(f"{name} failed" + (" (compiler warnings)" if c_test and warnings else ""))
        print(f"Passed {name}", flush=True)

    def artifact(self, path):
        data = path.read_bytes()
        self.report["artifacts"].append({"path": str(path.resolve()), "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()})


def write_if_changed(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")


def run(args, check):
    powershell = executable("pwsh", args.powershell, [shutil.which("powershell") or ""])
    compiler = executable("tcc", args.compiler, [Path("D:/Program Files/Polyspace/R2020b/sys/tcc/win64/tcc.exe")])
    check.report["tools"] = {"python": sys.executable, "powershell": powershell, "host_compiler": compiler}
    fixtures = ROOT / "SmartParking/tests/build"
    if not all((fixtures / name).is_file() for name in ("ota_test_public.h", "ota_good.pkg", "ota_bad_signature.pkg")):
        check.stage("prepare_ota_fixtures", [sys.executable, ROOT / "SmartParking/tests/prepare_ota_fixtures.py"])
    scripts = ["SmartParking/tests/run_motion_tests.ps1", "SmartParking/tests/run_gateway_tests.ps1",
               "SmartParking/tests/run_ota_tests.ps1", "SmartParking/tests/run_driver_tests.ps1", "esp32/tests/run_tests.ps1"]
    for script in scripts:
        name = ("esp32_" if script.startswith("esp32/") else "stm32_") + Path(script).stem
        check.stage(name, [powershell, "-NoProfile", "-File", ROOT / script, "-CompilerPath", compiler], c_test=True)
    check.stage("release_tools", [sys.executable, ROOT / "tools/test_release_firmware.py"])
    check.stage("check_runner", [sys.executable, ROOT / "tools/test_check_project.py"])
    if args.mode == "tests":
        return

    tools_root = Path(os.environ.get("IDF_TOOLS_PATH", "C:/Espressif/tools"))
    cmake = executable("cmake", args.cmake, sorted(tools_root.glob("cmake/*/bin/cmake.exe"), reverse=True))
    ninja = executable("ninja", args.ninja, sorted(tools_root.glob("ninja/*/ninja.exe"), reverse=True))
    local_app_data = Path(os.environ.get("LOCALAPPDATA", str(Path.home() / "AppData/Local")))
    arm = executable("arm-none-eabi-gcc", args.arm_compiler,
                     sorted((local_app_data / "stm32cube/bundles/gnu-tools-for-stm32").glob("*/bin/arm-none-eabi-gcc.exe"), reverse=True))
    profiles = sorted(tools_root.glob("Microsoft.*.PowerShell_profile.ps1"), reverse=True)
    profile = Path(args.idf_profile) if args.idf_profile else next(iter(profiles), None)
    if profile is None or not profile.is_file():
        raise FileNotFoundError("ESP-IDF PowerShell profile not found; pass --idf-profile")
    env = os.environ.copy()
    env["PATH"] = str(Path(arm).parent) + os.pathsep + str(Path(ninja).parent) + os.pathsep + env.get("PATH", "")
    check.report["tools"].update(cmake=cmake, ninja=ninja, arm_compiler=arm, idf_profile=str(profile))
    for name, gsm, gateway in (("gateway", "OFF", "ON"), ("gsm", "ON", "OFF")):
        build = ROOT / f"SmartParking/build/software_{name}"
        check.stage("configure_f411_" + name, [cmake, "-S", ROOT / "SmartParking", "-B", build, "-G", "Ninja",
                    "-DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake", f"-DCMAKE_MAKE_PROGRAM={ninja}",
                    "-DCMAKE_BUILD_TYPE=Debug", f"-DAPP_ENABLE_GSM={gsm}", f"-DAPP_ENABLE_GATEWAY={gateway}",
                    "-DAPP_ENABLE_OTA=ON"], env)
        check.stage("build_f411_" + name, [cmake, "--build", build], env)
        image = build / "SmartParking.bin"
        from firmware_tool import build_version
        build_version(image)
        check.artifact(image)
    key = fixtures / "ota_test_public.h"
    boot = ROOT / "Bootloader/build_software_test"
    check.stage("configure_bootloader", [cmake, "-S", ROOT / "Bootloader", "-B", boot, "-G", "Ninja",
                "-DCMAKE_TOOLCHAIN_FILE=../SmartParking/cmake/gcc-arm-none-eabi.cmake", f"-DCMAKE_MAKE_PROGRAM={ninja}",
                "-DCMAKE_BUILD_TYPE=Release", f"-DOTA_PUBLIC_KEY_HEADER={key.as_posix()}"], env)
    check.stage("build_bootloader", [cmake, "--build", boot], env)
    check.artifact(boot / "ParkingBootloader.bin")
    for name in ("default", "network"):
        build = ROOT / f"esp32/build_verify_{name}"
        config = build / "sdkconfig"
        content = ['CONFIG_IDF_TARGET="esp32s3"', 'CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y',
                   'CONFIG_PARTITION_TABLE_CUSTOM=y', 'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.csv"',
                   'CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y', '# CONFIG_PARKING_RELEASE_BUILD is not set']
        if name == "network":
            content += ['CONFIG_PARKING_ENABLE_COMMANDS=y', 'CONFIG_PARKING_ENABLE_OTA=y',
                        'CONFIG_PARKING_WIFI_SSID="parking-software-test"', 'CONFIG_PARKING_WIFI_PASSWORD="software-only"',
                        'CONFIG_PARKING_MQTT_URI="mqtts://broker.example.invalid:8883"',
                        'CONFIG_PARKING_OTA_URL="https://firmware.example.invalid/f411.pkg"',
                        'CONFIG_PARKING_OTA_PUBLIC_KEY_HEADER=' + json.dumps(key.as_posix())]
        else:
            content += ['# CONFIG_PARKING_ENABLE_COMMANDS is not set', '# CONFIG_PARKING_ENABLE_OTA is not set',
                        'CONFIG_PARKING_WIFI_SSID=""', 'CONFIG_PARKING_MQTT_URI=""']
        # Use a seed only on first configure; never rewrite an expanded sdkconfig every run.
        if not config.exists():
            write_if_changed(config, "\n".join(content) + "\n")
        check.stage("build_esp32_" + name, [powershell, "-NoProfile", "-File", ROOT / "tools/build_esp.ps1",
                    "-ProfilePath", profile, "-ProjectPath", ROOT / "esp32", "-BuildPath", build, "-ConfigPath", config], env)
        check.artifact(build / "parking_gateway.bin")
    from release_firmware import header_bytes
    point = header_bytes(key)
    if point not in (boot / "ParkingBootloader.bin").read_bytes() or point not in (ROOT / "esp32/build_verify_network/parking_gateway.bin").read_bytes():
        raise RuntimeError("test public key missing from the newly built Bootloader/gateway")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", choices=("tests", "all"), default="all")
    parser.add_argument("--output", type=Path)
    for name in ("compiler", "powershell", "cmake", "ninja", "arm-compiler", "idf-profile"):
        parser.add_argument("--" + name)
    args = parser.parse_args()
    stamp = datetime.now(timezone(timedelta(hours=8))).strftime("%Y%m%d_%H%M%S")
    output = args.output or ROOT / "SmartParking/build/software_checks" / stamp
    check = Checks(output, args.mode)
    code = 0
    try:
        run(args, check)
        check.report["status"] = "passed"
    except (OSError, ValueError, RuntimeError, KeyError) as error:
        check.report["status"] = "failed"; check.report["error"] = str(error); code = 1
        print(str(error), file=sys.stderr, flush=True)
    finally:
        check.report["finished_utc"] = datetime.now(timezone.utc).isoformat()
        check.report["c_groups"] = sum(item.get("c_groups", 0) for item in check.report["stages"])
        check.report["python_tests"] = sum(item.get("python_tests", 0) for item in check.report["stages"])
        check.save()
        print(f"Report: {check.output / 'summary.md'}", flush=True)
    return code


if __name__ == "__main__":
    sys.exit(main())
