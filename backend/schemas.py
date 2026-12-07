"""API 请求/响应模型。

字段与 config.py 的 InferenceConfig 一一对应，只暴露制谱实验需要的子集；
没暴露的字段（如 lookback、timing_leniency）沿用 configs/inference/*.yaml 的默认值。
"""

from enum import Enum
from typing import Optional

from pydantic import BaseModel, Field


class JobStatus(str, Enum):
    QUEUED = "queued"
    RUNNING = "running"
    SUCCEEDED = "succeeded"
    FAILED = "failed"
    CANCELED = "canceled"


class GenerateParams(BaseModel):
    """一次出谱的全部可调条件。默认值对齐「手机双拇指 4K」研究目标。"""

    model: str = "v32"  # configs/inference/ 下的配置名，如 v32、v32-mini
    gamemode: int = 3  # 3 = osu!mania
    keycount: Optional[int] = 4
    difficulty: Optional[float] = None  # 目标星级，不保证成谱星级
    hold_note_ratio: Optional[float] = None
    scroll_speed_ratio: Optional[float] = None

    seed: Optional[int] = None  # 不传则随机，实际用的值在 job 结果里回显
    temperature: Optional[float] = None
    top_p: Optional[float] = None
    cfg_scale: Optional[float] = None

    # 元数据。不传且给了参考谱时，compile_args_from_beatmap 会从参考谱补全。
    title: Optional[str] = None
    artist: Optional[str] = None
    creator: Optional[str] = None
    version: Optional[str] = None
    tags: Optional[str] = None

    # 只生成音频的 [start_time, end_time) 毫秒区间，用于快速试小段
    start_time: Optional[int] = None
    end_time: Optional[int] = None

    export_osz: bool = False
    super_timing: bool = False  # 慢但准的 timing 生成器
    hitsounded: Optional[bool] = None

    # 风格条件
    descriptors: Optional[list[str]] = None
    negative_descriptors: Optional[list[str]] = None
    mapper_id: Optional[int] = None
    year: Optional[int] = None

    # 运行条件。None 表示沿用 yaml 配置（v32.yaml 是 bf16 + auto 设备）。
    device: Optional[str] = None  # cpu/cuda/mps/auto
    precision: Optional[str] = None  # fp32/bf16/fp16/amp
    use_reference_timing: bool = False  # 上传了参考 .osu 时，只取它的 timing 作为上下文


class JobInfo(BaseModel):
    job_id: str
    status: JobStatus
    created_at: float
    started_at: Optional[float] = None
    finished_at: Optional[float] = None
    params: GenerateParams
    audio_filename: str
    reference_beatmap_filename: Optional[str] = None

    # 结束后回填
    actual_seed: Optional[int] = None
    result_filename: Optional[str] = None
    error: Optional[str] = None

    log_tail: list[str] = Field(default_factory=list)  # 最近若干行推理日志


class JobList(BaseModel):
    jobs: list[JobInfo]


class ModelInfo(BaseModel):
    name: str  # 配置名，传给 GenerateParams.model
    model_path: str
    version: Optional[str] = None


class HealthInfo(BaseModel):
    status: str = "ok"
    loaded_models: list[str] = Field(default_factory=list)  # 已常驻的模型服务
    running_job: Optional[str] = None
    queued_jobs: int = 0
