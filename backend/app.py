"""FastAPI 入口。

运行（在仓库根目录）：
    uvicorn backend.app:app --host 127.0.0.1 --port 8787

只绑定本机回环：API 没有认证，且能读服务器文件系统上的模型权重，
不要暴露到局域网/公网。
"""

import atexit
from contextlib import asynccontextmanager
from pathlib import Path

from fastapi import FastAPI, File, Form, HTTPException, UploadFile
from fastapi.responses import FileResponse

from .config_builder import REPO_ROOT, list_model_configs
from .jobs import DATA_DIR, JobManager
from .schemas import GenerateParams, HealthInfo, JobInfo, JobList, ModelInfo

VALID_AUDIO_SUFFIXES = {".mp3", ".wav", ".ogg", ".m4a", ".flac"}


@asynccontextmanager
async def lifespan(app: FastAPI):
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    app.state.jobs = JobManager()
    atexit.register(app.state.jobs.shutdown)
    yield
    app.state.jobs.shutdown()


app = FastAPI(
    title="Mapperatorinator 制谱后端",
    version="0.1.0",
    lifespan=lifespan,
)


def _jobs(app_: FastAPI) -> JobManager:
    return app_.state.jobs


@app.get("/api/v1/health", response_model=HealthInfo)
def health():
    h = _jobs(app).health()
    return HealthInfo(status="ok", **h)


@app.get("/api/v1/models", response_model=list[ModelInfo])
def models():
    """列出 configs/inference/ 下可用的模型配置。"""
    from hydra import initialize_config_dir, compose
    from omegaconf import OmegaConf
    from config import InferenceConfig

    result = []
    for name in list_model_configs():
        try:
            with initialize_config_dir(version_base="1.1",
                                       config_dir=str(REPO_ROOT / "configs" / "inference")):
                cfg: InferenceConfig = OmegaConf.to_object(compose(config_name=name))
            result.append(ModelInfo(name=name, model_path=cfg.model_path,
                                    version=getattr(cfg, "version", None)))
        except Exception:
            result.append(ModelInfo(name=name, model_path="(读取失败)"))
    return result


@app.post("/api/v1/jobs", response_model=JobInfo, status_code=202)
async def create_job(
    audio: UploadFile = File(..., description="歌曲音频，mp3/wav/ogg/m4a/flac"),
    reference_beatmap: UploadFile | None = File(None, description="可选参考 .osu"),
    params: str = Form(..., description="GenerateParams 的 JSON 字符串"),
):
    """提交出谱任务，立即返回 job_id，后台异步生成。"""
    import json
    from pydantic import ValidationError

    try:
        parsed = GenerateParams.model_validate(json.loads(params))
    except (json.JSONDecodeError, ValidationError) as e:
        raise HTTPException(400, f"params 不是合法的 GenerateParams JSON: {e}")

    suffix = Path(audio.filename or "").suffix.lower()
    if suffix not in VALID_AUDIO_SUFFIXES:
        raise HTTPException(400, f"音频扩展名须为 {sorted(VALID_AUDIO_SUFFIXES)} 之一")

    ref_bytes = None
    ref_name = None
    if reference_beatmap and reference_beatmap.filename:
        if not reference_beatmap.filename.lower().endswith(".osu"):
            raise HTTPException(400, "参考谱必须是 .osu 文件")
        ref_bytes = await reference_beatmap.read()
        ref_name = reference_beatmap.filename

    audio_bytes = await audio.read()
    if not audio_bytes:
        raise HTTPException(400, "音频文件为空")

    return _jobs(app).submit(
        parsed,
        audio_bytes=audio_bytes,
        audio_filename=audio.filename,
        reference_beatmap_bytes=ref_bytes,
        reference_beatmap_filename=ref_name,
    )


@app.get("/api/v1/jobs", response_model=JobList)
def list_jobs():
    return JobList(jobs=_jobs(app).list())


@app.get("/api/v1/jobs/{job_id}", response_model=JobInfo)
def get_job(job_id: str):
    info = _jobs(app).get(job_id)
    if not info:
        raise HTTPException(404, "job 不存在")
    return info


@app.get("/api/v1/jobs/{job_id}/result")
def get_result(job_id: str):
    """下载生成的 .osu 或 .osz。"""
    manager = _jobs(app)
    path = manager.result_path(job_id)
    if not path or not path.exists():
        info = manager.get(job_id)
        if not info:
            raise HTTPException(404, "job 不存在")
        raise HTTPException(409, f"job 状态为 {info.status}，结果不可用")
    return FileResponse(path, filename=path.name)


@app.delete("/api/v1/jobs/{job_id}", status_code=204)
def cancel_or_delete_job(job_id: str, purge: bool = False):
    """运行中则取消；已结束加 ?purge=true 连同工作目录删除。"""
    manager = _jobs(app)
    info = manager.get(job_id)
    if not info:
        raise HTTPException(404, "job 不存在")
    if purge:
        if not manager.delete(job_id):
            raise HTTPException(409, "job 正在运行，先取消再删除")
        return
    manager.cancel(job_id)


@app.post("/api/v1/admin/unload_models", status_code=204)
def unload_models():
    """释放常驻模型权重（空闲时）。下次出谱会重新加载。"""
    try:
        _jobs(app).unload_models()
    except RuntimeError as e:
        raise HTTPException(409, str(e))
