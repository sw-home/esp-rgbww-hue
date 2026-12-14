# PlatformIO post-script: passes the git revision to the project sources as
# FW_BUILD (e.g. "d297d7c" or "d297d7c-dirty" for uncommitted changes).
# Only the project environment gets the define, so a new revision does not
# rebuild the framework.
import subprocess

Import("env", "projenv")

try:
    rev = subprocess.check_output(
        ["git", "describe", "--always", "--dirty"],
        cwd=env.subst("$PROJECT_DIR"), text=True, stderr=subprocess.DEVNULL).strip()
except Exception:
    rev = "unknown"

projenv.Append(CPPDEFINES=[("FW_BUILD", env.StringifyMacro(rev))])
print("Firmware build: " + rev)
