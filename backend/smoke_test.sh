#!/usr/bin/env bash
# 端到端冒烟：e5 上起后端 → 提交合成鼓点 → 等结果 → 本地跑双指检查。
# 前提：setup_server.sh 已在 e5 跑完；本地已生成 /tmp/test_120bpm.wav。
# 注意：e5 登录 shell 是 fish，所有远程逻辑必须显式走 bash。
# 用法：bash backend/smoke_test.sh [服务器地址]
set -euo pipefail

HOST="${1:-100.110.81.82}"
BASE="/home/huanuyn/mapper-backend"
REPO="$BASE/Mapperatorinator"
VENV="$BASE/venv"
PORT=8787
WAV="${WAV:-/tmp/test_120bpm.wav}"

echo "== 上传测试音频 =="
scp -q "$WAV" "$HOST:/tmp/test_120bpm.wav"

echo "== 启动后端（若未在跑）=="
ssh -o BatchMode=yes "$HOST" bash -s <<EOF
set -e
if curl -sf --max-time 3 http://127.0.0.1:$PORT/api/v1/health >/dev/null; then
    echo '后端已在运行'
else
    cd $REPO
    nohup env HF_ENDPOINT=https://hf-mirror.com HF_HOME=$BASE/hf_cache \
        OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 TOKENIZERS_PARALLELISM=false \
        nice -n 10 $VENV/bin/uvicorn backend.app:app \
        --host 127.0.0.1 --port $PORT > $BASE/uvicorn.log 2>&1 &
    for i in \$(seq 1 30); do
        sleep 2
        curl -sf --max-time 3 http://127.0.0.1:$PORT/api/v1/health >/dev/null && break
    done
fi
curl -s http://127.0.0.1:$PORT/api/v1/health
EOF

echo
echo "== 提交出谱任务（mania 4K，目标 4 星，种子 42）=="
JOB_JSON=$(ssh -o BatchMode=yes "$HOST" bash -s <<EOF
curl -s -F 'audio=@/tmp/test_120bpm.wav' \
  -F 'params={"model":"v32","gamemode":3,"keycount":4,"difficulty":4.0,"seed":42,"title":"smoke-120bpm","device":"cpu","precision":"fp32"}' \
  http://127.0.0.1:$PORT/api/v1/jobs
EOF
)
echo "$JOB_JSON"
JOB_ID=$(echo "$JOB_JSON" | python3 -c "import sys,json; print(json.load(sys.stdin)['job_id'])")
echo "job_id=$JOB_ID"

echo "== 轮询直到结束（CPU 推理，可能要几分钟到十几分钟）=="
while true; do
    sleep 15
    INFO=$(ssh -o BatchMode=yes "$HOST" "curl -s http://127.0.0.1:$PORT/api/v1/jobs/$JOB_ID")
    STATUS=$(echo "$INFO" | python3 -c "import sys,json; print(json.load(sys.stdin)['status'])")
    echo "  $(date +%H:%M:%S) $STATUS"
    case "$STATUS" in
        succeeded|failed|canceled) break ;;
    esac
done

echo "$INFO" | python3 -c "
import sys, json
d = json.load(sys.stdin)
print('状态:', d['status'], ' 实际种子:', d.get('actual_seed'))
print('日志尾部:')
for line in d.get('log_tail', [])[-15:]:
    print('  ', line)
if d.get('error'):
    print('错误:', d['error'])
"

if [ "$STATUS" != "succeeded" ]; then
    echo "冒烟失败" >&2
    exit 1
fi

echo "== 下载谱面并跑双指检查 =="
RESULT_NAME=$(echo "$INFO" | python3 -c "import sys,json; print(json.load(sys.stdin)['result_filename'])")
scp -q "$HOST:$REPO/data/jobs/$JOB_ID/$RESULT_NAME" /tmp/smoke_result.osu
python3 "$(dirname "$0")/../tools/check_thumb4k.py" /tmp/smoke_result.osu --json /tmp/smoke_report.json || true

echo
echo "谱面：/tmp/smoke_result.osu  报告：/tmp/smoke_report.json"
echo "拍点对照：真值每 500ms 一拍（120BPM），检查谱面 timing 段和 note 落点。"
