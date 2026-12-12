export IDF_PYTHON_CHECK_CONSTRAINTS=no
. "$(dirname "${BASH_SOURCE[0]}")/esp-idf/export.sh" > /tmp/export.log 2>&1 || { tail -5 /tmp/export.log; }
