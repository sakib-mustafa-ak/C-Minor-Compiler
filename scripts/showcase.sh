#!/bin/sh
set -eu

cd "$(dirname "$0")/.."
if [ "${1-}" = "--saved" ]; then
    cat evidence/showcase/reproduction-commands.txt
    sed -n '1,25p' evidence/showcase/student-ir.txt
    sed -n '1,20p' evidence/showcase/backend.ll
    sed -n '1,17p' evidence/showcase/executable-inspection.txt
    cat evidence/showcase/execution-result.txt evidence/showcase/diagnostics.txt
    exit 0
fi
if [ "$#" -ne 0 ]; then
    printf '%s\n' 'Usage: scripts/showcase.sh [--saved]' >&2
    exit 2
fi
make demo
./cminorcc --capabilities
sed -n '1,12p' evidence/showcase/tokens.txt
sed -n '1,12p' evidence/showcase/ast.txt
sed -n '1,16p' evidence/showcase/symbols.txt
sed -n '1,25p' evidence/showcase/student-ir.txt
sed -n '1,20p' evidence/showcase/backend.ll
sed -n '1,20p' evidence/showcase/output.s
sed -n '1,17p' evidence/showcase/executable-inspection.txt
cat evidence/showcase/diagnostics.txt
