"""推理 worker：在独立进程里跑 main(cfg)。

照搬 web-ui.py 的 _inference_worker 模式：stdout/stderr 重定向进队列，
主进程据此更新 job 日志。放在独立模块是为了 multiprocessing spawn 也能
按模块路径找到入口（web-ui.py 文件名带横杠，只能 fork）。
"""

import multiprocessing as mp
import sys
import traceback

from config import InferenceConfig


class _QueueWriter:
    """把 print/日志按行转发进 mp.Queue。"""

    def __init__(self, q: mp.Queue):
        self.q = q
        self.buf = ""

    def write(self, s):
        self.buf += s
        while "\n" in self.buf:
            line, self.buf = self.buf.split("\n", 1)
            if line.strip():
                self.q.put(line)

    def flush(self):
        if self.buf.strip():
            self.q.put(self.buf)
        self.buf = ""


def run_job(cfg: InferenceConfig, out_q: mp.Queue):
    """进程入口。消息协议：str 为日志行；dict 为结束事件。"""
    sys.stdout = _QueueWriter(out_q)
    sys.stderr = sys.stdout

    # 延迟 import：让子进程 fork 后再碰 torch/CUDA，避免父进程状态污染。
    from inference import main

    try:
        # main() 直接接受 InferenceConfig（见 inference.py:686），
        # 返回 (Beatmap, result_path)。
        _, result_path = main(cfg)
        sys.stdout.flush()
        out_q.put({"_event": "exit", "code": 0,
                   "result_path": str(result_path), "seed": cfg.seed})
    except Exception as e:
        try:
            out_q.put(f"ERROR: {e}")
            out_q.put(traceback.format_exc())
        except Exception:
            pass
        out_q.put({"_event": "exit", "code": 1})
