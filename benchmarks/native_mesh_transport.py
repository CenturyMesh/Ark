"""A/B a cold native doc_load and its first parameter edit on a synthetic torus."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import statistics
import subprocess
import threading
import time

try:
    import psutil  # optional process memory sampling
except ImportError:
    psutil = None


def digest(path):
    with path.open("rb") as stream:
        h = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


class Session:
    def __init__(self, executable, directory, cache, worker=None):
        directory.mkdir()
        env = os.environ.copy()
        adjacent = executable.with_name("ark-occt-worker.exe" if os.name == "nt" else "ark-occt-worker")
        env["ARK_OCCT_WORKER"] = str((worker or adjacent).resolve(strict=True))
        env.update(LOCALAPPDATA=str(directory), XDG_CACHE_HOME=str(directory),
                   ARK_NATIVE_CACHE_DIRECTORY=str(directory / "native"),
                   ARK_MEMORY_DIRECTORY=str(directory / "memory"),
                   ARK_TEST_STATE_DIRECTORY=str(directory / "state"), ARK_UPDATE_LAUNCHED="1",
                   ARK_NATIVE_RESULT_CACHE=cache, ARK_NATIVE_THREADS="1", ARK_FEATURE_THREADS="1")
        self.log = (directory / "worker.log").open("wb")
        self.process = subprocess.Popen([str(executable)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=self.log, env=env, encoding="utf-8")
        self.serial = 0

    def __enter__(self):
        try:
            self.rpc("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                                    "clientInfo": {"name": "ARK mesh transport measurement", "version": "1"}})
            self.process.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
            self.process.stdin.flush()
            return self
        except BaseException:
            self.__exit__(None, None, None)
            raise

    def __exit__(self, *_):
        try:
            self.process.stdin.close()
            self.process.wait(timeout=15)
        finally:
            if self.process.poll() is None:
                self.process.terminate()
                self.process.wait()
            self.log.close()

    def rpc(self, method, params):
        self.serial += 1
        self.process.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.serial, "method": method,
                                             "params": params}, allow_nan=False) + "\n")
        self.process.stdin.flush()
        for line in self.process.stdout:
            response = json.loads(line)
            if response.get("id") != self.serial:
                continue
            if "error" in response:
                raise RuntimeError(response["error"])
            result = response["result"]
            if result.get("isError"):
                raise RuntimeError(result["structuredContent"]["error"])
            return result.get("structuredContent", result)
        raise RuntimeError("The MCP process exited before replying")

    def tool(self, name, **args):
        return self.rpc("tools/call", {"name": name, "arguments": args})


def measure(session, operation):
    peaks = {}
    stopped = threading.Event()

    def sample():
        host = psutil.Process(session.process.pid)
        while not stopped.is_set():
            try:
                def memory(process):
                    info = process.memory_info()
                    return info.private if os.name == "nt" else info.rss
                worker_bytes = sum(memory(p) for p in host.children(recursive=True)
                                   if p.name().lower().startswith("ark-occt-worker"))
                for kind, value in (("host", memory(host)), ("workers_combined", worker_bytes)):
                    peaks[kind] = max(peaks.get(kind, 0), value)
            except (psutil.NoSuchProcess, psutil.AccessDenied):
                pass
            stopped.wait(.02)

    thread = threading.Thread(target=sample) if psutil else None
    if thread:
        thread.start()
    try:
        start = time.perf_counter()
        result = operation()
        wall_ms = (time.perf_counter() - start) * 1000
    finally:
        stopped.set()
        if thread:
            thread.join()
    return result, {"wall_ms": wall_ms, "sampled_peak_bytes": peaks}


def observe(session):
    exact = session.tool("native_inspect", id=1)
    mesh = session.tool("mesh_inspect", id=1)
    report = exact["report"]
    if not report["brep_valid"] or report["solids"] != 1:
        raise RuntimeError("Invalid native torus")
    topology = json.dumps(exact["topology"], separators=(",", ":"), ensure_ascii=True)
    return {"brep_sha256": exact["topology"]["brep_sha256"],
            "topology_sha256": hashlib.sha256(topology.encode()).hexdigest(),
            "bounds_mm": report["bounds_mm"], "area_mm2": report["area_mm2"],
            "volume_mm3": report["volume_mm3"], "mesh": mesh}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--control", type=Path, required=True, help="Control ark-mcp executable")
    parser.add_argument("--candidate", type=Path, required=True, help="Candidate ark-mcp executable")
    parser.add_argument("--out", type=Path, required=True, help="New directory for all state and receipts")
    parser.add_argument("--radius", type=float, default=1600, help="Major radius in mm")
    parser.add_argument("--repeats", type=int, default=2)
    args = parser.parse_args()
    if args.repeats < 1 or not 1 <= args.radius <= 10000:
        parser.error("Choose at least one pair and a radius from 1 to 10000 mm")
    roots = {"control": args.control.resolve(strict=True), "candidate": args.candidate.resolve(strict=True)}
    root = args.out.resolve()
    root.mkdir(exist_ok=False, parents=True)
    model = root / "display-transport.ark"
    with Session(roots["control"], root / "create", "0") as s:
        applied = s.tool("doc_apply", expected_revision=0, commands=[
            {"op": "param.set", "name": "Radius", "expr": str(args.radius)},
            {"op": "feature.add", "type": "native_solid", "name": "Transport torus", "native": {"op": "torus"},
             "p": {"major_radius": "Radius", "minor_radius": args.radius / 4}}])
        saved = s.tool("doc_save", path=str(model), expected_revision=applied["revision"])
        if saved["saved_geometry"]["entries_saved"] != 0:
            raise RuntimeError("Cold fixture unexpectedly contains a saved result")
    summary = {"fixture_sha256": digest(model), "major_radius_mm": args.radius, "repeats": args.repeats,
               "memory_counter": ("process private bytes" if os.name == "nt" else "RSS") if psutil else None,
               "runs": []}
    summary["mcp_sha256"] = {arm: digest(exe) for arm, exe in roots.items()}
    summary["worker_sha256"] = {arm: digest(exe.with_name("ark-occt-worker.exe" if os.name == "nt"
                                                          else "ark-occt-worker")) for arm, exe in roots.items()}
    target = None
    for pair in range(args.repeats):
        order = ["control", "candidate"] if pair % 2 == 0 else ["candidate", "control"]
        for arm in order:
            row = {"pair": pair, "arm": arm, "completed": False}
            summary["runs"].append(row)
            path = root / "measurement.json"
            path.write_text(json.dumps(summary, indent=2), encoding="utf-8")
            with Session(roots[arm], root / f"{pair}-{arm}", "1") as s:
                opened, row["open"] = measure(s, lambda: s.tool("doc_load", path=str(model), expected_revision=0))
                row["before"] = observe(s)
                edited, row["edit"] = measure(s, lambda: s.tool("doc_apply", expected_revision=opened["revision"],
                    commands=[{"op": "param.set", "name": "Radius", "expr": str(args.radius * 1.01)}]))
                row["after"] = observe(s)
                info = s.tool("kernel_info")
                row["transport"] = info.get("native_mesh_transport")
                reopened, row["warm_open"] = measure(s, lambda: s.tool("doc_load", path=str(model),
                    expected_revision=edited["revision"]))
                if row["before"] != observe(s):
                    raise RuntimeError("Warm local-cache open differs from the cold document")
                _, row["warm_edit"] = measure(s, lambda: s.tool("doc_apply", expected_revision=reopened["revision"],
                    commands=[{"op": "param.set", "name": "Radius", "expr": str(args.radius * 1.01)}]))
                if row["after"] != observe(s):
                    raise RuntimeError("Warm local-cache edit differs from the cold document")
                row["warm_disk_cache_hits"] = s.tool("kernel_info")["native_result_cache_hits"] - info["native_result_cache_hits"]

                if arm == "candidate" and (not row["transport"] or row["transport"]["binary_results"] < 2):
                    raise RuntimeError("The cold load and edit must receive binary mesh responses")
                if row["after"]["brep_sha256"] == row["before"]["brep_sha256"]:
                    raise RuntimeError("Parameter edit did not change the body")
                if target is None:
                    target = (row["before"], row["after"])
                if target != (row["before"], row["after"]):
                    raise RuntimeError("Model, topology or display mesh changed between matched attempts")
                row["completed"] = True
                path.write_text(json.dumps(summary, indent=2), encoding="utf-8")
                print(arm, pair, "load/first edit ms", round(row["open"]["wall_ms"]), round(row["edit"]["wall_ms"]), flush=True)
    for arm in roots:
        rs = [r for r in summary["runs"] if r["arm"] == arm]
        print(arm, "median ms", {phase: round(statistics.median(r[phase]["wall_ms"] for r in rs), 2)
                                 for phase in ["open", "edit"]})


if __name__ == "__main__":
    main()
