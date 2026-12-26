#!/bin/bash
cd ~/edk2-mtk/Common/edk2/BaseTools/Conf
# Copy all templates to their actual names if they don't exist
for f in *.template; do
    base="${f%.template}"
    if [ ! -f "$base" ]; then
        cp "$f" "$base"
        echo "copied $f -> $base"
    fi
done
echo "---"
ls build_rule.txt target.txt tools_def.txt 2>&1

# Now run the build
cd ~/edk2-mtk
bash /mnt/c/edk2-mtk/.shim/build-agate.sh
