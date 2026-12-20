#!/usr/bin/env bash
set -Eeuo pipefail

readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
readonly REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd -P)"
output="${1:-${REPO_ROOT}/docs/llm-acceptance-results.json}"
python3 "${REPO_ROOT}/scripts/run_llm_acceptance.py" --output "$output"
