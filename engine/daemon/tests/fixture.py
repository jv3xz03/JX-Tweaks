# fixture.py
#
# By Jv3xz0
#
# 03-19-2000

import os

root = ""
data = ""


def init(r, d):
    global root, data
    root = r
    data = d


def put(rel, content):
    path = root + rel
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(content)


def get(rel):
    with open(root + rel) as f:
        return f.read().strip()


def policy(pid, cpus, freqs, cap, tunable=True):
    d = "/sys/devices/system/cpu/cpufreq/policy%d" % pid
    fl = [int(x) for x in freqs.split()]
    put(d + "/related_cpus", cpus)
    put(d + "/cpuinfo_min_freq", str(fl[0]))
    put(d + "/cpuinfo_max_freq", str(fl[-1]))
    put(d + "/scaling_min_freq", str(fl[0]))
    put(d + "/scaling_max_freq", str(fl[-1]))
    put(d + "/scaling_cur_freq", str(fl[1]))
    put(d + "/scaling_governor", "schedutil" if tunable else "sugov_ext")
    put(d + "/scaling_available_frequencies", freqs)
    if tunable:
        put(d + "/schedutil/up_rate_limit_us", "5000")
    for c in cpus.split():
        put("/sys/devices/system/cpu/cpu%s/cpu_capacity" % c, str(cap))


def build(kind="qualcomm"):
    props = {"sys.boot_completed": "1", "ro.product.brand": "Acme", "ro.product.model": "Phone 1",
             "ro.build.version.release": "14", "ro.build.version.sdk": "34", "ro.soc.manufacturer": "QTI",
             "ro.soc.model": "SM8550", "ro.board.platform": "kalama", "ro.hardware": "qcom"}
    if kind == "mediatek":
        props.update({"ro.soc.manufacturer": "MediaTek", "ro.soc.model": "MT6893", "ro.board.platform": "mt6893", "ro.hardware": "mt6893"})
    elif kind == "unisoc":
        props.update({"ro.soc.manufacturer": "UNISOC", "ro.soc.model": "T606", "ro.board.platform": "ums9230", "ro.hardware": "ums9230"})
    elif kind == "unknown":
        props.update({"ro.soc.manufacturer": "", "ro.soc.model": "", "ro.board.platform": "board1", "ro.hardware": "board1"})
    for k, v in props.items():
        put("/props/" + k, v)
    put("/proc/sys/kernel/osrelease", "5.15.1")
    put("/proc/sys/kernel/random/boot_id", "E2E-BOOT")
    put("/proc/sys/vm/swappiness", "100")
    put("/proc/sys/vm/watermark_scale_factor", "10")
    put("/proc/sys/vm/min_free_kbytes", "8192")
    put("/proc/meminfo", "MemTotal: 8000000 kB\nMemAvailable: 3000000 kB\nSwapTotal: 4000000 kB\nSwapFree: 3000000 kB\n")
    if kind == "mediatek":
        policy(0, "0 1 2 3", "500000 1000000 1500000 2000000", 0, False)
        policy(4, "4 5 6 7", "800000 1600000 2200000 2600000", 0, False)
        put("/sys/kernel/ged/hal/gpu_utilization", "35 12 3")
    elif kind == "unisoc":
        policy(0, "0 1 2 3 4 5", "614400 1000000 1500000 1800000", 0)
        policy(6, "6 7", "800000 1500000 2000000 2200000", 0)
        g = "/sys/class/devfreq/60000000.gpu"
        put(g + "/min_freq", "256000000")
        put(g + "/max_freq", "850000000")
        put(g + "/cur_freq", "256000000")
        put(g + "/available_frequencies", "256000000 384000000 512000000 640000000 850000000")
    elif kind == "unknown":
        policy(0, "0 1 2 3", "500000 1000000 1500000 2000000", 0)
    else:
        policy(0, "0 1 2 3", "400000 800000 1200000 1600000 2000000", 400)
        policy(4, "4 5 6", "500000 1000000 1500000 2000000 2800000", 800)
        policy(7, "7", "600000 1200000 1800000 2400000 3000000", 1024)
        g = "/sys/class/devfreq/3d00000.qcom,kgsl-3d0"
        put(g + "/min_freq", "285000000")
        put(g + "/max_freq", "680000000")
        put(g + "/cur_freq", "285000000")
        put(g + "/available_frequencies", "285000000 400000000 500000000 600000000 680000000")
        k = "/sys/class/kgsl/kgsl-3d0/devfreq"
        put(k + "/min_freq", "285000000")
        put(k + "/max_freq", "680000000")
        put(k + "/available_frequencies", "285000000 400000000 500000000 600000000 680000000")
        put("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", "42 %")
        put("/sys/class/kgsl/kgsl-3d0/gpu_model", "Adreno740")
        put("/dev/cpuctl/top-app/cpu.uclamp.min", "0.00")
    put("/sys/block/sda/queue/read_ahead_kb", "128")
    put("/sys/block/sda/queue/scheduler", "[none] mq-deadline kyber")
    put("/sys/block/sda/size", "1000000")
    put("/sys/block/sda/stat", "1 0 8 1 1 0 8 1 0 1 1")
    put("/sys/class/thermal/thermal_zone0/type", "cpu-0-0-usr")
    put("/sys/class/thermal/thermal_zone0/temp", "45000")
    put("/sys/class/power_supply/battery/temp", "330")
    put("/sys/class/power_supply/battery/capacity", "80")
    put("/sys/class/power_supply/battery/status", "Discharging")
    put("/proc/stat", "cpu  0 0 0 0 0 0 0 0 0 0\n" + "".join("cpu%d 10 0 10 100 0 0 0 0 0 0\n" % i for i in range(8)))
    put("/proc/pressure/cpu", "some avg10=0.00 avg60=0.00 avg300=0.00 total=1\n")
    put("/proc/pressure/memory", "some avg10=0.00 avg60=0.00 avg300=0.00 total=1\nfull avg10=0.00 avg60=0.00 avg300=0.00 total=1\n")
    put("/proc/pressure/io", "some avg10=0.00 avg60=0.00 avg300=0.00 total=1\nfull avg10=0.00 avg60=0.00 avg300=0.00 total=1\n")
    put("/proc/vmstat", "allocstall_normal 0\npgscan_direct 0\npswpin 0\npswpout 0\n")
    put("/proc/interrupts", "           CPU0\n  1:  10  GIC  timer\n")
