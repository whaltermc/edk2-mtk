#!/bin/bash
cd ~/edk2-mtk/Common/edk2/BaseTools/Source/C/VfrCompile

# Uncomment the ATokenBuffer.o rule if it got commented
sed -i 's/^#ATokenBuffer\.o:/ATokenBuffer.o:/' GNUmakefile
# Fix the recipe line under it (tab-indented, starts with $(BUILD_CXX))
sed -i '/^ATokenBuffer.o:/,/^[^#\t]/{s/^#\t/\t/}' GNUmakefile

# Verify the fix
echo "=== Lines around ATokenBuffer ==="
grep -n -A1 "ATokenBuffer" GNUmakefile | head -6

echo "=== Retrying BaseTools build ==="
cd ~/edk2-mtk
make -C Common/edk2/BaseTools 2>&1 | tail -10
