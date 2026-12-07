"""从 API 参数构建 InferenceConfig。

复用 web-ui.py 的既有流程：hydra compose 出 yaml 默认配置 → 覆盖请求字段 →
compile_args 做设备/精度回退、路径校验、随机种子填充。不重新发明配置逻辑。
"""

from pathlib import Path
from typing import Optional

from hydra import initialize_config_dir, compose
from omegaconf import OmegaConf

from config import InferenceConfig
from inference import compile_args
from osuT5.osuT5.event import ContextType

from .schemas import GenerateParams

REPO_ROOT = Path(__file__).resolve().parent.parent
CONFIG_DIR = REPO_ROOT / "configs" / "inference"


def list_model_configs() -> list[str]:
    """configs/inference/ 下可用的模型配置名（不含 default 和子目录）。"""
    return sorted(p.stem for p in CONFIG_DIR.glob("*.yaml") if p.stem != "default")


def build_inference_config(
    params: GenerateParams,
    *,
    audio_path: Path,
    output_dir: Path,
    reference_beatmap_path: Optional[Path] = None,
) -> InferenceConfig:
    """构建并校验 InferenceConfig。校验失败抛 ValueError。"""
    available = list_model_configs()
    if params.model not in available:
        raise ValueError(f"未知模型配置 '{params.model}'，可选：{', '.join(available)}")

    with initialize_config_dir(version_base="1.1", config_dir=str(CONFIG_DIR)):
        cfg = compose(config_name=params.model)
    cfg: InferenceConfig = OmegaConf.to_object(cfg)

    # 路径
    cfg.audio_path = str(audio_path)
    cfg.output_path = str(output_dir)
    cfg.beatmap_path = str(reference_beatmap_path) if reference_beatmap_path else None

    # 玩法与条件
    cfg.gamemode = params.gamemode
    cfg.keycount = params.keycount
    cfg.difficulty = params.difficulty
    cfg.hold_note_ratio = params.hold_note_ratio
    cfg.scroll_speed_ratio = params.scroll_speed_ratio

    # 采样
    if params.seed is not None:
        cfg.seed = params.seed
    if params.temperature is not None:
        cfg.temperature = params.temperature
    if params.top_p is not None:
        cfg.top_p = params.top_p
    if params.cfg_scale is not None:
        cfg.cfg_scale = params.cfg_scale

    # 元数据
    for key in ("title", "artist", "creator", "version", "tags"):
        value = getattr(params, key)
        if value is not None:
            setattr(cfg, key, value)

    # 片段与输出
    cfg.start_time = params.start_time
    cfg.end_time = params.end_time
    cfg.export_osz = params.export_osz
    cfg.super_timing = params.super_timing
    if params.hitsounded is not None:
        cfg.hitsounded = params.hitsounded

    # 风格
    cfg.descriptors = params.descriptors
    cfg.negative_descriptors = params.negative_descriptors
    cfg.mapper_id = params.mapper_id
    cfg.year = params.year

    # 运行条件：None 沿用 yaml；v32.yaml 默认 bf16，compile_args 会在
    # 非 CUDA 或不支持 bf16 的卡上自动回退 fp32。
    if params.device is not None:
        cfg.device = params.device
    if params.precision is not None:
        cfg.precision = params.precision

    # 参考谱上下文：只给 timing（实验 C 组），还是整张谱作为风格上下文。
    # 注意：只要给了 beatmap_path，compile_args_from_beatmap 就会补全
    # difficulty/hold_note_ratio 等 None 字段——C 组实验必须显式传这些参数，
    # 否则两组条件不可比。
    if reference_beatmap_path and params.use_reference_timing:
        cfg.in_context = [ContextType.TIMING]

    # 模型常驻：worker 通过 socket 连接本进程持有的 InferenceServer。
    cfg.use_server = True

    compile_args(cfg, verbose=False)
    return cfg
