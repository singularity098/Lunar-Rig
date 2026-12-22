#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
#
# Re-runs a failed run's jobs when they failed only because GitHub had no machine for them (macOS runners are often
# short: the job waits 15 minutes and is cancelled without starting). A run with any real failure is left alone.
#
#   retry-unstarted-jobs.sh <run id>      (GH_REPO: owner/name; DRY_RUN=1 only says what it would do)
set -euo pipefail

run="$1"
repo="${GH_REPO:?}"

jobs="$(gh api "repos/$repo/actions/runs/$run/jobs?per_page=100" \
    --jq '.jobs[] | select(.conclusion != "success" and .conclusion != "skipped") | "\(.id) \(.name)"')"

if [ -z "$jobs" ]; then
    echo "No failed jobs in run $run"
    exit 0
fi

while read -r id name; do
    # A job's id is also its check run's
    messages="$(gh api "repos/$repo/check-runs/$id/annotations" --jq '.[].message')"
    if ! grep -q "was not acquired by Runner" <<< "$messages"; then
        echo "$name failed for another reason: not retrying"
        exit 0
    fi
    echo "$name never got a machine"
done <<< "$jobs"

if [ "${DRY_RUN:-}" = 1 ]; then
    echo "Would re-run them"
else
    gh api -X POST "repos/$repo/actions/runs/$run/rerun-failed-jobs" > /dev/null
    echo "Re-running them"
fi
