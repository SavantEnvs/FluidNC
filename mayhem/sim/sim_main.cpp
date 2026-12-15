// File-input driver for the FluidNC Linux simulator (replaces FluidNC/capture/main.cpp in the
// fuzz build). One process = one input, so no state survives between inputs:
//
//   fluidnc_sim gcode    <file>   fixed machine config; runs "$X" then every line of <file>
//                                 (G-code, expressions, flow control, `$` commands) through the
//                                 same Channel/Protocol path serial/telnet/WebSocket input takes.
//   fluidnc_sim settings <file>   fixed machine config; runs every line of <file> as typed, with
//                                 no "$X" first (the `$` settings/command interpreter in alarm state).
//   fluidnc_sim config   <file>   <file> is the machine config.yaml loaded at boot (Configuration
//                                 parser, pin parser, machine/axis/spindle factories, ModbusVFD
//                                 command templates); then a fixed command list exercises it.
//
// The simulator reads ./native_localfs/config.yaml and keeps persisted settings in ./native_nvs/,
// relative to the cwd. Each process therefore first moves into its own fresh directory under
// $TMPDIR (default /tmp), so parallel fuzzer instances never share or race on that state and a
// read-only or foreign-owned cwd does not matter; the directory is removed on a normal exit.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <exception>
#include <unistd.h>


#include "Platform.h"

// mayhem/sim/sim_feed.cpp (a separate TU: Channel.h pulls in Arduino.h, which declares main)
void   sim_console_push(const char* data, size_t len);
size_t sim_console_queued();

extern "C" void setup();
extern "C" void loop();

// Globals the posix Console reads (defined by capture/main.cpp in upstream's simulator).
std::string command_line_cmds;
bool        continue_after_cmds = false;

// Fixed machine for the gcode/settings modes: three stepstick axes, PWM spindle, coolant, probe.
static const char fixed_config[] = R"FNCYAML(
name: fuzz
board: none
kinematics:
  Cartesian:
stepping:
  engine: Timed
  idle_ms: 250
axes:
  x:
    steps_per_mm: 80
    max_rate_mm_per_min: 5000
    acceleration_mm_per_sec2: 100
    max_travel_mm: 300
    soft_limits: false
    homing:
      cycle: 1
      mpos_mm: 0
      positive_direction: false
    motor0:
      stepstick:
        step_pin: gpio.2
        direction_pin: gpio.4
  y:
    steps_per_mm: 80
    max_rate_mm_per_min: 5000
    acceleration_mm_per_sec2: 100
    max_travel_mm: 300
    motor0:
      stepstick:
        step_pin: gpio.12
        direction_pin: gpio.14
  z:
    steps_per_mm: 400
    max_rate_mm_per_min: 1000
    acceleration_mm_per_sec2: 50
    max_travel_mm: 80
    motor0:
      stepstick:
        step_pin: gpio.15
        direction_pin: gpio.16
coolant:
  flood_pin: gpio.17
  mist_pin: gpio.18
probe:
  pin: gpio.19
user_outputs:
  digital0_pin: gpio.20
PWM:
  pwm_hz: 5000
  output_pin: gpio.21
  enable_pin: gpio.13
  speed_map: 0=0% 24000=100%
)FNCYAML";

static void quick_exit_handler();
static void sim_set_exit_handler();

// Plain arrays: they are zero-initialized before any constructor runs, whereas a std::string
// global could be re-initialized by this TU's own (later) static initialization.
static char g_workdir[4096];
static char g_origdir[4096];

static bool make_workdir() {
    const char* tmp = getenv("TMPDIR");
    snprintf(g_workdir, sizeof g_workdir, "%s/fluidnc_sim.XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(g_workdir) || chdir(g_workdir) != 0) {
        perror("fluidnc_sim: work directory");
        return false;
    }
    return true;
}

// The simulator's static constructors already touch the cwd (FILE_NVS creates ./native_nvs while
// globals are initialized, before main), so move into a scratch directory before them. AFL's
// forkserver starts after all constructors, so this directory is shared by the forked children;
// main() therefore moves each execution into a fresh directory of its own and drops this one.
__attribute__((constructor(101))) static void sim_enter_workdir() {
    if (!getcwd(g_origdir, sizeof g_origdir)) {
        strcpy(g_origdir, ".");
    }
    if (!make_workdir()) {
        _exit(2);
    }
}

static void quick_exit_handler() {
    // The simulator's own exit path calls exit(0) with joinable std::threads still owned by
    // static objects, whose destructors then std::terminate(). Leave without running them.
    if (g_workdir[0]) {
        std::error_code rec;
        std::filesystem::remove_all(g_workdir, rec);
    }
    fflush(stdout);
    fflush(stderr);
    _exit(0);
}

// A `$Bye`-style restart or any other exit() path leaves through here too. atexit handlers run
// last-in first-out, and setup() creates function-local statics (servers owning threads) whose
// destructors would otherwise run first, so this is registered before and after setup().
static void sim_set_exit_handler() {
    atexit(quick_exit_handler);
}

// Upstream's drain-exit path (PosixConsole::pollLine -> cleanup_threads -> exit(0)) runs on the
// protocol polling task's own thread, so cleanup_threads() destroys that still-joinable
// std::thread and std::terminate()s on every run. Treat exactly that case (no exception in
// flight, all input consumed) as the normal end of the run; anything else still aborts.
static bool g_input_pushed = false;
static void terminate_handler() {
    if (g_input_pushed && !std::current_exception() && sim_console_queued() == 0) {
        quick_exit_handler();
    }
    abort();
}

int main(int argc, char** argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s gcode|settings|config <file>\n", argv[0]);
        return 2;
    }
    std::string mode = argv[1];
    std::string path = argv[2];
    if (!path.empty() && path[0] != '/') {
        path = std::string(g_origdir) + "/" + path;  // the cwd moved in sim_enter_workdir()
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        fprintf(stderr, "cannot read %s\n", argv[2]);
        return 2;
    }
    std::string input((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    std::error_code ec;
    if (g_workdir[0]) {
        std::filesystem::remove_all(g_workdir, ec);  // the shared pre-main directory
    }
    if (!make_workdir()) {
        return 2;
    }
    std::filesystem::create_directories("native_nvs", ec);
    std::filesystem::create_directories("native_localfs");

    std::string config;
    std::string script;
    if (mode == "config") {
        config = input;
        script = "$X\n$CD\nG21 G90\nG0 X1 Y1\nG1 X2 F500\nM3 S12000\nG4 P0.1\nM8\nM9\nM5\n$G\n$#\n?\n";
    } else if (mode == "gcode" || mode == "settings") {
        config = fixed_config;
        script = mode == "gcode" ? "$X\n" : "";
        script += input;
        script += '\n';
    } else {
        fprintf(stderr, "unknown mode %s\n", mode.c_str());
        return 2;
    }
    {
        std::ofstream out("native_localfs/config.yaml", std::ios::binary);
        out << config;
    }

    // The script is pushed into the Console only after setup() has loaded the config, the way
    // bytes reach the serial console of a running machine. (Upstream's -c path pushes it in
    // Console::init, before the config exists, so a realtime '?' would report on a machine that
    // is not built yet.) A non-empty command_line_cmds makes the Console exit(0) once its queue
    // drains; protocol_main_loop() never returns otherwise. The Console queue holds 4 lines of
    // 255 bytes; bytes beyond that are dropped by Channel::push, as upstream does for a flood.
    command_line_cmds = "\n";
    sim_set_exit_handler();
    setup();
    sim_set_exit_handler();
    std::set_terminate(terminate_handler);
    sim_console_push(script.data(), script.size());
    g_input_pushed = true;
    while (!should_exit()) {
        loop();
    }
    quick_exit_handler();
}
