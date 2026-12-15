# PlatformIO pre-script for mayhem/platformio.ini: pick the compiler and add the fuzz flags.
# The compiler comes from the environment (PIO_CC/PIO_CXX, set by mayhem/build.sh) and is
# reached by name through PATH. The `native` platform's builder runs env.Tool("gcc"/"g++")
# after pre-scripts, which would reset CC/CXX to gcc, so re-apply the choice right after it.
# EXTRA_CCFLAGS / EXTRA_LINKFLAGS are appended after upstream's build_flags, so their
# -gdwarf-3 wins over any -g.
import os
import shlex

Import("env")

cc = os.environ.get("PIO_CC", "clang")
cxx = os.environ.get("PIO_CXX", "clang++")


def _use_ours(e):
    e.Replace(CC=cc, CXX=cxx, LINK=cxx)


_orig_tool = env.Tool


def _tool(name, *args, **kwargs):
    result = _orig_tool(name, *args, **kwargs)
    if name in ("gcc", "g++", "gnulink"):
        _use_ours(env)
    return result


env.Tool = _tool
# Hand afl-clang-fast its instrumentation mode (set by mayhem/build.sh) even if SCons scrubs ENV.
for _k in ("AFL_LLVM_INSTRUMENT",):
    if _k in os.environ:
        env["ENV"][_k] = os.environ[_k]
_use_ours(env)
env.Append(CCFLAGS=shlex.split(os.environ.get("EXTRA_CCFLAGS", "")),
           LINKFLAGS=shlex.split(os.environ.get("EXTRA_LINKFLAGS", "")))
