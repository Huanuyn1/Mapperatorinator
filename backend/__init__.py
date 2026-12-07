"""Mapperatorinator 制谱后端。

把仓库里 web-ui.py 的「组配置 → 常驻模型服务 → 子进程跑 main(cfg)」流程
封装成 HTTP API：上传音频，异步生成 .osu/.osz，轮询状态，下载结果。
"""
