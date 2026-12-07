#!/usr/bin/env bash
# V100 服务器（e5-2696v3）上的后端部署脚本。
# 前提：仓库已 rsync 到 ~/mapper-backend/Mapperatorinator，slider fork 在 ~/mapper-backend/slider。
# 幂等：已完成的步骤会跳过。用法：bash setup_server.sh
set -euo pipefail

BASE="$HOME/mapper-backend"
REPO="$BASE/Mapperatorinator"
VENV="$BASE/venv"
PY="$VENV/bin/python"

echo "== 1/4 venv (python 3.12) =="
if [ ! -x "$PY" ]; then
    uv venv --python 3.12 "$VENV"
fi

echo "== 2/4 安装依赖 =="
# CPU 版 torch：服务器 GPU 被 Strata 占满，先走 CPU 冒烟。
# pytorch 官方 cpu 源在国内可达性差时，退回 USTC pypi 源里的 CUDA 版（大但能用）。
TORCH_INDEX="https://download.pytorch.org/whl/cpu"
# USTC 偶发 429，准备多个镜像轮着试
PYPI_MIRRORS=(
    "https://mirrors.ustc.edu.cn/pypi/simple"
    "https://mirrors.aliyun.com/pypi/simple/"
    "https://pypi.tuna.tsinghua.edu.cn/simple"
)
PYPI_INDEX="${PYPI_MIRRORS[0]}"

uv_install() {
    local i
    for i in "${!PYPI_MIRRORS[@]}"; do
        if uv pip install --python "$PY" --index-url "${PYPI_MIRRORS[$i]}" "$@"; then
            return 0
        fi
        echo "镜像 ${PYPI_MIRRORS[$i]} 失败，换下一个" >&2
        sleep 5
    done
    return 1
}

if ! "$PY" -c "import torch" 2>/dev/null; then
    if curl -sf -o /dev/null --max-time 10 "$TORCH_INDEX/"; then
        uv pip install --python "$PY" --index-url "$TORCH_INDEX" torch torchaudio
    else
        echo "pytorch cpu 源不可达，改用 USTC pypi（CUDA 版 torch，体积大）"
        uv pip install --python "$PY" --index-url "$PYPI_INDEX" torch torchaudio
    fi
fi

uv_install \
    "transformers==4.57.3" "accelerate==1.12.0" "hydra-core==1.3.2" \
    "einops==0.8.1" "numpy" "scipy" "pandas" "pydub==0.25.1" "tqdm" \
    "huggingface-hub==0.36.2" "hf-xet==1.4.2" "datasets==4.8.3" "wandb" \
    "PyYAML==6.0.3" "rich" \
    "fastapi>=0.115" "uvicorn[standard]>=0.30" "python-multipart>=0.0.9"

# slider 是作者的 GitHub fork，服务器访问 GitHub 不稳，用本地 rsync 过去的副本
if ! "$PY" -c "import slider" 2>/dev/null; then
    uv_install "$BASE/slider"
fi

echo "== 3/4 下载模型权重（hf-mirror）=="
export HF_ENDPOINT="https://hf-mirror.com"
if [ ! -d "$BASE/hf_cache" ] || [ -z "$(ls -A "$BASE/hf_cache" 2>/dev/null)" ]; then
    HF_HOME="$BASE/hf_cache" "$PY" -c "
from huggingface_hub import snapshot_download
p = snapshot_download('OliBomby/Mapperatorinator-v32')
print('权重在', p)
"
fi

echo "== 4/4 自检 =="
cd "$REPO"
"$PY" -c "
import sys; sys.path.insert(0, '.')
import torch, transformers, hydra, slider, fastapi
print('torch', torch.__version__, 'cuda?', torch.cuda.is_available())
import inference  # 整条 import 链能走通才算数
print('inference 模块导入 OK')
"

echo "部署完成。启动命令（限 8 线程 + 低优先级，避免影响 Strata）："
echo "  cd $REPO && HF_ENDPOINT=https://hf-mirror.com HF_HOME=$BASE/hf_cache \\"
echo "    OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 TOKENIZERS_PARALLELISM=false \\"
echo "    nice -n 10 $VENV/bin/uvicorn backend.app:app --host 127.0.0.1 --port 8787"
