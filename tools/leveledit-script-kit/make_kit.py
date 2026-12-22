"""Puts the script kit together for the Level Editor (the script-kit folder beside its exe).

    python make_kit.py <folder>

It holds the sources of Code/Scripts/Scripts.dsp, every header in that folder, and the LevelEdit*
files here, which take the place of DLLmain.cpp.
"""
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPTS = os.path.normpath(os.path.join(HERE, "..", "..", "Code", "Scripts"))


def main():
    target = os.path.abspath(sys.argv[1])
    os.makedirs(target, exist_ok=True)
    wanted = {}
    with open(os.path.join(SCRIPTS, "Scripts.dsp"), encoding="latin-1") as project:
        listed = {os.path.basename(m).lower() for m in re.findall(r"SOURCE=(\S+)", project.read())}
    for name in os.listdir(SCRIPTS):
        low = name.lower()
        if low != "dllmain.cpp" and (low.endswith(".h") or (low.endswith(".cpp") and low in listed)):
            wanted[low] = os.path.join(SCRIPTS, name)
    for name in os.listdir(HERE):
        if name.endswith((".cpp", ".h")):
            wanted[name.lower()] = os.path.join(HERE, name)
    for name in os.listdir(target):
        if name.lower() not in wanted and name.lower().endswith((".cpp", ".h")):
            os.remove(os.path.join(target, name))
    for path in wanted.values():
        shutil.copy2(path, target)
    print("%d files in %s" % (len(wanted), target))


main()
