# 制谱后端

把 Mapperatorinator 的推理封装成 HTTP API：上传音频 → 异步生成 → 下载 `.osu`/`.osz`。
复用仓库既有机制（hydra 配置、`compile_args` 校验、模型常驻 socket 服务、子进程隔离），
与 `web-ui.py` 同一套推理路径，只是换成无界面的 API 形态。

## 运行

```bash
# 仓库根目录。先装主依赖，再装后端额外依赖
pip install -r requirements.txt -r backend/requirements.txt

uvicorn backend.app:app --host 127.0.0.1 --port 8787
```

首次出谱会下载/加载模型权重（V32 约 866 MB），之后常驻内存，连续出谱不重复加载。
**不要绑定到非回环地址**：API 无认证。

## API

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| POST | `/api/v1/jobs` | 提交任务。multipart：`audio` 文件 + `params`（JSON 字符串，见 `backend/schemas.py` 的 `GenerateParams`）+ 可选 `reference_beatmap`（.osu）。返回 202 与 job_id |
| GET | `/api/v1/jobs/{id}` | 状态：`queued/running/succeeded/failed/canceled`，含日志尾部、实际种子、错误信息 |
| GET | `/api/v1/jobs/{id}/result` | 下载 `.osu` 或 `.osz` |
| GET | `/api/v1/jobs` | 全部任务 |
| DELETE | `/api/v1/jobs/{id}` | 运行中则取消；`?purge=true` 删除已结束任务及其文件 |
| GET | `/api/v1/models` | 可用的模型配置名（`configs/inference/*.yaml`） |
| GET | `/api/v1/health` | 已常驻模型、运行中/排队任务数 |
| POST | `/api/v1/admin/unload_models` | 空闲时释放模型权重 |

交互式文档：启动后访问 `http://127.0.0.1:8787/docs`。

## 示例：4K 双拇指实验的三组调用

```bash
# A 组：V32 只听音频（mania 4K，目标 4.5 星，固定种子便于复现）
curl -F "audio=@song.mp3" -F 'params={"model":"v32","gamemode":3,"keycount":4,"difficulty":4.5,"seed":42,"title":"song"}' \
  http://127.0.0.1:8787/api/v1/jobs

# C 组：同参数 + 只取参考谱的 timing（use_reference_timing）。
# 注意：必须像 A 组一样显式传 difficulty/hold_note_ratio/seed——
# 只要给了参考谱，compile_args_from_beatmap 就会补全所有 None 字段，
# 不显式传参会让 C 组偷偷继承参考谱的条件，与 A 组不可比。
curl -F "audio=@song.mp3" -F "reference_beatmap=@ref.osu" \
  -F 'params={"model":"v32","gamemode":3,"keycount":4,"difficulty":4.5,"seed":42,"use_reference_timing":true}' \
  http://127.0.0.1:8787/api/v1/jobs

# 轮询与下载
curl http://127.0.0.1:8787/api/v1/jobs/<job_id>
curl -OJ http://127.0.0.1:8787/api/v1/jobs/<job_id>/result
```

## 结构

```
backend/
├── app.py             # FastAPI 路由
├── jobs.py            # JobManager：串行队列、模型常驻槽位、子进程调度、取消
├── worker.py          # 子进程入口：跑 inference.main(cfg)，日志回传
├── config_builder.py  # GenerateParams → InferenceConfig（hydra compose + compile_args）
└── schemas.py         # API 数据模型
data/jobs/<job_id>/    # 每个任务的输入音频、参考谱、输出谱面
```

## 设计取舍

- **任务异步**：出谱要几十秒到几分钟，同步 HTTP 会超时；用轮询而不是 WebSocket，先简单。
- **串行执行**：单 GPU 一次跑一个 job，其余排队。`InferenceServer` 本身支持 batch，
  并行采样是 `InferenceConfig.parallel` 的事，不在 API 层做并发。
- **取消 = terminate 子进程**：模型权重在本进程持有的 server 线程里，杀 worker 不伤权重。
- **模型常驻按 (模型, 设备, 精度, …) 做 key**：与 web-ui 相同；切换配置时自动释放旧权重。
- **取消/失败的任务文件保留在 `data/jobs/`**，便于事后查日志复现；要清理用 `purge=true`。
