"""Sample the Windows overlay process and GPU engines from the benchmark runner."""

import ctypes as ct
import math
import os
import re
import time
from collections import defaultdict
from ctypes import wintypes as win


class _Memory(ct.Structure):
    # PROCESS_MEMORY_COUNTERS
    _fields_ = [
        ("size", win.DWORD),
        ("faults", win.DWORD),
        ("peak_working_set", ct.c_size_t),
        ("working_set", ct.c_size_t),
        ("quotas_and_pagefile", ct.c_size_t * 6),
    ]


class _CounterValue(ct.Structure):
    _fields_ = [("status", win.DWORD), ("value", ct.c_double)]


class _CounterItem(ct.Structure):
    _fields_ = [("name", win.LPWSTR), ("counter", _CounterValue)]


def _function(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.restype = result
    fn.argtypes = args
    return fn


class _Process:
    def __init__(self, pid):
        kernel = ct.WinDLL("kernel32", use_last_error=True)
        open_process = _function(kernel, "OpenProcess", win.HANDLE, win.DWORD, win.BOOL, win.DWORD)
        self.close_handle = _function(kernel, "CloseHandle", win.BOOL, win.HANDLE)
        self.times = _function(kernel, "GetProcessTimes", win.BOOL, win.HANDLE, *([ct.POINTER(ct.c_ulonglong)] * 4))
        self.memory = _function(
            kernel, "K32GetProcessMemoryInfo", win.BOOL, win.HANDLE, ct.POINTER(_Memory), win.DWORD
        )
        self.handle = open_process(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not self.handle:
            raise ct.WinError(ct.get_last_error())

    def read(self):
        created, exited, kernel, user = (ct.c_ulonglong() for _ in range(4))
        mem = _Memory(size=ct.sizeof(_Memory))
        if not self.times(self.handle, created, exited, kernel, user) or not self.memory(self.handle, mem, mem.size):
            raise ct.WinError(ct.get_last_error())
        if exited.value:
            raise ValueError("Overlay exited during resource sampling")
        return (kernel.value + user.value) / 10_000_000, mem.working_set / 2**20

    def close(self):
        self.close_handle(self.handle)


_ENGINE = re.compile(r"pid_(\d+)_(luid_.+?_phys_\d+_eng_\d+)_engtype_", re.IGNORECASE)


def engine_usage(items, pid):
    # Engines run concurrently. Sum processes on each engine, then pick the
    # busiest engine separately for the system and for the overlay.
    system = defaultdict(float)
    overlay = defaultdict(float)
    for name, status, value in items:
        if status not in (0, 1) or not math.isfinite(value) or value < 0:
            continue
        match = _ENGINE.match(name)
        if not match:
            continue
        engine = match[2]
        system[engine] += value
        if int(match[1]) == pid:
            overlay[engine] += value

    def busiest(engines):
        return min(100.0, max(engines.values())) if engines else None

    return busiest(overlay), busiest(system)


class _Gpu:
    """One PDH query per trial. The first collection primes rate counters."""

    def __init__(self):
        pdh = ct.WinDLL("pdh")
        handle = win.HANDLE
        dword = win.DWORD
        ptr = ct.POINTER
        start = _function(pdh, "PdhOpenQueryW", dword, win.LPCWSTR, ct.c_size_t, ptr(handle))
        self.collect = _function(pdh, "PdhCollectQueryData", dword, handle)
        self.close_query = _function(pdh, "PdhCloseQuery", dword, handle)
        self.array = _function(
            pdh, "PdhGetFormattedCounterArrayW", dword, handle, dword, ptr(dword), ptr(dword), ct.c_void_p
        )
        self.query = handle()
        self.counter = handle()
        self.check(start(None, 0, self.query))
        try:
            # Prefer language-independent paths. Some installations expose
            # the English engine names but lack the translation table.
            for name in ("PdhAddEnglishCounterW", "PdhAddCounterW"):
                add = _function(pdh, name, dword, handle, win.LPCWSTR, ct.c_size_t, ptr(handle))
                status = add(self.query, r"\GPU Engine(*)\Utilization Percentage", 0, self.counter)
                if not status:
                    break
            self.check(status)
        except BaseException:
            self.close()
            raise

    @staticmethod
    def check(status):
        if status:
            raise OSError(f"GPU Engine counter returned PDH 0x{status:08X}")

    def close(self):
        self.close_query(self.query)

    def read(self, pid, prime=False):
        self.check(self.collect(self.query))
        if prime:
            return
        more_data = 0x800007D2
        fmt_double = 0x200
        # The set of processes can grow between sizing and reading the buffer.
        for _ in range(3):
            size, count = win.DWORD(), win.DWORD()
            status = self.array(self.counter, fmt_double, size, count, None)
            if status != more_data:
                self.check(status)
                return None, None
            buffer = ct.create_string_buffer(size.value)
            status = self.array(self.counter, fmt_double, size, count, buffer)
            if status != more_data:
                self.check(status)
                entries = ct.cast(buffer, ct.POINTER(_CounterItem))
                return engine_usage(
                    ((item.name or "", item.counter.status, item.counter.value) for item in entries[: count.value]), pid
                )
        self.check(status)


FIELDS = ("cpu_pct", "gpu_pct", "ram_mib", "system_gpu_pct")


def summarize_samples(samples):
    result = {}
    for field in FIELDS:
        valid = [(s[field], s["interval_s"]) for s in samples if s[field] is not None]
        duration = sum(dt for _, dt in valid)
        result[field] = {
            "mean": sum(value * dt for value, dt in valid) / duration if valid else None,
            "peak": max((value for value, _ in valid), default=None),
            "count": len(valid),
        }
    return result


class Sampler:
    def __init__(self, pid):
        self.pid = pid
        self.cpus = os.cpu_count() or 1
        self.process = _Process(pid) if pid else None
        self.gpu = None
        self.gpu_error = None
        try:
            self.gpu = _Gpu()
        except OSError as error:
            self.gpu_error = str(error)

    def close(self):
        if self.process:
            self.process.close()
        if self.gpu:
            self.gpu.close()

    def sample(self, seconds):
        samples = []
        if self.gpu:
            try:
                self.gpu.read(self.pid, prime=True)
            except OSError as error:
                self.gpu_error = str(error)
        previous_cpu = self.process.read()[0] if self.process else None
        start = previous = time.perf_counter()
        for i in range(1, seconds + 1):
            time.sleep(max(0, start + i - time.perf_counter()))
            now = time.perf_counter()
            dt = now - previous
            cpu = ram = gpu = system = None
            if self.process:
                current, ram = self.process.read()
                cpu = 100 * (current - previous_cpu) / (dt * self.cpus)
                previous_cpu = current
            # A counter can be missing on the first collection or while
            # processes change. Try again on the next one-second interval.
            if self.gpu:
                try:
                    gpu, system = self.gpu.read(self.pid)
                except OSError as error:
                    self.gpu_error = str(error)
            samples.append(
                dict(elapsed_s=now - start, interval_s=dt, cpu_pct=cpu, ram_mib=ram, gpu_pct=gpu, system_gpu_pct=system)
            )
            previous = now
        return dict(
            pid=self.pid,
            logical_cpus=self.cpus,
            gpu_error=self.gpu_error,
            samples=samples,
            summary=summarize_samples(samples),
        )
