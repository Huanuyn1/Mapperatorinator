"""任务管理：队列、模型常驻、子进程调度。

模型常驻机制与 web-ui.py 相同：本进程持有 InferenceClient，它在独立线程里
起 InferenceServer 加载权重并监听 unix socket；worker 子进程里的
load_model_with_server(use_server=True) 按同一 socket 路径连上它，
因此连续出谱不重复加载 ~866MB 权重。换模型/精度时先释放旧权重再加载新的。

GPU 一次只跑一个 job：单线程按提交顺序串行消费队列。
"""

import multiprocessing as mp
import queue as queue_mod
import shutil
import threading
import time
import uuid
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

from config import InferenceConfig
from inference import get_server_address, should_load_separate_timing_model
from osuT5.osuT5.inference.server import InferenceClient
from osuT5.osuT5.utils import load_model_loaders
from utils import routed_pickle

from .config_builder import build_inference_config
from .schemas import GenerateParams, JobInfo, JobStatus
from .worker import run_job

DATA_DIR = Path(__file__).resolve().parent.parent / "data" / "jobs"
LOG_TAIL_LINES = 200  # job 信息里保留的日志行数


@dataclass
class _Job:
    job_id: str
    params: GenerateParams
    work_dir: Path
    audio_path: Path
    audio_filename: str
    reference_beatmap_path: Optional[Path] = None
    reference_beatmap_filename: Optional[str] = None

    status: JobStatus = JobStatus.QUEUED
    created_at: float = field(default_factory=time.time)
    started_at: Optional[float] = None
    finished_at: Optional[float] = None

    cfg: Optional[InferenceConfig] = None
    log_lines: list[str] = field(default_factory=list)
    actual_seed: Optional[int] = None
    result_path: Optional[Path] = None
    error: Optional[str] = None

    process: Optional[mp.Process] = None
    out_q: Optional[mp.Queue] = None
    cancel_requested: bool = False

    def to_info(self) -> JobInfo:
        return JobInfo(
            job_id=self.job_id,
            status=self.status,
            created_at=self.created_at,
            started_at=self.started_at,
            finished_at=self.finished_at,
            params=self.params,
            audio_filename=self.audio_filename,
            reference_beatmap_filename=self.reference_beatmap_filename,
            actual_seed=self.actual_seed,
            result_filename=self.result_path.name if self.result_path else None,
            error=self.error,
            log_tail=self.log_lines[-LOG_TAIL_LINES:],
        )


class JobManager:
    def __init__(self):
        self._jobs: dict[str, _Job] = {}
        self._pending: queue_mod.Queue[str] = queue_mod.Queue()
        self._lock = threading.Lock()
        # (socket_path, device, precision, attn, fast_loop, max_batch) -> InferenceClient
        self._server_clients: dict[tuple, InferenceClient] = {}
        self._shutdown = threading.Event()
        self._runner = threading.Thread(target=self._run_loop, daemon=True,
                                        name="job-runner")
        self._runner.start()

    # ---------- 提交与查询 ----------

    def submit(
        self,
        params: GenerateParams,
        *,
        audio_bytes: bytes,
        audio_filename: str,
        reference_beatmap_bytes: Optional[bytes] = None,
        reference_beatmap_filename: Optional[str] = None,
    ) -> JobInfo:
        job_id = uuid.uuid4().hex[:12]
        work_dir = DATA_DIR / job_id
        work_dir.mkdir(parents=True, exist_ok=False)

        audio_path = work_dir / f"input{Path(audio_filename).suffix.lower()}"
        audio_path.write_bytes(audio_bytes)

        ref_path = None
        if reference_beatmap_bytes and reference_beatmap_filename:
            ref_path = work_dir / f"reference{Path(reference_beatmap_filename).suffix.lower()}"
            ref_path.write_bytes(reference_beatmap_bytes)

        job = _Job(
            job_id=job_id,
            params=params,
            work_dir=work_dir,
            audio_path=audio_path,
            audio_filename=audio_filename,
            reference_beatmap_path=ref_path,
            reference_beatmap_filename=reference_beatmap_filename,
        )
        with self._lock:
            self._jobs[job_id] = job
        self._pending.put(job_id)
        return job.to_info()

    def get(self, job_id: str) -> Optional[JobInfo]:
        with self._lock:
            job = self._jobs.get(job_id)
            return job.to_info() if job else None

    def list(self) -> list[JobInfo]:
        with self._lock:
            return [j.to_info() for j in
                    sorted(self._jobs.values(), key=lambda j: j.created_at, reverse=True)]

    def result_path(self, job_id: str) -> Optional[Path]:
        with self._lock:
            job = self._jobs.get(job_id)
            if job and job.status == JobStatus.SUCCEEDED:
                return job.result_path
            return None

    def cancel(self, job_id: str) -> Optional[JobInfo]:
        with self._lock:
            job = self._jobs.get(job_id)
            if not job:
                return None
            if job.status in (JobStatus.SUCCEEDED, JobStatus.FAILED, JobStatus.CANCELED):
                return job.to_info()
            job.cancel_requested = True
            if job.status == JobStatus.QUEUED:
                job.status = JobStatus.CANCELED
                job.finished_at = time.time()
            elif job.process and job.process.is_alive():
                job.process.terminate()
            return job.to_info()

    def delete(self, job_id: str) -> bool:
        with self._lock:
            job = self._jobs.get(job_id)
            if not job or job.status in (JobStatus.RUNNING,):
                return False
            del self._jobs[job_id]
        shutil.rmtree(job.work_dir, ignore_errors=True)
        return True

    def health(self) -> dict:
        with self._lock:
            running = next((j.job_id for j in self._jobs.values()
                            if j.status == JobStatus.RUNNING), None)
            queued = sum(1 for j in self._jobs.values()
                         if j.status == JobStatus.QUEUED)
            return {
                "loaded_models": [str(k[0]) for k in self._server_clients],
                "running_job": running,
                "queued_jobs": queued,
            }

    # ---------- 模型常驻（照搬 web-ui.py 的槽位逻辑） ----------

    @staticmethod
    def _server_key(args: InferenceConfig, *, auto_select: bool, lora_path):
        socket_path = get_server_address(
            args.model_path, lora_path=lora_path, gamemode=args.gamemode,
            auto_select_gamemode_model=auto_select,
        )
        return (socket_path, str(args.device), args.precision,
                args.attn_implementation, args.fast_decoder_loop,
                args.max_batch_size)

    def _ensure_model_server(self, args: InferenceConfig, *, auto_select: bool, lora_path):
        key = self._server_key(args, auto_select=auto_select, lora_path=lora_path)
        existing = self._server_clients.get(key)
        if existing is not None:
            existing.ensure_server()
            return

        model_loader, tokenizer_loader = load_model_loaders(
            ckpt_path=args.model_path,
            t5_args=args.train,
            device=args.device,
            precision=args.precision,
            attn_implementation=args.attn_implementation,
            eval_mode=True,
            pickle_module=routed_pickle,
            lora_path=lora_path,
            gamemode=args.gamemode,
            auto_select_gamemode_model=auto_select,
        )
        client = InferenceClient(
            model_loader,
            tokenizer_loader,
            max_batch_size=args.max_batch_size,
            idle_timeout=3600,
            server_thread_daemon=True,
            socket_path=key[0],
            fast_decoder_loop=args.fast_decoder_loop,
        )
        client.ensure_server()
        self._server_clients[key] = client

    def _ensure_inference_servers(self, args: InferenceConfig):
        specs = [(args.auto_select_gamemode_model, args.lora_path)]
        if should_load_separate_timing_model(args):
            specs.append((False, None))
        required = {self._server_key(args, auto_select=a, lora_path=l)
                    for a, l in specs}
        # 释放不再需要的权重（串行执行，此刻没有在跑的 job）。
        for key in list(self._server_clients.keys() - required):
            self._server_clients[key].shutdown_server()
            del self._server_clients[key]
        for auto_select, lora in specs:
            self._ensure_model_server(args, auto_select=auto_select, lora_path=lora)

    def unload_models(self):
        with self._lock:
            if any(j.status == JobStatus.RUNNING for j in self._jobs.values()):
                raise RuntimeError("有 job 正在运行，不能卸载模型")
            for client in self._server_clients.values():
                client.shutdown_server()
            self._server_clients.clear()

    # ---------- 执行循环 ----------

    def _run_loop(self):
        while not self._shutdown.is_set():
            try:
                job_id = self._pending.get(timeout=0.5)
            except queue_mod.Empty:
                continue
            with self._lock:
                job = self._jobs.get(job_id)
            if not job or job.status != JobStatus.QUEUED:
                continue  # 排队期间被取消
            try:
                self._run_job(job)
            except Exception as e:  # 调度层异常，不能让线程死掉
                with self._lock:
                    job.status = JobStatus.FAILED
                    job.error = f"调度失败: {e}"
                    job.finished_at = time.time()

    def _run_job(self, job: _Job):
        # 1. 构建配置（校验失败直接判 failed，不进 worker）
        job.cfg = build_inference_config(
            job.params,
            audio_path=job.audio_path,
            output_dir=job.work_dir,
            reference_beatmap_path=job.reference_beatmap_path,
        )

        with self._lock:
            job.status = JobStatus.RUNNING
            job.started_at = time.time()

        # 2. 确保模型已常驻
        self._ensure_inference_servers(job.cfg)

        # 3. 起子进程跑推理，收集日志直到结束
        out_q: mp.Queue = mp.Queue()
        proc = mp.Process(target=run_job, args=(job.cfg, out_q), daemon=True)
        with self._lock:
            job.process = proc
            job.out_q = out_q
        proc.start()

        exit_msg = None
        while True:
            try:
                msg = out_q.get(timeout=0.5)
            except queue_mod.Empty:
                if not proc.is_alive():
                    # 进程死了但队列可能还有残留，最后再捞一次
                    try:
                        while True:
                            msg = out_q.get_nowait()
                            if isinstance(msg, dict) and msg.get("_event") == "exit":
                                exit_msg = msg
                            else:
                                self._append_log(job, msg)
                    except queue_mod.Empty:
                        pass
                    break
                continue
            if isinstance(msg, dict) and msg.get("_event") == "exit":
                exit_msg = msg
                break
            self._append_log(job, msg)

        proc.join(timeout=5)
        if proc.is_alive():
            proc.terminate()
            proc.join(timeout=5)

        # 4. 落终态
        with self._lock:
            job.finished_at = time.time()
            if job.cancel_requested:
                job.status = JobStatus.CANCELED
            elif exit_msg and exit_msg.get("code") == 0:
                job.status = JobStatus.SUCCEEDED
                job.result_path = Path(exit_msg["result_path"])
                job.actual_seed = exit_msg.get("seed")
            else:
                job.status = JobStatus.FAILED
                job.error = next(
                    (line for line in reversed(job.log_lines)
                     if line.startswith("ERROR:")),
                    "worker 异常退出，详见日志",
                )
            job.process = None
            job.out_q = None

    def _append_log(self, job: _Job, line):
        with self._lock:
            job.log_lines.append(str(line))
            # 日志全量留在内存里对长任务没意义，截断到 10 倍 tail
            if len(job.log_lines) > LOG_TAIL_LINES * 10:
                del job.log_lines[:len(job.log_lines) - LOG_TAIL_LINES * 5]

    # ---------- 关闭 ----------

    def shutdown(self):
        self._shutdown.set()
        with self._lock:
            for job in self._jobs.values():
                if job.process and job.process.is_alive():
                    job.process.terminate()
            for client in self._server_clients.values():
                client.shutdown_server()
            self._server_clients.clear()
