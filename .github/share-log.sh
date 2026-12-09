#!/usr/bin/env bash
# shortcut: puts this job's log on a ci-log-* branch so it can be read with git while the Mac version is brought up;
# remove this file, its workflow steps and the branches once both builds pass.
set -e
branch="$1"
status="$2"
mkdir -p ../ci-log
cp ci.log ../ci-log/ 2>/dev/null || echo "no log" > ../ci-log/ci.log
cd ../ci-log
git init -q
git add ci.log
git -c user.name=ci -c user.email=ci@localhost commit -q --allow-empty -m "$status $GITHUB_SHA"
git push -fq "https://x-access-token:$GH_TOKEN@github.com/$GITHUB_REPOSITORY.git" "HEAD:refs/heads/$branch"
